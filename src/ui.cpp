#include "ui.h"
#include <algorithm>
#include <windowsx.h>
#include <commctrl.h>
#include <usp10.h>

namespace th { HFONT fSmall, fBase, fBaseB, fMed, fMedB, fInput, fBig, fLarge, fHuge; }
HINSTANCE g_inst;
static wchar_t g_face[LF_FACESIZE] = L"Tahoma";
static HBRUSH g_white;

static LRESULT CALLBACK winProc(HWND, UINT, WPARAM, LPARAM);
static LRESULT CALLBACK btnProc(HWND, UINT, WPARAM, LPARAM);
static LRESULT CALLBACK listProc(HWND, UINT, WPARAM, LPARAM);

static HFONT mkFont(int px, bool bold) {
    LOGFONTW lf = {};
    lf.lfHeight = -px;
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    lf.lfCharSet = ARABIC_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lstrcpynW(lf.lfFaceName, g_face, LF_FACESIZE);
    return CreateFontIndirectW(&lf);
}

void initUi() {
    g_inst = GetModuleHandleW(0);
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    // The Persian UI font is embedded in the exe; fall back to Tahoma if it cannot be loaded.
    int loaded = 0;
    for (int id = 101; id <= 102; id++) {
        HRSRC r = FindResourceW(g_inst, MAKEINTRESOURCEW(id), (LPCWSTR)RT_RCDATA);
        if (!r) continue;
        HGLOBAL g = LoadResource(g_inst, r);
        void* p = g ? LockResource(g) : 0;
        DWORD n = 0;
        if (p && AddFontMemResourceEx(p, SizeofResource(g_inst, r), 0, &n) && n > 0) loaded++;
    }
    if (loaded == 2) lstrcpyW(g_face, L"Vazirmatn UI");

    th::fSmall = mkFont(14, false);
    th::fBase = mkFont(16, false);
    th::fBaseB = mkFont(16, true);
    th::fMed = mkFont(18, false);
    th::fMedB = mkFont(18, true);
    th::fInput = mkFont(21, false);
    th::fBig = mkFont(22, true);
    th::fLarge = mkFont(34, true);
    th::fHuge = mkFont(46, true);
    g_white = CreateSolidBrush(th::card);

    WNDCLASSEXW wc = { sizeof wc };
    wc.hInstance = g_inst;
    wc.hCursor = LoadCursorW(0, (LPCWSTR)IDC_ARROW);
    wc.hIcon = LoadIconW(g_inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, 0);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = winProc;
    wc.lpszClassName = L"SWin";
    RegisterClassExW(&wc);
    wc.style = CS_DBLCLKS | CS_DROPSHADOW;
    wc.lpszClassName = L"SDlg";
    RegisterClassExW(&wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = listProc;
    wc.lpszClassName = L"SList";
    RegisterClassExW(&wc);
    wc.style = 0;
    wc.lpfnWndProc = btnProc;
    wc.hCursor = LoadCursorW(0, (LPCWSTR)IDC_HAND);
    wc.lpszClassName = L"SBtn";
    RegisterClassExW(&wc);
}

// ================================================================ drawing
void fillRect(HDC dc, const RECT& r, COLORREF c) {
    COLORREF old = SetBkColor(dc, c);
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &r, L"", 0, 0);
    SetBkColor(dc, old);
}
void roundRect(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pn = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pn);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius * 2, radius * 2);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pn);
}
// Text goes through Uniscribe so Persian shaping, measuring and right-to-left order always agree.
static bool analyse(HDC dc, const wchar_t* s, int n, bool rtl, SCRIPT_STRING_ANALYSIS* ssa, SIZE* size) {
    *ssa = 0;
    if (n <= 0) return false;
    DWORD fl = SSA_GLYPHS | SSA_FALLBACK | SSA_LINK | (rtl ? SSA_RTL : 0);
    SCRIPT_CONTROL ctl = {};
    SCRIPT_STATE st = {};
    st.uBidiLevel = rtl ? 1 : 0;      // explicit base direction (do not rely on SSA_RTL alone)
    if (FAILED(ScriptStringAnalyse(dc, s, n, n * 3 / 2 + 16, -1, fl, 0, &ctl, &st, 0, 0, 0, ssa)) || !*ssa) return false;
    const SIZE* sz = ScriptString_pSize(*ssa);
    if (!sz) { ScriptStringFree(ssa); return false; }
    *size = *sz;
    return true;
}
void drawText(HDC dc, const ws& s, RECT r, HFONT f, COLORREF c, UINT flags) {
    if (s.empty() || r.right <= r.left) return;
    HGDIOBJ o = SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    bool rtl = (flags & DT_RTLREADING) != 0;
    int avail = r.right - r.left;
    SCRIPT_STRING_ANALYSIS ssa = 0;
    SIZE sz = { 0, 0 };
    ws t = s;
    bool ok = analyse(dc, t.c_str(), (int)t.size(), rtl, &ssa, &sz);
    if (ok && sz.cx > avail && (flags & DT_END_ELLIPSIS) && s.size() > 1) {
        // longest prefix that fits together with an ellipsis
        int lo = 0, hi = (int)s.size() - 1;
        while (lo < hi) {
            int mid = (lo + hi + 1) / 2;
            ws cand = s.substr(0, mid) + L"\x2026";
            SCRIPT_STRING_ANALYSIS a2 = 0;
            SIZE z2 = { 0, 0 };
            bool fits = analyse(dc, cand.c_str(), (int)cand.size(), rtl, &a2, &z2) && z2.cx <= avail;
            if (a2) ScriptStringFree(&a2);
            if (fits) lo = mid; else hi = mid - 1;
        }
        ScriptStringFree(&ssa);
        t = s.substr(0, lo) + L"\x2026";
        ok = analyse(dc, t.c_str(), (int)t.size(), rtl, &ssa, &sz);
    }
    if (ok) {
        int x = (flags & DT_CENTER) ? r.left + (avail - sz.cx) / 2 : (flags & DT_RIGHT) ? r.right - sz.cx : r.left;
        int y = r.top + ((r.bottom - r.top) - sz.cy) / 2;
        ScriptStringOut(ssa, x, y, ETO_CLIPPED, &r, 0, 0, FALSE);
        ScriptStringFree(&ssa);
    } else {
        DrawTextW(dc, s.c_str(), (int)s.size(), &r, flags | DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER);
    }
    SelectObject(dc, o);
}
int textWidth(HDC dc, const ws& s, HFONT f) {
    if (s.empty()) return 0;
    HGDIOBJ o = SelectObject(dc, f);
    SCRIPT_STRING_ANALYSIS ssa = 0;
    SIZE sz = { 0, 0 };
    if (analyse(dc, s.c_str(), (int)s.size(), true, &ssa, &sz)) ScriptStringFree(&ssa);
    else {
        RECT r = { 0, 0, 0, 0 };
        DrawTextW(dc, s.c_str(), (int)s.size(), &r, DT_CALCRECT | DT_NOPREFIX | DT_SINGLELINE | DT_RTLREADING);
        sz.cx = r.right - r.left;
    }
    SelectObject(dc, o);
    return sz.cx;
}
int fontHeight(HFONT f) {
    HDC dc = GetDC(0);
    HGDIOBJ o = SelectObject(dc, f);
    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, o);
    ReleaseDC(0, dc);
    return tm.tmHeight;
}

