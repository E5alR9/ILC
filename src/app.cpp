// Sandogh - a simple Persian point-of-sale for small shops (barcode scanner friendly).
#include "ui.h"
#include "prince.h"
#include <windowsx.h>
#include <commdlg.h>
#include <algorithm>

static HWND g_top = 0;
static const wchar_t* APP_TITLE = L"صندوق فروشگاه";
static ws priceTitle(const wchar_t* what) { return ws(what) + L" (" + unitName() + L")"; }
static ws clock(const SYSTEMTIME& t) {
    wchar_t b[16];
    wsprintfW(b, L"%02d:%02d", t.wHour, t.wMinute);
    return faDigits(b);
}

static ws quoted(const ws& s) { return L"«" + s + L"»"; }

// ================================================================ dialogs
struct PickDlg : Dialog {
    Field search;
    ListCtl list;
    std::vector<int> view;
    ws hint;
    int picked = 0;
    void refresh() {
        view = g_store.search(search.text());
        list.setCount((int)view.size());
        list.top = 0;
        list.select(view.empty() ? -1 : 0);
    }
    void build() override {
        search.create(h, 1, th::fMed, L"جستجوی نام کالا…", EM_TEXT, true);
        fields.push_back(&search);
        int y = titleH + 16 + (hint.empty() ? 0 : 30);
        search.place(rc(pad, y, dw - pad, y + 48));
        y += 48 + 10;
        list.cols = { { L"نام کالا", -1, AL_START, CK_TEXT }, { priceTitle(L"قیمت"), 140, AL_CENTER, CK_TEXT } };
        list.focusable = false;
        list.empty = L"کالایی پیدا نشد";
        list.cell = [this](int r, int c) {
            Product* p = g_store.find(view[r]);
            if (!p) return ws();
            return c == 0 ? p->name : money(p->price);
        };
        list.onAct = [this](int r) { choose(r); };
        list.onClick = [this]() { SetFocus(search.edit); };
        list.create(h, 2);
        int by = dh - pad - 46;
        list.place(rc(pad, y, dw - pad, by - 14));
        HWND ok = makeBtn(h, 10, L"انتخاب", BK_PRIMARY, true, th::card);
        HWND no = makeBtn(h, 11, L"انصراف", BK_NEUTRAL, true, th::card);
        MoveWindow(ok, pad, by, 150, 46, TRUE);
        MoveWindow(no, pad + 162, by, 110, 46, TRUE);
        search.onKey([this](UINT m, WPARAM w, LPARAM) {
            if (m != WM_KEYDOWN) return false;
            if (w == VK_DOWN) { list.moveSel(1); return true; }
            if (w == VK_UP) { list.moveSel(-1); return true; }
            return false;
        });
        refresh();
        search.focus();
    }
    void body(HDC dc, const RECT& r) override {
        if (!hint.empty()) drawText(dc, hint, rc(pad, titleH + 10, r.right - pad, titleH + 40), th::fBase, th::muted, TR);
    }
    void choose(int r) {
        if (r < 0 || r >= (int)view.size()) return;
        picked = view[r];
        end(1);
    }
    void command(int id, int code, HWND) override {
        if (id == 1 && code == EN_CHANGE) refresh();
        else if (id == 10) choose(list.sel);
        else if (id == 11) end(0);
    }
    void onEnter(HWND) override { choose(list.sel); }
};

struct QtyDlg : Dialog {
    Field f;
    ws name;
    int value = 1;
    void build() override {
        f.create(h, 1, th::fBig, L"", EM_INT, false);
        fields.push_back(&f);
        f.place(rc(pad, titleH + 56, dw - pad, titleH + 56 + 56));
        f.set(num(value));
        HWND ok = makeBtn(h, 10, L"تأیید", BK_PRIMARY, true, th::card);
        HWND no = makeBtn(h, 11, L"انصراف", BK_NEUTRAL, true, th::card);
        int by = dh - pad - 46;
        MoveWindow(ok, pad, by, 150, 46, TRUE);
        MoveWindow(no, pad + 162, by, 110, 46, TRUE);
        f.focus(true);
    }
    void body(HDC dc, const RECT& r) override {
        drawText(dc, L"تعداد " + quoted(name), rc(pad, titleH + 16, r.right - pad, titleH + 48), th::fMed, th::muted, TR);
    }
    void accept() {
        int v = (int)parseNum(f.text());
        if (v <= 0) { f.focus(true); return; }
        value = v;
        end(1);
    }
    void command(int id, int, HWND) override {
        if (id == 10) accept();
        else if (id == 11) end(0);
    }
    void onEnter(HWND) override {
        ws scanned;
        if (f.takeScan(scanned)) { MessageBeep(MB_ICONEXCLAMATION); f.focus(true); return; }   // a scan is not a quantity
        accept();
    }
};

// Add / edit one product. "quick" mode is the short form shown after scanning an unknown barcode.
struct ProductDlg : Dialog {
    int pid = 0;
    bool quick = false;
    ws presetCode, presetName;
    int outPid = 0;
    Field fName, fPrice, fCode;
    ListCtl codes;
    std::vector<ws> codeList;
    HWND bDel = 0;
    ws err;
    int yChip = 0, yName = 0, yPrice = 0, yCodes = 0, yErr = 0;

    void prepare() {
        Product* p = pid ? g_store.find(pid) : nullptr;
        if (p) codeList = p->codes;
        else if (!presetCode.empty()) codeList.push_back(presetCode);
        title = p ? L"ویرایش کالا" : L"کالای جدید";
        int y = titleH + 16;
        if (quick) {
            dw = 480;
            if (!presetCode.empty()) { yChip = y; y += 44 + 10; }
            yName = y; y += 26 + 50 + 12;
            yPrice = y; y += 26 + 50;
            yErr = y; y += 34;
            if (!presetCode.empty()) y += 44 + 12;
            dh = y + 48 + pad;
        } else {
            dw = 540;
            yName = y; y += 26 + 48 + 10;
            yPrice = y; y += 26 + 48 + 14;
            yCodes = y; y += 26 + 48 + 8 + 116;
            yErr = y; y += 34;
            dh = y + 48 + pad;
        }
    }
    void build() override {
        Product* p = pid ? g_store.find(pid) : nullptr;
        fName.create(h, 1, th::fInput, L"مثلاً: شیر کاکائو", EM_TEXT, true);
        fPrice.create(h, 2, th::fInput, L"قیمت به " + unitName(), EM_MONEY, false);
        fields.push_back(&fName);
        fields.push_back(&fPrice);
        int fh = quick ? 50 : 48;
        fName.place(rc(pad, yName + 26, dw - pad, yName + 26 + fh));
        fPrice.place(rc(pad, yPrice + 26, dw - pad, yPrice + 26 + fh));
        if (p) { fName.set(p->name); fPrice.set(money(p->price)); }
        else if (!presetName.empty()) fName.set(presetName);

        int by = dh - pad - 48;
        if (!quick) {
            fCode.create(h, 3, th::fMed, L"بارکد را اینجا اسکن کنید", EM_CODE, false);
            fields.push_back(&fCode);
            int cy = yCodes + 26;
            fCode.place(rc(pad + 112, cy, dw - pad, cy + 48));
            HWND add = makeBtn(h, 12, L"افزودن", BK_NEUTRAL, true, th::card);
            MoveWindow(add, pad, cy, 104, 48, TRUE);
            codes.header = false;
            codes.rowH = 38;
            codes.cols = { { L"", -1, AL_START, CK_TEXT }, { L"", 46, AL_CENTER, CK_BTN } };
            codes.empty = L"هنوز بارکدی برای این کالا ثبت نشده";
            codes.cell = [this](int r, int c) { return c == 0 ? codeList[r] : ws(L"\x00D7"); };
            codes.style = [](int, int c) { return c == 0 ? ST_LTR : ST_DANGER; };
            codes.onBtn = [this](int r, int) {
                codeList.erase(codeList.begin() + r);
                codes.sel = -1;
                codes.setCount((int)codeList.size());
            };
            codes.create(h, 4);
            codes.place(rc(pad, cy + 56, dw - pad, cy + 56 + 116));
            codes.setCount((int)codeList.size());
        } else if (!presetCode.empty()) {
            HWND ex = makeBtn(h, 13, L"این کالا قبلاً ثبت شده؟ انتخاب از لیست کالاها", BK_LINK, true, th::card);
            btnSetFont(ex, th::fBase);
            MoveWindow(ex, pad, by - 44 - 12, dw - 2 * pad, 44, TRUE);
        }
        HWND ok = makeBtn(h, 10, L"ذخیره", BK_GREEN, true, th::card);
        HWND no = makeBtn(h, 11, L"انصراف", BK_NEUTRAL, true, th::card);
        MoveWindow(ok, pad, by, 170, 48, TRUE);
        MoveWindow(no, pad + 182, by, 110, 48, TRUE);
        if (p) {
            bDel = makeBtn(h, 14, L"حذف کالا", BK_DANGER_GHOST, true, th::card);
            MoveWindow(bDel, dw - pad - 120, by, 120, 48, TRUE);
        }
        if (p) fPrice.focus(true);
        else if (!presetName.empty()) fPrice.focus();
        else fName.focus();
    }
    void body(HDC dc, const RECT& r) override {
        int x0 = pad, x1 = r.right - pad;
        if (yChip) {
            RECT c = rc(x0, yChip, x1, yChip + 44);
            roundRect(dc, c, 8, th::primaryL, th::primaryL);
            drawText(dc, L"بارکد:  " + presetCode, rc(x0 + 14, yChip, x1 - 14, yChip + 44), th::fMedB, th::primary, TR);
        }
        drawText(dc, L"نام کالا", rc(x0, yName, x1, yName + 24), th::fBaseB, th::text, TR);
        drawText(dc, priceTitle(L"قیمت"), rc(x0, yPrice, x1, yPrice + 24), th::fBaseB, th::text, TR);
        if (yCodes) {
            drawText(dc, L"بارکدهای این کالا", rc(x0, yCodes, x1, yCodes + 24), th::fBaseB, th::text, TR);
            drawText(dc, L"هر طعم یا مدل، بارکد خودش را دارد", rc(x0, yCodes, x1 - 150, yCodes + 24), th::fSmall, th::faint, TL);
        }
        if (!err.empty()) drawText(dc, err, rc(x0, yErr + 4, x1, yErr + 32), th::fBase, th::red, TR);
    }
    void setErr(const ws& e) { err = e; redraw(); }
    bool addCode() {
        if (!fCode.edit) return true;
        ws c = canonCode(fCode.text());
        if (c.empty()) return true;
        Product* other = g_store.findCode(c);
        if (other && other->id != pid) {
            setErr(L"این بارکد قبلاً برای " + quoted(other->name) + L" ثبت شده است");
            fCode.focus(true);
            MessageBeep(MB_ICONEXCLAMATION);
            return false;
        }
        if (std::find(codeList.begin(), codeList.end(), c) == codeList.end()) codeList.push_back(c);
        codes.setCount((int)codeList.size());
        codes.select((int)codeList.size() - 1);
        fCode.set(L"");
        setErr(L"");
        return true;
    }
    void save() {
        ws name = trim(fName.text());
        if (name.empty()) { setErr(L"نام کالا را بنویسید"); fName.focus(); return; }
        i64 price = parseNum(fPrice.text());
        if (price <= 0) { setErr(L"قیمت کالا را وارد کنید"); fPrice.focus(); return; }
        if (!addCode()) return;
        if (pid) { g_store.update(pid, name, price, codeList); outPid = pid; }
        else outPid = g_store.add(name, price, codeList);
        end(1);
    }
    void command(int id, int, HWND) override {
        if (id == 10) save();
        else if (id == 11) end(0);
        else if (id == 12) { addCode(); if (fCode.edit) fCode.focus(); }
        else if (id == 13) {
            PickDlg d;
            d.title = L"انتخاب کالا";
            d.hint = L"این بارکد به کدام کالا اضافه شود؟";
            d.dw = 520;
            d.dh = 540;
            if (d.run(h) == 1 && d.picked) {
                g_store.addCode(d.picked, presetCode);
                outPid = d.picked;
                end(3);
            }
        } else if (id == 14) {
            Product* p = g_store.find(pid);
            if (p && ask(h, L"حذف کالا", { quoted(p->name) + L" از لیست کالاها حذف شود؟", L"این کار برگشت ندارد." },
                         L"بله، حذف کن", L"خیر", true, false) == 1) {
                g_store.remove(pid);
                end(2);
            }
        }
    }
    void onEnter(HWND f) override {
        // Scanning while the cursor is in the name or price box must never change the name or price.
        Field* fld = f == fName.edit ? &fName : f == fPrice.edit ? &fPrice : nullptr;
        ws scanned;
        if (fld && fld->takeScan(scanned)) {
            if (fCode.edit) {
                fCode.set(scanned);
                addCode();
            } else {
                MessageBeep(MB_ICONEXCLAMATION);
                setErr(L"اول این کالا را ذخیره کنید، بعد کالای بعدی را اسکن کنید");
            }
            return;
        }
        if (f == fName.edit) fPrice.focus(true);
        else if (f == fPrice.edit) save();
        else if (fCode.edit && f == fCode.edit) addCode();
    }
};

