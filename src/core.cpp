#include "core.h"
#include "prince.h"
#include <algorithm>

Store g_store;
Settings g_cfg;

ws unitName() { return g_cfg.rial ? L"ریال" : L"تومان"; }
ws keyName(int vk) {
    if (vk >= VK_F1 && vk <= VK_F12) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    switch (vk) {
    case VK_DELETE: return L"Delete";
    case VK_INSERT: return L"Insert";
    case VK_HOME: return L"Home";
    case VK_END: return L"End";
    case VK_PRIOR: return L"Page Up";
    case VK_NEXT: return L"Page Down";
    case VK_PAUSE: return L"Pause";
    }
    return L"?";
}
bool keyAllowed(int vk) {
    return (vk >= VK_F8 && vk <= VK_F12) || vk == VK_DELETE || vk == VK_INSERT || vk == VK_HOME || vk == VK_END ||
           vk == VK_PRIOR || vk == VK_NEXT || vk == VK_PAUSE;
}
bool keyIsEditing(int vk) { return vk == VK_DELETE || vk == VK_INSERT || vk == VK_HOME || vk == VK_END; }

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
ws jalaliShort(const SYSTEMTIME& st) {
    JDate j = jalaliOf(st);
    return num(j.d) + L" " + jalaliMonthName(j.m) + L" " + num(j.y);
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
    reloadAll();
    backup();
    return true;
}
void Store::reloadAll() {
    loadSettings();
    loadProducts();
    loadDebts();
    SYSTEMTIME now;
    GetLocalTime(&now);
    JDate j = jalaliOf(now);
    loadMonth(j.y, j.m, cur);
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
static std::vector<ws> listFiles(const ws& pattern) {
    std::vector<ws> files;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) files.push_back(fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(files.begin(), files.end());
    return files;
}
// Automatic daily copy of the product list and the pay-later accounts (newest 30 kept).
void Store::backup() {
    ws bdir = dir + L"backup";
    if (!ensureDir(bdir)) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    for (const wchar_t* base : { L"kala", L"nesiye" }) {
        std::string raw;
        if (!readFile(dir + base + L".txt", raw) || raw.size() < 8) continue;
        wchar_t name[64];
        wsprintfW(name, L"\\%s-%04d%02d%02d.txt", base, st.wYear, st.wMonth, st.wDay);
        ws target = bdir + name;
        if (GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES) writeFileAtomic(target, raw);
        std::vector<ws> files = listFiles(bdir + L"\\" + base + L"-*.txt");
        for (size_t i = 0; i + 30 < files.size(); i++) DeleteFileW((bdir + L"\\" + files[i]).c_str());
    }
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

// ---------------------------------------------------------------- pay-later accounts
static void parseStamp(const ws& d, const ws& t, SYSTEMTIME& st) {
    int y = 0, mo = 0, da = 0, hh = 0, mi = 0, ss = 0;
    swscanf(d.c_str(), L"%d-%d-%d", &y, &mo, &da);
    swscanf(t.c_str(), L"%d:%d:%d", &hh, &mi, &ss);
    st = SYSTEMTIME();
    st.wYear = (WORD)y; st.wMonth = (WORD)mo; st.wDay = (WORD)da;
    st.wHour = (WORD)hh; st.wMinute = (WORD)mi; st.wSecond = (WORD)ss;
}
static ws stamp(const SYSTEMTIME& st) {
    wchar_t b[64];
    wsprintfW(b, L"%04d-%02d-%02d\t%02d:%02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return b;
}
bool Store::loadDebts() {
    debtors.clear();
    nextDebtor = nextEntry = 1;
    std::string raw;
    if (!readFile(dir + L"nesiye.txt", raw)) return false;
    for (auto& r : parseLines(raw)) {
        if (r[0] == L"N" && r.size() >= 3) {
            Debtor d;
            d.id = (int)parseNum(r[1]);
            d.name = r[2];
            if (d.id <= 0 || debtor(d.id)) continue;
            d.norm = normName(d.name);
            d.skey = sortKey(d.norm);
            debtors.push_back(d);
            if (d.id >= nextDebtor) nextDebtor = d.id + 1;
        } else if ((r[0] == L"E" && r.size() >= 8) || (r[0] == L"Y" && r.size() >= 6)) {
            Debtor* d = debtor((int)parseNum(r[1]));
            if (!d) continue;
            DebtEntry e;
            e.id = (int)parseNum(r[2]);
            parseStamp(r[3], r[4], e.t);
            e.price = parseNum(r[5]);
            if (r[0] == L"E") { e.qty = (int)parseNum(r[6]); e.name = r[7]; e.prince = r.size() > 8 && r[8] == L"p"; }
            else {
                e.payment = true;
                e.prince = r.size() > 6 && r[6] == L"p";
                if (r.size() > 7) e.name = r[7];
            }
            if (e.qty < 1) e.qty = 1;
            d->entries.push_back(e);
            if (e.id >= nextEntry) nextEntry = e.id + 1;
        }
    }
    return true;
}
bool Store::saveDebts() {
    ws out;
    out += (wchar_t)0xFEFF;
    for (auto& d : debtors) {
        out += L"N\t" + std::to_wstring(d.id) + L"\t" + d.name + L"\r\n";
        for (auto& e : d.entries) {
            ws head = std::to_wstring(d.id) + L"\t" + std::to_wstring(e.id) + L"\t" + stamp(e.t) + L"\t" + std::to_wstring(e.price);
            ws src = e.prince ? L"p" : L"";
            if (e.payment) out += L"Y\t" + head + (e.prince || !e.name.empty() ? L"\t" + src + L"\t" + e.name : ws()) + L"\r\n";
            else out += L"E\t" + head + L"\t" + std::to_wstring(e.qty) + L"\t" + e.name + (e.prince ? L"\tp" : L"") + L"\r\n";
        }
    }
    return writeFileAtomic(dir + L"nesiye.txt", toUtf8(out));
}
Debtor* Store::debtor(int id) {
    for (auto& d : debtors) if (d.id == id) return &d;
    return nullptr;
}
Debtor* Store::debtorByName(const ws& name) {
    ws n = normName(name);
    for (auto& d : debtors) if (d.norm == n) return &d;
    return nullptr;
}
std::vector<int> Store::searchDebtors(const ws& text) {
    std::vector<ws> tokens = splitTokens(normName(text));
    std::vector<const Debtor*> hits;
    for (auto& d : debtors) if (tokens.empty() || matchTokens(d.norm, tokens)) hits.push_back(&d);
    std::sort(hits.begin(), hits.end(), [](const Debtor* a, const Debtor* b) {
        return a->skey != b->skey ? a->skey < b->skey : a->id < b->id;
    });
    std::vector<int> ids;
    for (auto* d : hits) ids.push_back(d->id);
    return ids;
}
int Store::addDebtor(const ws& name) {
    Debtor d;
    d.id = nextDebtor++;
    d.name = clean(name);
    d.norm = normName(d.name);
    d.skey = sortKey(d.norm);
    debtors.push_back(d);
    saveDebts();
    return d.id;
}
bool Store::removeDebtor(int id) {
    for (size_t i = 0; i < debtors.size(); i++) {
        if (debtors[i].id == id) {
            debtors.erase(debtors.begin() + i);
            return saveDebts();
        }
    }
    return false;
}
bool Store::addDebts(int did, const std::vector<SaleItem>& its, const SYSTEMTIME* at) {
    Debtor* d = debtor(did);
    if (!d) return false;
    SYSTEMTIME st;
    if (at) st = *at; else GetLocalTime(&st);
    for (auto& it : its) {
        DebtEntry e;
        e.id = nextEntry++;
        e.t = st;
        e.name = clean(it.name);
        e.price = it.price;
        e.qty = it.qty < 1 ? 1 : it.qty;
        d->entries.push_back(e);
    }
    return saveDebts();
}
bool Store::addPayment(int did, i64 amount, const SYSTEMTIME* at) {
    Debtor* d = debtor(did);
    if (!d || amount <= 0) return false;
    DebtEntry e;
    e.id = nextEntry++;
    if (at) e.t = *at; else GetLocalTime(&e.t);
    e.payment = true;
    e.price = amount;
    d->entries.push_back(e);
    return saveDebts();
}
bool Store::removeEntry(int did, int eid) {
    Debtor* d = debtor(did);
    if (!d) return false;
    for (size_t i = 0; i < d->entries.size(); i++) {
        if (d->entries[i].id == eid) {
            d->entries.erase(d->entries.begin() + i);
            return saveDebts();
        }
    }
    return false;
}
i64 Store::totalDebt() {
    i64 t = 0;
    for (auto& d : debtors) t += d.balance();
    return t;
}

// ---------------------------------------------------------------- settings
bool Store::loadSettings() {
    g_cfg = Settings();
    std::string raw;
    if (!readFile(dir + L"tanzimat.txt", raw)) return false;
    for (auto& r : parseLines(raw)) {
        if (r.size() < 2) continue;
        if (r[0] == L"vahed") g_cfg.rial = r[1] == L"rial";
        else if (r[0] == L"kelid_hazf" && keyAllowed((int)parseNum(r[1]))) g_cfg.keyDel = (int)parseNum(r[1]);
        else if (r[0] == L"kelid_pak" && keyAllowed((int)parseNum(r[1]))) g_cfg.keyClear = (int)parseNum(r[1]);
    }
    if (g_cfg.keyDel == g_cfg.keyClear) { g_cfg.keyDel = VK_DELETE; g_cfg.keyClear = VK_F8; }
    return true;
}
bool Store::saveSettings() {
    ws out;
    out += (wchar_t)0xFEFF;
    out += ws(L"vahed\t") + (g_cfg.rial ? L"rial" : L"toman") + L"\r\n";
    out += L"kelid_hazf\t" + std::to_wstring(g_cfg.keyDel) + L"\r\n";
    out += L"kelid_pak\t" + std::to_wstring(g_cfg.keyClear) + L"\r\n";
    return writeFileAtomic(dir + L"tanzimat.txt", toUtf8(out));
}

// ---------------------------------------------------------------- one-file backup
static const char BACKUP_MAGIC[] = "SANDOGH-BACKUP\t1\r\n";
static bool backupName(const ws& n) {   // only our own flat file names are accepted
    if (n.empty() || n.size() > 40) return false;
    for (wchar_t c : n) if (!((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'.')) return false;
    if (n.size() < 5 || n.compare(n.size() - 4, 4, L".txt") != 0) return false;
    return n == L"kala.txt" || n == L"nesiye.txt" || n == L"tanzimat.txt" || n.compare(0, 7, L"forush-") == 0;
}
bool Store::backupTo(const ws& path) {
    std::vector<ws> names = { L"kala.txt", L"nesiye.txt", L"tanzimat.txt" };
    for (auto& f : listFiles(dir + L"forush-*.txt")) names.push_back(f);
    std::string out = BACKUP_MAGIC;
    for (auto& n : names) {
        std::string raw;
        if (!backupName(n) || !readFile(dir + n, raw)) continue;
        out += "FILE\t" + toUtf8(n) + "\t" + std::to_string(raw.size()) + "\r\n";
        out += raw;
        out += "\r\n";
    }
    return writeFileAtomic(path, out);
}
bool Store::restoreFrom(const ws& path) {
    std::string raw;
    if (!readFile(path, raw)) return false;
    size_t magic = sizeof(BACKUP_MAGIC) - 1;
    if (raw.size() < magic || raw.compare(0, magic, BACKUP_MAGIC) != 0) return false;
    // read everything first; touch nothing unless the whole file is sound
    std::vector<std::pair<ws, std::string>> files;
    size_t pos = magic;
    while (pos < raw.size()) {
        size_t eol = raw.find("\r\n", pos);
        if (eol == std::string::npos) return false;
        std::string head = raw.substr(pos, eol - pos);
        if (head.compare(0, 5, "FILE\t") != 0) return false;
        size_t tab = head.find('\t', 5);
        if (tab == std::string::npos) return false;
        ws name = fromUtf8(head.substr(5, tab - 5));
        std::string num = head.substr(tab + 1);
        if (num.empty() || num.size() > 9) return false;
        size_t size = 0;
        for (char c : num) { if (c < '0' || c > '9') return false; size = size * 10 + (size_t)(c - '0'); }
        pos = eol + 2;
        if (!backupName(name) || pos + size + 2 > raw.size()) return false;
        files.push_back({ name, raw.substr(pos, size) });
        pos += size + 2;
    }
    if (files.empty()) return false;
    // keep a copy of what is here now, then replace
    ensureDir(dir + L"backup");
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t keep[96];
    wsprintfW(keep, L"backup\\ghabl-az-bazgardani-%04d%02d%02d-%02d%02d%02d.sbk", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    backupTo(dir + keep);
    DeleteFileW((dir + L"kala.txt").c_str());
    DeleteFileW((dir + L"nesiye.txt").c_str());
    DeleteFileW((dir + L"tanzimat.txt").c_str());
    for (auto& f : listFiles(dir + L"forush-*.txt")) DeleteFileW((dir + f).c_str());
    bool ok = true;
    for (auto& f : files) ok = writeFileAtomic(dir + f.first, f.second) && ok;
    reloadAll();
    return ok;
}

// ---------------------------------------------------------------- import from Prince
bool Store::importPrince(const PrinceData& d, bool toToman, ImportStats& st) {
    st = ImportStats();
    auto conv = [toToman](i64 rial) -> i64 { return toToman ? (rial >= 0 ? (rial + 5) / 10 : -((-rial + 5) / 10)) : rial; };
    // keep a copy of what is here now
    ensureDir(dir + L"backup");
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t keep[96];
    wsprintfW(keep, L"backup\\ghabl-az-prince-%04d%02d%02d-%02d%02d%02d.sbk", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    backupTo(dir + keep);

    // products: same barcode (or, without barcodes, same name) -> take Prince's name and price
    std::unordered_map<ws, int> byName;
    for (auto& p : items) if (p.codes.empty()) byName[p.norm] = p.id;
    for (auto& pp : d.products) {
        std::vector<ws> codes = cleanCodes(pp.codes);
        Product* hit = nullptr;
        for (auto& c : codes) if ((hit = findCode(c))) break;
        if (!hit && codes.empty()) {
            auto it = byName.find(normName(pp.name));
            if (it != byName.end()) hit = find(it->second);
        }
        i64 price = conv(pp.price);
        if (hit) {
            hit->name = clean(pp.name);
            hit->price = price;
            for (auto& c : codes) {
                auto o = codeMap.find(c);
                if (o == codeMap.end()) { hit->codes.push_back(c); codeMap[c] = hit->id; }
            }
            fillDerived(*hit);
            st.updated++;
        } else {
            Product p;
            p.id = nextPid++;
            p.name = clean(pp.name);
            p.price = price;
            for (auto& c : codes) if (!codeMap.count(c)) { p.codes.push_back(c); codeMap[c] = p.id; }
            fillDerived(p);
            idIndex[p.id] = (int)items.size();
            items.push_back(p);
            if (p.codes.empty()) byName[p.norm] = p.id;
            st.added++;
        }
    }
    reindex();
    bool ok = saveProducts();

    // pay-later: Prince's part of each account is replaced, entries typed here are kept
    for (auto& person : d.people) {
        Debtor* db = debtorByName(person.name);
        if (!db) {
            Debtor nd;
            nd.id = nextDebtor++;
            nd.name = clean(person.name);
            nd.norm = normName(nd.name);
            nd.skey = sortKey(nd.norm);
            debtors.push_back(nd);
            db = &debtors.back();
        }
        auto& es = db->entries;
        es.erase(std::remove_if(es.begin(), es.end(), [](const DebtEntry& e) { return e.prince; }), es.end());
        i64 sum = 0;
        for (auto& l : person.lines) {
            DebtEntry e;
            e.id = nextEntry++;
            e.t = l.t;
            e.payment = l.payment;
            e.name = clean(l.name);
            e.price = conv(l.price);
            e.qty = l.payment ? 1 : (l.qty < 1 ? 1 : l.qty);
            e.prince = true;
            sum += e.payment ? -e.amount() : e.amount();
            es.push_back(e);
            st.lines++;
        }
        i64 want = conv(person.balance);
        if (sum != want) {          // rounding rial -> toman: keep Prince's total exact
            DebtEntry e;
            e.id = nextEntry++;
            e.t = person.lines.empty() ? now : person.lines.back().t;
            e.payment = sum > want;
            e.name = L"گرد کردن";
            e.price = sum > want ? sum - want : want - sum;
            e.prince = true;
            es.push_back(e);
        }
        std::stable_sort(es.begin(), es.end(), [](const DebtEntry& a, const DebtEntry& b) {
            FILETIME fa, fb;
            SystemTimeToFileTime(&a.t, &fa);
            SystemTimeToFileTime(&b.t, &fb);
            return CompareFileTime(&fa, &fb) < 0;
        });
        st.people++;
        st.debt += want;
    }
    ok = saveDebts() && ok;
    return ok;
}