// Paint through an off-screen bitmap covering just the dirty rectangle (no flicker).
template <class F> static void bufferedPaint(HWND h, F draw) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT cl;
    GetClientRect(h, &cl);
    int w = ps.rcPaint.right - ps.rcPaint.left, hg = ps.rcPaint.bottom - ps.rcPaint.top;
    if (w > 0 && hg > 0) {
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, w, hg);
        HGDIOBJ ob = SelectObject(mem, bmp);
        SetViewportOrgEx(mem, -ps.rcPaint.left, -ps.rcPaint.top, 0);
        draw(mem, cl);
        SetViewportOrgEx(mem, 0, 0, 0);
        BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, w, hg, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
    }
    EndPaint(h, &ps);
}

// ================================================================ button
struct BtnData {
    ws text, hint;
    int kind = BK_NEUTRAL;
    bool hover = false, down = false, sel = false, focusable = false;
    COLORREF bg = th::bg;
    HFONT font = 0;
};
static BtnData* bd(HWND h) { return (BtnData*)GetWindowLongPtrW(h, GWLP_USERDATA); }

static void btnPaint(HWND h, BtnData* d, HDC dc, const RECT& r) {
    fillRect(dc, r, d->bg);
    bool en = IsWindowEnabled(h) != 0, focus = d->focusable && GetFocus() == h;
    COLORREF fill = th::card, border = th::lineD, fg = th::text;
    switch (d->kind) {
    case BK_PRIMARY: fill = d->down ? th::primaryD : d->hover ? RGB(49, 110, 240) : th::primary; border = fill; fg = RGB(255, 255, 255); break;
    case BK_GREEN: fill = d->down ? th::greenD : d->hover ? RGB(26, 176, 82) : th::green; border = fill; fg = RGB(255, 255, 255); break;
    case BK_DANGER: fill = d->down ? th::redD : d->hover ? RGB(230, 56, 56) : th::red; border = fill; fg = RGB(255, 255, 255); break;
    case BK_DANGER_GHOST: fill = d->down || d->hover ? th::redL : th::card; border = RGB(252, 165, 165); fg = th::red; break;
    case BK_NAV:
        if (d->sel) { fill = th::primaryL; border = fill; fg = th::primary; }
        else { fill = d->hover ? th::hover : d->bg; border = fill; fg = th::muted; }
        break;
    case BK_LINK: fill = d->hover ? th::primaryL : d->bg; border = fill; fg = th::primary; break;
    case BK_TOGGLE:
        if (d->sel) { fill = th::primaryL; border = th::primary; fg = th::primary; }
        else { fill = d->hover ? th::hover : th::card; fg = th::muted; }
        break;
    case BK_AMBER: fill = d->down ? th::amberL : d->hover ? RGB(255, 249, 225) : th::card; border = RGB(245, 180, 80); fg = th::amberD; break;
    default: fill = d->down ? th::line : d->hover ? th::hover : th::card; break;
    }
    if (!en) { fill = th::disabledBg; border = fill; fg = th::faint; }
    roundRect(dc, r, 8, fill, border);
    if (focus) {
        RECT in = r;
        InflateRect(&in, -3, -3);
        bool solid = d->kind == BK_PRIMARY || d->kind == BK_GREEN || d->kind == BK_DANGER;
        HPEN pn = CreatePen(PS_DOT, 1, solid ? RGB(255, 255, 255) : th::muted);
        HGDIOBJ op = SelectObject(dc, pn), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        SetBkMode(dc, TRANSPARENT);
        RoundRect(dc, in.left, in.top, in.right, in.bottom, 10, 10);
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(pn);
    }
    HFONT f = d->font ? d->font : (d->kind == BK_NAV && !d->sel ? th::fMed : th::fMedB);
    RECT tr = r;
    if (!d->hint.empty()) {
        RECT hr = r;
        hr.left += 10;
        hr.right = hr.left + 34;
        COLORREF hc = (d->kind == BK_PRIMARY || d->kind == BK_GREEN || d->kind == BK_DANGER) && en ? RGB(220, 240, 228) : th::faint;
        hr.right = hr.left + 70;
        HGDIOBJ o = SelectObject(dc, th::fSmall);
        SetTextColor(dc, hc);
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, d->hint.c_str(), (int)d->hint.size(), &hr, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        SelectObject(dc, o);
    }
    drawText(dc, d->text, tr, f, fg, TC);
}
static void btnClick(HWND h) {
    SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(h), BN_CLICKED), (LPARAM)h);
}
static LRESULT CALLBACK btnProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    BtnData* d = bd(h);
    switch (m) {
    case WM_NCCREATE:
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
        break;
    case WM_NCDESTROY:
        delete d;
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
        if (d) { bufferedPaint(h, [&](HDC dc, const RECT& r) { btnPaint(h, d, dc, r); }); return 0; }
        break;
    case WM_MOUSEMOVE:
        if (d && !d->hover) {
            d->hover = true;
            TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 };
            TrackMouseEvent(&t);
            InvalidateRect(h, 0, FALSE);
        }
        break;
    case WM_MOUSELEAVE:
        if (d) { d->hover = false; InvalidateRect(h, 0, FALSE); }
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (d) {
            d->down = true;
            SetCapture(h);
            if (d->focusable) SetFocus(h);
            InvalidateRect(h, 0, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (d && d->down) {
            d->down = false;
            ReleaseCapture();
            InvalidateRect(h, 0, FALSE);
            POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            RECT r;
            GetClientRect(h, &r);
            if (PtInRect(&r, p)) btnClick(h);
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (d && d->down) { d->down = false; InvalidateRect(h, 0, FALSE); }
        break;
    case WM_KEYDOWN:
        if (w == VK_SPACE) { btnClick(h); return 0; }
        break;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    case WM_ENABLE:
        InvalidateRect(h, 0, FALSE);
        break;
    case WM_GETDLGCODE: return DLGC_BUTTON;
    }
    return DefWindowProcW(h, m, w, l);
}
HWND makeBtn(HWND parent, int id, const ws& text, int kind, bool focusable, COLORREF bg) {
    BtnData* d = new BtnData;
    d->text = text;
    d->kind = kind;
    d->focusable = focusable;
    d->bg = bg;
    return CreateWindowExW(0, L"SBtn", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | (focusable ? WS_TABSTOP : 0),
                           0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g_inst, d);
}
void btnSetSel(HWND b, bool sel) { if (bd(b) && bd(b)->sel != sel) { bd(b)->sel = sel; InvalidateRect(b, 0, FALSE); } }
void btnSetText(HWND b, const ws& t) { if (bd(b) && bd(b)->text != t) { bd(b)->text = t; InvalidateRect(b, 0, FALSE); } }
void btnSetHint(HWND b, const ws& t) { if (bd(b)) { bd(b)->hint = t; InvalidateRect(b, 0, FALSE); } }
void btnSetFont(HWND b, HFONT f) { if (bd(b)) { bd(b)->font = f; InvalidateRect(b, 0, FALSE); } }
bool isBtn(HWND h) {
    wchar_t c[16];
    return h && GetClassNameW(h, c, 16) && lstrcmpW(c, L"SBtn") == 0;
}

// ================================================================ text field
struct EditData {
    WNDPROC old = 0;
    ws ph;
    int mode = EM_TEXT;
    bool persian = false, busy = false, wasEmpty = true;
    KeyFn onKey;
    HKL prev = 0;
    HFONT font = 0;
    // A barcode scanner types a whole code in a few milliseconds, then presses Enter.
    DWORD lastCh = 0;
    int burstN = 0;
    ws burst, burstBefore;
};
static ws windowText(HWND h) {
    int n = GetWindowTextLengthW(h);
    ws s(n + 1, 0);
    n = GetWindowTextW(h, &s[0], n + 1);
    s.resize(n);
    return s;
}
static EditData* ed(HWND h) { return (EditData*)GetPropW(h, L"sd"); }

// Inside a text box the thousands mark is the Arabic one (U+066C); it shapes together with Persian digits.
static ws editMoney(ws s) {
    for (auto& c : s) if (c == L',') c = (wchar_t)0x066C;
    return s;
}
static void reformatNumber(HWND h, EditData* d) {
    if (d->busy) return;
    wchar_t b[64];
    GetWindowTextW(h, b, 64);
    ws cur = b, dg;
    for (wchar_t c : enDigits(cur)) if (c >= L'0' && c <= L'9') dg += c;
    size_t z = 0;
    while (z < dg.size() && dg[z] == L'0') z++;
    dg = dg.substr(z);
    size_t maxLen = d->mode == EM_INT ? 4 : 11;
    if (dg.size() > maxLen) dg.resize(maxLen);
    ws out = dg.empty() ? L"" : (d->mode == EM_INT ? num(parseNum(dg)) : editMoney(money(parseNum(dg))));
    if (out != cur) {
        d->busy = true;
        SetWindowTextW(h, out.c_str());
        SendMessageW(h, EM_SETSEL, out.size(), out.size());
        d->busy = false;
    }
}
static LRESULT CALLBACK editProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    EditData* d = ed(h);
    if (!d) return DefWindowProcW(h, m, w, l);
    bool numeric = d->mode == EM_MONEY || d->mode == EM_INT;
    switch (m) {
    case WM_KEYDOWN:
        if (d->onKey && d->onKey(m, w, l)) return 0;
        break;
    case WM_CHAR:
        if (w == L'\r' || w == L'\n' || w == L'\t' || w == 27) return 0;
        if (w >= 32) {
            DWORD now = GetTickCount();
            if (d->burstN == 0 || now - d->lastCh > 80) {
                d->burstN = 0;
                d->burst.clear();
                d->burstBefore = windowText(h);
            }
            d->burstN++;
            d->burst += (wchar_t)w;
            d->lastCh = now;
        }
        if (d->onKey && d->onKey(m, w, l)) return 0;
        if (numeric && w >= 32) {
            wchar_t c = (wchar_t)w;
            bool digit = (c >= L'0' && c <= L'9') || (c >= 0x06F0 && c <= 0x06F9) || (c >= 0x0660 && c <= 0x0669);
            if (!digit) return 0;
        }
        break;
    case WM_SETFOCUS:
        if (d->persian) {
            HKL list[32];
            int n = GetKeyboardLayoutList(32, list);
            HKL cur = GetKeyboardLayout(0);
            for (int i = 0; i < n; i++) {
                if (LOWORD((UINT_PTR)list[i]) == 0x0429 && list[i] != cur) {
                    d->prev = cur;
                    ActivateKeyboardLayout(list[i], 0);
                    break;
                }
            }
        }
        break;
    case WM_KILLFOCUS:
        if (d->prev) { ActivateKeyboardLayout(d->prev, 0); d->prev = 0; }
        break;
    case WM_PAINT: {
        LRESULT r = CallWindowProcW(d->old, h, m, w, l);
        if (!d->ph.empty() && GetWindowTextLengthW(h) == 0) {
            HDC dc = GetDC(h);
            RECT c;
            GetClientRect(h, &c);
            bool own = GetFocus() == h;
            if (own) HideCaret(h);
            c.right -= 3;
            drawText(dc, d->ph, c, d->font, th::faint, TR);
            if (own) ShowCaret(h);
            ReleaseDC(h, dc);
        }
        return r;
    }
    case WM_NCDESTROY: {
        WNDPROC old = d->old;
        RemovePropW(h, L"sd");
        delete d;
        return CallWindowProcW(old, h, m, w, l);
    }
    }
    LRESULT r = CallWindowProcW(d->old, h, m, w, l);
    if (m == WM_CHAR || m == WM_KEYDOWN || m == WM_PASTE || m == WM_CUT || m == WM_CLEAR || m == WM_SETTEXT) {
        if (numeric && m != WM_SETTEXT) reformatNumber(h, d);
        bool empty = GetWindowTextLengthW(h) == 0;
        if (empty != d->wasEmpty) { d->wasEmpty = empty; InvalidateRect(h, 0, TRUE); }
    }
    return r;
}
void Field::create(HWND parent, int id, HFONT f, const ws& placeholder, int mode, bool persianKeyboard) {
    font = f;
    DWORD ex = WS_EX_RIGHT | ((mode == EM_TEXT || mode == EM_CODE) ? WS_EX_RTLREADING : 0);
    edit = CreateWindowExW(ex, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | ES_AUTOHSCROLL,
                           0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g_inst, 0);
    SendMessageW(edit, WM_SETFONT, (WPARAM)f, 0);
    SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(2, 2));
    SendMessageW(edit, EM_SETLIMITTEXT, mode == EM_CODE ? 200 : 80, 0);
    EditData* d = new EditData;
    d->ph = placeholder;
    d->mode = mode;
    d->persian = persianKeyboard;
    d->font = f;
    SetPropW(edit, L"sd", d);
    d->old = (WNDPROC)SetWindowLongPtrW(edit, GWLP_WNDPROC, (LONG_PTR)editProc);
}
void Field::place(const RECT& fr) {
    frame = fr;
    int th = fontHeight(font) + 2, padX = 14;
    MoveWindow(edit, fr.left + padX, fr.top + ((fr.bottom - fr.top) - th) / 2, (fr.right - fr.left) - 2 * padX, th, TRUE);
}
void Field::onKey(KeyFn fn) { if (ed(edit)) ed(edit)->onKey = fn; }
ws Field::text() const { return windowText(edit); }
bool Field::isScan() const {
    EditData* d = ed(edit);
    return d && d->burstN >= 6 && GetTickCount() - d->lastCh < 250;
}
bool Field::takeScan(ws& code) {
    if (!isScan()) return false;
    EditData* d = ed(edit);
    code = canonCode(d->burst);
    ws before = d->burstBefore;
    d->burstN = 0;
    set(before);
    return true;
}
void Field::set(const ws& text) {
    EditData* d = ed(edit);
    ws s = d && d->mode == EM_MONEY ? editMoney(text) : text;
    SetWindowTextW(edit, s.c_str());
    SendMessageW(edit, EM_SETSEL, s.size(), s.size());
}
void Field::focus(bool selectAll) {
    SetFocus(edit);
    if (selectAll) SendMessageW(edit, EM_SETSEL, 0, -1);
}

