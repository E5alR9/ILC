// Small hand-rolled UI kit on plain Win32/GDI: flat buttons, list, text fields, modal dialogs.
// Layout is done right-to-left by hand so it looks the same on every Windows version.
#pragma once
#include "core.h"

namespace th {
extern HFONT fSmall, fBase, fBaseB, fMed, fMedB, fInput, fBig, fLarge, fHuge;
const COLORREF bg = RGB(243, 245, 248), card = RGB(255, 255, 255), line = RGB(226, 230, 236),
               lineD = RGB(203, 213, 225), text = RGB(31, 41, 55), muted = RGB(107, 114, 128),
               faint = RGB(156, 163, 175), primary = RGB(37, 99, 235), primaryD = RGB(29, 78, 216),
               primaryL = RGB(232, 240, 254), green = RGB(22, 163, 74), greenD = RGB(21, 128, 61),
               greenL = RGB(220, 252, 231), red = RGB(220, 38, 38), redD = RGB(185, 28, 28),
               redL = RGB(254, 226, 226), hover = RGB(241, 243, 246), disabledBg = RGB(229, 231, 235),
               amber = RGB(217, 119, 6), amberD = RGB(180, 83, 9), amberL = RGB(254, 243, 199);
}

extern HINSTANCE g_inst;
void initUi();

// ---- drawing ----
const UINT TR = DT_RIGHT | DT_RTLREADING | DT_END_ELLIPSIS;    // start side (right)
const UINT TC = DT_CENTER | DT_RTLREADING | DT_END_ELLIPSIS;
const UINT TL = DT_LEFT | DT_RTLREADING | DT_END_ELLIPSIS;     // end side (left)
void fillRect(HDC dc, const RECT& r, COLORREF c);
void roundRect(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border);
void drawText(HDC dc, const ws& s, RECT r, HFONT f, COLORREF c, UINT flags);
int textWidth(HDC dc, const ws& s, HFONT f);
int fontHeight(HFONT f);
inline RECT rc(int l, int t, int r, int b) { RECT x = { l, t, r, b }; return x; }

// ---- button ----
enum { BK_NEUTRAL, BK_PRIMARY, BK_GREEN, BK_DANGER, BK_NAV, BK_DANGER_GHOST, BK_LINK, BK_TOGGLE, BK_AMBER };
HWND makeBtn(HWND parent, int id, const ws& text, int kind, bool focusable, COLORREF bg = th::bg);
void btnSetSel(HWND b, bool sel);
void btnSetText(HWND b, const ws& text);
void btnSetHint(HWND b, const ws& hint);
void btnSetFont(HWND b, HFONT f);
bool isBtn(HWND h);

// ---- text field ----
enum { EM_TEXT = 0, EM_MONEY = 1, EM_CODE = 2, EM_INT = 3 };
typedef std::function<bool(UINT, WPARAM, LPARAM)> KeyFn;
struct Field {
    HWND edit = 0;
    RECT frame{};
    HFONT font = 0;
    void create(HWND parent, int id, HFONT font, const ws& placeholder, int mode, bool persianKeyboard);
    void place(const RECT& frame);
    void onKey(KeyFn fn);
    ws text() const;
    bool isScan() const;          // the text just entered came from a barcode scanner (very fast typing)
    bool takeScan(ws& code);      // same, and puts the field back to what it was before the scan
    void set(const ws& s);
    void focus(bool selectAll = false);
};

// ---- list ----
enum { AL_START = 0, AL_CENTER = 1, AL_END = 2 };
enum { CK_TEXT = 0, CK_BTN = 1 };
enum { ST_BOLD = 1, ST_MUTED = 2, ST_DANGER = 4, ST_DISABLED = 8, ST_PRIMARY = 16, ST_LTR = 32, ST_GREEN = 64, ST_RED = 128 };
struct Col { ws title; int w; int align; int kind; };   // w > 0: pixels, w < 0: flexible weight
struct ListCtl {
    HWND h = 0;
    std::vector<Col> cols;
    std::vector<RECT> colX;        // left/right of each column (top/bottom unused)
    int rowH = 44, headH = 38;
    bool header = true, focusable = false;
    int count = 0, sel = -1, top = 0, hoverRow = -1, hoverCol = -1;
    HFONT font = 0, fontB = 0;
    ws empty;
    std::function<ws(int, int)> cell;
    std::function<int(int, int)> style;
    std::function<void(int)> onSel, onAct;
    std::function<void(int, int)> onBtn;
    std::function<void()> onClick;     // any click (parent may want to restore focus)

    void create(HWND parent, int id);
    void place(const RECT& r);
    void setCount(int n);
    void select(int i, bool notify = false);
    void ensureVisible(int i);
    void refresh();
    void moveSel(int delta);
    // internals
    LRESULT proc(UINT m, WPARAM w, LPARAM l);
    void calcCols();
    void updateScroll();
    void scrollTo(int px);
    void paint(HDC dc, const RECT& client);
    bool hit(int x, int y, int& row, int& col);
    int viewH();
};

// ---- window base ----
struct Win {
    HWND h = 0;
    COLORREF bgc = th::bg;
    std::vector<Field*> fields;
    virtual ~Win() {}
    HWND createWin(HWND parent, DWORD style, DWORD ex, int x, int y, int w, int hgt, const wchar_t* title, const wchar_t* cls);
    virtual LRESULT proc(UINT m, WPARAM w, LPARAM l);
    virtual void paint(HDC, const RECT&) {}
    virtual void layout(int, int) {}
    virtual void command(int, int, HWND) {}
    void redraw(const RECT* r = nullptr) { if (h) InvalidateRect(h, r, FALSE); }
};

// ---- modal dialog ----
struct Dialog : Win {
    bool done = false;
    int result = 0;
    ws title;
    int dw = 480, dh = 300;
    static const int titleH = 54, pad = 24;
    virtual void build() {}
    virtual void body(HDC, const RECT&) {}
    virtual void onEnter(HWND) {}
    virtual void onCancel() { end(0); }
    virtual bool preKey(MSG&) { return false; }
    void end(int r) { result = r; done = true; }
    int run(HWND owner);
    LRESULT proc(UINT m, WPARAM w, LPARAM l) override;
    void paint(HDC dc, const RECT& r) override;
};

// Simple question / message box with Persian buttons. Returns 1 for yes.
int ask(HWND owner, const ws& title, const std::vector<ws>& lines, const ws& yes, const ws& no,
        bool danger = false, bool defaultYes = true);
void info(HWND owner, const ws& title, const std::vector<ws>& lines);