// returns: 0 cancelled, 1 saved, 2 deleted, 3 barcode attached to an existing product
static int productDialog(HWND owner, int pid, bool quick, const ws& code, const ws& name, int* outPid) {
    ProductDlg d;
    d.pid = pid;
    d.quick = quick;
    d.presetCode = code;
    d.presetName = name;
    d.prepare();
    int r = d.run(owner);
    if (outPid) *outPid = d.outPid;
    return r;
}

// ================================================================ sale page
struct Line { int pid; ws name; i64 price; int qty; };

struct SalePage : Win {
    Field scan;
    ListCtl list, sug;
    HWND bCommit = 0, bClear = 0, bCredit = 0;
    std::vector<Line> lines;
    std::vector<int> sugIds;
    bool sugOn = false;
    ws toast1, toast2;
    bool toastErr = false;
    RECT panel{};
    int commitTop = 0;

    i64 total() const { i64 t = 0; for (auto& l : lines) t += l.price * l.qty; return t; }
    int pieces() const { int n = 0; for (auto& l : lines) n += l.qty; return n; }

    void build(HWND parent) {
        createWin(parent, WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 10, 10, L"", L"SWin");
        scan.create(h, 100, th::fInput, L"بارکد کالا را اسکن کنید، یا نام کالا را بنویسید…", EM_CODE, false);
        fields.push_back(&scan);
        list.rowH = 48;
        list.cols = { { L"ردیف", 52, AL_CENTER, CK_TEXT }, { L"نام کالا", -1, AL_START, CK_TEXT },
                      { L"قیمت", 104, AL_CENTER, CK_TEXT }, { L"", 40, AL_CENTER, CK_BTN },
                      { L"تعداد", 52, AL_CENTER, CK_BTN }, { L"", 40, AL_CENTER, CK_BTN },
                      { L"جمع", 116, AL_CENTER, CK_TEXT }, { L"حذف", 46, AL_CENTER, CK_BTN } };
        list.empty = L"برای شروع، بارکد کالا را اسکن کنید";
        list.cell = [this](int r, int c) -> ws {
            const Line& l = lines[r];
            switch (c) {
            case 0: return num(r + 1);
            case 1: return l.name;
            case 2: return money(l.price);
            case 3: return L"+";
            case 4: return num(l.qty);
            case 5: return L"\x2212";
            case 6: return money(l.price * l.qty);
            case 7: return L"\x00D7";
            }
            return ws();
        };
        list.style = [this](int r, int c) {
            if (c == 0) return (int)ST_MUTED;
            if (c == 6) return (int)ST_BOLD;
            if (c == 4) return (int)ST_PRIMARY;
            if (c == 5) return lines[r].qty <= 1 ? (int)ST_DISABLED : 0;
            if (c == 7) return (int)ST_DANGER;
            return 0;
        };
        list.onBtn = [this](int r, int c) {
            if (c == 3) changeQty(r, 1);
            else if (c == 5) changeQty(r, -1);
            else if (c == 7) removeLine(r);
            else if (c == 4) askQty(r);
        };
        list.onAct = [this](int r) { askQty(r); };
        list.onClick = [this]() { scan.focus(); };
        list.create(h, 103);

        sug.header = false;
        sug.rowH = 44;
        sug.cols = { { L"", -1, AL_START, CK_TEXT }, { L"", 150, AL_END, CK_TEXT } };
        sug.cell = [this](int r, int c) {
            Product* p = g_store.find(sugIds[r]);
            if (!p) return ws();
            return c == 0 ? p->name : money(p->price) + L" " + unitName();
        };
        sug.style = [](int, int c) { return c == 1 ? (int)ST_MUTED : 0; };
        sug.onClick = [this]() {
            if (sugOn && sug.sel >= 0 && sug.sel < (int)sugIds.size()) {
                int id = sugIds[sug.sel];
                clearScan();
                addProduct(id);
            }
            scan.focus();
        };
        sug.create(h, 104);
        ShowWindow(sug.h, SW_HIDE);

        bCommit = makeBtn(h, 101, L"ثبت فروش", BK_GREEN, false, th::card);
        btnSetFont(bCommit, th::fBig);
        btnSetHint(bCommit, L"F5");
        bClear = makeBtn(h, 102, L"پاک کردن لیست", BK_NEUTRAL, false, th::card);
        btnSetFont(bClear, th::fBase);
        bCredit = makeBtn(h, 105, L"ثبت به حساب نسیه", BK_AMBER, false, th::card);
        btnSetFont(bCredit, th::fBaseB);
        btnSetHint(bCredit, L"F7");
        applyCfg();

        scan.onKey([this](UINT m, WPARAM w, LPARAM) { return scanKey(m, w); });
        update();
    }
    void layout(int W, int H) override {
        int pad = 16;
        int pw = W * 26 / 100;
        if (pw < 240) pw = 240;
        if (pw > 360) pw = 360;
        list.cols[2].w = W < 960 ? 0 : 104;      // small screens: drop the unit-price column
        panel = rc(pad, pad, pad + pw, H - pad);
        int mx0 = panel.right + pad, mx1 = W - pad;
        scan.place(rc(mx0, pad, mx1, pad + 60));
        list.place(rc(mx0, pad + 72, mx1, H - pad));
        int bx0 = panel.left + 20, bx1 = panel.right - 20, by = panel.bottom - 20;
        MoveWindow(bClear, bx0, by - 44, bx1 - bx0, 44, TRUE);
        by -= 44 + 10;
        MoveWindow(bCredit, bx0, by - 44, bx1 - bx0, 44, TRUE);
        by -= 44 + 10;
        MoveWindow(bCommit, bx0, by - 68, bx1 - bx0, 68, TRUE);
        commitTop = by - 68;
        placeSug();
    }
    void paint(HDC dc, const RECT&) override {
        roundRect(dc, panel, 10, th::card, th::lineD);
        int x0 = panel.left + 20, x1 = panel.right - 20, y = panel.top + 22;
        drawText(dc, L"جمع کل", rc(x0, y, x1, y + 28), th::fMed, th::muted, TC);
        y += 34;
        ws tot = money(total());
        HFONT f = textWidth(dc, tot, th::fHuge) <= (x1 - x0) ? th::fHuge : th::fLarge;
        drawText(dc, tot, rc(x0, y, x1, y + 66), f, lines.empty() ? th::faint : th::text, TC);
        y += 66;
        drawText(dc, unitName(), rc(x0, y, x1, y + 26), th::fBase, th::muted, TC);
        y += 42;
        fillRect(dc, rc(x0, y, x1, y + 1), th::line);
        y += 14;
        drawText(dc, L"تعداد کالا", rc(x0, y, x1, y + 30), th::fMed, th::muted, TR);
        drawText(dc, num(pieces()), rc(x0, y, x1, y + 30), th::fMedB, th::text, TL);
        y += 34;
        drawText(dc, L"تعداد ردیف", rc(x0, y, x1, y + 30), th::fMed, th::muted, TR);
        drawText(dc, num((int)lines.size()), rc(x0, y, x1, y + 30), th::fMedB, th::text, TL);
        y += 44;
        if (!toast1.empty() && commitTop - 78 > y) {
            RECT t = rc(x0, commitTop - 78, x1, commitTop - 14);
            roundRect(dc, t, 8, toastErr ? th::redL : th::greenL, toastErr ? th::redL : th::greenL);
            bool two = !toast2.empty();
            drawText(dc, toast1, rc(t.left + 10, t.top + (two ? 6 : 0), t.right - 10, two ? t.top + 34 : t.bottom), th::fBaseB,
                     toastErr ? th::redD : th::greenD, TC);
            if (two) drawText(dc, toast2, rc(t.left + 10, t.top + 32, t.right - 10, t.bottom - 4), th::fSmall, toastErr ? th::redD : th::greenD, TC);
        }
    }
    void setToast(const ws& a, const ws& b, bool isErr) {
        toast1 = a;
        toast2 = b;
        toastErr = isErr;
        KillTimer(h, 2);
        if (!a.empty()) SetTimer(h, 2, 8000, 0);
        redraw(&panel);
    }
    void update() {
        list.setCount((int)lines.size());
        EnableWindow(bCommit, !lines.empty());
        EnableWindow(bClear, !lines.empty());
        EnableWindow(bCredit, !lines.empty());
        redraw(&panel);
    }
    void applyCfg() { btnSetHint(bClear, keyName(g_cfg.keyClear)); }
    void syncWithStore() {   // prices / names may have been edited on the products page
        applyCfg();
        for (auto& l : lines) {
            Product* p = g_store.find(l.pid);
            if (p) { l.name = p->name; l.price = p->price; }
        }
        update();
    }
    void clearScan() {
        KillTimer(h, 1);
        scan.set(L"");
        hideSug();
    }
    void addProduct(int pid) {
        Product* p = g_store.find(pid);
        if (!p) return;
        if (!toast1.empty()) setToast(L"", L"", false);
        for (int i = 0; i < (int)lines.size(); i++) {
            if (lines[i].pid == pid) {
                lines[i].qty++;
                lines[i].name = p->name;
                lines[i].price = p->price;
                update();
                list.select(i);
                return;
            }
        }
        lines.push_back({ pid, p->name, p->price, 1 });
        update();
        list.select((int)lines.size() - 1);
    }
    void changeQty(int r, int d) {
        if (r < 0 || r >= (int)lines.size()) return;
        int q = lines[r].qty + d;
        if (q < 1 || q > 9999) return;
        lines[r].qty = q;
        update();
    }
    void removeLine(int r) {
        if (r < 0 || r >= (int)lines.size()) return;
        lines.erase(lines.begin() + r);
        update();
        list.select(r < (int)lines.size() ? r : (int)lines.size() - 1);
    }
    void askQty(int r) {
        if (r < 0 || r >= (int)lines.size()) return;
        QtyDlg d;
        d.title = L"تعداد";
        d.name = lines[r].name;
        d.value = lines[r].qty;
        d.dw = 380;
        d.dh = Dialog::titleH + 56 + 56 + 24 + 46 + Dialog::pad;
        if (d.run(g_top) == 1 && r < (int)lines.size()) {
            lines[r].qty = d.value;
            update();
        }
        scan.focus();
    }
    void commit() {
        if (lines.empty()) return;
        std::vector<SaleItem> items;
        for (auto& l : lines) items.push_back({ l.pid, l.name, l.price, l.qty });
        i64 t = total();
        int id = g_store.addSale(items, t);
        if (!id) {
            setToast(L"فروش ثبت نشد!", L"فایل اطلاعات قابل نوشتن نیست", true);
            MessageBeep(MB_ICONHAND);
            return;
        }
        lines.clear();
        list.sel = -1;
        update();
        clearScan();
        setToast(L"فروش ثبت شد", L"فاکتور " + num(id) + L"  —  " + money(t) + L" " + unitName(), false);
        scan.focus();
    }
    void clearAll() {
        if (lines.empty()) return;
        if (ask(g_top, L"پاک کردن لیست", { L"همه‌ی کالاهای این لیست پاک شود؟", L"این فروش ثبت نخواهد شد." },
                L"بله، پاک کن", L"خیر", true, false) == 1) {
            lines.clear();
            list.sel = -1;
            update();
        }
        scan.focus();
    }

    void toCredit();     // put this list on a customer's pay-later account

    // ---- suggestions (search by name) ----
    void placeSug() {
        if (!sug.h) return;
        int n = (int)sugIds.size();
        RECT r = rc(scan.frame.left, scan.frame.bottom + 4, scan.frame.right, scan.frame.bottom + 4 + n * sug.rowH + 1);
        SetWindowPos(sug.h, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE);
    }
    void hideSug() {
        if (sugOn) { sugOn = false; ShowWindow(sug.h, SW_HIDE); }
        sugIds.clear();
    }
    void showSug(const std::vector<int>& ids) {
        sugIds = ids;
        if (sugIds.empty()) { hideSug(); return; }
        sug.top = 0;
        sug.setCount((int)sugIds.size());
        sug.select(0);
        placeSug();
        if (!sugOn) { sugOn = true; ShowWindow(sug.h, SW_SHOWNA); }
        sug.refresh();
    }
    void updateSug() {
        ws t = trim(scan.text());
        if (t.size() < 2 || isDigitsOnly(canonCode(t))) { hideSug(); return; }
        showSug(g_store.search(t, 7));
    }