// ================================================================ list
void ListCtl::create(HWND parent, int id) {
    if (!font) font = th::fMed;
    if (!fontB) fontB = th::fMedB;
    CreateWindowExW(WS_EX_LEFTSCROLLBAR, L"SList", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | (focusable ? WS_TABSTOP : 0),
                    0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g_inst, this);
    ShowScrollBar(h, SB_VERT, FALSE);
}
void ListCtl::place(const RECT& r) { MoveWindow(h, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE); }
int ListCtl::viewH() {
    RECT c;
    GetClientRect(h, &c);
    int v = c.bottom - (header ? headH : 0);
    return v < 0 ? 0 : v;
}
void ListCtl::calcCols() {
    RECT c;
    GetClientRect(h, &c);
    int fixed = 0, weight = 0;
    for (auto& k : cols) { if (k.w > 0) fixed += k.w; else weight += -k.w; }
    int flex = c.right - 2 - fixed;
    if (flex < 60) flex = 60;
    colX.assign(cols.size(), RECT());
    int x = c.right - 1, used = 0, seen = 0;
    for (size_t i = 0; i < cols.size(); i++) {
        int w = cols[i].w;
        if (w < 0) {
            seen += -w;
            int upto = weight ? flex * seen / weight : 0;
            w = upto - used;
            used = upto;
        }
        colX[i].right = x;
        colX[i].left = x - w;
        x -= w;
    }
}
void ListCtl::updateScroll() {
    static bool busy = false;
    if (busy || !h) return;
    busy = true;
    for (int pass = 0; pass < 2; pass++) {   // showing the bar changes the client size
        int total = count * rowH, view = viewH();
        int maxTop = total > view ? total - view : 0;
        if (top > maxTop) top = maxTop;
        if (top < 0) top = 0;
        SCROLLINFO si = { sizeof si };
        si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
        si.nMin = 0;
        si.nMax = total > view ? total - 1 : 0;
        si.nPage = total > view ? view : 0;
        si.nPos = top;
        SetScrollInfo(h, SB_VERT, &si, TRUE);
    }
    busy = false;
    calcCols();
}
void ListCtl::scrollTo(int px) {
    int total = count * rowH, view = viewH();
    int maxTop = total > view ? total - view : 0;
    if (px > maxTop) px = maxTop;
    if (px < 0) px = 0;
    if (px == top) return;
    top = px;
    SetScrollPos(h, SB_VERT, top, TRUE);
    InvalidateRect(h, 0, FALSE);
}
void ListCtl::setCount(int n) {
    count = n;
    if (sel >= count) sel = count - 1;
    updateScroll();
    refresh();
}
void ListCtl::refresh() { if (h) InvalidateRect(h, 0, FALSE); }
void ListCtl::select(int i, bool notify) {
    if (i >= count) i = count - 1;
    if (i < -1) i = -1;
    sel = i;
    if (i >= 0) ensureVisible(i);
    refresh();
    if (notify && onSel) onSel(sel);
}
void ListCtl::ensureVisible(int i) {
    int y = i * rowH, view = viewH();
    if (y < top) scrollTo(y);
    else if (y + rowH > top + view) scrollTo(y + rowH - view);
}
void ListCtl::moveSel(int delta) {
    if (count == 0) return;
    int i = sel + delta;
    if (sel < 0) i = delta > 0 ? 0 : count - 1;
    if (i < 0) i = 0;
    if (i >= count) i = count - 1;
    select(i, true);
}
bool ListCtl::hit(int x, int y, int& row, int& col) {
    row = col = -1;
    int y0 = header ? headH : 0;
    if (y < y0) return false;
    int r = (y - y0 + top) / rowH;
    if (r < 0 || r >= count) return false;
    row = r;
    for (size_t i = 0; i < colX.size(); i++) if (x >= colX[i].left && x < colX[i].right) { col = (int)i; break; }
    return true;
}
void ListCtl::paint(HDC dc, const RECT& c) {
    fillRect(dc, c, th::card);
    int y0 = header ? headH : 0;
    if (count == 0 && !empty.empty()) {
        RECT er = c;
        er.top = y0;
        drawText(dc, empty, er, th::fMed, th::faint, TC);
    }
    for (int i = rowH ? top / rowH : 0; i < count; i++) {
        int y = y0 + i * rowH - top;
        if (y >= c.bottom) break;
        RECT rr = { c.left, y, c.right, y + rowH };
        bool s = i == sel;
        if (s) fillRect(dc, rr, th::primaryL);
        else if (i == hoverRow) fillRect(dc, rr, RGB(249, 250, 252));
        fillRect(dc, rc(c.left, y + rowH - 1, c.right, y + rowH), th::line);
        if (s) fillRect(dc, rc(c.right - 4, y, c.right, y + rowH - 1), th::primary);
        for (size_t k = 0; k < cols.size(); k++) {
            RECT cr = { colX[k].left, y, colX[k].right, y + rowH };
            ws t = cell ? cell(i, (int)k) : ws();
            int st = style ? style(i, (int)k) : 0;
            if (cols[k].kind == CK_BTN) {
                if (t.empty()) continue;
                RECT b = cr;
                int bh = rowH - 12 > 34 ? 34 : rowH - 12;
                b.left += 4; b.right -= 4;
                b.top = y + (rowH - bh) / 2; b.bottom = b.top + bh;
                bool hot = i == hoverRow && (int)k == hoverCol && !(st & ST_DISABLED);
                COLORREF fill = hot ? th::hover : th::card, border = th::lineD, fg = th::text;
                if (st & ST_DANGER) { fill = hot ? th::redL : th::card; border = RGB(252, 165, 165); fg = th::red; }
                if (st & ST_PRIMARY) { fill = hot ? RGB(214, 228, 253) : th::card; border = RGB(147, 180, 245); fg = th::primary; }
                if (st & ST_DISABLED) { fill = s ? th::primaryL : th::card; border = th::line; fg = th::line; }
                roundRect(dc, b, 6, fill, border);
                drawText(dc, t, b, t.size() <= 1 ? th::fBig : th::fBase, fg, TC);
            } else {
                RECT tr = cr;
                tr.left += 10; tr.right -= 10;
                UINT fl = cols[k].align == AL_START ? TR : cols[k].align == AL_CENTER ? TC : TL;
                if (st & ST_LTR) fl &= ~DT_RTLREADING;
                COLORREF fg = (st & ST_MUTED) ? th::muted : (st & ST_PRIMARY) ? th::primary : (st & ST_GREEN) ? th::greenD :
                              (st & ST_RED) ? th::red : th::text;
                drawText(dc, t, tr, (st & ST_BOLD) ? fontB : font, fg, fl);
            }
        }
    }
    if (header) {
        RECT hr = { c.left, 0, c.right, headH };
        fillRect(dc, hr, RGB(248, 250, 252));
        fillRect(dc, rc(c.left, headH - 1, c.right, headH), th::line);
        for (size_t k = 0; k < cols.size(); k++) {
            RECT tr = { colX[k].left + 10, 0, colX[k].right - 10, headH };
            UINT fl = cols[k].align == AL_START ? TR : cols[k].align == AL_CENTER ? TC : TL;
            if (cols[k].kind == CK_BTN) { fl = TC; tr.left -= 10; tr.right += 10; }
            drawText(dc, cols[k].title, tr, th::fSmall, th::muted, fl);
        }
    }
    HBRUSH br = CreateSolidBrush(th::lineD);
    FrameRect(dc, &c, br);
    DeleteObject(br);
}
LRESULT ListCtl::proc(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
        bufferedPaint(h, [&](HDC dc, const RECT& r) { paint(dc, r); });
        return 0;
    case WM_SIZE:
        updateScroll();
        InvalidateRect(h, 0, FALSE);
        return 0;
    case WM_VSCROLL: {
        SCROLLINFO si = { sizeof si };
        si.fMask = SIF_ALL;
        GetScrollInfo(h, SB_VERT, &si);
        int p = top;
        switch (LOWORD(w)) {
        case SB_LINEUP: p -= rowH; break;
        case SB_LINEDOWN: p += rowH; break;
        case SB_PAGEUP: p -= viewH(); break;
        case SB_PAGEDOWN: p += viewH(); break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: p = si.nTrackPos; break;
        case SB_TOP: p = 0; break;
        case SB_BOTTOM: p = count * rowH; break;
        }
        scrollTo(p);
        return 0;
    }
    case WM_MOUSEWHEEL:
        scrollTo(top - GET_WHEEL_DELTA_WPARAM(w) * rowH * 2 / WHEEL_DELTA);
        return 0;
    case WM_MOUSEMOVE: {
        int r, c;
        hit(GET_X_LPARAM(l), GET_Y_LPARAM(l), r, c);
        if (r != hoverRow || c != hoverCol) {
            if (hoverRow < 0) {
                TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 };
                TrackMouseEvent(&t);
            }
            hoverRow = r;
            hoverCol = c;
            InvalidateRect(h, 0, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        hoverRow = hoverCol = -1;
        InvalidateRect(h, 0, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        if (focusable) SetFocus(h);
        int r, c;
        if (hit(GET_X_LPARAM(l), GET_Y_LPARAM(l), r, c)) {
            bool isBtnCell = c >= 0 && cols[c].kind == CK_BTN && cell && !cell(r, c).empty();
            if (r != sel) select(r, true);
            if (isBtnCell) {
                if (!(style && (style(r, c) & ST_DISABLED)) && onBtn) onBtn(r, c);
            } else if (m == WM_LBUTTONDBLCLK && onAct) onAct(r);
        }
        if (onClick) onClick();
        return 0;
    }
    case WM_KEYDOWN:
        switch (w) {
        case VK_UP: moveSel(-1); return 0;
        case VK_DOWN: moveSel(1); return 0;
        case VK_PRIOR: moveSel(-(viewH() / rowH)); return 0;
        case VK_NEXT: moveSel(viewH() / rowH); return 0;
        case VK_HOME: if (count) select(0, true); return 0;
        case VK_END: if (count) select(count - 1, true); return 0;
        case VK_RETURN: if (sel >= 0 && onAct) onAct(sel); return 0;
        }
        break;
    case WM_GETDLGCODE: return DLGC_WANTARROWS;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(h, 0, FALSE);
        break;
    }
    return DefWindowProcW(h, m, w, l);
}
static LRESULT CALLBACK listProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    ListCtl* c = (ListCtl*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_NCCREATE) {
        c = (ListCtl*)((CREATESTRUCTW*)l)->lpCreateParams;
        c->h = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)c);
    } else if (m == WM_NCDESTROY) {
        if (c) c->h = 0;
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        c = 0;
    }
    return c ? c->proc(m, w, l) : DefWindowProcW(h, m, w, l);
}

