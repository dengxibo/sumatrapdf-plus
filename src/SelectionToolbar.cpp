/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"
#include "utils/Dpi.h"

#include "wingui/UIModels.h"

#include "Settings.h"
#include "AppSettings.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "GlobalPrefs.h"
#include "DisplayModel.h"
#include "TextSelection.h"
#include "MainWindow.h"
#include "WindowTab.h"
#include "Selection.h"
#include "Commands.h"
#include "Translations.h"
#include "Theme.h"
#include "FloatingPopupStyle.h"
#include "SvgIcons.h"
#include "Toolbar.h"
#include "WordLookup.h"
#include "InlineTranslate.h"
#include "SumatraPDF.h"
#include "SelectionToolbar.h"
#include "EbookAnnotations.h"

#define kSelectionToolbarClassName L"SumatraSelectionToolbar"

struct SelectionToolbarButton {
    int cmdId;
    const char* label; // English literal, translated for the hover tip
    TbIcon icon = TbIcon::None;
    bool enabled = true;
    Rect rc;                 // position within the toolbar client area
    bool groupStart = false; // a separator is drawn before it
};

struct SelectionToolbar {
    MainWindow* win = nullptr;
    WindowTab* tab = nullptr; // tab the current selection belongs to
    HWND hwnd = nullptr;
    HFONT font = nullptr;
    bool fontOwned = false;
    int dpi = 0;
    int hotIndex = -1;
    int pressedIndex = -1;
    bool trackingMouse = false;
    Size size;
    Rect lastPlaced; // last screen rect we moved the window to (avoids redundant SetWindowPos)
    HWND tip = nullptr;
    SelectionToolbarButton buttons[12];
    int nButtons = 0;
};

// Groups, left to right:
// - Copy: the most common action, always first (as in system text menus)
// - reading aids: Look Up, Translate, Ask AI, then Read Aloud (listening)
// - annotations: they change the document, so they come last
static void InitButtons(SelectionToolbar* tb, MainWindow* win) {
    int i = 0;
    auto add = [&](int cmdId, const char* label, TbIcon icon, bool enabled, bool groupStart) {
        bool sep = groupStart && i > 0;
        tb->buttons[i++] = {cmdId, label, icon, enabled, {}, sep};
    };
    add(CmdCopySelection, "Copy", TbIcon::SelCopy, true, false);

    bool readingGroup = true;
    add(CmdLookupSelection, "Look Up", TbIcon::SelLookup, CanLookupSelectionInTab(win->CurrentTab()), readingGroup);
    readingGroup = false;
    if (gGlobalPrefs->enableInlineTranslate) {
        add(CmdTranslateSelection, "Translate", TbIcon::Dictionary, true, false);
    }
    if (gGlobalPrefs->enableAskAI) {
        add(CmdAnalyzeSelectionWithDoubao, "Ask AI", TbIcon::SidebarAi, true, readingGroup);
        readingGroup = false;
    }
    add(CmdReadAloudSelection, "Read Aloud", TbIcon::SelSpeak, HasPermission(Perm::CopySelection), readingGroup);

    DisplayModel* dm = win->AsFixed();
    EngineBase* engine = dm ? dm->GetEngine() : nullptr;
    bool canAnnotate = (engine && EngineSupportsAnnotations(engine)) || EbookAnnotationsSupported(win->CurrentTab());
    if (canAnnotate) {
        add(CmdCreateAnnotHighlight, "Highlight", TbIcon::SelHighlight, true, true);
        add(CmdCreateAnnotUnderline, "Underline", TbIcon::SelUnderline, true, false);
        add(CmdCreateAnnotSquiggly, "Squiggly", TbIcon::SelSquiggly, true, false);
        add(CmdCreateAnnotStrikeOut, "Strike Out", TbIcon::SelStrikeOut, true, false);
    }
    if (CoverAnnotationsSupported(win->CurrentTab())) {
        add(CmdCreateCover, _TRN("Cover"), TbIcon::SelCover, true, !canAnnotate);
    }
    tb->nButtons = i;
}

constexpr int kIcon = 20;    // glyph inside each button
constexpr int kBtnPad = 5;   // padding around the glyph
constexpr int kMargin = 5;   // margin around the row of buttons
constexpr int kBtnGap = 6;   // gap between buttons
constexpr int kGroupGap = 4; // space on each side of a group separator
// compact variant of the dictionary popup chrome (same palette, smaller scale)
constexpr int kToolbarCornerRadius = 10;
constexpr int kToolbarButtonRadius = 6;
constexpr int kToolbarFontPct = 108;