    // ---- scanner / keyboard input ----
    bool scanKey(UINT m, WPARAM w) {
        if (m == WM_CHAR) {
            if (GetWindowTextLengthW(scan.edit) == 0 && !lines.empty() && (w == L'+' || w == L'-')) {
                changeQty(list.sel, w == L'+' ? 1 : -1);
                return true;
            }
            return false;
        }
        switch (w) {
        case VK_RETURN: submit(); return true;
        case VK_ESCAPE: if (sugOn) hideSug(); else clearScan(); return true;
        case VK_DOWN: if (sugOn) sug.moveSel(1); else list.moveSel(1); return true;
        case VK_UP: if (sugOn) sug.moveSel(-1); else list.moveSel(-1); return true;
        }
        return false;
    }
    void submit() {
        KillTimer(h, 1);
        ws raw = trim(scan.text());
        if (raw.empty()) return;
        bool fast = scan.isScan();
        ws code = canonCode(raw);
        if (Product* p = g_store.findCode(code)) {       // the normal case: known barcode
            int id = p->id;
            clearScan();
            addProduct(id);
            return;
        }
        if (sugOn && sug.sel >= 0 && sug.sel < (int)sugIds.size() && !fast) {
            int id = sugIds[sug.sel];
            clearScan();
            addProduct(id);
            return;
        }
        bool typedName = !fast && !isDigitsOnly(code);
        if (typedName) {
            std::vector<int> ids = g_store.search(raw, 7);
            if (ids.size() == 1) { clearScan(); addProduct(ids[0]); return; }
            if (ids.size() > 1) { showSug(ids); return; }
            if (!isAsciiOnly(code)) {     // a Persian name that is not in the list
                clearScan();
                MessageBeep(MB_ICONEXCLAMATION);
                if (ask(g_top, L"کالا پیدا نشد", { L"کالایی با نام " + quoted(raw) + L" در لیست نیست.", L"می‌خواهید آن را اضافه کنید؟" },
                        L"بله، اضافه کن", L"خیر") == 1) {
                    int id = 0;
                    if (productDialog(g_top, 0, true, L"", raw, &id) && id) addProduct(id);
                }
                scan.focus();
                return;
            }
        }
        // unknown barcode
        clearScan();
        MessageBeep(MB_ICONEXCLAMATION);
        if (ask(g_top, L"کالای جدید", { L"این کالا در لیست نیست.", L"بارکد:  " + code, L"می‌خواهید آن را اضافه کنید؟" },
                L"بله، اضافه کن", L"خیر") == 1) {
            int id = 0;
            if (productDialog(g_top, 0, true, code, L"", &id) && id) addProduct(id);
        }
        scan.focus();
    }
    void command(int id, int code, HWND) override {
        if (id == 100 && code == EN_CHANGE) {
            KillTimer(h, 1);
            if (GetWindowTextLengthW(scan.edit) == 0) hideSug();
            else SetTimer(h, 1, 160, 0);
        } else if (id == 101) { commit(); scan.focus(); }
        else if (id == 102) clearAll();
        else if (id == 105) toCredit();
    }
    LRESULT proc(UINT m, WPARAM w, LPARAM l) override {
        switch (m) {
        case WM_TIMER:
            if (w == 1) { KillTimer(h, 1); updateSug(); }
            else if (w == 2) setToast(L"", L"", false);
            return 0;
        case WM_MOUSEWHEEL:
            return SendMessageW(sugOn ? sug.h : list.h, m, w, l);
        case WM_LBUTTONDOWN:
            hideSug();
            scan.focus();
            return 0;
        }
        return Win::proc(m, w, l);
    }
};

// ================================================================ products page
struct ProductsPage : Win {
    Field search;
    HWND bNew = 0;
    ListCtl list;
    std::vector<int> view;
    RECT foot{};

    void build(HWND parent) {
        createWin(parent, WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 10, 10, L"", L"SWin");
        search.create(h, 200, th::fInput, L"جستجوی کالا (نام یا بارکد)…", EM_CODE, true);
        fields.push_back(&search);
        bNew = makeBtn(h, 201, L"+  کالای جدید", BK_PRIMARY, false);
        list.rowH = 46;
        list.cols = { { L"نام کالا", -3, AL_START, CK_TEXT }, { priceTitle(L"قیمت"), 150, AL_CENTER, CK_TEXT },
                      { L"بارکد", -2, AL_CENTER, CK_TEXT }, { L"", 104, AL_CENTER, CK_BTN } };
        list.empty = L"هنوز کالایی ثبت نشده است";
        list.cell = [this](int r, int c) -> ws {
            Product* p = g_store.find(view[r]);
            if (!p) return ws();
            switch (c) {
            case 0: return p->name;
            case 1: return money(p->price);
            case 2:
                if (p->codes.empty()) return L"\x2014";
                if (p->codes.size() == 1) return p->codes[0];
                return num((int)p->codes.size()) + L" بارکد";
            case 3: return L"ویرایش";
            }
            return ws();
        };
        list.style = [this](int r, int c) {
            if (c == 1) return (int)ST_BOLD;
            if (c == 2) {
                Product* p = g_store.find(view[r]);
                return (int)(ST_MUTED | (p && p->codes.size() == 1 ? ST_LTR : 0));
            }
            return 0;
        };
        list.onBtn = [this](int r, int) { edit(r); };
        list.onAct = [this](int r) { edit(r); };
        list.onClick = [this]() { search.focus(); };
        list.create(h, 202);
        search.onKey([this](UINT m, WPARAM w, LPARAM) {
            if (m != WM_KEYDOWN) return false;
            if (w == VK_DOWN) { list.moveSel(1); return true; }
            if (w == VK_UP) { list.moveSel(-1); return true; }
            if (w == VK_ESCAPE) { search.set(L""); return true; }
            if (w == VK_RETURN) { if (!view.empty()) edit(list.sel >= 0 ? list.sel : 0); return true; }
            return false;
        });
    }
    void layout(int W, int H) override {
        int pad = 16;
        MoveWindow(bNew, pad, pad, 190, 54, TRUE);
        search.place(rc(pad + 190 + 12, pad, W - pad, pad + 54));
        list.place(rc(pad, pad + 66, W - pad, H - pad - 30));
        foot = rc(pad, H - pad - 26, W - pad, H - pad);
    }
    void paint(HDC dc, const RECT&) override {
        ws t = num((int)g_store.items.size()) + L" کالا ثبت شده";
        if (view.size() != g_store.items.size()) t += L"  —  " + num((int)view.size()) + L" مورد پیدا شد";
        drawText(dc, t, foot, th::fBase, th::muted, TR);
    }
    void refresh(int keepId = 0) {
        list.cols[1].title = priceTitle(L"قیمت");
        ws q = trim(search.text());
        list.empty = g_store.items.empty() ? L"هنوز کالایی ثبت نشده است" : L"کالایی پیدا نشد";
        view = g_store.search(q);
        int s = -1;
        for (int i = 0; i < (int)view.size(); i++) if (view[i] == keepId) s = i;
        if (s < 0 && !q.empty() && !view.empty()) s = 0;
        list.sel = -1;
        list.setCount((int)view.size());
        if (s < 0) list.top = 0;
        list.select(s);
        list.updateScroll();
        redraw(&foot);
    }
    void edit(int r) {
        if (r < 0 || r >= (int)view.size()) return;
        int id = view[r];
        productDialog(g_top, id, false, L"", L"", nullptr);
        refresh(id);
        search.focus(true);
    }
    void addNew() {
        int id = 0;
        productDialog(g_top, 0, false, L"", L"", &id);
        if (id) search.set(L"");
        refresh(id);
        search.focus();
    }
    void command(int id, int code, HWND) override {
        if (id == 200 && code == EN_CHANGE) refresh();
        else if (id == 201) addNew();
    }
    LRESULT proc(UINT m, WPARAM w, LPARAM l) override {
        if (m == WM_MOUSEWHEEL) return SendMessageW(list.h, m, w, l);
        if (m == WM_LBUTTONDOWN) { search.focus(); return 0; }
        return Win::proc(m, w, l);
    }
};

// ================================================================ report page
struct ReportPage : Win {
    SYSTEMTIME day{};
    Month mon;
    std::vector<int> view;      // indexes into mon.sales, newest first
    ListCtl inv, items;
    HWND bPrev = 0, bNext = 0, bToday = 0, bVoid = 0;
    i64 dayTotal = 0, monTotal = 0;
    RECT dateR{}, cards[3]{}, invTitle{}, itemsTitle{};

    const Sale* current() {
        if (inv.sel < 0 || inv.sel >= (int)view.size()) return nullptr;
        return &mon.sales[view[inv.sel]];
    }
    void build(HWND parent) {
        createWin(parent, WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 10, 10, L"", L"SWin");
        bPrev = makeBtn(h, 300, L"روز قبل", BK_NEUTRAL, false);
        bNext = makeBtn(h, 301, L"روز بعد", BK_NEUTRAL, false);
        bToday = makeBtn(h, 302, L"امروز", BK_NEUTRAL, false);
        bVoid = makeBtn(h, 303, L"حذف این فاکتور", BK_DANGER_GHOST, false);
        for (HWND b : { bPrev, bNext, bToday, bVoid }) btnSetFont(b, th::fBase);
        inv.focusable = true;
        inv.cols = { { L"شماره", 78, AL_CENTER, CK_TEXT }, { L"ساعت", 86, AL_CENTER, CK_TEXT },
                     { L"تعداد", 70, AL_CENTER, CK_TEXT }, { priceTitle(L"مبلغ"), -1, AL_CENTER, CK_TEXT } };
        inv.empty = L"در این روز فروشی ثبت نشده";
        inv.cell = [this](int r, int c) -> ws {
            const Sale& s = mon.sales[view[r]];
            switch (c) {
            case 0: return num(s.id);
            case 1: {
                wchar_t b[16];
                wsprintfW(b, L"%02d:%02d", s.t.wHour, s.t.wMinute);
                return faDigits(b);
            }
            case 2: { int n = 0; for (auto& it : s.items) n += it.qty; return num(n); }
            case 3: return money(s.total);
            }
            return ws();
        };
        inv.style = [](int, int c) { return c == 3 ? (int)ST_BOLD : c == 0 ? (int)ST_MUTED : 0; };
        inv.onSel = [this](int) { selChanged(); };
        inv.create(h, 304);
        items.cols = { { L"نام کالا", -1, AL_START, CK_TEXT }, { L"تعداد", 64, AL_CENTER, CK_TEXT },
                       { L"قیمت", 108, AL_CENTER, CK_TEXT }, { L"جمع", 120, AL_CENTER, CK_TEXT } };
        items.empty = L"یک فاکتور را انتخاب کنید";
        items.cell = [this](int r, int c) -> ws {
            const Sale* s = current();
            if (!s || r >= (int)s->items.size()) return ws();
            const SaleItem& it = s->items[r];
            switch (c) {
            case 0: return it.name;
            case 1: return num(it.qty);
            case 2: return money(it.price);
            case 3: return money(it.price * it.qty);
            }
            return ws();
        };
        items.style = [](int, int c) { return c == 3 ? (int)ST_BOLD : 0; };
        items.onClick = [this]() { SetFocus(inv.h); };
        items.create(h, 305);
        GetLocalTime(&day);
    }
    void layout(int W, int H) override {
        int pad = 16, y = pad, x = W - pad;
        MoveWindow(bPrev, x - 110, y, 110, 46, TRUE);
        x -= 110;
        dateR = rc(x - 300, y, x, y + 46);
        x -= 300;
        MoveWindow(bNext, x - 110, y, 110, 46, TRUE);
        x -= 110 + 12;
        MoveWindow(bToday, x - 90, y, 90, 46, TRUE);
        y += 46 + 12;
        int cw = (W - 2 * pad - 24) / 3;
        for (int i = 0; i < 3; i++) {
            int right = W - pad - i * (cw + 12);
            cards[i] = rc(right - cw, y, right, y + 92);
        }
        y += 92 + 12;
        int invW = (W - 2 * pad - 12) * 42 / 100;
        bool compact = invW < 400;
        inv.cols[0].w = compact ? 58 : 78;
        inv.cols[1].w = compact ? 66 : 86;
        inv.cols[2].w = compact ? 52 : 70;
        items.cols[2].w = compact ? 0 : 108;
        invTitle = rc(W - pad - invW, y, W - pad, y + 28);
        itemsTitle = rc(pad, y, W - pad - invW - 12, y + 28);
        y += 32;
        inv.place(rc(invTitle.left, y, invTitle.right, H - pad));
        items.place(rc(itemsTitle.left, y, itemsTitle.right, H - pad - 44 - 12));
        MoveWindow(bVoid, pad, H - pad - 44, 170, 44, TRUE);
    }
    void paint(HDC dc, const RECT&) override {
        SYSTEMTIME now;
        GetLocalTime(&now);
        ws d = jalaliLong(day);
        if (sameDay(day, now)) d += L" (امروز)";
        drawText(dc, d, dateR, th::fMedB, th::text, TC);
        JDate j = jalaliOf(day);
        ws labels[3] = { priceTitle(L"فروش این روز"), L"تعداد فاکتورهای این روز", priceTitle((L"فروش ماه " + jalaliMonthName(j.m)).c_str()) };
        ws values[3] = { money(dayTotal), num((int)view.size()), money(monTotal) };
        for (int i = 0; i < 3; i++) {
            roundRect(dc, cards[i], 10, th::card, th::lineD);
            RECT c = cards[i];
            drawText(dc, labels[i], rc(c.left + 16, c.top + 10, c.right - 16, c.top + 38), th::fBase, th::muted, TR);
            drawText(dc, values[i], rc(c.left + 16, c.top + 38, c.right - 16, c.bottom - 8), th::fLarge, i == 0 ? th::green : th::text, TR);
        }
        drawText(dc, L"فاکتورهای این روز", invTitle, th::fBaseB, th::text, TR);
        const Sale* s = current();
        drawText(dc, s ? L"کالاهای فاکتور شماره " + num(s->id) : L"کالاهای فاکتور", itemsTitle, th::fBaseB, th::text, TR);
    }
    void selChanged() {
        const Sale* s = current();
        items.top = 0;
        items.sel = -1;
        items.setCount(s ? (int)s->items.size() : 0);
        EnableWindow(bVoid, s != nullptr);
        redraw();
    }
    void reload() {
        inv.cols[3].title = priceTitle(L"مبلغ");
        JDate j = jalaliOf(day);
        g_store.loadMonth(j.y, j.m, mon);
        view.clear();
        dayTotal = monTotal = 0;
        for (int i = (int)mon.sales.size() - 1; i >= 0; i--) {
            const Sale& s = mon.sales[i];
            if (s.voided) continue;
            monTotal += s.total;
            if (sameDay(s.t, day)) { view.push_back(i); dayTotal += s.total; }
        }
        inv.top = 0;
        inv.sel = -1;
        inv.setCount((int)view.size());
        inv.select(view.empty() ? -1 : 0);
        SYSTEMTIME now;
        GetLocalTime(&now);
        EnableWindow(bNext, !sameDay(day, now));
        EnableWindow(bToday, !sameDay(day, now));
        selChanged();
    }
    void command(int id, int, HWND) override {
        SYSTEMTIME now;
        GetLocalTime(&now);
        if (id == 300) { day = addDays(day, -1); reload(); }
        else if (id == 301) { if (!sameDay(day, now)) { day = addDays(day, 1); reload(); } }
        else if (id == 302) { day = now; reload(); }
        else if (id == 303) {
            const Sale* s = current();
            if (s && ask(g_top, L"حذف فاکتور", { L"فاکتور شماره " + num(s->id) + L" به مبلغ " + money(s->total) + L" " + unitName() + L" حذف شود؟",
                                                   L"این کار برگشت ندارد." }, L"بله، حذف کن", L"خیر", true, false) == 1) {
                g_store.voidSale(mon.jy, mon.jm, s->id);
                reload();
            }
        }
        SetFocus(inv.h);
    }
    LRESULT proc(UINT m, WPARAM w, LPARAM l) override {
        if (m == WM_MOUSEWHEEL) {
            POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            RECT r;
            GetWindowRect(items.h, &r);
            return SendMessageW(PtInRect(&r, p) ? items.h : inv.h, m, w, l);
        }
        if (m == WM_LBUTTONDOWN) { SetFocus(inv.h); return 0; }
        return Win::proc(m, w, l);
    }
};


