// Sandogh - a simple Persian point-of-sale for small shops (barcode scanner friendly).
#include "ui.h"
#include <windowsx.h>
#include <algorithm>

static HWND g_top = 0;
static const wchar_t* APP_TITLE = L"صندوق فروشگاه";
static const ws TOMAN = L"تومان";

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
        list.cols = { { L"نام کالا", -1, AL_START, CK_TEXT }, { L"قیمت (تومان)", 140, AL_CENTER, CK_TEXT } };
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
        fPrice.create(h, 2, th::fInput, L"قیمت به تومان", EM_MONEY, false);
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
        drawText(dc, L"قیمت (تومان)", rc(x0, yPrice, x1, yPrice + 24), th::fBaseB, th::text, TR);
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
    HWND bCommit = 0, bClear = 0;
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
            return c == 0 ? p->name : money(p->price) + L" " + TOMAN;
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
        by -= 44 + 12;
        MoveWindow(bCommit, bx0, by - 72, bx1 - bx0, 72, TRUE);
        commitTop = by - 72;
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
        drawText(dc, TOMAN, rc(x0, y, x1, y + 26), th::fBase, th::muted, TC);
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
        redraw(&panel);
    }
    void syncWithStore() {   // prices / names may have been edited on the products page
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
        setToast(L"فروش ثبت شد", L"فاکتور " + num(id) + L"  —  " + money(t) + L" " + TOMAN, false);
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
        case VK_DELETE:
            if (GetWindowTextLengthW(scan.edit) == 0 && list.sel >= 0) { removeLine(list.sel); return true; }
            return false;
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
        list.cols = { { L"نام کالا", -3, AL_START, CK_TEXT }, { L"قیمت (تومان)", 150, AL_CENTER, CK_TEXT },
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
                     { L"تعداد", 70, AL_CENTER, CK_TEXT }, { L"مبلغ (تومان)", -1, AL_CENTER, CK_TEXT } };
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
        ws labels[3] = { L"فروش این روز (تومان)", L"تعداد فاکتورهای این روز", L"فروش ماه " + jalaliMonthName(j.m) + L" (تومان)" };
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
            if (s && ask(g_top, L"حذف فاکتور", { L"فاکتور شماره " + num(s->id) + L" به مبلغ " + money(s->total) + L" " + TOMAN + L" حذف شود؟",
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

// ================================================================ main window
struct MainWin : Win {
    static const int headH = 68;
    HWND nav[3] = {};
    SalePage sale;
    ProductsPage prods;
    ReportPage rep;
    int page = 0;
    RECT clockR{};

    HWND pageWnd(int i) { return i == 0 ? sale.h : i == 1 ? prods.h : rep.h; }
    void build() {
        bgc = th::bg;
        createWin(0, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 0, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 720, APP_TITLE, L"SWin");
        g_top = h;
        const wchar_t* names[3] = { L"فروش", L"کالاها", L"گزارش" };
        const wchar_t* keys[3] = { L"F1", L"F2", L"F3" };
        for (int i = 0; i < 3; i++) {
            nav[i] = makeBtn(h, 10 + i, names[i], BK_NAV, false, th::card);
            btnSetHint(nav[i], keys[i]);
        }
        sale.build(h);
        prods.build(h);
        rep.build(h);
        SetTimer(h, 1, 10000, 0);
        show(0);
    }
    void layout(int W, int H) override {
        int x = W - 16 - 150;
        for (int i = 0; i < 3; i++) {
            MoveWindow(nav[i], x - 132, 11, 132, 46, TRUE);
            x -= 132 + 8;
        }
        clockR = rc(16, 0, x - 8 > 16 ? x - 8 : 16, headH);
        for (int i = 0; i < 3; i++) MoveWindow(pageWnd(i), 0, headH, W, H - headH > 0 ? H - headH : 0, TRUE);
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
        wchar_t t[16];
        wsprintfW(t, L"%02d:%02d", now.wHour, now.wMinute);
        if (clockR.right - clockR.left > 260)
            drawText(dc, jalaliLong(now) + L"   |   " + faDigits(t), clockR, th::fBase, th::muted, TL);
    }
    void show(int i) {
        page = i;
        for (int k = 0; k < 3; k++) {
            btnSetSel(nav[k], k == i);
            ShowWindow(pageWnd(k), k == i ? SW_SHOW : SW_HIDE);
        }
        if (i == 0) sale.syncWithStore();
        else if (i == 1) prods.refresh();
        else { GetLocalTime(&rep.day); rep.reload(); }
        focusPage();
    }
    void focusPage() {
        if (page == 0) sale.scan.focus();
        else if (page == 1) prods.search.focus();
        else SetFocus(rep.inv.h);
    }
    void command(int id, int, HWND) override {
        if (id >= 10 && id <= 12) show(id - 10);
    }
    bool preKey(MSG& m) {
        if (m.message != WM_KEYDOWN) return false;
        switch (m.wParam) {
        case VK_F1: show(0); return true;
        case VK_F2: show(1); return true;
        case VK_F3: show(2); return true;
        case VK_F5: if (page == 0) sale.commit(); return true;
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

    out += fails ? "RESULT: FAILED\r\n" : "RESULT: OK\r\n";
    writeFileAtomic(g_store.dir + L"selftest.txt", out);
    return fails ? 1 : 0;
}

// ================================================================ entry
static MainWin g_main;

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR cmd, int) {
    HANDLE mx = CreateMutexW(0, TRUE, L"SandoghShopAppMutex");
    bool test = cmd && wcsstr(cmd, L"--selftest");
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
    if (test) return selfTest();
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