static HFONT CreateScaledFontFrom(HFONT base, int pct) {
    if (!base) {
        return nullptr;
    }
    LOGFONTW lf{};
    GetObjectW(base, sizeof(lf), &lf);
    lf.lfHeight = MulDiv(lf.lfHeight, pct, 100);
    return CreateFontIndirectW(&lf);
}

static TempStr ToolbarButtonLabelTemp(const SelectionToolbarButton& button) {
    TempStr label = str::ReplaceTemp(_TRA(button.label), "(&T)", "");
    return str::ReplaceTemp(label, "&", "");
}

static bool IsActivelySelecting(MainWindow* win) {
    MouseAction ma = win->mouseAction;
    return ma == MouseAction::Selecting || ma == MouseAction::SelectingText;
}

static int SelPx(const SelectionToolbar* tb, int x) {
    int dpi = 96;
    if (tb && tb->dpi >= 72) {
        dpi = tb->dpi;
    } else if (tb && tb->hwnd) {
        dpi = DpiGet(tb->hwnd);
    }
    return MulDiv(x, dpi, 96);
}

static void ApplyToolbarDpi(SelectionToolbar* tb, int dpi) {
    if (!tb || dpi < 72 || (tb->dpi == dpi && tb->font)) {
        return;
    }
    if (tb->fontOwned && tb->font) {
        DeleteObject(tb->font);
        tb->font = nullptr;
    }
    tb->dpi = dpi;
    tb->fontOwned = false;
    HFONT base = GetAppFontForDpi(dpi);
    tb->font = CreateScaledFontFrom(base, kToolbarFontPct);
    tb->fontOwned = tb->font && tb->font != base;
    if (!tb->font) {
        tb->font = base;
    }
}

static void LayoutToolbar(SelectionToolbar* tb) {
    int margin = SelPx(tb, kMargin);
    int gap = SelPx(tb, kBtnGap);
    int side = SelPx(tb, kIcon + kBtnPad * 2);

    int groupGap = SelPx(tb, kGroupGap);

    int x = margin;
    int n = tb->nButtons;
    for (int i = 0; i < n; i++) {
        SelectionToolbarButton& b = tb->buttons[i];
        if (b.groupStart) {
            // gap already added after the previous button; separator line is 1px
            x += groupGap * 2 + 1 - gap;
        }
        b.rc = Rect(x, margin, side, side);
        x += side + gap;
    }
    if (n > 0) {
        x -= gap;
    }
    int bar = n > 0 ? side : 0;
    tb->size = Size(x + margin, bar + 2 * margin);
}

static int ButtonFromPoint(SelectionToolbar* tb, int x, int y) {
    Point pt(x, y);
    for (int i = 0; i < tb->nButtons; i++) {
        if (tb->buttons[i].rc.Contains(pt)) {
            return i;
        }
    }
    return -1;
}

static void PaintToolbar(SelectionToolbar* tb, HDC hdc) {
    HWND hwnd = tb->hwnd;
    Rect rc = ClientRect(hwnd);
    COLORREF bgCol = FloatingPopupBg();
    COLORREF borderCol = FloatingPopupBorderColor();
    COLORREF textCol = FloatingPopupTextColor();
    COLORREF mutedCol = FloatingPopupMutedTextColor();
    COLORREF hoverBg = FloatingPopupHoverBg(bgCol);
    int cornerRadius = SelPx(tb, kToolbarCornerRadius);
    int btnRadius = SelPx(tb, kToolbarButtonRadius);

    FillFloatingPopupRoundedRect(hdc, rc, cornerRadius, bgCol);
    StrokeFloatingPopupRoundedRect(hdc, rc, cornerRadius, borderCol);

    COLORREF sepCol = FloatingPopupSeparatorColor();
    int sepInset = SelPx(tb, 6);
    for (int i = 0; i < tb->nButtons; i++) {
        SelectionToolbarButton& b = tb->buttons[i];
        if (b.groupStart) {
            int sx = b.rc.x - SelPx(tb, kGroupGap) - 1;
            RECT line{sx, b.rc.y + sepInset, sx + 1, b.rc.y + b.rc.dy - sepInset};
            ScopedGdiObj<HBRUSH> sepBr(CreateSolidBrush(sepCol));
            FillRect(hdc, &line, sepBr);
        }
        bool isHot = b.enabled && (i == tb->hotIndex);
        bool isPressed = b.enabled && (i == tb->pressedIndex);
        COLORREF btnBg = bgCol;
        if (isPressed) {
            btnBg = FloatingToolButtonPressedBg();
        } else if (isHot) {
            btnBg = hoverBg;
        }
        if (isHot || isPressed) {
            FillFloatingPopupRoundedRect(hdc, b.rc, btnRadius, btnBg);
        }
        int icon = SelPx(tb, kIcon);
        Rect glyph(b.rc.x + (b.rc.dx - icon) / 2, b.rc.y + (b.rc.dy - icon) / 2, icon, icon);
        DrawSvgIcon(hdc, glyph, b.icon, b.enabled ? textCol : mutedCol, btnBg);
    }
}