// ================================================================ pay-later (nesiye) dialogs
// Choose whose account a pay-later purchase goes on: pick from the list or type a new name.
struct PersonPickDlg : Dialog {
    Field name;
    ListCtl list;
    std::vector<int> view;
    ws info;
    int picked = 0;
    HWND bNew = 0;
    void refresh() {
        view = g_store.searchDebtors(name.text());
        list.top = 0;
        list.setCount((int)view.size());
        list.select(view.empty() ? -1 : 0);
        ws t = trim(name.text());
        EnableWindow(bNew, !t.empty() && !g_store.debtorByName(t));
    }
    void build() override {
        name.create(h, 1, th::fInput, L"نام شخص را بنویسید…", EM_TEXT, true);
        fields.push_back(&name);
        int y = titleH + 14 + 30;
        name.place(rc(pad, y, dw - pad, y + 50));
        y += 50 + 10;
        list.cols = { { L"نام", -1, AL_START, CK_TEXT }, { priceTitle(L"بدهی فعلی"), 160, AL_CENTER, CK_TEXT } };
        list.empty = g_store.debtors.empty() ? L"هنوز کسی ثبت نشده — نام را بالا بنویسید" : L"این نام در لیست نیست — «شخص جدید» را بزنید";
        list.cell = [this](int r, int c) {
            Debtor* d = g_store.debtor(view[r]);
            if (!d) return ws();
            return c == 0 ? d->name : money(d->balance());
        };
        list.onAct = [this](int r) { choose(r); };
        list.onClick = [this]() { SetFocus(name.edit); };
        list.create(h, 2);
        int by = dh - pad - 46;
        list.place(rc(pad, y, dw - pad, by - 14));
        HWND ok = makeBtn(h, 10, L"انتخاب", BK_PRIMARY, true, th::card);
        bNew = makeBtn(h, 12, L"+ شخص جدید", BK_NEUTRAL, true, th::card);
        HWND no = makeBtn(h, 11, L"انصراف", BK_NEUTRAL, true, th::card);
        MoveWindow(ok, pad, by, 130, 46, TRUE);
        MoveWindow(bNew, pad + 142, by, 150, 46, TRUE);
        MoveWindow(no, pad + 304, by, 100, 46, TRUE);
        name.onKey([this](UINT m, WPARAM w, LPARAM) {
            if (m != WM_KEYDOWN) return false;
            if (w == VK_DOWN) { list.moveSel(1); return true; }
            if (w == VK_UP) { list.moveSel(-1); return true; }
            return false;
        });
        refresh();
        name.focus();
    }
    void body(HDC dc, const RECT& r) override {
        drawText(dc, info, rc(pad, titleH + 10, r.right - pad, titleH + 40), th::fBase, th::muted, TR);
    }
    void choose(int r) {
        if (r < 0 || r >= (int)view.size()) return;
        picked = view[r];
        end(1);
    }
    void createNew() {
        ws t = trim(name.text());
        if (t.empty()) return;
        Debtor* d = g_store.debtorByName(t);
        picked = d ? d->id : g_store.addDebtor(t);
        end(1);
    }
    void command(int id, int code, HWND) override {
        if (id == 1 && code == EN_CHANGE) refresh();
        else if (id == 10) { if (list.sel >= 0) choose(list.sel); else createNew(); }
        else if (id == 12) createNew();
        else if (id == 11) end(0);
    }
    void onEnter(HWND) override {
        ws scanned;
        if (name.takeScan(scanned)) { MessageBeep(MB_ICONEXCLAMATION); return; }   // a barcode is not a name
        if (list.sel >= 0) choose(list.sel); else createNew();
    }
};

// One line of text (used for a new person's name).
struct NameDlg : Dialog {
    Field f;
    ws label, value, err;
    void build() override {
        f.create(h, 1, th::fInput, L"", EM_TEXT, true);
        fields.push_back(&f);
        f.place(rc(pad, titleH + 46, dw - pad, titleH + 46 + 50));
        HWND ok = makeBtn(h, 10, L"ذخیره", BK_GREEN, true, th::card);
        HWND no = makeBtn(h, 11, L"انصراف", BK_NEUTRAL, true, th::card);
        int by = dh - pad - 46;
        MoveWindow(ok, pad, by, 150, 46, TRUE);
        MoveWindow(no, pad + 162, by, 110, 46, TRUE);
        f.focus();
    }
    void body(HDC dc, const RECT& r) override {
        drawText(dc, label, rc(pad, titleH + 14, r.right - pad, titleH + 40), th::fBaseB, th::text, TR);
        if (!err.empty()) drawText(dc, err, rc(pad, titleH + 100, r.right - pad, titleH + 128), th::fBase, th::red, TR);
    }
    void accept() {
        ws scanned;
        if (f.takeScan(scanned)) { MessageBeep(MB_ICONEXCLAMATION); return; }
        ws t = trim(f.text());
        if (t.empty()) { err = L"نام را بنویسید"; redraw(); return; }
        if (g_store.debtorByName(t)) { err = L"شخصی با این نام قبلاً ثبت شده است"; redraw(); return; }
        value = t;
        end(1);
    }
    void command(int id, int, HWND) override {
        if (id == 10) accept();
        else if (id == 11) end(0);
    }
    void onEnter(HWND) override { accept(); }
};

// Something a person took (free text: it does not have to be in the product list).
struct DebtItemDlg : Dialog {
    Field fName, fPrice, fQty;
    ws person, err, outName;
    i64 outPrice = 0;
    int outQty = 1;
    void build() override {
        fName.create(h, 1, th::fInput, L"مثلاً: نان، یا بارکد کالا را اسکن کنید", EM_TEXT, true);
        fPrice.create(h, 2, th::fInput, L"قیمت هر عدد", EM_MONEY, false);
        fQty.create(h, 3, th::fInput, L"", EM_INT, false);
        fields.push_back(&fName);
        fields.push_back(&fPrice);
        fields.push_back(&fQty);
        int y = titleH + 16;
        fName.place(rc(pad, y + 26, dw - pad, y + 26 + 50));
        y += 26 + 50 + 12;
        fPrice.place(rc(pad + 132, y + 26, dw - pad, y + 26 + 50));
        fQty.place(rc(pad, y + 26, pad + 120, y + 26 + 50));
        fQty.set(num(1));
        HWND ok = makeBtn(h, 10, L"افزودن به حساب", BK_GREEN, true, th::card);
        HWND no = makeBtn(h, 11, L"انصراف", BK_NEUTRAL, true, th::card);
        int by = dh - pad - 48;
        MoveWindow(ok, pad, by, 190, 48, TRUE);
        MoveWindow(no, pad + 202, by, 110, 48, TRUE);
        fName.focus();
    }
    void body(HDC dc, const RECT& r) override {
        int y = titleH + 16, x1 = r.right - pad;
        drawText(dc, L"چه چیزی برد؟", rc(pad, y, x1, y + 24), th::fBaseB, th::text, TR);
        y += 26 + 50 + 12;
        drawText(dc, priceTitle(L"قیمت هر عدد"), rc(pad + 132, y, x1, y + 24), th::fBaseB, th::text, TR);
        drawText(dc, L"تعداد", rc(pad, y, pad + 120, y + 24), th::fBaseB, th::text, TR);
        y += 26 + 50;
        if (!err.empty()) drawText(dc, err, rc(pad, y + 4, x1, y + 32), th::fBase, th::red, TR);
    }
    void setErr(const ws& e) { err = e; redraw(); }
    void fillFrom(Product* p) {
        fName.set(p->name);
        fPrice.set(money(p->price));
        setErr(L"");
        fQty.focus(true);
    }
    void save() {
        ws name = trim(fName.text());
        if (name.empty()) { setErr(L"بنویسید چه چیزی برده است"); fName.focus(); return; }
        i64 price = parseNum(fPrice.text());
        if (price <= 0) { setErr(L"قیمت را وارد کنید"); fPrice.focus(); return; }
        int q = (int)parseNum(fQty.text());
        outName = name;
        outPrice = price;
        outQty = q < 1 ? 1 : q;
        end(1);
    }
    void command(int id, int, HWND) override {
        if (id == 10) save();
        else if (id == 11) end(0);
    }
    void onEnter(HWND f) override {
        // a scanned barcode anywhere in this form looks the product up
        Field* fld = f == fName.edit ? &fName : f == fPrice.edit ? &fPrice : f == fQty.edit ? &fQty : nullptr;
        ws scanned;
        if (fld && fld->takeScan(scanned)) {
            Product* p = g_store.findCode(scanned);
            if (p) fillFrom(p);
            else { MessageBeep(MB_ICONEXCLAMATION); setErr(L"این بارکد در لیست کالاها نیست؛ نام و قیمت را بنویسید"); }
            return;
        }
        if (f == fName.edit) {
            if (parseNum(fPrice.text()) == 0) {      // typed the exact name of a known product: bring its price
                ws n = normName(fName.text());
                for (auto& p : g_store.items) if (p.norm == n) { fPrice.set(money(p.price)); break; }
            }
            fPrice.focus(true);
        } else save();
    }
};

