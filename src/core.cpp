#include "core.h"
#include <algorithm>

Store g_store;

// ---------------------------------------------------------------- text
std::string toUtf8(const ws& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), 0, 0, 0, 0);
    std::string o(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &o[0], n, 0, 0);
    return o;
}
ws fromUtf8(const std::string& s) {
    if (s.empty()) return ws();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), 0, 0);
    ws o(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &o[0], n);
    return o;
}
static bool isSpace(wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0xA0; }
ws trim(const ws& s) {
    size_t a = 0, b = s.size();
    while (a < b && isSpace(s[a])) a++;
    while (b > a && isSpace(s[b - 1])) b--;
    return s.substr(a, b - a);
}
ws faDigits(ws s) {
    for (auto& c : s) if (c >= L'0' && c <= L'9') c = (wchar_t)(0x06F0 + (c - L'0'));
    return s;
}
ws enDigits(ws s) {
    for (auto& c : s) {
        if (c >= 0x06F0 && c <= 0x06F9) c = (wchar_t)(L'0' + (c - 0x06F0));
        else if (c >= 0x0660 && c <= 0x0669) c = (wchar_t)(L'0' + (c - 0x0660));
    }
    return s;
}
static ws plainNum(i64 v) {
    if (v == 0) return L"0";
    bool neg = v < 0;
    if (neg) v = -v;
    ws d;
    while (v > 0) { d.insert(d.begin(), (wchar_t)(L'0' + (int)(v % 10))); v /= 10; }
    return neg ? L"-" + d : d;
}
ws money(i64 v) {
    bool neg = v < 0;
    if (neg) v = -v;
    ws d = plainNum(v), o;
    int n = (int)d.size();
    for (int i = 0; i < n; i++) {
        o += d[i];
        int rem = n - 1 - i;
        if (rem > 0 && rem % 3 == 0) o += L',';   // plain comma: stays glued to the digits in right-to-left text
    }
    o = faDigits(o);
    return neg ? L"-" + o : o;
}
ws num(i64 v) { return faDigits(plainNum(v)); }
i64 parseNum(const ws& s) {
    i64 v = 0;
    int digits = 0;
    for (wchar_t c : enDigits(s)) {
        if (c >= L'0' && c <= L'9') {
            if (digits >= 15) break;
            v = v * 10 + (c - L'0');
            digits++;
        }
    }
    return v;
}
ws normName(const ws& in) {
    ws o;
    bool sp = true;
    for (wchar_t c : enDigits(in)) {
        if (c == 0x064A || c == 0x0649) c = 0x06CC;                    // ي ى -> ی
        else if (c == 0x0643) c = 0x06A9;                              // ك -> ک
        else if (c == 0x0629 || c == 0x06C0) c = 0x0647;               // ة -> ه
        else if (c == 0x0622 || c == 0x0623 || c == 0x0625) c = 0x0627; // آ أ إ -> ا
        else if (c == 0x0624) c = 0x0648;                              // ؤ -> و
        if (c == 0x200C || c == 0x200D || c == 0x0640 || c == 0x200E || c == 0x200F ||
            (c >= 0x064B && c <= 0x0652)) continue;                    // ZWNJ, tatweel, harakat
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c + 32);
        if (isSpace(c)) {
            if (!sp) { o += L' '; sp = true; }
            continue;
        }
        o += c;
        sp = false;
    }
    while (!o.empty() && o.back() == L' ') o.pop_back();
    return o;
}
ws sortKey(const ws& norm) {
    static const wchar_t ab[] = L"\x0627\x0628\x067E\x062A\x062B\x062C\x0686\x062D\x062E\x062F\x0630\x0631\x0632\x0698"
                                L"\x0633\x0634\x0635\x0636\x0637\x0638\x0639\x063A\x0641\x0642\x06A9\x06AF\x0644\x0645"
                                L"\x0646\x0648\x0647\x06CC";
    ws k = norm;
    for (auto& c : k) {
        for (int i = 0; ab[i]; i++) if (ab[i] == c) { c = (wchar_t)(0x0600 + i); break; }
    }
    return k;
}
ws canonCode(const ws& in) {
    ws o;
    for (wchar_t c : enDigits(trim(in))) {
        if (c < 32 || c == 0x7F || c == 0x200C || c == 0x200D || c == 0x200E || c == 0x200F) continue;
        o += c;
    }
    return o;
}
bool isDigitsOnly(const ws& s) {
    if (s.empty()) return false;
    for (wchar_t c : s) if (c < L'0' || c > L'9') return false;
    return true;
}
bool isAsciiOnly(const ws& s) {
    for (wchar_t c : s) if (c > 0x7E) return false;
    return true;
}
std::vector<ws> splitTokens(const ws& norm) {
    std::vector<ws> t;
    ws cur;
    for (wchar_t c : norm) {
        if (c == L' ') { if (!cur.empty()) { t.push_back(cur); cur.clear(); } }
        else cur += c;
    }
    if (!cur.empty()) t.push_back(cur);
    return t;
}
bool matchTokens(const ws& name, const std::vector<ws>& tokens) {
    for (auto& t : tokens) if (name.find(t) == ws::npos) return false;
    return true;
}