// ================================================================ window base
static LRESULT CALLBACK winProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Win* self = (Win*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_NCCREATE) {
        self = (Win*)((CREATESTRUCTW*)l)->lpCreateParams;
        self->h = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
    } else if (m == WM_NCDESTROY) {
        LRESULT r = self ? self->proc(m, w, l) : DefWindowProcW(h, m, w, l);
        if (self) self->h = 0;
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        return r;
    }
    return self ? self->proc(m, w, l) : DefWindowProcW(h, m, w, l);
}
HWND Win::createWin(HWND parent, DWORD style, DWORD ex, int x, int y, int w, int hgt, const wchar_t* title, const wchar_t* cls) {
    return CreateWindowExW(ex, cls, title, style, x, y, w, hgt, parent, 0, g_inst, this);
}
LRESULT Win::proc(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
        bufferedPaint(h, [&](HDC dc, const RECT& r) {
            fillRect(dc, r, bgc);
            paint(dc, r);
            HWND f = GetFocus();
            for (Field* fl : fields) {
                if (!fl->edit || !IsWindowVisible(fl->edit)) continue;
                bool on = f == fl->edit;
                roundRect(dc, fl->frame, 8, th::card, on ? th::primary : th::lineD);
                if (on) {
                    RECT in = fl->frame;
                    InflateRect(&in, -1, -1);
                    HPEN pn = CreatePen(PS_SOLID, 1, th::primary);
                    HGDIOBJ op = SelectObject(dc, pn), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
                    RoundRect(dc, in.left, in.top, in.right, in.bottom, 14, 14);
                    SelectObject(dc, op);
                    SelectObject(dc, ob);
                    DeleteObject(pn);
                }
            }
        });
        return 0;
    case WM_SIZE:
        if (w != SIZE_MINIMIZED) {
            layout(LOWORD(l), HIWORD(l));
            InvalidateRect(h, 0, FALSE);
        }
        return 0;
    case WM_COMMAND:
        if (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS) {
            for (Field* fl : fields) if (fl->edit == (HWND)l) { RECT r = fl->frame; InvalidateRect(h, &r, FALSE); }
        }
        command(LOWORD(w), HIWORD(w), (HWND)l);
        return 0;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
        SetBkColor((HDC)w, th::card);
        SetTextColor((HDC)w, th::text);
        return (LRESULT)g_white;
    }
    return DefWindowProcW(h, m, w, l);
}