struct PaymentDlg : Dialog {
    Field f;
    i64 balance = 0, value = 0;
    ws person, err;
    void build() override {
        f.create(h, 1, th::fBig, L"", EM_MONEY, false);
        fields.push_back(&f);
        f.place(rc(pad, titleH + 82, dw - pad, titleH + 82 + 56));
        if (balance > 0) f.set(money(balance));
        HWND ok = makeBtn(h, 10, L"ثبت پرداخت", BK_GREEN, true, th::card);
        HWND no = makeBtn(h, 11, L"انصراف", BK_NEUTRAL, true, th::card);
        int by = dh - pad - 48;
        MoveWindow(ok, pad, by, 170, 48, TRUE);
        MoveWindow(no, pad + 182, by, 110, 48, TRUE);
        f.focus(true);
    }
    void body(HDC dc, const RECT& r) override {
        int x1 = r.right - pad;
        drawText(dc, L"بدهی فعلی " + quoted(person) + L":  " + money(balance) + L" " + unitName(), rc(pad, titleH + 14, x1, titleH + 42), th::fMed, th::muted, TR);
        drawText(dc, priceTitle(L"چقدر پرداخت کرد؟"), rc(pad, titleH + 50, x1, titleH + 76), th::fBaseB, th::text, TR);
        if (!err.empty()) drawText(dc, err, rc(pad, titleH + 142, x1, titleH + 170), th::fBase, th::red, TR);
    }
    void accept() {
        ws scanned;
        if (f.takeScan(scanned)) { MessageBeep(MB_ICONEXCLAMATION); f.focus(true); return; }
        i64 v = parseNum(f.text());
        if (v <= 0) { err = L"مبلغ را وارد کنید"; redraw(); f.focus(); return; }
        value = v;
        end(1);
    }
    void command(int id, int, HWND) override {
        if (id == 10) accept();
        else if (id == 11) end(0);
    }
    void onEnter(HWND) override { accept(); }
};

// Waits for one key press (choosing a shortcut key in settings).
struct KeyDlg : Dialog {
    ws what, err;
    int other = 0, value = 0;
    void build() override {
        HWND no = makeBtn(h, 11, L"انصراف", BK_NEUTRAL, true, th::card);
        MoveWindow(no, pad, dh - pad - 46, 120, 46, TRUE);
        SetFocus(no);
    }
    void body(HDC dc, const RECT& r) override {
        int x1 = r.right - pad, y = titleH + 16;
        drawText(dc, what, rc(pad, y, x1, y + 30), th::fMedB, th::text, TR);
        drawText(dc, L"کلید جدید را روی صفحه‌کلید فشار دهید", rc(pad, y + 34, x1, y + 64), th::fMed, th::primary, TR);
        drawText(dc, L"کلیدهای قابل انتخاب:", rc(pad, y + 74, x1, y + 100), th::fBase, th::muted, TR);
        drawText(dc, L"F8  F9  F10  F11  F12  Delete  Insert  Home  End  Page Up  Page Down", rc(pad, y + 100, x1, y + 126), th::fBase, th::muted,
                 DT_RIGHT | DT_END_ELLIPSIS);
        if (!err.empty()) drawText(dc, err, rc(pad, y + 132, x1, y + 160), th::fBase, th::red, TR);
    }
    void command(int id, int, HWND) override { if (id == 11) end(0); }
    bool preKey(MSG& m) override {
        int k = (int)m.wParam;
        if (k == VK_ESCAPE) return false;
        if (k == VK_SHIFT || k == VK_CONTROL || k == VK_MENU) return true;
        if (!keyAllowed(k)) err = L"این کلید قابل انتخاب نیست";
        else if (k == other) err = L"این کلید برای کار دیگری انتخاب شده است";
        else { value = k; end(1); return true; }
        MessageBeep(MB_ICONEXCLAMATION);
        redraw();
        return true;
    }
    LRESULT proc(UINT m, WPARAM w, LPARAM l) override {
        if (m == WM_SYSKEYDOWN && w == VK_F10) {     // F10 arrives as a system key
            MSG k = {};
            k.wParam = w;
            preKey(k);
            return 0;
        }
        return Dialog::proc(m, w, l);
    }
};

void SalePage::toCredit() {
    if (lines.empty()) return;
    i64 t = total();
    PersonPickDlg d;
    d.title = L"ثبت نسیه";
    d.info = L"جمع این خرید " + money(t) + L" " + unitName() + L" است. به حساب چه کسی نوشته شود؟";
    d.dw = 540;
    d.dh = 540;
    if (d.run(g_top) == 1 && d.picked) {
        std::vector<SaleItem> items;
        for (auto& l : lines) items.push_back({ l.pid, l.name, l.price, l.qty });
        Debtor* p = g_store.debtor(d.picked);
        if (p && g_store.addDebts(d.picked, items)) {
            ws who = p->name;
            lines.clear();
            list.sel = -1;
            update();
            clearScan();
            setToast(L"به حساب نسیه‌ی " + quoted(who) + L" نوشته شد", money(t) + L" " + unitName(), false);
        } else {
            setToast(L"ثبت نشد!", L"فایل اطلاعات قابل نوشتن نیست", true);
            MessageBeep(MB_ICONHAND);
        }
    }
    scan.focus();
}

// ================================================================ pay-later (nesiye) page
struct CreditPage : Win {
    Field search;
    HWND bNew = 0, bAdd = 0, bPay = 0, bDel = 0;
    ListCtl people, ledger;
    std::vector<int> view;
    int curId = 0;
    bool compact = false;
    RECT head{}, foot{};

    Debtor* cur() { return g_store.debtor(curId); }
    void build(HWND parent) {
        createWin(parent, WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 10, 10, L"", L"SWin");
        search.create(h, 400, th::fInput, L"جستجوی نام شخص…", EM_TEXT, true);
        fields.push_back(&search);
        bNew = makeBtn(h, 401, L"+  شخص جدید", BK_PRIMARY, false);
        bAdd = makeBtn(h, 402, L"+  افزودن کالا", BK_PRIMARY, false);
        bPay = makeBtn(h, 403, L"ثبت پرداخت", BK_GREEN, false);
        bDel = makeBtn(h, 404, L"حذف شخص", BK_DANGER_GHOST, false);
        btnSetFont(bDel, th::fBase);
        people.rowH = 46;
        people.cols = { { L"نام", -1, AL_START, CK_TEXT }, { L"", 132, AL_CENTER, CK_TEXT } };
        people.empty = L"هنوز کسی ثبت نشده است";
        people.cell = [this](int r, int c) -> ws {
            Debtor* d = g_store.debtor(view[r]);
            if (!d) return ws();
            if (c == 0) return d->name;
            i64 b = d->balance();
            return b == 0 ? ws(L"تسویه") : money(b < 0 ? -b : b);
        };
        people.style = [this](int r, int c) {
            if (c != 1) return 0;
            Debtor* d = g_store.debtor(view[r]);
            i64 b = d ? d->balance() : 0;
            return (int)(b > 0 ? (ST_RED | ST_BOLD) : ST_GREEN);
        };
        people.onSel = [this](int r) {
            curId = r >= 0 && r < (int)view.size() ? view[r] : 0;
            personChanged();
        };
        people.onClick = [this]() { search.focus(); };
        people.create(h, 405);
        ledger.rowH = 44;
        ledger.cols = { { L"تاریخ", 196, AL_START, CK_TEXT }, { L"چه چیزی", -1, AL_START, CK_TEXT },
                        { L"تعداد", 56, AL_CENTER, CK_TEXT }, { L"قیمت", 100, AL_CENTER, CK_TEXT },
                        { L"جمع", 112, AL_CENTER, CK_TEXT }, { L"حذف", 46, AL_CENTER, CK_BTN } };
        ledger.cell = [this](int r, int c) -> ws {
            const DebtEntry* e = entryAt(r);
            if (!e) return ws();
            switch (c) {
            case 0: return compact ? jalaliShort(e->t) : jalaliShort(e->t) + L"   " + clock(e->t);
            case 1: return e->payment ? (e->name.empty() ? ws(L"پرداخت کرد") : e->name) : e->name;
            case 2: return e->payment ? ws() : num(e->qty);
            case 3: return e->payment ? ws() : money(e->price);
            case 4: return money(e->amount());
            case 5: return L"\x00D7";
            }
            return ws();
        };
        ledger.style = [this](int r, int c) {
            const DebtEntry* e = entryAt(r);
            bool pay = e && e->payment;
            if (c == 0) return (int)ST_MUTED;
            if (c == 1) return pay ? (int)(ST_GREEN | ST_BOLD) : 0;
            if (c == 4) return (int)(ST_BOLD | (pay ? ST_GREEN : 0));
            if (c == 5) return (int)ST_DANGER;
            return 0;
        };
        ledger.onBtn = [this](int r, int) { removeEntry(r); };
        ledger.onClick = [this]() { search.focus(); };
        ledger.create(h, 406);
        search.onKey([this](UINT m, WPARAM w, LPARAM) {
            if (m != WM_KEYDOWN) return false;
            if (w == VK_DOWN) { people.moveSel(1); return true; }
            if (w == VK_UP) { people.moveSel(-1); return true; }
            if (w == VK_ESCAPE) { search.set(L""); return true; }
            return false;
        });
    }
    const DebtEntry* entryAt(int r) {     // newest first
        Debtor* d = cur();
        if (!d) return nullptr;
        int i = (int)d->entries.size() - 1 - r;
        return i >= 0 && i < (int)d->entries.size() ? &d->entries[i] : nullptr;
    }
    void layout(int W, int H) override {
        int pad = 16;
        int pw = W * 32 / 100;
        if (pw < 250) pw = 250;
        if (pw > 420) pw = 420;
        int rx0 = W - pad - pw, rx1 = W - pad;
        search.place(rc(rx0, pad, rx1, pad + 54));
        MoveWindow(bNew, rx0, pad + 64, pw, 46, TRUE);
        people.cols[1].w = pw < 320 ? 118 : 132;
        people.place(rc(rx0, pad + 120, rx1, H - pad - 30));
        foot = rc(rx0, H - pad - 26, rx1, H - pad);
        int lx0 = pad, lx1 = rx0 - 12;
        head = rc(lx0, pad, lx1, pad + 94);
        int by = pad + 94 + 10, x = lx1;
        MoveWindow(bAdd, x - 176, by, 176, 46, TRUE);
        x -= 176 + 10;
        MoveWindow(bPay, x - 150, by, 150, 46, TRUE);
        MoveWindow(bDel, lx0, by, 116, 46, TRUE);
        compact = lx1 - lx0 < 700;
        ledger.cols[0].w = compact ? 132 : 196;
        ledger.cols[3].w = compact ? 0 : 100;
        ledger.place(rc(lx0, by + 56, lx1, H - pad));
        ledger.updateScroll();
    }
    void paint(HDC dc, const RECT&) override {
        roundRect(dc, head, 10, th::card, th::lineD);
        Debtor* d = cur();
        int x0 = head.left + 20, x1 = head.right - 20;
        if (!d) {
            drawText(dc, L"یک نفر را از لیست انتخاب کنید، یا «شخص جدید» را بزنید", rc(x0, head.top, x1, head.bottom), th::fMed, th::faint, TC);
        } else {
            int mid = head.left + (head.right - head.left) * 45 / 100;
            drawText(dc, d->name, rc(mid, head.top + 12, x1, head.top + 52), th::fBig, th::text, TR);
            drawText(dc, num((int)d->entries.size()) + L" مورد ثبت شده", rc(mid, head.top + 52, x1, head.top + 80), th::fBase, th::muted, TR);
            i64 b = d->balance();
            ws label = b > 0 ? priceTitle(L"بدهی") : b < 0 ? priceTitle(L"بیشتر پرداخت کرده") : L"بدهی ندارد";
            drawText(dc, label, rc(x0, head.top + 10, mid, head.top + 36), th::fBase, th::muted, TL);
            drawText(dc, b == 0 ? ws(L"تسویه") : money(b < 0 ? -b : b), rc(x0, head.top + 34, mid, head.bottom - 8), th::fLarge, b > 0 ? th::red : th::green, TL);
        }
        drawText(dc, L"جمع کل طلب:  " + money(g_store.totalDebt()) + L" " + unitName(), foot, th::fBase, th::muted, TR);
    }
    void personChanged() {
        Debtor* d = cur();
        ledger.empty = d ? L"هنوز چیزی برای این شخص ثبت نشده" : L"";
        ledger.top = 0;
        ledger.sel = -1;
        ledger.setCount(d ? (int)d->entries.size() : 0);
        EnableWindow(bAdd, d != nullptr);
        EnableWindow(bPay, d != nullptr);
        EnableWindow(bDel, d != nullptr);
        redraw();
    }
    void refresh(int selectId = -1) {
        if (selectId >= 0) curId = selectId;
        people.cols[1].title = priceTitle(L"بدهی");
        people.empty = g_store.debtors.empty() ? L"هنوز کسی ثبت نشده است" : L"کسی با این نام پیدا نشد";
        view = g_store.searchDebtors(search.text());
        int s = -1;
        for (int i = 0; i < (int)view.size(); i++) if (view[i] == curId) s = i;
        if (s < 0 && !view.empty()) s = 0;
        curId = s >= 0 ? view[s] : 0;
        people.sel = -1;
        people.setCount((int)view.size());
        people.select(s);
        people.updateScroll();
        personChanged();
    }
    void newPerson() {
        NameDlg d;
        d.title = L"شخص جدید";
        d.label = L"نام شخص";
        d.dw = 440;
        d.dh = Dialog::titleH + 136 + 46 + Dialog::pad;
        if (d.run(g_top) == 1) {
            int id = g_store.addDebtor(d.value);
            search.set(L"");
            refresh(id);
        }
        search.focus();
    }
    void addItem() {
        Debtor* p = cur();
        if (!p) return;
        DebtItemDlg d;
        d.title = L"نسیه برای " + quoted(p->name);
        d.dw = 500;
        d.dh = Dialog::titleH + 16 + 88 + 76 + 34 + 48 + Dialog::pad;
        if (d.run(g_top) == 1) {
            g_store.addDebts(curId, { { 0, d.outName, d.outPrice, d.outQty } });
            refresh();
        }
        search.focus();
    }
    void addPayment() {
        Debtor* p = cur();
        if (!p) return;
        PaymentDlg d;
        d.title = L"ثبت پرداخت";
        d.person = p->name;
        d.balance = p->balance();
        d.dw = 460;
        d.dh = Dialog::titleH + 176 + 48 + Dialog::pad;
        if (d.run(g_top) == 1) {
            g_store.addPayment(curId, d.value);
            refresh();
        }
        search.focus();
    }
    void removeEntry(int r) {
        const DebtEntry* e = entryAt(r);
        if (!e) return;
        int eid = e->id;
        ws what = e->payment ? L"پرداخت " + money(e->price) + L" " + unitName() : quoted(e->name);
        if (ask(g_top, L"حذف از حساب", { what + L" از این حساب حذف شود؟", L"این کار برگشت ندارد." }, L"بله، حذف کن", L"خیر", true, false) == 1) {
            g_store.removeEntry(curId, eid);
            refresh();
        }
        search.focus();
    }
    void removePerson() {
        Debtor* p = cur();
        if (!p) return;
        i64 b = p->balance();
        std::vector<ws> lines = { quoted(p->name) + L" و همه‌ی حسابش حذف شود؟" };
        if (b > 0) lines.push_back(L"هنوز " + money(b) + L" " + unitName() + L" بدهکار است!");
        lines.push_back(L"این کار برگشت ندارد.");
        if (ask(g_top, L"حذف شخص", lines, L"بله، حذف کن", L"خیر", true, false) == 1) {
            g_store.removeDebtor(curId);
            refresh(0);
        }
        search.focus();
    }
    void command(int id, int code, HWND) override {
        if (id == 400 && code == EN_CHANGE) refresh();
        else if (id == 401) newPerson();
        else if (id == 402) addItem();
        else if (id == 403) addPayment();
        else if (id == 404) removePerson();
    }
    LRESULT proc(UINT m, WPARAM w, LPARAM l) override {
        if (m == WM_MOUSEWHEEL) {
            POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            RECT r;
            GetWindowRect(people.h, &r);
            return SendMessageW(PtInRect(&r, p) ? people.h : ledger.h, m, w, l);
        }
        if (m == WM_LBUTTONDOWN) { search.focus(); return 0; }
        return Win::proc(m, w, l);
    }
};