static void UpdateSelectionTip(SelectionToolbar* tb, int idx) {
    if (!tb->tip && tb->hwnd) {
        tb->tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                                  CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, tb->hwnd, nullptr,
                                  GetModuleHandle(nullptr), nullptr);
        if (tb->tip) {
            ThemeTooltip(tb->tip);
            TOOLINFOW info{};
            info.cbSize = sizeof(info);
            info.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
            info.hwnd = tb->hwnd;
            info.uId = (UINT_PTR)tb->hwnd;
            info.lpszText = const_cast<WCHAR*>(L"");
            SendMessageW(tb->tip, TTM_ADDTOOLW, 0, (LPARAM)&info);
            SendMessageW(tb->tip, TTM_SETMAXTIPWIDTH, 0, 240);
        }
    }
    if (!tb->tip) {
        return;
    }
    const char* text = "";
    if (idx >= 0 && idx < tb->nButtons) {
        text = ToolbarButtonLabelTemp(tb->buttons[idx]);
    }
    TOOLINFOW info{};
    info.cbSize = sizeof(info);
    info.hwnd = tb->hwnd;
    info.uId = (UINT_PTR)tb->hwnd;
    info.lpszText = (WCHAR*)ToWStrTemp(text);
    SendMessageW(tb->tip, TTM_UPDATETIPTEXTW, 0, (LPARAM)&info);
    if (idx < 0) {
        SendMessageW(tb->tip, TTM_POP, 0, 0);
    }
}

static void TrackMouseLeave(SelectionToolbar* tb) {
    if (tb->trackingMouse) {
        return;
    }
    TRACKMOUSEEVENT tme{};
    tme.cbSize = sizeof(tme);
    tme.dwFlags = TME_LEAVE;
    tme.hwndTrack = tb->hwnd;
    TrackMouseEvent(&tme);
    tb->trackingMouse = true;
}

static LRESULT CALLBACK WndProcSelectionToolbar(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SelectionToolbar* tb;
    if (msg == WM_NCCREATE) {
        LPCREATESTRUCT cs = reinterpret_cast<LPCREATESTRUCT>(lp);
        tb = reinterpret_cast<SelectionToolbar*>(cs->lpCreateParams);
        tb->hwnd = hwnd;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(tb));
        return DefWindowProc(hwnd, msg, wp, lp);
    }
    tb = reinterpret_cast<SelectionToolbar*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    if (!tb) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_ERASEBKGND:
            return TRUE;

        case WM_DPICHANGED: {
            int dpi = RoundUp((int)LOWORD(wp), 4);
            if (dpi < 72) {
                dpi = 96;
            }
            ApplyToolbarDpi(tb, dpi);
            LayoutToolbar(tb);
            SetWindowPos(hwnd, nullptr, 0, 0, tb->size.dx, tb->size.dy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            UpdateFloatingPopupWindowRgn(hwnd, SelPx(tb, kToolbarCornerRadius));
            HwndScheduleRepaint(hwnd);
            return 0;
        }

        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            int idx = ButtonFromPoint(tb, x, y);
            if (idx >= 0 && !tb->buttons[idx].enabled) {
                idx = -1;
            }
            if (idx != tb->hotIndex) {
                tb->hotIndex = idx;
                UpdateSelectionTip(tb, idx);
                HwndScheduleRepaint(hwnd);
            }
            TrackMouseLeave(tb);
            return 0;
        }

        case WM_MOUSELEAVE:
            tb->trackingMouse = false;
            if (tb->hotIndex != -1) {
                tb->hotIndex = -1;
                HwndScheduleRepaint(hwnd);
            }
            UpdateSelectionTip(tb, -1);
            return 0;

        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            int idx = ButtonFromPoint(tb, x, y);
            if (idx >= 0 && tb->buttons[idx].enabled) {
                tb->pressedIndex = idx;
            } else {
                tb->pressedIndex = -1;
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            int idx = ButtonFromPoint(tb, x, y);
            int pressed = tb->pressedIndex;
            tb->pressedIndex = -1;
            if (idx >= 0 && idx == pressed && tb->buttons[idx].enabled) {
                int cmdId = tb->buttons[idx].cmdId;
                MainWindow* win = tb->win;
                HideSelectionToolbar(win);
                HwndPostCommand(win->hwndFrame, cmdId, 0);
            }
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            // Hover changes repaint the background and all button labels. Draw
            // them off-screen so the intermediate cleared background is never
            // visible while moving the pointer between buttons.
            DoubleBuffer buffer(hwnd, ClientRect(hwnd));
            PaintToolbar(tb, buffer.GetDC());
            buffer.Flush(hdc, &ps.rcPaint);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static void RegisterSelectionToolbarClass() {
    static bool registered = false;
    if (registered) {
        return;
    }
    WNDCLASSEX wcex{};
    FillWndClassEx(wcex, kSelectionToolbarClassName, WndProcSelectionToolbar);
    wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassEx(&wcex);
    registered = true;
}

static bool GetSelectionBounds(MainWindow* win, Rect& out) {
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return false;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->selectionOnPage) {
        return false;
    }
    Rect canvas = win->canvasRc;
    Rect bounds;
    bool first = true;
    for (SelectionOnPage& sel : *tab->selectionOnPage) {
        Rect r = sel.GetRect(dm).Intersect(canvas);
        if (r.IsEmpty()) {
            continue;
        }
        if (first) {
            bounds = r;
            first = false;
        } else {
            bounds = bounds.Union(r);
        }
    }
    if (first) {
        return false;
    }
    out = bounds;
    return true;
}