// ================================================================ modal dialog
LRESULT Dialog::proc(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_NCHITTEST: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(h, &p);
        if (p.y >= 0 && p.y < titleH) return HTCAPTION;
        break;
    }
    case WM_CLOSE:
        onCancel();
        return 0;
    }
    return Win::proc(m, w, l);
}
void Dialog::paint(HDC dc, const RECT& r) {
    fillRect(dc, r, th::card);
    drawText(dc, title, rc(pad, 0, r.right - pad, titleH), th::fBig, th::text, TR);
    fillRect(dc, rc(0, titleH - 1, r.right, titleH), th::line);
    body(dc, r);
    HBRUSH br = CreateSolidBrush(RGB(148, 163, 184));
    FrameRect(dc, &r, br);
    DeleteObject(br);
}
// keys a barcode scanner can "type" (digits, letters, punctuation) - not arrows or other navigation keys
static bool isTypingKey(WPARAM k) {
    return (k >= 0x30 && k <= 0x5A) || (k >= VK_NUMPAD0 && k <= VK_DIVIDE) || (k >= 0xBA && k <= 0xE2);
}
int Dialog::run(HWND owner) {
    done = false;
    result = 0;
    bgc = th::card;
    RECT o, wa;
    GetWindowRect(owner, &o);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int x = o.left + ((o.right - o.left) - dw) / 2, y = o.top + ((o.bottom - o.top) - dh) / 2;
    if (x + dw > wa.right) x = wa.right - dw;
    if (y + dh > wa.bottom) y = wa.bottom - dh;
    if (x < wa.left) x = wa.left;
    if (y < wa.top) y = wa.top;
    createWin(owner, WS_POPUP | WS_CLIPCHILDREN, 0, x, y, dw, dh, title.c_str(), L"SDlg");
    if (!h) return 0;
    build();
    EnableWindow(owner, FALSE);
    ShowWindow(h, SW_SHOW);
    UpdateWindow(h);
    MSG m;
    DWORD lastKey = 0;
    while (!done) {
        BOOL r = GetMessageW(&m, 0, 0, 0);
        if (r <= 0) { PostQuitMessage(r == 0 ? (int)m.wParam : 0); break; }
        if (m.message == WM_KEYDOWN && (m.hwnd == h || IsChild(h, m.hwnd))) {
            // Enter that arrives right after other keys is the end of a barcode scan: it must not press a button.
            bool scanEnter = m.wParam == VK_RETURN && GetTickCount() - lastKey < 250;
            if (isTypingKey(m.wParam)) lastKey = GetTickCount();
            if (scanEnter && isBtn(GetFocus())) continue;
            if (preKey(m)) continue;
            if (m.wParam == VK_ESCAPE) { onCancel(); continue; }
            if (m.wParam == VK_TAB) {
                HWND nx = GetNextDlgTabItem(h, GetFocus(), GetKeyState(VK_SHIFT) < 0);
                if (nx) {
                    SetFocus(nx);
                    wchar_t cls[16];
                    if (GetClassNameW(nx, cls, 16) && lstrcmpiW(cls, L"EDIT") == 0) SendMessageW(nx, EM_SETSEL, 0, -1);
                }
                continue;
            }
            if (m.wParam == VK_RETURN) {
                HWND f = GetFocus();
                if (isBtn(f)) SendMessageW(h, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(f), BN_CLICKED), (LPARAM)f);
                else onEnter(f);
                continue;
            }
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);
    DestroyWindow(h);
    return result;
}