// ================================================================ settings page
// reads a Prince backup in the background, with a progress bar
struct PrinceReadDlg : Dialog {
    volatile LONG pct = 0, finished = 0;
    ws path;
    PrinceData* data = nullptr;
    HANDLE worker = 0;
    static DWORD WINAPI work(LPVOID p) {
        PrinceReadDlg* d = (PrinceReadDlg*)p;
        readPrince(d->path, *d->data, &d->pct);
        InterlockedExchange(&d->finished, 1);
        return 0;
    }
    void build() override {
        SetTimer(h, 1, 150, 0);
        worker = CreateThread(0, 0, work, this, 0, 0);
        if (!worker) work(this);
    }
    void body(HDC dc, const RECT& r) override {
        int x1 = r.right - pad, y = titleH + 18;
        drawText(dc, L"فایل پشتیبان پرنس در حال خواندن است…", rc(pad, y, x1, y + 30), th::fMed, th::text, TR);
        drawText(dc, L"چند لحظه صبر کنید؛ فایل‌های بزرگ ممکن است یکی دو دقیقه طول بکشند.", rc(pad, y + 34, x1, y + 60), th::fBase, th::muted, TR);
        RECT bar = rc(pad, y + 78, x1, y + 96);
        roundRect(dc, bar, 8, th::line, th::line);
        int w = (int)((bar.right - bar.left) * pct / 100);
        if (w > 16) roundRect(dc, rc(bar.right - w, bar.top, bar.right, bar.bottom), 8, th::primary, th::primary);
        drawText(dc, num(pct) + L"٪", rc(pad, y + 102, x1, y + 128), th::fBase, th::muted, TC);
    }
    void onCancel() override {}
    LRESULT proc(UINT m, WPARAM w, LPARAM l) override {
        if (m == WM_TIMER) {
            if (finished) {
                KillTimer(h, 1);
                if (worker) { WaitForSingleObject(worker, INFINITE); CloseHandle(worker); worker = 0; }
                end(1);
            } else redraw();
            return 0;
        }
        return Dialog::proc(m, w, l);
    }
};

struct SettingsPage : Win {
    HWND bToman = 0, bRial = 0, bKeyDel = 0, bKeyClear = 0, bBackup = 0, bRestore = 0, bPrince = 0;
    RECT cards[3]{};
    ws msg;
    bool msgErr = false;
    std::function<void()> onRestored;

    void build(HWND parent) {
        createWin(parent, WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 10, 10, L"", L"SWin");
        bToman = makeBtn(h, 500, L"تومان", BK_TOGGLE, false, th::card);
        bRial = makeBtn(h, 501, L"ریال", BK_TOGGLE, false, th::card);
        bKeyDel = makeBtn(h, 502, L"", BK_NEUTRAL, false, th::card);
        bKeyClear = makeBtn(h, 503, L"", BK_NEUTRAL, false, th::card);
        bBackup = makeBtn(h, 504, L"گرفتن پشتیبان", BK_PRIMARY, false, th::card);
        bRestore = makeBtn(h, 505, L"بازگردانی از پشتیبان", BK_NEUTRAL, false, th::card);
        btnSetFont(bRestore, th::fBaseB);
        bPrince = makeBtn(h, 506, L"وارد کردن از پرنس", BK_NEUTRAL, false, th::card);
        btnSetFont(bPrince, th::fBaseB);
        refresh();
    }
    void refresh() {
        btnSetSel(bToman, !g_cfg.rial);
        btnSetSel(bRial, g_cfg.rial);
        btnSetText(bKeyDel, keyName(g_cfg.keyDel));
        btnSetText(bKeyClear, keyName(g_cfg.keyClear));
        redraw();
    }
    void layout(int W, int H) override {
        int pad = 16, w = W - 2 * pad;
        if (w > 860) w = 860;
        int x1 = W - pad, x0 = x1 - w, y = pad;
        cards[0] = rc(x0, y, x1, y + 104);
        MoveWindow(bRial, x0 + 20, y + 30, 120, 46, TRUE);
        MoveWindow(bToman, x0 + 20 + 130, y + 30, 120, 46, TRUE);
        y += 104 + 12;
        cards[1] = rc(x0, y, x1, y + 160);
        MoveWindow(bKeyDel, x0 + 20, y + 50, 150, 44, TRUE);
        MoveWindow(bKeyClear, x0 + 20, y + 102, 150, 44, TRUE);
        y += 160 + 12;
        cards[2] = rc(x0, y, x1, y + 196);
        MoveWindow(bBackup, x1 - 20 - 190, y + 104, 190, 48, TRUE);
        MoveWindow(bRestore, x1 - 20 - 190 - 12 - 210, y + 104, 210, 48, TRUE);
        MoveWindow(bPrince, x1 - 20 - 190 - 12 - 210 - 12 - 200, y + 104, 200, 48, TRUE);
    }
    void paint(HDC dc, const RECT&) override {
        for (auto& c : cards) roundRect(dc, c, 10, th::card, th::lineD);
        RECT c = cards[0];
        int x1 = c.right - 20, x0 = c.left + 20;
        drawText(dc, L"واحد پول", rc(x0 + 280, c.top + 14, x1, c.top + 46), th::fMedB, th::text, TR);
        drawText(dc, L"فقط نام واحد عوض می‌شود؛ قیمت‌های ثبت‌شده تغییر نمی‌کنند.", rc(x0 + 280, c.top + 50, x1, c.top + 80), th::fBase, th::muted, TR);
        c = cards[1];
        drawText(dc, L"کلیدهای میانبر صفحه‌ی فروش", rc(x0, c.top + 12, x1, c.top + 44), th::fMedB, th::text, TR);
        drawText(dc, L"حذف ردیف انتخاب‌شده", rc(x0 + 170, c.top + 50, x1, c.top + 94), th::fMed, th::text, TR);
        drawText(dc, L"پاک کردن کل لیست فروش", rc(x0 + 170, c.top + 102, x1, c.top + 146), th::fMed, th::text, TR);
        drawText(dc, L"برای تغییر، روی کلید بزنید", rc(x0, c.top + 12, x0 + 260, c.top + 44), th::fSmall, th::faint, TL);
        c = cards[2];
        drawText(dc, L"پشتیبان‌گیری و انتقال به کامپیوتر دیگر", rc(x0, c.top + 12, x1, c.top + 44), th::fMedB, th::text, TR);
        drawText(dc, L"«گرفتن پشتیبان» همه‌ی اطلاعات (کالاها، فروش‌ها، نسیه‌ها) را در یک فایل ذخیره می‌کند.", rc(x0, c.top + 46, x1, c.top + 72), th::fBase, th::muted, TR);
        drawText(dc, L"آن فایل را با فلش به کامپیوتر دیگر ببرید و آن‌جا «بازگردانی از پشتیبان» را بزنید.", rc(x0, c.top + 70, x1, c.top + 96), th::fBase, th::muted, TR);
        if (!msg.empty()) drawText(dc, msg, rc(x0, c.top + 158, x1, c.top + 188), th::fBaseB, msgErr ? th::red : th::greenD, TR);
        drawText(dc, L"ساخته‌شده توسط کسری", rc(x0, c.bottom + 14, x1, c.bottom + 44), th::fBase, th::faint, TC);
    }
    void setMsg(const ws& m, bool isErr) { msg = m; msgErr = isErr; redraw(); }
    void changeKey(bool clearKey) {
        KeyDlg d;
        d.title = L"تغییر کلید";
        d.what = clearKey ? L"کلیدِ «پاک کردن کل لیست فروش»" : L"کلیدِ «حذف ردیف انتخاب‌شده»";
        d.other = clearKey ? g_cfg.keyDel : g_cfg.keyClear;
        d.dw = 560;
        d.dh = Dialog::titleH + 16 + 164 + 46 + Dialog::pad;
        if (d.run(g_top) == 1) {
            (clearKey ? g_cfg.keyClear : g_cfg.keyDel) = d.value;
            g_store.saveSettings();
            refresh();
        }
    }
    bool pickFile(bool save, wchar_t* file) {
        OPENFILENAMEW o = {};
        o.lStructSize = sizeof o;
        o.hwndOwner = g_top;
        o.lpstrFilter = L"Sandogh backup (*.sbk)\0*.sbk\0";
        o.lpstrFile = file;
        o.nMaxFile = MAX_PATH;
        o.lpstrDefExt = L"sbk";
        o.lpstrTitle = save ? L"فایل پشتیبان کجا ذخیره شود؟" : L"فایل پشتیبان را انتخاب کنید";
        o.Flags = OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
        return (save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o)) != 0;
    }
    void doBackup() {
        SYSTEMTIME st;
        GetLocalTime(&st);
        JDate j = jalaliOf(st);
        wchar_t file[MAX_PATH];
        wsprintfW(file, L"Sandogh-poshtiban-%04d-%02d-%02d.sbk", j.y, j.m, j.d);
        if (!pickFile(true, file)) return;
        if (g_store.backupTo(file)) setMsg(L"پشتیبان ذخیره شد:  " + ws(file), false);
        else setMsg(L"پشتیبان ذخیره نشد! جای دیگری را انتخاب کنید.", true);
    }
    void doRestore() {
        wchar_t file[MAX_PATH] = L"";
        if (!pickFile(false, file)) return;
        if (ask(g_top, L"بازگردانی از پشتیبان", { L"همه‌ی اطلاعات فعلی این کامپیوتر کنار گذاشته می‌شود", L"و اطلاعات فایل پشتیبان جای آن می‌آید. ادامه می‌دهید؟" },
                L"بله، بازگردانی کن", L"خیر", true, false) != 1) return;
        if (g_store.restoreFrom(file)) {
            if (onRestored) onRestored();
            refresh();
            setMsg(L"اطلاعات از فایل پشتیبان بازگردانی شد.", false);
        } else {
            setMsg(L"این فایل، پشتیبانِ این برنامه نیست یا خراب است. چیزی تغییر نکرد.", true);
            MessageBeep(MB_ICONHAND);
        }
    }
    void doPrince() {
        wchar_t file[MAX_PATH] = L"";
        OPENFILENAMEW o = {};
        o.lStructSize = sizeof o;
        o.hwndOwner = g_top;
        o.lpstrFilter = L"Prince backup (*.zip, *.bak)\0*.zip;*.bak\0All files (*.*)\0*.*\0";
        o.lpstrFile = file;
        o.nMaxFile = MAX_PATH;
        o.lpstrTitle = L"فایل پشتیبان پرنس را انتخاب کنید";
        o.Flags = OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;
        if (!GetOpenFileNameW(&o)) return;
        PrinceData data;
        PrinceReadDlg rd;
        rd.title = L"وارد کردن از پرنس";
        rd.path = file;
        rd.data = &data;
        rd.dw = 600;
        rd.dh = Dialog::titleH + 18 + 132 + Dialog::pad;
        rd.run(g_top);
        if (!data.error.empty()) {
            setMsg(data.error, true);
            info(g_top, L"وارد کردن از پرنس", { L"فایل خوانده نشد:", data.error });
            return;
        }
        i64 debt = 0;
        for (auto& p : data.people) debt += p.balance;
        if (!g_cfg.rial) debt = (debt + 5) / 10;
        std::vector<ws> lines = {
            L"در این فایل " + num((i64)data.products.size()) + L" کالا و " + num(data.barcodes) + L" بارکد هست،",
            L"و " + num((i64)data.people.size()) + L" حساب نسیه با جمع طلب " + money(debt) + L" " + unitName() + L".",
            g_cfg.rial ? ws(L"قیمت‌ها همان ریالِ پرنس می‌ماند.") : ws(L"قیمت‌های پرنس ریال است و به تومان تبدیل می‌شود."),
            L"کالایی که بارکدش این‌جا هست، نام و قیمتش به‌روز می‌شود.",
            L"نسیه‌هایی که خودتان این‌جا ثبت کرده‌اید، سر جایش می‌ماند.",
            L"وارد شود؟" };
        if (ask(g_top, L"وارد کردن از پرنس", lines, L"بله، وارد کن", L"خیر", false, true) != 1) return;
        SetCursor(LoadCursor(0, IDC_WAIT));
        ImportStats st;
        bool ok = g_store.importPrince(data, !g_cfg.rial, st);
        if (onRestored) onRestored();
        refresh();
        if (!ok) { setMsg(L"در ذخیره‌ی اطلاعات مشکلی پیش آمد! پوشه‌ی data قابل نوشتن نیست.", true); return; }
        setMsg(L"از پرنس وارد شد:  " + num(st.added) + L" کالای جدید،  " + num(st.updated) + L" کالا به‌روز شد،  " + num(st.people) + L" حساب نسیه.", false);
    }
    void command(int id, int, HWND) override {
        if (id == 506) { doPrince(); return; }
        if (id == 500 || id == 501) {
            g_cfg.rial = id == 501;
            g_store.saveSettings();
            refresh();
        } else if (id == 502) changeKey(false);
        else if (id == 503) changeKey(true);
        else if (id == 504) doBackup();
        else if (id == 505) doRestore();
    }
};