// ---------------------------------------------------------------- calendar
JDate toJalali(int gy, int gm, int gd) {
    static const int gdm[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    int gy2 = (gm > 2) ? (gy + 1) : gy;
    int days = 355666 + (365 * gy) + ((gy2 + 3) / 4) - ((gy2 + 99) / 100) + ((gy2 + 399) / 400) + gd + gdm[gm - 1];
    int jy = -1595 + (33 * (days / 12053));
    days %= 12053;
    jy += 4 * (days / 1461);
    days %= 1461;
    if (days > 365) { jy += (days - 1) / 365; days = (days - 1) % 365; }
    JDate j;
    j.y = jy;
    if (days < 186) { j.m = 1 + days / 31; j.d = 1 + days % 31; }
    else { j.m = 7 + (days - 186) / 30; j.d = 1 + (days - 186) % 30; }
    return j;
}
void toGregorian(int jy, int jm, int jd, int& gy, int& gm, int& gd) {
    jy += 1595;
    int days = -355668 + (365 * jy) + ((jy / 33) * 8) + (((jy % 33) + 3) / 4) + jd +
               ((jm < 7) ? (jm - 1) * 31 : ((jm - 7) * 30) + 186);
    gy = 400 * (days / 146097);
    days %= 146097;
    if (days > 36524) {
        gy += 100 * (--days / 36524);
        days %= 36524;
        if (days >= 365) days++;
    }
    gy += 4 * (days / 1461);
    days %= 1461;
    if (days > 365) { gy += (days - 1) / 365; days = (days - 1) % 365; }
    gd = days + 1;
    int sal[] = { 0, 31, ((gy % 4 == 0 && gy % 100 != 0) || (gy % 400 == 0)) ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    for (gm = 0; gm < 13 && gd > sal[gm]; gm++) gd -= sal[gm];
}
JDate jalaliOf(const SYSTEMTIME& st) { return toJalali(st.wYear, st.wMonth, st.wDay); }
ws jalaliMonthName(int m) {
    static const wchar_t* names[] = { L"", L"فروردین", L"اردیبهشت", L"خرداد", L"تیر", L"مرداد", L"شهریور",
                                      L"مهر", L"آبان", L"آذر", L"دی", L"بهمن", L"اسفند" };
    return (m >= 1 && m <= 12) ? names[m] : L"";
}
static SYSTEMTIME normalized(SYSTEMTIME st) {
    // recompute wDayOfWeek
    FILETIME ft;
    if (SystemTimeToFileTime(&st, &ft)) FileTimeToSystemTime(&ft, &st);
    return st;
}
ws jalaliLong(const SYSTEMTIME& in) {
    static const wchar_t* wd[] = { L"یکشنبه", L"دوشنبه", L"سه‌شنبه", L"چهارشنبه", L"پنجشنبه", L"جمعه", L"شنبه" };
    SYSTEMTIME st = normalized(in);
    JDate j = jalaliOf(st);
    return ws(wd[st.wDayOfWeek % 7]) + L" " + num(j.d) + L" " + jalaliMonthName(j.m) + L" " + num(j.y);
}
SYSTEMTIME addDays(SYSTEMTIME st, int days) {
    st.wHour = 12; st.wMinute = 0; st.wSecond = 0; st.wMilliseconds = 0;
    FILETIME ft;
    SystemTimeToFileTime(&st, &ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
    u.QuadPart += (LONGLONG)days * 864000000000LL;
    ft.dwLowDateTime = u.LowPart; ft.dwHighDateTime = u.HighPart;
    FileTimeToSystemTime(&ft, &st);
    return st;
}
bool sameDay(const SYSTEMTIME& a, const SYSTEMTIME& b) {
    return a.wYear == b.wYear && a.wMonth == b.wMonth && a.wDay == b.wDay;
}

// ---------------------------------------------------------------- files
bool readFile(const ws& path, std::string& out) {
    out.clear();
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(f, 0);
    if (size == INVALID_FILE_SIZE) { CloseHandle(f); return false; }
    out.resize(size);
    DWORD got = 0, total = 0;
    while (total < size) {
        if (!ReadFile(f, &out[total], size - total, &got, 0) || got == 0) break;
        total += got;
    }
    CloseHandle(f);
    out.resize(total);
    return total == size;
}
static bool writeAll(HANDLE f, const std::string& data) {
    DWORD total = 0, put = 0;
    while (total < data.size()) {
        if (!WriteFile(f, data.data() + total, (DWORD)data.size() - total, &put, 0)) return false;
        total += put;
    }
    return true;
}
bool writeFileAtomic(const ws& path, const std::string& data) {
    ws tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) return false;
    bool ok = writeAll(f, data);
    FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok) { DeleteFileW(tmp.c_str()); return false; }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}
bool appendFile(const ws& path, const std::string& data) {
    HANDLE f = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    if (GetFileSize(f, 0) == 0) ok = writeAll(f, "\xEF\xBB\xBF");
    SetFilePointer(f, 0, 0, FILE_END);
    ok = ok && writeAll(f, data);
    FlushFileBuffers(f);
    CloseHandle(f);
    return ok;
}
static bool dirExists(const ws& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static bool ensureDir(const ws& p) { return dirExists(p) || CreateDirectoryW(p.c_str(), 0) || dirExists(p); }
static bool writable(const ws& dir) {
    ws t = dir + L"\\~test.tmp";
    HANDLE f = CreateFileW(t.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) return false;
    CloseHandle(f);
    DeleteFileW(t.c_str());
    return true;
}
static ws envVar(const wchar_t* name) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH * 2);
    return (n > 0 && n < MAX_PATH * 2) ? ws(buf, n) : ws();
}
static ws lower(ws s) { for (auto& c : s) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c + 32); return s; }
static std::vector<std::vector<ws>> parseLines(const std::string& raw) {
    std::vector<std::vector<ws>> rows;
    ws text = fromUtf8(raw);
    size_t i = 0;
    if (!text.empty() && text[0] == 0xFEFF) i = 1;
    std::vector<ws> row;
    ws cell;
    for (; i <= text.size(); i++) {
        wchar_t c = i < text.size() ? text[i] : L'\n';
        if (c == L'\r') continue;
        if (c == L'\t') { row.push_back(cell); cell.clear(); }
        else if (c == L'\n') {
            row.push_back(cell);
            cell.clear();
            if (!(row.size() == 1 && row[0].empty())) rows.push_back(row);
            row.clear();
        } else cell += c;
    }
    return rows;
}
static ws clean(const ws& s) {   // no tabs / newlines inside a stored field
    ws o;
    for (wchar_t c : s) o += (c == L'\t' || c == L'\r' || c == L'\n') ? L' ' : c;
    return trim(o);
}