struct AskDlg : Dialog {
    std::vector<ws> lines;
    ws yes, no;
    bool danger = false, defYes = true;
    HWND bYes = 0, bNo = 0;
    DWORD lastKey = 0;
    void build() override {
        int bh = 46, y = dh - pad - bh, wYes = no.empty() ? 140 : 190;
        bYes = makeBtn(h, 1, yes, danger ? BK_DANGER : BK_PRIMARY, true, th::card);
        MoveWindow(bYes, pad, y, wYes, bh, TRUE);
        if (!no.empty()) {
            bNo = makeBtn(h, 2, no, BK_NEUTRAL, true, th::card);
            MoveWindow(bNo, pad + wYes + 12, y, 120, bh, TRUE);
        }
        SetFocus(defYes || !bNo ? bYes : bNo);
    }
    void body(HDC dc, const RECT& r) override {
        int y = titleH + 18;
        for (size_t i = 0; i < lines.size(); i++) {
            drawText(dc, lines[i], rc(pad, y, r.right - pad, y + 34), i == 0 ? th::fMedB : th::fMed, i == 0 ? th::text : th::muted, TR);
            y += 34;
        }
    }
    void command(int id, int, HWND) override { end(id == 1 ? 1 : 0); }
    bool preKey(MSG& m) override {
        // A barcode scanner "types" then presses Enter. Never let a stray scan answer the question.
        if (m.wParam == VK_RETURN || m.wParam == VK_SPACE) return GetTickCount() - lastKey < 250;
        if (m.wParam == VK_ESCAPE || m.wParam == VK_TAB) return false;
        if (m.wParam == VK_LEFT || m.wParam == VK_RIGHT) {
            if (bNo) SetFocus(GetFocus() == bYes ? bNo : bYes);
            return true;
        }
        if (isTypingKey(m.wParam)) lastKey = GetTickCount();
        return true;
    }
};
int ask(HWND owner, const ws& title, const std::vector<ws>& lines, const ws& yes, const ws& no, bool danger, bool defaultYes) {
    AskDlg d;
    d.title = title;
    d.lines = lines;
    d.yes = yes;
    d.no = no;
    d.danger = danger;
    d.defYes = defaultYes;
    d.dw = 470;
    {   // wide enough for the longest line (within the screen)
        HDC dc = GetDC(0);
        int w = 0;
        for (auto& l : lines) w = std::max(w, textWidth(dc, l, th::fMedB));
        ReleaseDC(0, dc);
        RECT wa;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        int maxW = std::min(860, (int)(wa.right - wa.left) - 40);
        d.dw = std::max(470, std::min(maxW, w + 2 * Dialog::pad + 16));
    }
    d.dh = Dialog::titleH + 18 + (int)lines.size() * 34 + 22 + 46 + Dialog::pad;
    return d.run(owner);
}
void info(HWND owner, const ws& title, const std::vector<ws>& lines) {
    ask(owner, title, lines, L"باشه", L"");
}