// ================================================================ main window
struct MainWin : Win {
    static const int headH = 68;
    static const int NP = 5;
    HWND nav[NP] = {};
    SalePage sale;
    ProductsPage prods;
    ReportPage rep;
    CreditPage credit;
    SettingsPage settings;
    int page = 0;
    RECT clockR{};

    HWND pageWnd(int i) { return i == 0 ? sale.h : i == 1 ? prods.h : i == 2 ? rep.h : i == 3 ? credit.h : settings.h; }
    void build() {
        bgc = th::bg;
        createWin(0, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 0, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 720, APP_TITLE, L"SWin");
        g_top = h;
        const wchar_t* names[NP] = { L"فروش", L"کالاها", L"گزارش", L"نسیه", L"تنظیمات" };
        for (int i = 0; i < NP; i++) nav[i] = makeBtn(h, 10 + i, names[i], BK_NAV, false, th::card);
        sale.build(h);
        prods.build(h);
        rep.build(h);
        credit.build(h);
        settings.build(h);
        settings.onRestored = [this]() { sale.syncWithStore(); };
        SetTimer(h, 1, 10000, 0);
        show(0);
    }
    void layout(int W, int H) override {
        const wchar_t* keys[NP] = { L"F1", L"F2", L"F3", L"F4", L"F6" };
        int x = W - 16 - 150, bw = W >= 1000 ? 124 : 100;
        for (int i = 0; i < NP; i++) {
            MoveWindow(nav[i], x - bw, 11, bw, 46, TRUE);
            btnSetHint(nav[i], bw >= 120 ? keys[i] : L"");
            x -= bw + 6;
        }
        clockR = rc(16, 0, x - 8 > 16 ? x - 8 : 16, headH);
        for (int i = 0; i < NP; i++) MoveWindow(pageWnd(i), 0, headH, W, H - headH > 0 ? H - headH : 0, TRUE);
    }
    void paint(HDC dc, const RECT& r) override {
        fillRect(dc, rc(0, 0, r.right, headH), th::card);
        fillRect(dc, rc(0, headH - 1, r.right, headH), th::lineD);
        // logo: a little barcode
        RECT lg = rc(r.right - 16 - 40, 14, r.right - 16, 54);
        roundRect(dc, lg, 9, th::primary, th::primary);
        int bars[] = { 3, 1, 2, 1, 3, 2, 1 };
        int bx = lg.left + 9;
        for (int i = 0; i < 7; i++) {
            if (i % 2 == 0) fillRect(dc, rc(bx, lg.top + 11, bx + bars[i], lg.bottom - 11), RGB(255, 255, 255));
            bx += bars[i] + 1;
        }
        drawText(dc, L"صندوق", rc(r.right - 16 - 150, 0, r.right - 16 - 50, headH), th::fBig, th::text, TR);
        SYSTEMTIME now;
        GetLocalTime(&now);
        if (clockR.right - clockR.left > 260)
            drawText(dc, jalaliLong(now) + L"   |   " + clock(now), clockR, th::fBase, th::muted, TL);
    }
    void show(int i) {
        page = i;
        for (int k = 0; k < NP; k++) {
            btnSetSel(nav[k], k == i);
            ShowWindow(pageWnd(k), k == i ? SW_SHOW : SW_HIDE);
        }
        if (i == 0) sale.syncWithStore();
        else if (i == 1) prods.refresh();
        else if (i == 2) { GetLocalTime(&rep.day); rep.reload(); }
        else if (i == 3) credit.refresh();
        else { settings.msg.clear(); settings.refresh(); }
        focusPage();
    }
    void focusPage() {
        if (page == 0) sale.scan.focus();
        else if (page == 1) prods.search.focus();
        else if (page == 2) SetFocus(rep.inv.h);
        else if (page == 3) credit.search.focus();
    }
    void command(int id, int, HWND) override {
        if (id >= 10 && id < 10 + NP) show(id - 10);
    }
    bool preKey(MSG& m) {
        if (m.message == WM_SYSKEYDOWN && m.wParam == VK_F10 && page == 0 &&
            (g_cfg.keyClear == VK_F10 || g_cfg.keyDel == VK_F10)) {      // F10 arrives as a system key
            if (g_cfg.keyClear == VK_F10) sale.clearAll();
            else if (sale.list.sel >= 0) sale.removeLine(sale.list.sel);
            return true;
        }
        if (m.message != WM_KEYDOWN) return false;
        int k = (int)m.wParam;
        switch (k) {
        case VK_F1: show(0); return true;
        case VK_F2: show(1); return true;
        case VK_F3: show(2); return true;
        case VK_F4: show(3); return true;
        case VK_F6: show(4); return true;
        case VK_F5: if (page == 0) sale.commit(); return true;
        case VK_F7: if (page == 0) sale.toCredit(); return true;
        }
        if (page == 0 && (k == g_cfg.keyClear || k == g_cfg.keyDel)) {
            // Delete / Home / End / Insert keep their normal job while something is typed in the scan box
            if (keyIsEditing(k) && GetWindowTextLengthW(sale.scan.edit) != 0) return false;
            if (k == g_cfg.keyClear) sale.clearAll();
            else if (sale.list.sel >= 0) sale.removeLine(sale.list.sel);
            return true;
        }
        return false;
    }
    LRESULT proc(UINT m, WPARAM w, LPARAM l) override {
        switch (m) {
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mm = (MINMAXINFO*)l;
            mm->ptMinTrackSize.x = 800;
            mm->ptMinTrackSize.y = 560;
            return 0;
        }
        case WM_SETFOCUS:
            focusPage();
            return 0;
        case WM_TIMER:
            if (w == 1) redraw(&clockR);
            return 0;
        case WM_CLOSE:
            if (!sale.lines.empty() &&
                ask(h, L"خروج از برنامه", { L"لیست فروش هنوز ثبت نشده است.", L"از برنامه خارج می‌شوید؟" }, L"بله، خارج شو", L"خیر", true, false) != 1)
                return 0;
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
        return Win::proc(m, w, l);
    }
};