static bool SelTbCanShowToolbar(MainWindow* win) {
    if (!win || !gGlobalPrefs->annotations.selectionToolbar || IsActivelySelecting(win)) {
        return false;
    }
    if (IsWordLookupVisible()) {
        return false;
    }
    DisplayModel* dm = win->AsFixed();
    if (!dm || dm->textSelection->result.len <= 0) {
        return false;
    }
    Rect sel;
    if (!GetSelectionBounds(win, sel)) {
        return false;
    }
    return true;
}

static void PositionToolbar(SelectionToolbar* tb, const Rect& sel) {
    MainWindow* win = tb->win;
    Rect canvas = win->canvasRc;
    int gap = SelPx(tb, 6);
    int w = tb->size.dx;
    int h = tb->size.dy;

    int x = sel.x + sel.dx / 2 - w / 2;
    int y = sel.y - gap - h;
    if (y < canvas.y) {
        y = sel.y + sel.dy + gap;
    }

    int maxX = canvas.x + canvas.dx - w;
    if (x > maxX) {
        x = maxX;
    }
    if (x < canvas.x) {
        x = canvas.x;
    }
    int maxY = canvas.y + canvas.dy - h;
    if (y > maxY) {
        y = maxY;
    }
    if (y < canvas.y) {
        y = canvas.y;
    }

    Rect clientPlaced(x, y, w, h);
    Rect placed = MapLtrClientRectToScreen(win->hwndCanvas, clientPlaced);
    Rect canvasScreen = MapLtrClientRectToScreen(win->hwndCanvas, canvas);
    int sx = placed.x;
    int sy = placed.y;
    int maxSx = canvasScreen.x + canvasScreen.dx - w;
    int maxSy = canvasScreen.y + canvasScreen.dy - h;
    if (sx < canvasScreen.x) {
        sx = canvasScreen.x;
    }
    if (sy < canvasScreen.y) {
        sy = canvasScreen.y;
    }
    if (sx > maxSx) {
        sx = maxSx;
    }
    if (sy > maxSy) {
        sy = maxSy;
    }
    Rect screenPlaced(sx, sy, w, h);
    if (screenPlaced == tb->lastPlaced) {
        return;
    }
    bool sizeChanged = screenPlaced.dx != tb->lastPlaced.dx || screenPlaced.dy != tb->lastPlaced.dy;
    tb->lastPlaced = screenPlaced;
    SetWindowPos(tb->hwnd, HWND_TOP, sx, sy, w, h, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    // Moving preserves the toolbar's pixels. Reapplying the region on every
    // scroll forces a redraw and makes the popup flicker as it follows the page.
    if (sizeChanged) {
        UpdateFloatingPopupWindowRgn(tb->hwnd, SelPx(tb, kToolbarCornerRadius));
    }
}

static SelectionToolbar* GetOrCreateToolbar(MainWindow* win) {
    if (win->selectionToolbar) {
        return win->selectionToolbar;
    }
    RegisterSelectionToolbarClass();
    auto tb = new SelectionToolbar();
    tb->win = win;
    ApplyToolbarDpi(tb, DpiGet(win->hwndFrame));
    DWORD style = WS_POPUP;
    DWORD styleEx = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    HWND hwnd = CreateWindowEx(styleEx, kSelectionToolbarClassName, nullptr, style, 0, 0, 0, 0, win->hwndFrame, nullptr,
                               GetModuleHandle(nullptr), tb);
    if (!hwnd) {
        delete tb;
        return nullptr;
    }
    win->selectionToolbar = tb;
    return tb;
}

void ShowSelectionToolbar(MainWindow* win) {
    if (!win || !gGlobalPrefs->annotations.selectionToolbar) {
        return;
    }
    if (IsWordLookupVisible()) {
        return;
    }
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return;
    }
    if (dm->textSelection->result.len <= 0) {
        return;
    }
    Rect sel;
    if (!GetSelectionBounds(win, sel)) {
        return;
    }
    SelectionToolbar* tb = GetOrCreateToolbar(win);
    if (!tb) {
        return;
    }
    tb->tab = win->CurrentTab();
    tb->hotIndex = -1;
    tb->pressedIndex = -1;
    InitButtons(tb, win);
    ApplyToolbarDpi(tb, DpiGet(win->hwndFrame));
    LayoutToolbar(tb);
    PositionToolbar(tb, sel);
    ShowWindow(tb->hwnd, SW_SHOWNOACTIVATE);
    HwndScheduleRepaint(tb->hwnd);
}

