// Prince backup reader.
//
// A Prince backup is a zip holding one SQL Server backup (.bak). A .bak keeps the database's 8 KB pages
// as they are, so the tables can be read straight from the pages:
//   1. unzip (inflate) the .bak as a stream, never the whole file in memory;
//   2. pass 1: keep the pages of the system catalog and learn where each table lives;
//   3. pass 2: read the rows of the few tables we need (products, barcodes, prices, accounts...).
#include "prince.h"
#include <map>
#include <set>
#include <algorithm>
#include <cstring>
#include <cmath>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

static inline u16 rd16(const u8* p) { return (u16)(p[0] | (p[1] << 8)); }
static inline u32 rd32(const u8* p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static inline u64 rd64(const u8* p) { return (u64)rd32(p) | ((u64)rd32(p + 4) << 32); }

namespace {

struct Fail { ws msg; };
const wchar_t* E_BROKEN = L"فایل ناقص یا خراب است.";

// ---------------------------------------------------------------- file input
struct InFile {
    HANDLE f = INVALID_HANDLE_VALUE;
    u64 size = 0;
    ~InFile() { if (f != INVALID_HANDLE_VALUE) CloseHandle(f); }
    bool open(const ws& path) {
        f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0);
        if (f == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER s;
        if (!GetFileSizeEx(f, &s)) return false;
        size = (u64)s.QuadPart;
        return true;
    }
    bool readAt(u64 pos, void* buf, u32 n) {
        LARGE_INTEGER p;
        p.QuadPart = (LONGLONG)pos;
        if (!SetFilePointerEx(f, p, 0, FILE_BEGIN)) return false;
        DWORD got = 0, total = 0;
        while (total < n) {
            if (!ReadFile(f, (u8*)buf + total, n - total, &got, 0) || got == 0) return false;
            total += got;
        }
        return true;
    }
};

// Sequential reader over a byte range of the file.
struct Range {
    InFile* f;
    u64 pos, end;
    std::vector<u8> buf;
    size_t bp = 0, bn = 0;
    Range(InFile* file, u64 start, u64 stop) : f(file), pos(start), end(stop), buf(1 << 20) {}
    u64 left() const { return (end - pos) + (bn - bp); }
    bool fill() {
        if (pos >= end) return false;
        u32 n = (u32)std::min<u64>(buf.size(), end - pos);
        if (!f->readAt(pos, buf.data(), n)) throw Fail{ E_BROKEN };
        pos += n;
        bp = 0;
        bn = n;
        return true;
    }
};

typedef void (*SinkFn)(void* ctx, const u8* data, size_t n);

// ---------------------------------------------------------------- inflate (RFC 1951)
struct Huff {
    static const int FAST = 10;
    u16 fast[1 << FAST];        // (symbol << 4) | length, 0 = longer code
    short count[16], symbol[320];
    bool build(const u8* lens, int n) {
        memset(count, 0, sizeof count);
        for (int i = 0; i < n; i++) count[lens[i]]++;
        count[0] = 0;
        short offs[16];
        offs[1] = 0;
        for (int l = 1; l < 15; l++) offs[l + 1] = (short)(offs[l] + count[l]);
        int left = 1;
        for (int l = 1; l < 16; l++) { left <<= 1; left -= count[l]; if (left < 0) return false; }
        for (int i = 0; i < n; i++) if (lens[i]) symbol[offs[lens[i]]++] = (short)i;
        memset(fast, 0, sizeof fast);
        int code = 0, k = 0;
        for (int l = 1; l <= FAST; l++) {
            for (int j = 0; j < count[l]; j++, k++, code++) {
                int rev = 0;
                for (int b = 0; b < l; b++) if (code & (1 << b)) rev |= 1 << (l - 1 - b);
                for (int x = rev; x < (1 << FAST); x += 1 << l) fast[x] = (u16)((symbol[k] << 4) | l);
            }
            code <<= 1;
        }
        return true;
    }
};

struct Inflater {
    Range& in;
    SinkFn sink;
    void* ctx;
    volatile bool* stop;
    u64 bits = 0;
    int nb = 0, overrun = 0;
    std::vector<u8> out;
    size_t op = 0, flushed = 0;
    static const size_t WIN = 32768, OUTN = (2u << 20) + WIN;
    Inflater(Range& r, SinkFn s, void* c, volatile bool* st) : in(r), sink(s), ctx(c), stop(st), out(OUTN) {}

    inline void need(int n) {
        while (nb < n) {
            if (in.bp >= in.bn && !in.fill()) {
                if (++overrun > 16) throw Fail{ E_BROKEN };
                nb += 8;            // just past the end: zeros (only the last code's lookahead)
                continue;
            }
            bits |= (u64)in.buf[in.bp++] << nb;
            nb += 8;
        }
    }
    inline u32 take(int n) {
        if (n == 0) return 0;
        need(n);
        u32 v = (u32)(bits & ((1ull << n) - 1));
        bits >>= n;
        nb -= n;
        return v;
    }
    int decode(const Huff& h) {
        need(16);
        u16 e = h.fast[bits & ((1 << Huff::FAST) - 1)];
        if (e) { int l = e & 15; bits >>= l; nb -= l; return e >> 4; }
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; l++) {
            code |= (int)take(1);
            int c = h.count[l];
            if (code - c < first) return h.symbol[index + (code - first)];
            index += c;
            first += c;
            first <<= 1;
            code <<= 1;
        }
        throw Fail{ E_BROKEN };
    }
    void flush(bool all) {
        if (op > flushed) sink(ctx, out.data() + flushed, op - flushed);
        if (all) { flushed = op; return; }
        memmove(out.data(), out.data() + op - WIN, WIN);
        op = flushed = WIN;
    }
    inline void room() { if (op + 300 > OUTN) flush(false); }
    void stored() {
        bits >>= nb & 7;
        nb -= nb & 7;
        u32 len = take(16), nlen = take(16);
        if ((len ^ 0xFFFF) != nlen) throw Fail{ E_BROKEN };
        while (len--) { room(); out[op++] = (u8)take(8); }
    }
    void codes(const Huff& lit, const Huff& dist) {
        static const short lb[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
        static const short le[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
        static const int db[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
        static const short de[] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
        for (;;) {
            int s = decode(lit);
            if (s < 256) { room(); out[op++] = (u8)s; continue; }
            if (s == 256) return;
            s -= 257;
            if (s >= 29) throw Fail{ E_BROKEN };
            int len = lb[s] + (int)take(le[s]);
            int d = decode(dist);
            if (d >= 30) throw Fail{ E_BROKEN };
            size_t dd = (size_t)db[d] + take(de[d]);
            room();
            if (dd > op) throw Fail{ E_BROKEN };
            u8* o = out.data() + op;
            const u8* from = o - dd;
            for (int i = 0; i < len; i++) o[i] = from[i];
            op += len;
        }
    }
    void run() {
        Huff lit, dist;
        int last;
        do {
            if (*stop) return;
            last = (int)take(1);
            int type = (int)take(2);
            if (type == 0) stored();
            else if (type == 1) {
                u8 l[288];
                int i = 0;
                for (; i < 144; i++) l[i] = 8;
                for (; i < 256; i++) l[i] = 9;
                for (; i < 280; i++) l[i] = 7;
                for (; i < 288; i++) l[i] = 8;
                u8 d[30];
                for (i = 0; i < 30; i++) d[i] = 5;
                lit.build(l, 288);
                dist.build(d, 30);
                codes(lit, dist);
            } else if (type == 2) {
                static const u8 order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
                int nlen = (int)take(5) + 257, ndist = (int)take(5) + 1, ncode = (int)take(4) + 4;
                if (nlen > 286 || ndist > 30) throw Fail{ E_BROKEN };
                u8 cl[19] = {};
                for (int i = 0; i < ncode; i++) cl[order[i]] = (u8)take(3);
                Huff ch;
                if (!ch.build(cl, 19)) throw Fail{ E_BROKEN };
                u8 lens[320] = {};
                int i = 0;
                while (i < nlen + ndist) {
                    int s = decode(ch);
                    if (s < 16) { lens[i++] = (u8)s; continue; }
                    int rep, v = 0;
                    if (s == 16) { if (i == 0) throw Fail{ E_BROKEN }; v = lens[i - 1]; rep = 3 + (int)take(2); }
                    else if (s == 17) rep = 3 + (int)take(3);
                    else rep = 11 + (int)take(7);
                    if (i + rep > nlen + ndist) throw Fail{ E_BROKEN };
                    while (rep--) lens[i++] = (u8)v;
                }
                lit.build(lens, nlen);
                dist.build(lens + nlen, ndist);
                codes(lit, dist);
            } else throw Fail{ E_BROKEN };
        } while (!last);
        flush(true);
    }
};

// ---------------------------------------------------------------- where the .bak bytes are
struct Source {
    InFile file;
    u64 start = 0, csize = 0;
    bool deflated = false;
};

void openSource(const ws& path, Source& s) {
    if (!s.file.open(path)) throw Fail{ L"فایل باز نشد." };
    u8 head[4] = {};
    if (s.file.size < 4096 || !s.file.readAt(0, head, 4)) throw Fail{ L"این فایل، پشتیبان پرنس نیست." };
    if (memcmp(head, "TAPE", 4) == 0) { s.start = 0; s.csize = s.file.size; return; }
    if (memcmp(head, "PK\x03\x04", 4) != 0) throw Fail{ L"این فایل، پشتیبان پرنس نیست (باید zip یا bak باشد)." };
    // zip: find the central directory
    u32 tailN = (u32)std::min<u64>(s.file.size, 65557);
    std::vector<u8> tail(tailN);
    if (!s.file.readAt(s.file.size - tailN, tail.data(), tailN)) throw Fail{ E_BROKEN };
    int eocd = -1;
    for (int i = (int)tailN - 22; i >= 0; i--) if (rd32(&tail[i]) == 0x06054b50) { eocd = i; break; }
    if (eocd < 0) throw Fail{ E_BROKEN };
    u64 cdOff = rd32(&tail[eocd + 16]), cdSize = rd32(&tail[eocd + 12]);
    if (cdOff == 0xFFFFFFFFu && eocd >= 20 && rd32(&tail[eocd - 20]) == 0x07064b50) {
        u64 z64 = rd64(&tail[eocd - 20 + 8]);
        u8 z[56];
        if (!s.file.readAt(z64, z, 56) || rd32(z) != 0x06064b50) throw Fail{ E_BROKEN };
        cdSize = rd64(z + 40);
        cdOff = rd64(z + 48);
    }
    if (cdSize > (64u << 20) || cdOff + cdSize > s.file.size) throw Fail{ E_BROKEN };
    std::vector<u8> cd((size_t)cdSize);
    if (cdSize && !s.file.readAt(cdOff, cd.data(), (u32)cdSize)) throw Fail{ E_BROKEN };
    bool found = false, foundBak = false;
    u64 bestU = 0, bestOff = 0, bestC = 0;
    int bestMethod = 0, bestFlags = 0;
    for (size_t p = 0; p + 46 <= cd.size() && rd32(&cd[p]) == 0x02014b50;) {
        int flags = rd16(&cd[p + 8]), method = rd16(&cd[p + 10]);
        u64 csz = rd32(&cd[p + 20]), usz = rd32(&cd[p + 24]);
        int nl = rd16(&cd[p + 28]), xl = rd16(&cd[p + 30]), cl = rd16(&cd[p + 32]);
        u64 lo = rd32(&cd[p + 42]);
        if (p + 46 + nl + xl > cd.size()) break;
        std::string name((const char*)&cd[p + 46], nl);
        for (size_t x = p + 46 + nl; x + 4 <= p + 46 + nl + xl;) {       // zip64 sizes / offset
            int id = rd16(&cd[x]), sz = rd16(&cd[x + 2]);
            if (id == 1) {
                size_t q = x + 4;
                if (usz == 0xFFFFFFFFu && q + 8 <= x + 4 + sz) { usz = rd64(&cd[q]); q += 8; }
                if (csz == 0xFFFFFFFFu && q + 8 <= x + 4 + sz) { csz = rd64(&cd[q]); q += 8; }
                if (lo == 0xFFFFFFFFu && q + 8 <= x + 4 + sz) { lo = rd64(&cd[q]); q += 8; }
            }
            x += 4 + sz;
        }
        std::string low = name;
        for (auto& c : low) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        bool isBak = low.size() > 4 && low.compare(low.size() - 4, 4, ".bak") == 0;
        if ((isBak && !foundBak) || (isBak == foundBak && usz > bestU)) {
            found = true; foundBak = isBak;
            bestU = usz; bestC = csz; bestOff = lo; bestMethod = method; bestFlags = flags;
        }
        p += 46 + nl + xl + cl;
    }
    if (!found) throw Fail{ L"در این فایل zip، پشتیبان پرنس (فایل bak) پیدا نشد." };
    if (bestFlags & 1) throw Fail{ L"فایل zip رمز دارد. اول آن را باز (Extract) کنید و فایل bak را انتخاب کنید." };
    if (bestMethod != 0 && bestMethod != 8) throw Fail{ L"این نوع فشرده‌سازی zip پشتیبانی نمی‌شود. فایل را Extract کنید و فایل bak را انتخاب کنید." };
    u8 lh[30];
    if (!s.file.readAt(bestOff, lh, 30) || rd32(lh) != 0x04034b50) throw Fail{ E_BROKEN };
    s.start = bestOff + 30 + rd16(lh + 26) + rd16(lh + 28);
    s.csize = bestC;
    s.deflated = bestMethod == 8;
    if (s.start + s.csize > s.file.size) throw Fail{ E_BROKEN };
}

// ---------------------------------------------------------------- pages
const int PAGE = 8192;
struct PageHead {
    int type, level, idx, slots, freeData;
    u32 obj, pid;
    int fid;
    u64 au() const { return ((u64)idx << 48) | ((u64)obj << 16); }
};
bool pageHead(const u8* p, PageHead& h) {
    if (p[0] != 1) return false;
    h.type = p[1];
    if (h.type < 1 || h.type > 20) return false;
    h.level = p[3];
    h.idx = rd16(p + 6);
    h.slots = rd16(p + 22);
    h.obj = rd32(p + 24);
    h.freeData = rd16(p + 30);
    h.pid = rd32(p + 32);
    h.fid = rd16(p + 36);
    if (h.fid != 1 || h.freeData < 96 || h.freeData > PAGE || h.slots > (PAGE - 96) / 2) return false;
    if (h.freeData > PAGE - 2 * h.slots) return false;
    int n = std::min(h.slots, 8);
    for (int i = 0; i < n; i++) {
        int o = rd16(p + PAGE - 2 * (i + 1));
        if (o != 0 && (o < 96 || o >= h.freeData)) return false;
    }
    return true;
}

typedef void (*PageFn)(void* ctx, const u8* page, const PageHead& h);
// Cuts the unpacked .bak stream into pages. Pages sit on 512-byte boundaries.
struct Scanner {
    std::vector<u8> b;
    size_t n = 0;
    u64 abs = 0;              // stream offset of b[0]
    PageFn fn;
    void* ctx;
    Scanner(PageFn f, void* c) : b(4 << 20), fn(f), ctx(c) {}
    void feed(const u8* d, size_t len) {
        while (len) {
            size_t k = std::min(len, b.size() - n);
            memcpy(b.data() + n, d, k);
            n += k; d += k; len -= k;
            process(false);
        }
    }
    void process(bool end) {
        size_t i = (size_t)((512 - abs % 512) % 512);
        while (i + PAGE <= n) {
            PageHead h;
            if (pageHead(b.data() + i, h)) { fn(ctx, b.data() + i, h); i += PAGE; }
            else i += 512;
        }
        if (end) return;
        if (i > n) i = n;
        memmove(b.data(), b.data() + i, n - i);
        n -= i;
        abs += i;
    }
};

// ---------------------------------------------------------------- rows
struct Col {                 // where a column lives inside a row
    int type = 0, off = 0, bit = 0, varIdx = -1, nullbit = 0, len = 0;
    bool ok = false;
};
struct Row {
    const u8* r = nullptr;
    int fixend = 0, ncol = 0, nvar = 0, varData = 0;
    const u8* nulls = nullptr;
    const u8* ends = nullptr;
    bool open(const u8* page, int slot) {
        int o = rd16(page + PAGE - 2 * (slot + 1));
        if (o < 96 || o > PAGE - 4) return false;
        r = page + o;
        int rt = (r[0] >> 1) & 7;
        if (rt != 0 && rt != 1) return false;        // only data rows (not stubs, ghosts...)
        fixend = rd16(r + 2);
        if (fixend < 4 || o + fixend + 2 > PAGE) return false;
        ncol = rd16(r + fixend);
        int nb = (ncol + 7) / 8;
        nulls = r + fixend + 2;
        int p = fixend + 2 + nb;
        nvar = 0;
        if (r[0] & 0x20) {
            if (o + p + 2 > PAGE) return false;
            nvar = rd16(r + p);
            p += 2;
            ends = r + p;
            p += 2 * nvar;
        }
        varData = p;
        return o + p <= PAGE;
    }
    bool null(const Col& c) const {
        if (!c.ok) return true;
        int nbit = c.nullbit - 1;
        if (nbit >= 0 && nbit < ncol && ((nulls[nbit / 8] >> (nbit % 8)) & 1)) return true;
        if (c.varIdx >= 0) return c.varIdx >= nvar || (rd16(ends + 2 * c.varIdx) & 0x8000);
        return c.off + c.len > fixend;
    }
    i64 integer(const Col& c) const {
        if (null(c)) return 0;
        const u8* p = r + c.off;
        switch (c.type) {
        case 0x30: return p[0];                                   // tinyint
        case 0x34: return (short)rd16(p);                         // smallint
        case 0x38: return (int)rd32(p);                           // int
        case 0x7f: return (i64)rd64(p);                           // bigint
        case 0x68: return (p[0] >> c.bit) & 1;                    // bit
        case 0x3c: return (i64)llround((double)(i64)rd64(p) / 10000.0);  // money -> whole units
        case 0x7a: return (i64)llround((double)(int)rd32(p) / 10000.0);  // smallmoney
        case 0x3b: case 0x3e: return (i64)llround(real(c));
        }
        return 0;
    }
    double real(const Col& c) const {
        if (null(c)) return 0;
        const u8* p = r + c.off;
        if (c.type == 0x3b) { float f; memcpy(&f, p, 4); return f; }
        if (c.type == 0x3e) { double d; memcpy(&d, p, 8); return d; }
        if (c.type == 0x3c) return (double)(i64)rd64(p) / 10000.0;
        return (double)integer(c);
    }
    ws text(const Col& c) const {
        if (null(c)) return ws();
        const u8* p;
        int n;
        if (c.varIdx >= 0) {
            int s = c.varIdx == 0 ? varData : (rd16(ends + 2 * (c.varIdx - 1)) & 0x7fff);
            int e = rd16(ends + 2 * c.varIdx) & 0x7fff;
            if (e < s || e > PAGE) return ws();
            p = r + s; n = e - s;
        } else { p = r + c.off; n = c.len; }
        if (c.type == 0xe7 || c.type == 0xef) {                   // nvarchar / nchar
            ws o;
            for (int i = 0; i + 1 < n; i += 2) o += (wchar_t)rd16(p + i);
            return o;
        }
        std::string a((const char*)p, n);                         // varchar / char: Arabic code page
        if (a.empty()) return ws();
        int k = MultiByteToWideChar(1256, 0, a.data(), (int)a.size(), 0, 0);
        ws o(k, 0);
        if (k) MultiByteToWideChar(1256, 0, a.data(), (int)a.size(), &o[0], k);
        return o;
    }
};

// ---------------------------------------------------------------- the catalog
const u64 AU_COLS = (0ull << 48) | (3ull << 16);      // sysrscols
const u64 AU_RS = (0ull << 48) | (5ull << 16);        // sysrowsets
const u64 AU_AU = (0ull << 48) | (7ull << 16);        // sysallocunits
const u64 AU_OBJ = (1ull << 48) | (34ull << 16);      // sysschobjs
const u64 AU_PAR = (1ull << 48) | (41ull << 16);      // syscolpars
Col fixed(int type, int off, int len = 0) { Col c; c.type = type; c.off = off; c.len = len; c.ok = true; return c; }
Col var(int type, int idx) { Col c; c.type = type; c.varIdx = idx; c.ok = true; return c; }

struct Table {
    ws name;
    std::set<u64> aus;
    std::map<ws, Col> cols;
    Col col(const wchar_t* n) const { auto it = cols.find(n); return it == cols.end() ? Col() : it->second; }
};

struct Reader {
    volatile LONG* progress;
    volatile bool stop = false;
    Source src;
    int pass = 1;
    std::map<u32, std::string> sysPages[5];
    std::map<u64, int> pageCount;          // pass 1: pages of every table
    std::map<u64, int> want, got;           // pass 2
    std::map<u64, Table*> byAu;
    std::set<u32> seen;

    Table tKala, tCode, tPrice, tAcc, tTx, tPop, tItem, tTables;
    // rows we keep
    struct Kala { ws name; bool off; };
    std::map<int, Kala> kala;
    std::vector<std::pair<int, ws>> codes;
    struct Price { i64 price; bool def; int id; };
    std::map<int, Price> prices;
    struct Acc { ws name; int holder; i64 amount; };
    std::map<int, Acc> accs;
    struct Tx { int id, acn, pop, dec; i64 value, when; ws desc; };
    std::vector<Tx> txs;
    std::map<int, std::pair<int, int>> pops;         // POP_ID -> (table, row id)
    struct Item { int fct, cmd; double qty; i64 unit, fin; };
    std::vector<Item> items;
    std::map<ws, int> tableIds;

    void report(u64 done, u64 total) {
        if (!progress || !total) return;
        LONG v = (LONG)((pass - 1) * 50 + (done * 50) / total);
        if (v > 99) v = 99;
        InterlockedExchange(progress, v);
    }
    static void onPage(void* ctx, const u8* p, const PageHead& h) { ((Reader*)ctx)->page(p, h); }
    Scanner* scan = nullptr;

    void page(const u8* p, const PageHead& h) {
        if (h.type != 1 || h.level != 0) return;
        if (!seen.insert(h.pid).second) return;
        u64 au = h.au();
        if (pass == 1) {
            pageCount[au]++;
            int k = au == AU_COLS ? 0 : au == AU_RS ? 1 : au == AU_AU ? 2 : au == AU_OBJ ? 3 : au == AU_PAR ? 4 : -1;
            if (k >= 0) sysPages[k][h.pid].assign((const char*)p, PAGE);
            return;
        }
        auto it = byAu.find(au);
        if (it == byAu.end()) return;
        rows(it->second, p, h);
        if (++got[au] == want[au]) {
            for (auto& w : want) if (got[w.first] < w.second) return;
            stop = true;                       // every page we need is read
        }
    }

    void runPass() {
        seen.clear();
        Scanner sc(onPage, this);
        scan = &sc;
        Range r(&src.file, src.start, src.start + src.csize);
        u64 total = src.csize;
        if (src.deflated) {
            struct Ctx { Reader* me; Range* r; u64 total; u64 lastRep; };
            Ctx c = { this, &r, total, 0 };
            auto sink = [](void* x, const u8* d, size_t n) {
                Ctx* c = (Ctx*)x;
                c->me->scan->feed(d, n);
                u64 done = c->total - c->r->left();
                if (done - c->lastRep > (1u << 20)) { c->lastRep = done; c->me->report(done, c->total); }
            };
            Inflater inf(r, sink, &c, &stop);
            inf.run();
        } else {
            while (!stop && r.fill()) {
                sc.feed(r.buf.data(), r.bn);
                r.bp = r.bn;
                report(total - r.left(), total);
            }
        }
        if (!stop) sc.process(true);
        scan = nullptr;
    }

    template <class F> void sysRows(int k, F f) {
        for (auto& pg : sysPages[k]) {
            const u8* p = (const u8*)pg.second.data();
            int slots = rd16(p + 22);
            for (int s = 0; s < slots; s++) {
                Row r;
                if (r.open(p, s)) f(r);
            }
        }
    }

    void catalog() {
        std::map<int, ws> userTables;
        Col oId = fixed(0x38, 4), oType = fixed(0xaf, 17, 2), oName = var(0xe7, 0);
        sysRows(3, [&](Row& r) {
            if (r.text(oType) == L"U ") userTables[(int)r.integer(oId)] = r.text(oName);
        });
        struct Rs { int obj; i64 rows; };
        std::map<u64, Rs> rowsets;
        Col rId = fixed(0x7f, 4), rMaj = fixed(0x38, 13), rMin = fixed(0x38, 17), rRows = fixed(0x7f, 31);
        sysRows(1, [&](Row& r) {
            int mn = (int)r.integer(rMin);
            if (mn == 0 || mn == 1) rowsets[(u64)r.integer(rId)] = Rs{ (int)r.integer(rMaj), r.integer(rRows) };
        });
        std::map<u64, std::vector<u64>> ausOf;        // rowset -> in-row allocation units
        Col aId = fixed(0x7f, 4), aType = fixed(0x30, 12), aOwner = fixed(0x7f, 13);
        sysRows(2, [&](Row& r) {
            if (r.integer(aType) == 1) ausOf[(u64)r.integer(aOwner)].push_back((u64)r.integer(aId));
        });
        Table* targets[] = { &tKala, &tCode, &tPrice, &tAcc, &tTx, &tPop, &tItem, &tTables };
        const wchar_t* names[] = { L"Commodity", L"CommodityBarcode", L"PriceLevel", L"Account", L"FinancialTransaction",
                                   L"PaymentOperation", L"FactorItem", L"Table" };
        std::map<int, Table*> chosenObj;
        for (int t = 0; t < 8; t++) {
            targets[t]->name = names[t];
            int best = 0;
            i64 bestRows = -1;
            for (auto& u : userTables) {
                if (u.second != names[t]) continue;
                i64 n = 0;
                for (auto& rs : rowsets) if (rs.second.obj == u.first) n += rs.second.rows;
                if (n > bestRows) { bestRows = n; best = u.first; }
            }
            if (best) chosenObj[best] = targets[t];
        }
        // column names of the chosen tables
        std::map<int, std::map<int, ws>> colNames;
        Col pId = fixed(0x38, 4), pNum = fixed(0x34, 8), pCol = fixed(0x38, 10), pName = var(0xe7, 0);
        sysRows(4, [&](Row& r) {
            int id = (int)r.integer(pId);
            if (chosenObj.count(id) && r.integer(pNum) == 0) colNames[id][(int)r.integer(pCol)] = r.text(pName);
        });
        // physical layout of each rowset
        std::map<u64, int> rsObj;
        for (auto& rs : rowsets) if (chosenObj.count(rs.second.obj)) rsObj[rs.first] = rs.second.obj;
        Col cRs = fixed(0x7f, 4), cHb = fixed(0x38, 16), cTi = fixed(0x38, 28), cOff = fixed(0x38, 44), cNull = fixed(0x38, 48), cBit = fixed(0x34, 52);
        std::map<u64, std::map<ws, Col>> layouts;
        sysRows(0, [&](Row& r) {
            u64 rs = (u64)r.integer(cRs);
            auto it = rsObj.find(rs);
            if (it == rsObj.end()) return;
            int hb = (int)r.integer(cHb);
            auto& cn = colNames[it->second];
            auto nm = cn.find(hb);
            if (nm == cn.end()) return;
            u32 ti = (u32)r.integer(cTi);
            u32 off = (u32)r.integer(cOff) & 0xFFFF;
            Col c;
            c.type = (int)(ti & 0xFF);
            c.len = (int)((ti >> 8) & 0xFFFF);
            c.nullbit = (int)r.integer(cNull);
            c.bit = (int)r.integer(cBit);
            if (off >= 0x8000) c.varIdx = (int)(0xFFFF - off);
            else c.off = (int)off;
            switch (c.type) {                       // storage size of fixed types
            case 0x30: case 0x68: c.len = 1; break;
            case 0x34: c.len = 2; break;
            case 0x38: case 0x3b: case 0x7a: case 0x3a: c.len = 4; break;
            case 0x7f: case 0x3c: case 0x3e: case 0x3d: c.len = 8; break;
            }
            c.ok = true;
            layouts[rs][nm->second] = c;
        });
        for (auto& rs : rsObj) {
            Table* t = chosenObj[rs.second];
            for (u64 au : ausOf[rs.first]) {
                t->aus.insert(au);
                byAu[au] = t;
                auto pc = pageCount.find(au);
                if (pc != pageCount.end()) want[au] = pc->second;
            }
            if (t->cols.empty()) t->cols = layouts[rs.first];
        }
        if (tKala.aus.empty() || tKala.col(L"CMD_Name").ok == false)
            throw Fail{ L"این فایل، پشتیبان پرنس نیست (جدول کالاها پیدا نشد)." };
    }

    struct {
        Col kId, kName, kOff, bCmd, bCode, pId, pCmd, pSale, pDef, aId, aName, aHold, aAmt;
        Col tId, tAcn, tVal, tDec, tDt, tDate, tTime, tPop, tDesc, oId, oTbl, oHid, iFct, iCmd, iQty, iUnit, iFin, xId, xName;
    } c;
    void prepCols() {
        c.kId = tKala.col(L"CMD_ID"); c.kName = tKala.col(L"CMD_Name"); c.kOff = tKala.col(L"CMD_IsDisabled");
        c.bCmd = tCode.col(L"BRC_CMD_ID"); c.bCode = tCode.col(L"BRC_CODE");
        c.pId = tPrice.col(L"PRL_ID"); c.pCmd = tPrice.col(L"PRL_CMD_ID"); c.pSale = tPrice.col(L"PRL_SalePrice"); c.pDef = tPrice.col(L"PRL_IsDefault");
        c.aId = tAcc.col(L"ACN_ID"); c.aName = tAcc.col(L"ACN_Name"); c.aHold = tAcc.col(L"ACN_TBL_Holder"); c.aAmt = tAcc.col(L"ACN_CurrentAmount");
        c.tId = tTx.col(L"FNT_ID"); c.tAcn = tTx.col(L"FNT_ACN_ID"); c.tVal = tTx.col(L"FNT_Value"); c.tDec = tTx.col(L"FNT_DecINC");
        c.tDt = tTx.col(L"FNT_DateTime_Int"); c.tDate = tTx.col(L"FNT_Date"); c.tTime = tTx.col(L"FNT_Time"); c.tPop = tTx.col(L"FNT_POP_ID");
        c.tDesc = tTx.col(L"FNT_Description");
        c.oId = tPop.col(L"POP_ID"); c.oTbl = tPop.col(L"POP_TBL_Handled"); c.oHid = tPop.col(L"POP_HandledID");
        c.iFct = tItem.col(L"FCI_FCT_ID"); c.iCmd = tItem.col(L"FCI_CMD_ID"); c.iQty = tItem.col(L"FCI_Quantity");
        c.iUnit = tItem.col(L"FCI_UnitPrice"); c.iFin = tItem.col(L"FCI_FinalPrice");
        c.xId = tTables.col(L"TBL_ID"); c.xName = tTables.col(L"TBL_Name");
    }

    // pass 2: one page of a table we need
    void rows(Table* t, const u8* p, const PageHead& h) {
        for (int s = 0; s < h.slots; s++) {
            Row r;
            if (!r.open(p, s)) continue;
            if (t == &tKala) {
                kala[(int)r.integer(c.kId)] = Kala{ r.text(c.kName), r.integer(c.kOff) != 0 };
            } else if (t == &tCode) {
                codes.push_back({ (int)r.integer(c.bCmd), r.text(c.bCode) });
            } else if (t == &tPrice) {
                int k = (int)r.integer(c.pCmd), pid = (int)r.integer(c.pId);
                Price np = { r.integer(c.pSale), r.integer(c.pDef) != 0, pid };
                auto it = prices.find(k);
                if (it == prices.end() || (np.def && !it->second.def) || (np.def == it->second.def && pid < it->second.id)) prices[k] = np;
            } else if (t == &tAcc) {
                accs[(int)r.integer(c.aId)] = Acc{ r.text(c.aName), (int)r.integer(c.aHold), r.integer(c.aAmt) };
            } else if (t == &tTx) {
                Tx x;
                x.id = (int)r.integer(c.tId);
                x.acn = (int)r.integer(c.tAcn);
                x.value = r.integer(c.tVal);
                x.dec = (int)r.integer(c.tDec);
                x.pop = (int)r.integer(c.tPop);
                x.when = r.integer(c.tDt);
                if (x.when < 13000101000000LL) {        // no packed date: build it from the text columns
                    ws a = r.text(c.tDate), b = r.text(c.tTime);
                    int y = 0, m = 0, dd = 0, hh = 0, mi = 0, ss = 0;
                    swscanf(a.c_str(), L"%d/%d/%d", &y, &m, &dd);
                    swscanf(b.c_str(), L"%d:%d:%d", &hh, &mi, &ss);
                    x.when = ((((i64)y * 100 + m) * 100 + dd) * 100 + hh) * 10000 + mi * 100 + ss;
                }
                x.desc = r.text(c.tDesc);
                if (x.desc.size() > 80) x.desc.resize(80);
                txs.push_back(x);
            } else if (t == &tPop) {
                pops[(int)r.integer(c.oId)] = { (int)r.integer(c.oTbl), (int)r.integer(c.oHid) };
            } else if (t == &tItem) {
                items.push_back(Item{ (int)r.integer(c.iFct), (int)r.integer(c.iCmd), r.real(c.iQty), r.integer(c.iUnit), r.integer(c.iFin) });
            } else if (t == &tTables) {
                tableIds[r.text(c.xName)] = (int)r.integer(c.xId);
            }
        }
    }
};

ws persian(const ws& in) {      // Arabic ي ك -> Persian ی ک, tidy spaces
    ws o;
    bool sp = true;
    for (wchar_t c : in) {
        if (c == 0x064A || c == 0x0649) c = 0x06CC;
        else if (c == 0x0643) c = 0x06A9;
        if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0xA0) {
            if (!sp) { o += L' '; sp = true; }
            continue;
        }
        if (c < 32) continue;
        o += c;
        sp = false;
    }
    while (!o.empty() && o.back() == L' ') o.pop_back();
    return o;
}

SYSTEMTIME fromJalaliStamp(i64 v) {
    SYSTEMTIME st = {};
    int ss = (int)(v % 100), mi = (int)(v / 100 % 100), hh = (int)(v / 10000 % 100);
    int jd = (int)(v / 1000000 % 100), jm = (int)(v / 100000000 % 100), jy = (int)(v / 10000000000LL);
    if (jy < 1300 || jy > 1500 || jm < 1 || jm > 12 || jd < 1 || jd > 31) { GetLocalTime(&st); return st; }
    int gy, gm, gd;
    toGregorian(jy, jm, jd, gy, gm, gd);
    st.wYear = (WORD)gy; st.wMonth = (WORD)gm; st.wDay = (WORD)gd;
    st.wHour = (WORD)(hh % 24); st.wMinute = (WORD)(mi % 60); st.wSecond = (WORD)(ss % 60);
    return st;
}

ws factorTitle(const ws& desc) {   // "فروش (فاکتور شماره 43184)" -> "فاکتور شماره ۴۳۱۸۴"
    size_t p = desc.find(L"فاکتور");
    if (p == ws::npos) p = desc.find(L"فاكتور");
    ws digits;
    for (size_t i = p == ws::npos ? 0 : p; i < desc.size(); i++) {
        if (desc[i] >= L'0' && desc[i] <= L'9') digits += desc[i];
        else if (!digits.empty()) break;
    }
    return digits.empty() ? ws(L"خرید نسیه") : L"فاکتور شماره " + digits;
}

void assemble(Reader& rd, PrinceData& out) {
    // products
    std::map<int, std::vector<ws>> codesOf;
    for (auto& c : rd.codes) {
        ws code = persian(c.second);
        if (!code.empty()) codesOf[c.first].push_back(code);
    }
    for (auto& k : rd.kala) {
        if (k.second.off) continue;
        PrinceProduct p;
        p.name = persian(k.second.name);
        if (p.name.empty()) continue;
        auto pr = rd.prices.find(k.first);
        p.price = pr == rd.prices.end() ? 0 : std::max<i64>(0, pr->second.price);
        p.codes = codesOf[k.first];
        out.barcodes += (int)p.codes.size();
        out.products.push_back(p);
    }
    // customers: accounts held by a person
    int personTbl = rd.tableIds.count(L"CompanyPerson") ? rd.tableIds[L"CompanyPerson"] : 15;
    int factorTbl = rd.tableIds.count(L"Factor") ? rd.tableIds[L"Factor"] : 24;
    std::map<int, std::vector<const Reader::Tx*>> txOf;
    for (auto& t : rd.txs) {
        auto a = rd.accs.find(t.acn);
        if (a != rd.accs.end() && a->second.holder == personTbl && (t.dec == 1 || t.dec == -1)) txOf[t.acn].push_back(&t);
    }
    std::map<int, std::vector<const Reader::Item*>> itemsOf;
    std::set<int> neededFactors;
    struct Open { int acn; size_t from; i64 opening; };
    std::vector<Open> opens;
    for (auto& a : txOf) {
        auto& v = a.second;
        std::sort(v.begin(), v.end(), [](const Reader::Tx* x, const Reader::Tx* y) {
            return x->when != y->when ? x->when < y->when : x->id < y->id;
        });
        i64 b = 0, opening = 0;
        size_t cut = 0;
        for (size_t i = 0; i < v.size(); i++) {
            b += v[i]->value * v[i]->dec;
            if (b <= 0) { cut = i + 1; opening = b; }
        }
        if (b == 0) continue;
        opens.push_back(Open{ a.first, cut, opening });
        for (size_t i = cut; i < v.size(); i++) {
            auto p = rd.pops.find(v[i]->pop);
            if (v[i]->dec == 1 && p != rd.pops.end() && p->second.first == factorTbl) neededFactors.insert(p->second.second);
        }
    }
    for (auto& it : rd.items) if (neededFactors.count(it.fct)) itemsOf[it.fct].push_back(&it);
    std::map<ws, int> nameUse;
    for (auto& o : opens) {
        PrincePerson person;
        person.name = persian(rd.accs[o.acn].name);
        if (person.name.empty()) person.name = L"بدون نام";
        int n = ++nameUse[normName(person.name)];
        if (n > 1) person.name += L" (" + num(n) + L")";
        auto& v = txOf[o.acn];
        if (o.opening < 0) {
            PrinceLine l;
            l.t = fromJalaliStamp(v[o.from - 1]->when);
            l.payment = true;
            l.name = L"مانده‌ی بستانکاری قبلی";
            l.price = -o.opening;
            person.lines.push_back(l);
        }
        for (size_t i = o.from; i < v.size(); i++) {
            const Reader::Tx& t = *v[i];
            SYSTEMTIME when = fromJalaliStamp(t.when);
            if (t.dec == -1) {
                PrinceLine l;
                l.t = when;
                l.payment = true;
                l.name = persian(t.desc);
                l.price = t.value;
                person.lines.push_back(l);
                continue;
            }
            // a sale on credit: list what was bought when the invoice adds up to the same amount
            std::vector<PrinceLine> parts;
            auto p = rd.pops.find(t.pop);
            if (p != rd.pops.end() && p->second.first == factorTbl) {
                i64 sum = 0;
                for (auto* it : itemsOf[p->second.second]) {
                    PrinceLine l;
                    l.t = when;
                    auto k = rd.kala.find(it->cmd);
                    l.name = k != rd.kala.end() ? persian(k->second.name) : ws(L"کالا");
                    double q = it->qty;
                    i64 fin = it->fin;
                    if (fin == 0 && it->unit) fin = (i64)llround(it->unit * q);
                    i64 iq = (i64)llround(q);
                    if (iq >= 1 && std::fabs(q - (double)iq) < 1e-6 && fin % iq == 0) { l.qty = (int)iq; l.price = fin / iq; }
                    else {
                        l.qty = 1;
                        l.price = fin;
                        wchar_t b[32];
                        swprintf(b, 32, L"%.3g", q);
                        l.name += L" (" + faDigits(b) + L")";
                    }
                    sum += fin;
                    parts.push_back(l);
                }
                if (sum != t.value || parts.empty()) parts.clear();
            }
            if (parts.empty()) {
                PrinceLine l;
                l.t = when;
                l.name = factorTitle(t.desc);
                l.price = t.value;
                parts.push_back(l);
            }
            for (auto& l : parts) person.lines.push_back(l);
        }
        i64 bal = 0;
        for (auto& l : person.lines) bal += l.payment ? -l.price * l.qty : l.price * l.qty;
        person.balance = bal;
        out.people.push_back(person);
    }
    std::sort(out.people.begin(), out.people.end(), [](const PrincePerson& a, const PrincePerson& b) { return a.name < b.name; });
}

}  // namespace

bool readPrince(const ws& path, PrinceData& out, volatile LONG* progress) {
    out = PrinceData();
    Reader* rd = new Reader();
    bool ok = false;
    try {
        rd->progress = progress;
        openSource(path, rd->src);
        rd->pass = 1;
        rd->runPass();
        if (rd->sysPages[3].empty() || rd->sysPages[0].empty())
            throw Fail{ L"در این فایل، پایگاه داده‌ی پرنس پیدا نشد. (اگر فایل SQL فشرده است، از خود پرنس پشتیبان معمولی بگیرید.)" };
        rd->catalog();
        rd->prepCols();
        rd->pass = 2;
        rd->stop = false;
        rd->runPass();
        if (rd->kala.empty()) throw Fail{ L"در این پشتیبان هیچ کالایی پیدا نشد." };
        assemble(*rd, out);
        ok = true;
    } catch (Fail& f) {
        out.error = f.msg;
    } catch (std::bad_alloc&) {
        out.error = L"حافظه‌ی کامپیوتر برای خواندن این فایل کافی نیست.";
    } catch (...) {
        out.error = E_BROKEN;
    }
    delete rd;
    if (progress) InterlockedExchange(progress, 100);
    return ok;
}