// ---------------------------------------------------------------- store
bool Store::init() {
    wchar_t buf[MAX_PATH * 2];
    ws forced = envVar(L"SANDOGH_DATA");
    bool ok = false;
    if (!forced.empty()) {
        dir = forced;
        ok = ensureDir(dir) && writable(dir);
    } else {
        GetModuleFileNameW(0, buf, MAX_PATH * 2);
        ws exe = buf;
        ws exeDir = exe.substr(0, exe.find_last_of(L'\\'));
        // Running straight out of a zip / temp folder: never keep shop data there.
        ws tmp = lower(envVar(L"TEMP"));
        bool inTemp = !tmp.empty() && lower(exeDir).compare(0, tmp.size(), tmp) == 0;
        if (!inTemp) {
            dir = exeDir + L"\\data";
            ok = ensureDir(dir) && writable(dir);
        }
    }
    if (!ok) {
        ws app = envVar(L"APPDATA");
        if (app.empty()) return false;
        dir = app + L"\\Sandogh";
        if (!(ensureDir(dir) && writable(dir))) return false;
    }
    dir += L"\\";
    loadProducts();
    backup();
    SYSTEMTIME now;
    GetLocalTime(&now);
    JDate j = jalaliOf(now);
    loadMonth(j.y, j.m, cur);
    return true;
}
void Store::reindex() {
    codeMap.clear();
    idIndex.clear();
    for (int i = 0; i < (int)items.size(); i++) {
        idIndex[items[i].id] = i;
        for (auto& c : items[i].codes) codeMap[c] = items[i].id;
    }
}
Product* Store::find(int id) {
    auto it = idIndex.find(id);
    return it == idIndex.end() ? nullptr : &items[it->second];
}
Product* Store::findCode(const ws& code) {
    auto it = codeMap.find(code);
    return it == codeMap.end() ? nullptr : find(it->second);
}
std::vector<int> Store::search(const ws& text, size_t limit) {
    ws n = normName(text);
    std::vector<ws> tokens = splitTokens(n);
    ws code = canonCode(text);
    std::vector<const Product*> hits;
    for (auto& p : items) {
        bool hit = tokens.empty() || matchTokens(p.norm, tokens);
        if (!hit && !code.empty()) {
            for (auto& c : p.codes) if (c.find(code) != ws::npos) { hit = true; break; }
        }
        if (hit) hits.push_back(&p);
    }
    std::sort(hits.begin(), hits.end(), [](const Product* a, const Product* b) {
        return a->skey != b->skey ? a->skey < b->skey : a->id < b->id;
    });
    std::vector<int> ids;
    for (auto* p : hits) {
        if (limit && ids.size() >= limit) break;
        ids.push_back(p->id);
    }
    return ids;
}
static void fillDerived(Product& p) {
    p.norm = normName(p.name);
    p.skey = sortKey(p.norm);
}
bool Store::loadProducts() {
    items.clear();
    nextPid = 1;
    std::string raw;
    if (!readFile(dir + L"kala.txt", raw)) { reindex(); return false; }
    std::unordered_map<int, int> idx;
    for (auto& r : parseLines(raw)) {
        if (r[0] == L"K" && r.size() >= 4) {
            Product p;
            p.id = (int)parseNum(r[1]);
            p.price = parseNum(r[2]);
            p.name = r[3];
            if (p.id <= 0 || idx.count(p.id)) continue;
            fillDerived(p);
            idx[p.id] = (int)items.size();
            items.push_back(p);
            if (p.id >= nextPid) nextPid = p.id + 1;
        } else if (r[0] == L"B" && r.size() >= 3) {
            auto it = idx.find((int)parseNum(r[1]));
            ws c = canonCode(r[2]);
            if (it != idx.end() && !c.empty()) items[it->second].codes.push_back(c);
        }
    }
    reindex();
    return true;
}
bool Store::saveProducts() {
    ws out;
    out += (wchar_t)0xFEFF;
    for (auto& p : items) {
        out += L"K\t" + std::to_wstring(p.id) + L"\t" + std::to_wstring(p.price) + L"\t" + p.name + L"\r\n";
        for (auto& c : p.codes) out += L"B\t" + std::to_wstring(p.id) + L"\t" + c + L"\r\n";
    }
    return writeFileAtomic(dir + L"kala.txt", toUtf8(out));
}
static std::vector<ws> cleanCodes(const std::vector<ws>& codes) {
    std::vector<ws> o;
    for (auto& c : codes) {
        ws k = canonCode(c);
        if (!k.empty() && std::find(o.begin(), o.end(), k) == o.end()) o.push_back(k);
    }
    return o;
}
int Store::add(const ws& name, i64 price, const std::vector<ws>& codes) {
    Product p;
    p.id = nextPid++;
    p.name = clean(name);
    p.price = price;
    p.codes = cleanCodes(codes);
    fillDerived(p);
    items.push_back(p);
    reindex();
    saveProducts();
    return p.id;
}
bool Store::update(int id, const ws& name, i64 price, const std::vector<ws>& codes) {
    Product* p = find(id);
    if (!p) return false;
    p->name = clean(name);
    p->price = price;
    p->codes = cleanCodes(codes);
    fillDerived(*p);
    reindex();
    return saveProducts();
}
bool Store::addCode(int id, const ws& code) {
    Product* p = find(id);
    ws k = canonCode(code);
    if (!p || k.empty()) return false;
    if (std::find(p->codes.begin(), p->codes.end(), k) == p->codes.end()) p->codes.push_back(k);
    reindex();
    return saveProducts();
}
bool Store::remove(int id) {
    auto it = idIndex.find(id);
    if (it == idIndex.end()) return false;
    items.erase(items.begin() + it->second);
    reindex();
    return saveProducts();
}
void Store::backup() {
    std::string raw;
    if (!readFile(dir + L"kala.txt", raw) || raw.size() < 8) return;
    ws bdir = dir + L"backup";
    if (!ensureDir(bdir)) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t name[64];
    wsprintfW(name, L"\\kala-%04d%02d%02d.txt", st.wYear, st.wMonth, st.wDay);
    ws target = bdir + name;
    if (GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES) writeFileAtomic(target, raw);
    // keep the newest 30
    std::vector<ws> files;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((bdir + L"\\kala-*.txt").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { files.push_back(fd.cFileName); } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(files.begin(), files.end());
    for (size_t i = 0; i + 30 < files.size(); i++) DeleteFileW((bdir + L"\\" + files[i]).c_str());
}

ws Store::monthPath(int jy, int jm) {
    wchar_t name[64];
    wsprintfW(name, L"forush-%04d-%02d.txt", jy, jm);
    return dir + name;
}
bool Store::loadMonth(int jy, int jm, Month& out) {
    out = Month();
    out.jy = jy;
    out.jm = jm;
    std::string raw;
    if (!readFile(monthPath(jy, jm), raw)) return false;
    for (auto& r : parseLines(raw)) {
        if (r[0] == L"F" && r.size() >= 5) {
            Sale s;
            s.id = (int)parseNum(r[1]);
            int y = 0, mo = 0, d = 0, hh = 0, mi = 0, ss = 0;
            swscanf(r[2].c_str(), L"%d-%d-%d", &y, &mo, &d);
            swscanf(r[3].c_str(), L"%d:%d:%d", &hh, &mi, &ss);
            s.t.wYear = (WORD)y; s.t.wMonth = (WORD)mo; s.t.wDay = (WORD)d;
            s.t.wHour = (WORD)hh; s.t.wMinute = (WORD)mi; s.t.wSecond = (WORD)ss;
            s.total = parseNum(r[4]);
            out.sales.push_back(s);
            if (s.id >= out.nextId) out.nextId = s.id + 1;
        } else if (r[0] == L"R" && r.size() >= 5 && !out.sales.empty()) {
            SaleItem it;
            it.pid = (int)parseNum(r[1]);
            it.price = parseNum(r[2]);
            it.qty = (int)parseNum(r[3]);
            it.name = r[4];
            out.sales.back().items.push_back(it);
        } else if (r[0] == L"V" && r.size() >= 2) {
            int id = (int)parseNum(r[1]);
            for (auto& s : out.sales) if (s.id == id) s.voided = true;
        }
    }
    return true;
}
int Store::addSale(const std::vector<SaleItem>& its, i64 total, const SYSTEMTIME* at) {
    SYSTEMTIME st;
    if (at) st = *at; else GetLocalTime(&st);
    JDate j = jalaliOf(st);
    if (cur.jy != j.y || cur.jm != j.m) loadMonth(j.y, j.m, cur);
    Sale s;
    s.id = cur.nextId;
    s.t = st;
    s.items = its;
    s.total = total;
    wchar_t head[128];
    wsprintfW(head, L"F\t%d\t%04d-%02d-%02d\t%02d:%02d:%02d\t", s.id, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    ws out = ws(head) + std::to_wstring(total) + L"\r\n";
    for (auto& it : its)
        out += L"R\t" + std::to_wstring(it.pid) + L"\t" + std::to_wstring(it.price) + L"\t" + std::to_wstring(it.qty) + L"\t" + clean(it.name) + L"\r\n";
    if (!appendFile(monthPath(j.y, j.m), toUtf8(out))) return 0;
    cur.nextId++;
    cur.sales.push_back(s);
    return s.id;
}
bool Store::voidSale(int jy, int jm, int id) {
    if (!appendFile(monthPath(jy, jm), toUtf8(L"V\t" + std::to_wstring(id) + L"\r\n"))) return false;
    if (cur.jy == jy && cur.jm == jm)
        for (auto& s : cur.sales) if (s.id == id) s.voided = true;
    return true;
}