void UpdateSelectionToolbarPosition(MainWindow* win) {
    if (!win) {
        return;
    }
    if (IsActivelySelecting(win)) {
        SelectionToolbar* activeTb = win->selectionToolbar;
        if (activeTb && activeTb->hwnd && IsWindowVisible(activeTb->hwnd)) {
            HideSelectionToolbar(win);
        }
        return;
    }
    SelectionToolbar* tb = win->selectionToolbar;
    if (!tb || !tb->hwnd || !IsWindowVisible(tb->hwnd)) {
        if (win->showSelection && SelTbCanShowToolbar(win)) {
            ShowSelectionToolbar(win);
        }
        return;
    }
    if (win->CurrentTab() != tb->tab) {
        HideSelectionToolbar(win);
        return;
    }
    Rect sel;
    if (!GetSelectionBounds(win, sel)) {
        HideSelectionToolbar(win);
        return;
    }
    // Follow every canvas frame, including small scroll steps and the final
    // frame. PositionToolbar skips unchanged screen rectangles, so stationary
    // selection/read-aloud repaints do not move or redraw the popup.
    int dpi = DpiGet(win->hwndFrame);
    if (tb->dpi != dpi) {
        ApplyToolbarDpi(tb, dpi);
        LayoutToolbar(tb);
    }
    PositionToolbar(tb, sel);
}

void RefreshSelectionToolbarTheme() {
    for (MainWindow* win : gWindows) {
        SelectionToolbar* tb = win ? win->selectionToolbar : nullptr;
        if (!tb || !tb->hwnd || !IsWindowVisible(tb->hwnd)) {
            continue;
        }
        if (tb->tip) {
            ThemeTooltip(tb->tip);
        }
        RedrawWindow(tb->hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    }
}

void HideSelectionToolbar(MainWindow* win) {
    SelectionToolbar* tb = win ? win->selectionToolbar : nullptr;
    if (!tb || !tb->hwnd) {
        return;
    }
    if (IsWindowVisible(tb->hwnd)) {
        ShowWindow(tb->hwnd, SW_HIDE);
    }
    tb->hotIndex = -1;
    tb->pressedIndex = -1;
    tb->tab = nullptr;
    tb->lastPlaced = Rect();
    if (tb->tip) {
        SendMessageW(tb->tip, TTM_POP, 0, 0);
    }
}

void DeleteSelectionToolbar(MainWindow* win) {
    SelectionToolbar* tb = win ? win->selectionToolbar : nullptr;
    if (!tb) {
        return;
    }
    if (tb->hwnd) {
        DestroyWindow(tb->hwnd);
    }
    if (tb->fontOwned && tb->font) {
        DeleteObject(tb->font);
    }
    delete tb;
    win->selectionToolbar = nullptr;
}
