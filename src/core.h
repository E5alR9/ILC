// Core data + helpers (no UI). All text is UTF-16 in memory, UTF-8 on disk.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <functional>

typedef std::wstring ws;
typedef long long i64;

// ---- text helpers ----
std::string toUtf8(const ws& s);
ws fromUtf8(const std::string& s);
ws trim(const ws& s);
ws faDigits(ws s);            // 0-9 -> Persian digits
ws enDigits(ws s);            // Persian/Arabic digits -> 0-9
ws money(i64 v);              // 1250000 -> ۱٬۲۵۰٬۰۰۰
ws num(i64 v);                // 12 -> ۱۲
i64 parseNum(const ws& s);    // keeps digits only
ws normName(const ws& s);     // search-friendly form of a name
ws sortKey(const ws& norm);   // Persian alphabetical order key
ws canonCode(const ws& s);    // canonical barcode text
bool isDigitsOnly(const ws& s);
bool isAsciiOnly(const ws& s);
bool matchTokens(const ws& normName, const std::vector<ws>& tokens);
std::vector<ws> splitTokens(const ws& norm);

// ---- Jalali calendar ----
struct JDate { int y, m, d; };
JDate toJalali(int gy, int gm, int gd);
void toGregorian(int jy, int jm, int jd, int& gy, int& gm, int& gd);
JDate jalaliOf(const SYSTEMTIME& st);
ws jalaliLong(const SYSTEMTIME& st);       // جمعه ۱۳ آذر ۱۴۰۵
ws jalaliMonthName(int m);
SYSTEMTIME addDays(SYSTEMTIME st, int days);
bool sameDay(const SYSTEMTIME& a, const SYSTEMTIME& b);

// ---- data ----
struct Product {
    int id = 0;
    ws name, norm, skey;
    i64 price = 0;
    std::vector<ws> codes;
};
struct SaleItem { int pid = 0; ws name; i64 price = 0; int qty = 0; };
struct Sale {
    int id = 0;
    SYSTEMTIME t{};
    std::vector<SaleItem> items;
    i64 total = 0;
    bool voided = false;
};
struct Month {
    int jy = 0, jm = 0;
    std::vector<Sale> sales;
    int nextId = 1;
};

struct Store {
    ws dir;                                  // data folder, with trailing backslash
    std::vector<Product> items;
    std::unordered_map<ws, int> codeMap;     // barcode -> product id
    std::unordered_map<int, int> idIndex;    // product id -> index in items
    int nextPid = 1;
    Month cur;                               // month that new sales go to

    bool init();
    Product* find(int id);
    Product* findCode(const ws& code);
    std::vector<int> search(const ws& text, size_t limit = 0);   // product ids, sorted by name
    int add(const ws& name, i64 price, const std::vector<ws>& codes);
    bool update(int id, const ws& name, i64 price, const std::vector<ws>& codes);
    bool addCode(int id, const ws& code);
    bool remove(int id);
    bool saveProducts();
    bool loadProducts();

    ws monthPath(int jy, int jm);
    bool loadMonth(int jy, int jm, Month& out);
    int addSale(const std::vector<SaleItem>& items, i64 total, const SYSTEMTIME* at = nullptr);
    bool voidSale(int jy, int jm, int id);

    void reindex();
    void backup();
};

extern Store g_store;

bool readFile(const ws& path, std::string& out);
bool writeFileAtomic(const ws& path, const std::string& data);
bool appendFile(const ws& path, const std::string& data);