// ================================================================ self test (run with --selftest)
static int selfTest() {
    std::string out;
    int fails = 0;
    auto check = [&](bool ok, const char* what) {
        out += std::string(ok ? "PASS " : "FAIL ") + what + "\r\n";
        if (!ok) fails++;
    };
    JDate j = toJalali(2026, 12, 4);
    check(j.y == 1405 && j.m == 9 && j.d == 13, "jalali 2026-12-04 = 1405/09/13");
    j = toJalali(2025, 3, 21);
    check(j.y == 1404 && j.m == 1 && j.d == 1, "jalali 2025-03-21 = 1404/01/01");
    j = toJalali(2025, 3, 20);
    check(j.y == 1403 && j.m == 12 && j.d == 30, "jalali 2025-03-20 = 1403/12/30 (leap)");
    int gy, gm, gd;
    toGregorian(1405, 9, 13, gy, gm, gd);
    check(gy == 2026 && gm == 12 && gd == 4, "gregorian roundtrip");
    SYSTEMTIME st = {};
    st.wYear = 2026; st.wMonth = 12; st.wDay = 4;
    check(jalaliLong(st) == L"جمعه ۱۳ آذر ۱۴۰۵", "long date text");
    check(money(1250000) == L"۱,۲۵۰,۰۰۰", "money format");
    check(money(0) == L"۰" && money(999) == L"۹۹۹", "money small");
    check(parseNum(L"۱,۲۵۰,۰۰۰") == 1250000 && parseNum(L"۱\x066C۲۵۰") == 1250, "parse money");
    check(canonCode(L" ۶۲۶۰۰۰۱۲۳۴۵۶۷\r") == L"6260001234567", "barcode typed with Persian keyboard");
    check(canonCode(L"٦٢٦") == L"626", "barcode arabic digits");
    check(normName(L"شير  كاكائو") == normName(L"شیر کاکائو"), "arabic/persian letters equal");
    check(normName(L"می‌خواهم") == normName(L"میخواهم"), "zwnj ignored");
    check(sortKey(normName(L"پنیر")) < sortKey(normName(L"تخم مرغ")), "persian order: pe before te");
    check(sortKey(normName(L"گوجه")) < sortKey(normName(L"لیمو")), "persian order: gaf before lam");

    Store s;
    s.dir = g_store.dir;
    DeleteFileW((s.dir + L"kala.txt").c_str());
    DeleteFileW(s.monthPath(1405, 9).c_str());
    DeleteFileW(s.monthPath(1405, 10).c_str());
    int a = s.add(L"شیر طعم‌دار", 25000, { L"6260001111111" });
    int b = s.add(L"پنیر", 98000, {});
    check(a == 1 && b == 2, "ids");
    check(s.addCode(a, L"۶۲۶۰۰۰۲۲۲۲۲۲۲"), "second barcode on same product");
    check(s.findCode(L"6260001111111") && s.findCode(L"6260002222222") && s.findCode(L"6260002222222")->id == a, "both barcodes find the product");
    check(!s.findCode(L"999"), "unknown barcode");
    check(s.search(L"شير").size() == 1 && s.search(L"").size() == 2, "search");
    check(s.search(L"")[0] == b, "sorted by persian name");
    Store s2;
    s2.dir = s.dir;
    s2.loadProducts();
    check(s2.items.size() == 2 && s2.find(a) && s2.find(a)->codes.size() == 2 && s2.find(a)->price == 25000 && s2.find(a)->name == L"شیر طعم‌دار", "reload products from disk");
    check(s2.nextPid == 3, "next id after reload");
    s2.update(b, L"پنیر لیقوان", 120000, { L"abc-123" });
    s2.remove(a);
    Store s3;
    s3.dir = s.dir;
    s3.loadProducts();
    check(s3.items.size() == 1 && s3.findCode(L"abc-123") && !s3.findCode(L"6260001111111") && s3.find(b)->price == 120000, "update + remove persisted");

    SYSTEMTIME t1 = {};
    t1.wYear = 2026; t1.wMonth = 12; t1.wDay = 4; t1.wHour = 10; t1.wMinute = 5;
    std::vector<SaleItem> its = { { 1, L"شیر طعم‌دار", 25000, 3 }, { 2, L"پنیر", 98000, 1 } };
    int id1 = s.addSale(its, 173000, &t1);
    int id2 = s.addSale(its, 173000, &t1);
    SYSTEMTIME t2 = t1;
    t2.wDay = 25;   // 4 Dey: next Jalali month
    int id3 = s.addSale(its, 173000, &t2);
    check(id1 == 1 && id2 == 2 && id3 == 1, "invoice numbers restart each month");
    check(s.voidSale(1405, 9, id1), "void sale");
    Month m;
    check(s.loadMonth(1405, 9, m) && m.sales.size() == 2 && m.sales[0].voided && !m.sales[1].voided, "reload month + void flag");
    check(m.sales[1].items.size() == 2 && m.sales[1].items[0].qty == 3 && m.sales[1].items[0].name == L"شیر طعم‌دار" && m.sales[1].total == 173000 && m.sales[1].t.wHour == 10, "sale lines persisted");
    check(m.nextId == 3, "next invoice id");
    check(s.loadMonth(1405, 10, m) && m.sales.size() == 1, "second month file");
    DeleteFileW((s.dir + L"kala.txt").c_str());
    DeleteFileW(s.monthPath(1405, 9).c_str());
    DeleteFileW(s.monthPath(1405, 10).c_str());

    // pay-later accounts
    DeleteFileW((s.dir + L"nesiye.txt").c_str());
    DeleteFileW((s.dir + L"tanzimat.txt").c_str());
    Store c;
    c.dir = s.dir;
    int ali = c.addDebtor(L"علی رضایی"), sara = c.addDebtor(L"سارا");
    SYSTEMTIME d1 = t1, d2 = t1;
    d2.wDay = 5;
    check(c.addDebts(ali, { { 1, L"شیر", 25000, 2 }, { 0, L"نان بربری", 15000, 3 } }, &d1), "add pay-later items");
    check(c.addDebts(ali, { { 0, L"پنیر", 98000, 1 } }, &d2), "same person, another day");
    check(c.debtor(ali)->balance() == 193000 && c.debtor(sara)->balance() == 0, "balance");
    check(c.addPayment(ali, 100000, &d2) && c.debtor(ali)->balance() == 93000, "payment lowers the debt");
    check(c.totalDebt() == 93000, "total debt");
    Store c2;
    c2.dir = s.dir;
    c2.loadDebts();
    Debtor* a2 = c2.debtor(ali);
    check(c2.debtors.size() == 2 && a2 && a2->entries.size() == 4 && a2->balance() == 93000, "reload accounts from disk");
    check(a2 && a2->entries[1].name == L"نان بربری" && a2->entries[1].qty == 3 && a2->entries[1].t.wDay == 4 && a2->entries[2].t.wDay == 5 && a2->entries[3].payment, "each entry keeps its own date");
    check(c2.debtorByName(L"علي رضايي") == a2, "find person by name (arabic letters)");
    check(c2.searchDebtors(L"")[0] == sara && c2.searchDebtors(L"رضا").size() == 1, "search / sort people");
    check(c2.removeEntry(ali, a2->entries[0].id) && c2.debtor(ali)->balance() == 43000, "remove one entry");
    check(c2.nextEntry == 5 && c2.nextDebtor == 3, "next ids");

    // settings
    g_cfg = Settings();
    g_cfg.rial = true;
    g_cfg.keyDel = VK_F9;
    g_cfg.keyClear = VK_F12;
    c.saveSettings();
    g_cfg = Settings();
    check(unitName() == L"تومان" && g_cfg.keyClear == VK_F8 && g_cfg.keyDel == VK_DELETE, "default settings");
    c.loadSettings();
    check(g_cfg.rial && unitName() == L"ریال" && g_cfg.keyDel == VK_F9 && g_cfg.keyClear == VK_F12, "settings saved and loaded");
    check(keyName(VK_F12) == L"F12" && keyName(VK_DELETE) == L"Delete" && !keyAllowed(VK_RETURN) && !keyAllowed('A') && !keyAllowed(VK_F5), "key rules");

    // backup -> wipe -> restore (moving to another computer)
    Store b1;
    b1.dir = s.dir;
    b1.add(L"چای", 250000, { L"111222333" });
    b1.loadDebts();
    b1.addSale(its, 173000, &t1);
    ws bak = s.dir + L"test-backup.sbk";
    check(b1.backupTo(bak), "write backup file");
    DeleteFileW((s.dir + L"kala.txt").c_str());
    DeleteFileW((s.dir + L"nesiye.txt").c_str());
    DeleteFileW((s.dir + L"tanzimat.txt").c_str());
    DeleteFileW(s.monthPath(1405, 9).c_str());
    Store b2;
    b2.dir = s.dir;
    b2.reloadAll();
    check(b2.items.empty() && b2.debtors.empty() && !g_cfg.rial, "wiped");
    check(b2.restoreFrom(bak), "restore backup");
    Month rm;
    check(b2.items.size() == 1 && b2.findCode(L"111222333") && b2.debtors.size() == 2 && b2.debtor(ali)->balance() == 43000 && g_cfg.rial &&
          b2.loadMonth(1405, 9, rm) && rm.sales.size() == 1 && rm.sales[0].total == 173000, "everything is back after restore");
    writeFileAtomic(s.dir + L"bad.sbk", "this is not a backup");
    check(!b2.restoreFrom(s.dir + L"bad.sbk") && b2.items.size() == 1, "a wrong file is refused and nothing changes");
    writeFileAtomic(s.dir + L"bad.sbk", std::string("SANDOGH-BACKUP\t1\r\nFILE\t..\\evil.txt\t3\r\nabc\r\n"));
    check(!b2.restoreFrom(s.dir + L"bad.sbk"), "backup with a strange file name is refused");
    for (const wchar_t* f : { L"kala.txt", L"nesiye.txt", L"tanzimat.txt", L"test-backup.sbk", L"bad.sbk" }) DeleteFileW((s.dir + f).c_str());
    DeleteFileW(s.monthPath(1405, 9).c_str());
    g_cfg = Settings();

    // import from Prince (data as the Prince reader hands it over, in rial)
    {
        for (const wchar_t* f : { L"kala.txt", L"nesiye.txt" }) DeleteFileW((s.dir + f).c_str());
        Store p;
        p.dir = s.dir;
        p.reloadAll();
        int mine = p.add(L"شیر قدیمی", 20000, { L"6260001000011" });
        int sara = p.addDebtor(L"سارا");
        p.addDebts(sara, { { 0, L"نان", 5000, 2 } });
        PrinceData pd;
        PrinceProduct a; a.name = L"شیر کاکائو"; a.price = 285000; a.codes = { L"6260001000011", L"6260001000028" };
        PrinceProduct b; b.name = L"پفک"; b.price = 110005; b.codes = { L"6260009000009" };
        PrinceProduct c; c.name = L"نان لواش"; c.price = 8000;
        pd.products = { a, b, c };
        PrincePerson ps; ps.name = L"سارا";
        PrinceLine l1; l1.t = t1; l1.name = L"پفک"; l1.price = 110005; l1.qty = 2;
        PrinceLine l2; l2.t = t2; l2.payment = true; l2.name = L"تسویه"; l2.price = 100000;
        ps.lines = { l1, l2 };
        ps.balance = 120010;
        pd.people = { ps };
        ImportStats st;
        check(p.importPrince(pd, true, st) && st.added == 2 && st.updated == 1 && st.people == 1, "prince import: counts");
        Product* m = p.find(mine);
        check(m && m->name == L"شیر کاکائو" && m->price == 28500 && m->codes.size() == 2 && p.findCode(L"6260001000028") == m, "prince import: same barcode updates the product, rial -> toman");
        check(p.findCode(L"6260009000009") && p.findCode(L"6260009000009")->price == 11001, "prince import: new product");
        Debtor* d = p.debtorByName(L"سارا");
        check(d && d->balance() == 10000 + 12001, "prince import: account keeps own entries and adds Prince's (exact total)");
        check(p.importPrince(pd, true, st) && p.items.size() == 3 && p.debtorByName(L"سارا")->balance() == 22001, "prince import twice: nothing doubles");
        Store q;
        q.dir = s.dir;
        q.reloadAll();
        Debtor* qd = q.debtorByName(L"سارا");
        int fromPrince = 0;
        bool named = false;
        for (auto& e : qd->entries) { fromPrince += e.prince; if (e.payment && e.name == L"تسویه") named = true; }
        check(qd->balance() == 22001 && fromPrince >= 2 && named, "prince entries saved and loaded");
        PrinceData bad;
        check(!readPrince(s.dir + L"nesiye.txt", bad, nullptr) && !bad.error.empty(), "a file that is not a Prince backup is refused");
        for (const wchar_t* f : { L"kala.txt", L"nesiye.txt" }) DeleteFileW((s.dir + f).c_str());
        WIN32_FIND_DATAW fd;
        HANDLE fh = FindFirstFileW((s.dir + L"backup\\ghabl-az-prince-*").c_str(), &fd);
        if (fh != INVALID_HANDLE_VALUE) { do DeleteFileW((s.dir + L"backup\\" + fd.cFileName).c_str()); while (FindNextFileW(fh, &fd)); FindClose(fh); }
    }

    out += fails ? "RESULT: FAILED\r\n" : "RESULT: OK\r\n";
    writeFileAtomic(g_store.dir + L"selftest.txt", out);
    return fails ? 1 : 0;
}

// ================================================================ entry
static MainWin g_main;

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR cmd, int) {
    HANDLE mx = CreateMutexW(0, TRUE, L"SandoghShopAppMutex");
    bool test = cmd && (wcsstr(cmd, L"--selftest") || wcsstr(cmd, L"--prince "));
    if (!test && mx && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(L"SWin", APP_TITLE);
        if (other) {
            if (IsIconic(other)) ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
        }
        return 0;
    }
    if (!g_store.init()) {
        MessageBoxW(0, L"پوشه‌ی اطلاعات برنامه قابل ساختن نیست.\nبرنامه را در پوشه‌ای مثل Desktop یا Documents قرار دهید.", APP_TITLE,
                    MB_OK | MB_ICONERROR | MB_RTLREADING | MB_RIGHT);
        return 1;
    }
    if (cmd && wcsstr(cmd, L"--selftest")) return selfTest();
    if (const wchar_t* pt = cmd ? wcsstr(cmd, L"--prince ") : nullptr) {    // developer check: read a Prince backup and import it
        ws path = trim(ws(pt + 9));
        if (!path.empty() && path[0] == L'"') path = path.substr(1, path.find(L'"', 1) - 1);
        PrinceData d;
        DWORD t0 = GetTickCount();
        bool ok = readPrince(path, d, nullptr);
        DWORD t1 = GetTickCount();
        ws o = L"ok " + std::to_wstring(ok) + L" err " + d.error + L" ms " + std::to_wstring(t1 - t0) + L"\r\n";
        o += L"products " + std::to_wstring(d.products.size()) + L" barcodes " + std::to_wstring(d.barcodes) + L" people " + std::to_wstring(d.people.size()) + L"\r\n";
        for (size_t i = 0; i < d.products.size() && i < 5; i++) o += L"P " + d.products[i].name + L" " + std::to_wstring(d.products[i].price) + L" " + (d.products[i].codes.empty() ? ws() : d.products[i].codes[0]) + L"\r\n";
        for (auto& p : d.people) {
            o += L"N " + p.name + L"\t" + std::to_wstring(p.balance) + L"\t" + std::to_wstring(p.lines.size()) + L"\r\n";
            for (size_t i = 0; i < p.lines.size() && i < 3; i++)
                o += L"   " + jalaliShort(p.lines[i].t) + L" " + (p.lines[i].payment ? L"-" : L"+") + p.lines[i].name + L" " + std::to_wstring(p.lines[i].qty) + L" x " + std::to_wstring(p.lines[i].price) + L"\r\n";
        }
        if (ok) {
            ImportStats st;
            bool ok2 = g_store.importPrince(d, !g_cfg.rial, st);
            o += L"import " + std::to_wstring(ok2) + L" added " + std::to_wstring(st.added) + L" updated " + std::to_wstring(st.updated) + L" people " + std::to_wstring(st.people) + L" lines " + std::to_wstring(st.lines) + L" debt " + std::to_wstring(st.debt) + L" total " + std::to_wstring(g_store.totalDebt()) + L"\r\n";
        }
        writeFileAtomic(g_store.dir + L"prince-test.txt", toUtf8(o));
        return ok ? 0 : 1;
    }
    initUi();
    g_main.build();
    ShowWindow(g_main.h, SW_SHOWMAXIMIZED);
    UpdateWindow(g_main.h);
    MSG m;
    while (GetMessageW(&m, 0, 0, 0) > 0) {
        if (g_main.preKey(m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
