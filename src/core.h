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
// "nesiye": things a customer took and will pay for later
struct DebtEntry {
    int id = 0;
    SYSTEMTIME t{};
    bool payment = false;      // true: money the customer paid back
    ws name;
    i64 price = 0;             // unit price, or the paid amount
    int qty = 1;
    bool prince = false;       // came from a Prince backup (replaced on the next import)
    i64 amount() const { return payment ? price : price * qty; }
};
struct Debtor {
    int id = 0;
    ws name, norm, skey;
    std::vector<DebtEntry> entries;
    i64 balance() const {
        i64 b = 0;
        for (auto& e : entries) b += e.payment ? -e.amount() : e.amount();
        return b;
    }
};
struct Settings {
    bool rial = false;          // show "ریال" instead of "تومان"
    int keyDel = VK_DELETE;     // sale page: remove selected row
    int keyClear = VK_F8;       // sale page: clear the whole list
};
extern Settings g_cfg;
ws unitName();
ws keyName(int vk);
bool keyAllowed(int vk);       // keys the user may choose for shortcuts
bool keyIsEditing(int vk);     // keys that also edit text (only act when the scan box is empty)
ws jalaliShort(const SYSTEMTIME& st);      // ۱۳ آذر ۱۴۰۵

struct Month {
    int jy = 0, jm = 0;
    std::vector<Sale> sales;
    int nextId = 1;
};

struct PrinceData;
struct ImportStats { int added = 0, updated = 0, people = 0, lines = 0; i64 debt = 0; };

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

    // pay-later accounts
    std::vector<Debtor> debtors;
    int nextDebtor = 1, nextEntry = 1;
    bool loadDebts();
    bool saveDebts();
    Debtor* debtor(int id);
    Debtor* debtorByName(const ws& name);
    std::vector<int> searchDebtors(const ws& text);     // ids, sorted by name
    int addDebtor(const ws& name);
    bool removeDebtor(int id);
    bool addDebts(int did, const std::vector<SaleItem>& items, const SYSTEMTIME* at = nullptr);
    bool addPayment(int did, i64 amount, const SYSTEMTIME* at = nullptr);
    bool removeEntry(int did, int eid);
    i64 totalDebt();

    bool loadSettings();
    bool saveSettings();

    // one-file backup of everything, for moving to another computer
    bool backupTo(const ws& path);
    bool restoreFrom(const ws& path);
    void reloadAll();

    // bring products and pay-later accounts over from the Prince program (see prince.h)
    bool importPrince(const PrinceData& d, bool toToman, ImportStats& st);

    void reindex();
    void backup();
};

extern Store g_store;

bool readFile(const ws& path, std::string& out);
bool writeFileAtomic(const ws& path, const std::string& data);
bool appendFile(const ws& path, const std::string& data);
