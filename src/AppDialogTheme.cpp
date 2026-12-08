/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/FileUtil.h"
#include "utils/WinUtil.h"
#include "utils/Dpi.h"

#include "utils/WinDynCalls.h"

#include "Settings.h"
#include "Translations.h"
#include "AppSettings.h"
#include "Theme.h"
#include "AppDialogTheme.h"
#include "SumatraDialogs.h"
#include "DarkModeSubclass.h"
#include "resource.h"
#include "OverlayScrollbar.h"
#include "wingui/ComboBoxCustom.h"

#include <uxtheme.h>
#include <vsstyle.h>
#include <commctrl.h>

// Windows 11 push buttons stay paper-white. On Light-Warm that reads as a bright
// chip on the beige dialog; Light-White is already near white, so the same
// system button does not glare. Only eye-care chrome replaces the fill.
constexpr UINT_PTR kWarmPushButtonSubclassId = 0xA11B;
constexpr const wchar_t* kWarmPushButtonProp = L"SumatraWarmPushBtn";

struct WarmPushButtonState {
    bool hot = false;
};

static bool IsPushButton(HWND hwnd) {
    WCHAR cls[32]{};
    if (GetClassNameW(hwnd, cls, dimof(cls)) <= 0 || !str::EqI(cls, L"Button")) {
        return false;
    }
    UINT type = (UINT)GetWindowLongPtrW(hwnd, GWL_STYLE) & BS_TYPEMASK;
    return type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON;
}

static void PaintWarmPushButton(HWND hwnd, HDC hdc, bool hot) {
    RECT wr{};
    GetClientRect(hwnd, &wr);
    if (wr.right <= wr.left || wr.bottom <= wr.top) {
        return;
    }
    // Fill the button's client (including round-rect corners) with the parent
    // page color so system chrome cannot leave a white rim.
    // Dark: Options / annotations page (BackgroundColor). Light-Warm sidebar:
    // control color so the button does not sit in a darker window-color halo.
    HWND parent = GetParent(hwnd);
    bool flat = GetPropW(parent, L"SumatraRoundedDialogButtons") != nullptr;
    COLORREF page = flat ? AppDialogPanelBackgroundColor() : ThemeWindowBackgroundColor();
    if (!flat && !ThemeUsesDarkChrome()) {
        if (parent) {
            WCHAR cls[64]{};
            if (GetClassNameW(parent, cls, dimof(cls)) > 0) {
                // Wingui pages and the signature dialog are caption-colored.
                // The round-rect corners must use that same face, or the old
                // window color shows through as a darker halo.
                if (str::EqI(cls, L"SumatraWgDefaultWinClass") ||
                    (ThemeUsesEyeCareChrome() && str::EqI(cls, L"SumatraHandwrittenSignature"))) {
                    page = ThemeChromeBackgroundColor();
                }
            }
        }
    }
    {
        ScopedGdiObj<HBRUSH> pageBr(CreateSolidBrush(page));
        FillRect(hdc, &wr, pageBr);
    }

    DWORD bst = (DWORD)SendMessageW(hwnd, BM_GETSTATE, 0, 0);
    DWORD uiState = (DWORD)SendMessageW(hwnd, WM_QUERYUISTATE, 0, 0);
    bool pushed = (bst & BST_PUSHED) != 0;
    bool enabled = IsWindowEnabled(hwnd) != FALSE;
    bool focused = enabled && (bst & BST_FOCUS) != 0 && (uiState & UISF_HIDEFOCUS) == 0;
    bool dracula = flat && ThemeUsesDarkChrome() && !ThemeUsesBlackChrome();
    COLORREF fill = ThemeWindowControlBackgroundColor();
    if (ThemeUsesDarkChrome()) {
        // Options OK/Cancel face: chrome control surface, slightly lifted when hot.
        fill = ThemeChromeBackgroundColor();
    }
    if (flat) fill = page;
    if (!enabled) {
        fill = page;
    } else if (pushed) {
        fill = AccentColor(fill, 8);
    } else if (hot && ThemeUsesDarkChrome()) {
        fill = dracula ? ThemeWindowControlBackgroundColor() : AccentColor(fill, 0, 8);
    }
    int borderDelta = 32;
    if (hot || pushed) {
        borderDelta = 48;
    }
    UINT type = (UINT)GetWindowLongPtrW(hwnd, GWL_STYLE) & BS_TYPEMASK;
    LRESULT defId = SendMessageW(GetParent(hwnd), DM_GETDEFID, 0, 0);
    bool isDefault = type == BS_DEFPUSHBUTTON || (HIWORD(defId) == DC_HASDEFID && LOWORD(defId) == GetDlgCtrlID(hwnd));
    if (isDefault && enabled) {
        borderDelta = 56;
    }
    // Dark: Options edge (link tint). Light: quiet accent from the page.
    COLORREF border = ThemeUsesDarkChrome() && !flat ? AccentColor(ThemeWindowLinkColor(), (hot || pushed) ? 0 : -20)
                                                     : AccentColor(page, borderDelta);
    if (dracula && enabled) {
        border = AdjustLightness2(ThemeWindowLinkColor(), (hot || pushed || focused) ? -12 : borderDelta - 84);
    }

    RECT box = wr;
    InflateRect(&box, -1, -1);
    int rad = DpiScale(hwnd, 8);
    {
        ScopedGdiObj<HBRUSH> fillBr(CreateSolidBrush(fill));
        ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, border));
        ScopedSelectObject selBr(hdc, fillBr);
        ScopedSelectObject selPen(hdc, pen);
        RoundRect(hdc, box.left, box.top, box.right, box.bottom, rad, rad);
    }

    WCHAR text[256]{};
    GetWindowTextW(hwnd, text, dimof(text));
    HFONT font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
    HGDIOBJ oldFont = font ? SelectObject(hdc, font) : nullptr;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, enabled ? ThemeWindowTextColor() : ThemeWindowTextDisabledColor());
    DWORD flags =
        (GetPropW(hwnd, L"AnnotLeftAligned") ? DT_LEFT : DT_CENTER) | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    if ((uiState & UISF_HIDEACCEL) != 0) {
        flags |= DT_HIDEPREFIX;
    }
    if ((GetWindowLongPtrW(hwnd, GWL_STYLE) & BS_MULTILINE) != 0) {
        flags &= ~DT_SINGLELINE;
        flags |= DT_WORDBREAK;
    }
    InflateRect(&box, -DpiScale(hwnd, 4), -DpiScale(hwnd, 2));
    DrawTextW(hdc, text, -1, &box, flags);

    if (focused && !dracula) {
        InflateRect(&box, -DpiScale(hwnd, 1), -DpiScale(hwnd, 1));
        DrawFocusRect(hdc, &box);
    }
    if (oldFont) {
        SelectObject(hdc, oldFont);
    }
}

static LRESULT CALLBACK WarmPushButtonProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto* st = (WarmPushButtonState*)data;
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (GetPropW(hwnd, L"AnnotFooterAction")) {
                DoubleBuffer buffer(hwnd, ToRect(ps.rcPaint));
                PaintWarmPushButton(hwnd, buffer.GetDC(), st && st->hot);
                buffer.Flush(hdc);
            } else {
                PaintWarmPushButton(hwnd, hdc, st && st->hot);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PRINTCLIENT:
            if (GetPropW(hwnd, L"AnnotFooterAction")) {
                PaintWarmPushButton(hwnd, (HDC)wp, st && st->hot);
                return 0;
            }
            break;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            if (st && !st->hot) {
                st->hot = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        }
        case WM_MOUSELEAVE:
            if (st && st->hot) {
                st->hot = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_ENABLE:
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, WarmPushButtonProc, id);
            RemovePropW(hwnd, kWarmPushButtonProp);
            free(st);
            return DefSubclassProc(hwnd, msg, wp, lp);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void InstallWarmPushButton(HWND hwnd) {
    if (!IsPushButton(hwnd)) {
        return;
    }
    if (auto* existing = (WarmPushButtonState*)GetPropW(hwnd, kWarmPushButtonProp)) {
        // A theme refresh can install native painters above the shared painter.
        RemoveWindowSubclass(hwnd, WarmPushButtonProc, kWarmPushButtonSubclassId);
        SetWindowSubclass(hwnd, WarmPushButtonProc, kWarmPushButtonSubclassId, (DWORD_PTR)existing);
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }
    auto* st = AllocStruct<WarmPushButtonState>();
    if (!SetWindowSubclass(hwnd, WarmPushButtonProc, kWarmPushButtonSubclassId, (DWORD_PTR)st)) {
        free(st);
        return;
    }
    SetPropW(hwnd, kWarmPushButtonProp, (HANDLE)st);
    InvalidateRect(hwnd, nullptr, TRUE);
}

static void RemoveWarmPushButton(HWND hwnd) {
    auto* st = (WarmPushButtonState*)RemovePropW(hwnd, kWarmPushButtonProp);
    if (!st) {
        return;
    }
    RemoveWindowSubclass(hwnd, WarmPushButtonProc, kWarmPushButtonSubclassId);
    free(st);
    InvalidateRect(hwnd, nullptr, TRUE);
}

static void InstallWarmCombo(HWND hwnd);
constexpr const wchar_t* kWarmComboProp = L"SumatraWarmCombo";

constexpr UINT_PTR kWarmEditSubclassId = 0xA11D;
constexpr const wchar_t* kCenteredEditProp = L"SumatraCenteredEdit";

static COLORREF WarmComboPageColor(HWND hwnd);

static bool IsSingleLineEdit(HWND hwnd) {
    WCHAR cls[32]{};
    if (GetClassNameW(hwnd, cls, dimof(cls)) <= 0 || !str::EqI(cls, L"Edit")) {
        return false;
    }
    if (GetWindowLongPtrW(hwnd, GWL_STYLE) & ES_MULTILINE) {
        return false;
    }
    HWND parent = GetParent(hwnd);
    WCHAR parentCls[32]{};
    if (parent && GetClassNameW(parent, parentCls, dimof(parentCls)) > 0 && str::EqI(parentCls, L"SumatraCombo")) {
        return false;
    }
    return true;
}

static void PaintWarmEditChrome(HWND hwnd, HDC dc) {
    RECT rc{};
    GetWindowRect(hwnd, &rc);
    OffsetRect(&rc, -rc.left, -rc.top);
    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        return;
    }
    AppDialogPaintEditFrame(hwnd, dc, rc, WarmComboPageColor(hwnd), IsWindowEnabled(hwnd), GetFocus() == hwnd);
}

COLORREF AppDialogEditBackgroundColor() {
    return ThemeUsesBlackChrome() ? ThemeChromeBackgroundColor() : ThemeWindowControlBackgroundColor();
}

void AppDialogPaintEditFrame(HWND hwnd, HDC dc, const RECT& rc, COLORREF page, bool enabled, bool focused) {
    COLORREF border = ThemeUsesDarkChrome() ? AccentColor(ThemeWindowLinkColor(), focused ? 0 : -20)
                                            : AccentColor(page, focused ? 56 : 32);
    COLORREF fill = AppDialogEditBackgroundColor();
    if (!enabled) {
        fill = page;
    }
    {
        ScopedGdiObj<HBRUSH> pageBr(CreateSolidBrush(page));
        FillRect(dc, &rc, pageBr);
    }
    int rad = DpiScale(hwnd, 8);
    int h = rc.bottom - rc.top;
    if (rad > h - 2) {
        rad = std::max(2, h - 2);
    }
    ScopedGdiObj<HBRUSH> fillBr(CreateSolidBrush(fill));
    ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, border));
    ScopedSelectObject selBr(dc, fillBr);
    ScopedSelectObject selPen(dc, pen);
    // Draw in window coordinates; the text client is excluded by the caller.
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, rad, rad);
}

static void PaintWarmEditFrame(HWND hwnd) {
    HDC dc = GetWindowDC(hwnd);
    if (!dc) return;
    RECT window{};
    GetWindowRect(hwnd, &window);
    RECT client{};
    GetClientRect(hwnd, &client);
    POINT origin{};
    ClientToScreen(hwnd, &origin);
    OffsetRect(&client, origin.x - window.left, origin.y - window.top);
    ExcludeClipRect(dc, client.left, client.top, client.right, client.bottom);
    PaintWarmEditChrome(hwnd, dc);
    ReleaseDC(hwnd, dc);
}

static LRESULT CALLBACK WarmEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    switch (msg) {
        case WM_NCCALCSIZE: {
            // Native text, selection and caret drawing must stay off the rim.
            RECT* rc = wp ? &((NCCALCSIZE_PARAMS*)lp)->rgrc[0] : (RECT*)lp;
            // Reserve the whole corner radius horizontally; a thin vertical
            // rim keeps compact single-line fields tall enough for their font.
            InflateRect(rc, -std::max(4, DpiScale(hwnd, 4)), -std::max(1, DpiScale(hwnd, 1)));
            if (GetPropW(hwnd, kCenteredEditProp)) {
                HDC dc = GetDC(hwnd);
                if (dc) {
                    TEXTMETRICW metrics{};
                    bool measured = false;
                    {
                        ScopedSelectObject font(dc, GetWindowFont(hwnd));
                        measured = GetTextMetricsW(dc, &metrics);
                    }
                    ReleaseDC(hwnd, dc);
                    if (measured) {
                        int extra = std::max(0L, rc->bottom - rc->top - metrics.tmHeight);
                        rc->top += extra / 2;
                        rc->bottom -= extra - extra / 2;
                    }
                }
            }
            return 0;
        }
        case WM_SETFONT: {
            LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
            if (GetPropW(hwnd, kCenteredEditProp)) {
                SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            }
            return result;
        }
        case WM_NCPAINT:
            PaintWarmEditFrame(hwnd);
            return 0;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_ENABLE: {
            LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
            PaintWarmEditFrame(hwnd);
            return result;
        }
        case WM_NCDESTROY:
            RemovePropW(hwnd, kCenteredEditProp);
            RemoveWindowSubclass(hwnd, WarmEditProc, id);
            break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void InstallWarmEdit(HWND hwnd) {
    if (!IsSingleLineEdit(hwnd)) {
        return;
    }
    // Center the native editing strip, so text, selection and caret share
    // one layout inside the custom frame. Preserve explicit opt-outs when
    // reapplying the theme to an already styled control.
    if (!GetPropW(hwnd, L"SumatraWarmEdit")) {
        SetPropW(hwnd, kCenteredEditProp, (HANDLE)1);
    }
    // Our non-client painter owns the frame, including after theme refresh.
    DarkMode::removeCustomBorderForListBoxOrEditCtrlSubclass(hwnd);
    SetWindowTheme(hwnd, L"", L"");
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    ex &= ~(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_WINDOWEDGE);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex);
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    style &= ~WS_BORDER;
    SetWindowLongPtrW(hwnd, GWL_STYLE, style);

    if (GetPropW(hwnd, L"SumatraWarmEdit")) {
        RemoveWindowSubclass(hwnd, WarmEditProc, kWarmEditSubclassId);
        SetWindowSubclass(hwnd, WarmEditProc, kWarmEditSubclassId, 0);
    } else {
        if (SetWindowSubclass(hwnd, WarmEditProc, kWarmEditSubclassId, 0)) {
            SetPropW(hwnd, L"SumatraWarmEdit", (HANDLE)1);
        }
    }
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    int pad = DpiScale(hwnd, 3);
    SendMessageW(hwnd, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(pad, pad));
}

void AppDialogStyleEdit(HWND hwnd, bool verticallyCenter) {
    InstallWarmEdit(hwnd);
    if (!IsSingleLineEdit(hwnd)) return;
    if (verticallyCenter)
        SetPropW(hwnd, kCenteredEditProp, (HANDLE)1);
    else
        RemovePropW(hwnd, kCenteredEditProp);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

static LRESULT CALLBACK ThemedProgressProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, ThemedProgressProc, id);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    bool themed = ThemeUsesEyeCareChrome() || ThemeUsesDarkChrome();
    bool marquee = (GetWindowLongPtrW(hwnd, GWL_STYLE) & PBS_MARQUEE) != 0;
    if (themed && !marquee && msg == WM_ERASEBKGND) return 1;
    if (themed && !marquee && (msg == WM_PAINT || msg == WM_PRINTCLIENT)) {
        PAINTSTRUCT ps{};
        HDC dc = msg == WM_PAINT ? BeginPaint(hwnd, &ps) : (HDC)wp;
        Rect client = ClientRect(hwnd);
        if (dc && client.dx > 0 && client.dy > 0) {
            DoubleBuffer buffer(hwnd, client);
            RECT track = ToRECT(client);
            ScopedGdiObj<HBRUSH> background(CreateSolidBrush(ThemeWindowControlBackgroundColor()));
            FillRect(buffer.GetDC(), &track, background);
            PBRANGE range{};
            SendMessageW(hwnd, PBM_GETRANGE, 0, (LPARAM)&range);
            int position = (int)SendMessageW(hwnd, PBM_GETPOS, 0, 0);
            if (range.iHigh > range.iLow && position > range.iLow) {
                RECT completed = track;
                completed.right = (LONG)((i64)client.dx * (limitValue(position, range.iLow, range.iHigh) - range.iLow) /
                                         (range.iHigh - range.iLow));
                int state = (int)SendMessageW(hwnd, PBM_GETSTATE, 0, 0);
                COLORREF color = state == PBST_ERROR     ? RGB(190, 60, 48)
                                 : state == PBST_PAUSED  ? RGB(170, 126, 24)
                                 : IsWindowEnabled(hwnd) ? ThemeWindowLinkColor()
                                                         : ThemeWindowTextDisabledColor();
                ScopedGdiObj<HBRUSH> fill(CreateSolidBrush(color));
                FillRect(buffer.GetDC(), &completed, fill);
            }
            buffer.Flush(dc, msg == WM_PAINT ? &ps.rcPaint : nullptr);
        }
        if (msg == WM_PAINT) EndPaint(hwnd, &ps);
        return 0;
    }
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == PBM_SETPOS || msg == PBM_DELTAPOS || msg == PBM_SETRANGE || msg == PBM_SETRANGE32 ||
        msg == PBM_SETSTATE || msg == WM_ENABLE || msg == WM_THEMECHANGED)
        InvalidateRect(hwnd, nullptr, FALSE);
    return result;
}

static BOOL CALLBACK SyncWarmPushButton(HWND child, LPARAM warm) {
    WCHAR className[64]{};
    if (GetClassNameW(child, className, dimof(className)) && str::EqI(className, PROGRESS_CLASSW)) {
        SetWindowSubclass(child, ThemedProgressProc, 0xA123, 0);
        InvalidateRect(child, nullptr, FALSE);
    }
    // Dropdown faces share one painter in all four themes, including White.
    // Theme tokens supply the colors; only push-button treatment is Warm-only.
    InstallWarmCombo(child);
    InstallWarmEdit(child);
    if (warm) {
        InstallWarmPushButton(child);
    } else {
        if (GetPropW(child, kWarmPushButtonProp)) {
            RemoveWarmPushButton(child);
        }
    }
    return TRUE;
}

// Win11 drop-down lists stay paper-white, same as the push buttons. The closed
// face is themed in WM_PAINT, so a parent CTLCOLOR brush never reaches it.
constexpr UINT_PTR kWarmComboSubclassId = 0xA11C;

struct WarmComboState {
    bool hot = false;
    COLORREF brushCol = CLR_INVALID;
    HBRUSH brush = nullptr;
};

static bool IsDropDownList(HWND hwnd) {
    WCHAR cls[32]{};
    if (GetClassNameW(hwnd, cls, dimof(cls)) <= 0 || !str::EqI(cls, L"SumatraCombo")) {
        return false;
    }
    UINT type = (UINT)GetWindowLongPtrW(hwnd, GWL_STYLE) & CBS_DROPDOWNLIST;
    return type == CBS_DROPDOWNLIST || type == CBS_DROPDOWN;
}

static HBRUSH WarmComboBrush(WarmComboState* st, COLORREF col) {
    if (!st) {
        return nullptr;
    }
    if (st->brush && st->brushCol == col) {
        return st->brush;
    }
    DeleteObject(st->brush);
    st->brush = CreateSolidBrush(col);
    st->brushCol = col;
    return st->brush;
}

static COLORREF WarmComboPageColor(HWND hwnd) {
    COLORREF page = ThemeWindowBackgroundColor();
    // Dark: keep the Options / annotations page color so the purple edge sits
    // on the same surface as Note. Light-Warm sidebar uses control color.
    if (ThemeUsesDarkChrome()) {
        return page;
    }
    HWND parent = GetParent(hwnd);
    if (!parent) {
        return page;
    }
    if (GetPropW(parent, L"SumatraAppDialogPanel")) {
        return AppDialogPanelBackgroundColor();
    }
    WCHAR cls[64]{};
    if (GetPropW(parent, L"SumatraCustomTree") ||
        (GetClassNameW(parent, cls, dimof(cls)) > 0 && str::EqI(cls, WC_TREEVIEWW))) {
        return ThemeSidebarBackgroundColor();
    }
    if (GetClassNameW(parent, cls, dimof(cls)) > 0 &&
        (str::EqI(cls, L"SumatraWgDefaultWinClass") || str::EqI(cls, L"#32770"))) {
        page = ThemeWindowControlBackgroundColor();
    }
    return page;
}

static void WarmComboClosedFaceRect(HWND hwnd, RECT* out);

// Closed-face chevron, shared by the painter and the editable inset. The list
// combos have no child edit, so this rect is the whole arrow. An editable
// combo's edit must end at textRight or it paints over the left of the same v.
struct WarmComboFace {
    RECT box{};
    RECT arrow{};
    int textRight = 0;
};

static bool WarmComboFaceMetrics(HWND hwnd, WarmComboFace* out) {
    RECT face{};
    WarmComboClosedFaceRect(hwnd, &face);
    if (face.right <= face.left + DpiScale(hwnd, 24) || face.bottom <= face.top) {
        return false;
    }
    // A not-yet-shown combo reports the dropped-list height. Don't lock the
    // edit to that, or the closed face never gets a real chevron gap.
    if (face.bottom - face.top > DpiScale(hwnd, 48)) {
        return false;
    }
    RECT box = face;
    InflateRect(&box, -1, -1);
    int halfArrow = std::max(1, DpiScale(hwnd, 7) / 2);
    int aw = halfArrow * 2;
    int ax = box.right - DpiScale(hwnd, 10) - aw;
    out->box = box;
    out->arrow = RECT{ax - DpiScale(hwnd, 3), box.top, ax + aw + DpiScale(hwnd, 3), box.bottom};
    out->textRight = ax - DpiScale(hwnd, 4);
    return out->textRight > box.left + DpiScale(hwnd, 12);
}

static bool DesiredComboEditRect(HWND combo, RECT* out) {
    COMBOBOXINFO info{sizeof(info)};
    if (!GetAppComboBoxInfo(combo, &info) || info.rcButton.bottom <= 0) {
        return false;
    }
    WarmComboFace face{};
    if (!WarmComboFaceMetrics(combo, &face)) {
        return false;
    }
    // Same closed face as a dropdown list. The edit fills only the text, and
    // stops where that list's text stops, so it cannot cover the chevron.
    // Keep the edit outside the rounded corner, including at fractional DPI.
    int inset = std::max(2, DpiScale(combo, 2));
    out->left = std::max(3, DpiScale(combo, 5));
    out->top = inset;
    out->right = face.textRight;
    out->bottom = (int)info.rcButton.bottom - inset;
    return out->right > out->left + DpiScale(combo, 12) && out->bottom > out->top + DpiScale(combo, 8);
}

static LRESULT CALLBACK WarmComboEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    // The combo face already draws the rounded rim. The inner edit's own
    // non-client border is the broken left edge on editable combos.
    if (msg == WM_NCPAINT) {
        return 0;
    }
    // The combo puts the edit back over the stroke and the chevron after we
    // move it. Clamp every position change.
    if (msg == WM_WINDOWPOSCHANGING) {
        auto* pos = (WINDOWPOS*)lp;
        RECT want{};
        if (pos && !(pos->flags & SWP_HIDEWINDOW) && DesiredComboEditRect(GetParent(hwnd), &want)) {
            pos->x = want.left;
            pos->y = want.top;
            pos->cx = want.right - want.left;
            pos->cy = want.bottom - want.top;
            pos->flags &= ~(SWP_NOMOVE | SWP_NOSIZE);
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void AppDialogInsetComboEdit(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) {
        return;
    }
    if ((GetWindowLongPtrW(hwnd, GWL_STYLE) & CBS_DROPDOWNLIST) != CBS_DROPDOWN) {
        return;
    }
    COMBOBOXINFO info{sizeof(info)};
    if (!GetAppComboBoxInfo(hwnd, &info) || !info.hwndItem || info.rcButton.right <= info.rcButton.left) {
        return;
    }
    HWND edit = info.hwndItem;
    // The native edit covers the rounded stroke. Dropdown-list faces have no
    // child edit, which is why only these combos lose the left edge.
    RECT want{};
    if (!DesiredComboEditRect(hwnd, &want)) {
        return;
    }
    int left = want.left;
    int top = want.top;
    int right = want.right;
    int bottom = want.bottom;
    RECT cur{};
    GetWindowRect(edit, &cur);
    MapWindowPoints(HWND_DESKTOP, hwnd, (POINT*)&cur, 2);
    bool placed = cur.left == left && cur.top == top && cur.right == right && cur.bottom == bottom;
    DWORD_PTR unused = 0;
    BOOL subclassed = GetWindowSubclass(edit, WarmComboEditProc, kWarmComboSubclassId, &unused);
    if (placed && subclassed) {
        return;
    }
    if (!subclassed) {
        if (DynSetWindowTheme) {
            DynSetWindowTheme(edit, L"", L"");
        }
        LONG_PTR ex = GetWindowLongPtrW(edit, GWL_EXSTYLE);
        ex &= ~(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_WINDOWEDGE);
        SetWindowLongPtrW(edit, GWL_EXSTYLE, ex);
        SetWindowSubclass(edit, WarmComboEditProc, kWarmComboSubclassId, 0);
        // Closed list text starts DpiScale(8) from the face. The edit is already inset.
        int pad = std::max(0, DpiScale(hwnd, 8) - left);
        SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(pad, DpiScale(hwnd, 4)));
    }
    if (!placed) {
        SetWindowPos(edit, nullptr, left, top, right - left, bottom - top,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

static void AlignComboEditText(HWND hwnd) {
    AppDialogInsetComboEdit(hwnd);
}

static void WarmComboClosedFaceRect(HWND hwnd, RECT* out) {
    GetClientRect(hwnd, out);
    if (out->bottom <= DpiScale(hwnd, 48)) return;
    // Some layouts retain the dropped height and clip the window to its face.
    COMBOBOXINFO info{sizeof(info)};
    if (GetAppComboBoxInfo(hwnd, &info) && info.rcButton.bottom > 0) {
        out->bottom = info.rcButton.bottom + 1;
    }
}
void AppDialogComboClosedFaceRect(HWND combo, RECT* rect) {
    WarmComboClosedFaceRect(combo, rect);
}

static void PaintWarmCombo(HWND hwnd, HDC hdc, bool hot) {
    RECT wr{};
    WarmComboClosedFaceRect(hwnd, &wr);
    if (wr.right <= wr.left || wr.bottom <= wr.top) {
        return;
    }
    bool editable = (GetWindowLongPtrW(hwnd, GWL_STYLE) & CBS_DROPDOWNLIST) == CBS_DROPDOWN;
    int savedDc = SaveDC(hdc);
    if (editable) {
        COMBOBOXINFO info{};
        info.cbSize = sizeof(info);
        if (GetAppComboBoxInfo(hwnd, &info) && info.hwndItem) {
            // Clip the edit window, not rcItem. rcItem includes the left stroke.
            RECT er{};
            GetWindowRect(info.hwndItem, &er);
            MapWindowPoints(HWND_DESKTOP, hwnd, (POINT*)&er, 2);
            ExcludeClipRect(hdc, er.left, er.top, er.right, er.bottom);
        }
    }
    COLORREF page = WarmComboPageColor(hwnd);
    {
        ScopedGdiObj<HBRUSH> pageBr(CreateSolidBrush(page));
        FillRect(hdc, &wr, pageBr);
    }

    bool dropped = SendMessageW(hwnd, CB_GETDROPPEDSTATE, 0, 0) != 0;
    bool enabled = IsWindowEnabled(hwnd) != FALSE;
    bool focused = enabled && GetFocus() == hwnd;
    // Light themes: ignore hover for the closed face. Border-delta changes on
    // enter/leave were the remaining flash after the leave-loop fix.
    bool hotVisual = hot && ThemeUsesDarkChrome();
    COLORREF fill = AppDialogEditBackgroundColor();
    if (!enabled) {
        fill = page;
    } else if (dropped) {
        fill = AccentColor(fill, 8);
    } else if (hotVisual) {
        fill = AccentColor(fill, 0, 8);
    }
    int borderDelta = 32;
    if (hotVisual || dropped) {
        borderDelta = 48;
    }
    if (focused) {
        borderDelta = 56;
    }
    // Dark: same purple edge as Note / Options (DarkMode setEdgeColor).
    COLORREF border = ThemeUsesDarkChrome()
                          ? AccentColor(ThemeWindowLinkColor(), (hotVisual || dropped || focused) ? 0 : -20)
                          : AccentColor(page, borderDelta);

    RECT box = wr;
    InflateRect(&box, -1, -1);
    int rad = DpiScale(hwnd, 8);
    {
        ScopedGdiObj<HBRUSH> fillBr(CreateSolidBrush(fill));
        ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, border));
        ScopedSelectObject selBr(hdc, fillBr);
        ScopedSelectObject selPen(hdc, pen);
        RoundRect(hdc, box.left, box.top, box.right, box.bottom, rad, rad);
    }

    COLORREF ink = enabled ? ThemeWindowTextColor() : ThemeWindowTextDisabledColor();
    WarmComboFace face{};
    if (!WarmComboFaceMetrics(hwnd, &face)) {
        face.box = box;
        face.arrow = box;
        face.textRight = box.right - DpiScale(hwnd, 22);
    }
    {
        // Same chevron, same rect, as the dropdown-list faces.
        ScopedSelectObject arrowFont(hdc, GetWindowFont(hwnd));
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, ink);
        DrawTextW(hdc, L"\u02c5", -1, &face.arrow, DT_NOPREFIX | DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    WCHAR text[256]{};
    GetWindowTextW(hwnd, text, dimof(text));
    HFONT font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
    HGDIOBJ oldFont = font ? SelectObject(hdc, font) : nullptr;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, ink);
    RECT textRc = box;
    textRc.left += DpiScale(hwnd, 8);
    textRc.right = face.textRight;
    if (editable) {
        // The child edit owns the value, not the combo face painter.
    } else if (GetWindowLongW(hwnd, GWL_STYLE) & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) {
        // Preserve owner-drawn values (e.g. annotation icon previews) on the
        // closed face too, instead of replacing them with plain window text.
        DRAWITEMSTRUCT item{};
        item.CtlType = ODT_COMBOBOX;
        item.CtlID = GetDlgCtrlID(hwnd);
        item.itemID = (UINT)SendMessageW(hwnd, CB_GETCURSEL, 0, 0);
        item.itemAction = ODA_DRAWENTIRE;
        item.itemState = ODS_COMBOBOXEDIT | (enabled ? 0 : ODS_DISABLED);
        item.hwndItem = hwnd;
        item.hDC = hdc;
        item.rcItem = textRc;
        item.rcItem.left = box.left + 2;
        // Owner drawing fills its rectangle: keep it off the rounded rim.
        InflateRect(&item.rcItem, 0, -DpiScale(hwnd, 2));
        item.itemData = SendMessageW(hwnd, CB_GETITEMDATA, item.itemID, 0);
        int saved = SaveDC(hdc);
        IntersectClipRect(hdc, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom);
        SendMessageW(GetParent(hwnd), WM_DRAWITEM, item.CtlID, (LPARAM)&item);
        RestoreDC(hdc, saved);
    } else {
        DrawTextW(hdc, text, -1, &textRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if (oldFont) {
        SelectObject(hdc, oldFont);
    }
    RestoreDC(hdc, savedDc);
}

static LRESULT CALLBACK WarmComboProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto* st = (WarmComboState*)data;
    switch (msg) {
        case WM_NCCALCSIZE:
            // The rounded client face is the only frame. Do not reserve the
            // native combo's square non-client rim around it.
            return 0;
        case WM_SIZE:
        case WM_SETFONT:
        case WM_THEMECHANGED:
        case CB_SETITEMHEIGHT: {
            LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
            AlignComboEditText(hwnd);
            return result;
        }
        case WM_PARENTNOTIFY:
            if (LOWORD(wp) == WM_CREATE) {
                // SetWindowTheme recreates the edit after the first inset.
                AlignComboEditText(hwnd);
            }
            break;
        case WM_PAINT: {
            // First show lays the edit out before the arrow button exists, so
            // the edit covers the chevron. Theme switches redo this after the
            // button is real; do the same before the first paint.
            AppDialogInsetComboEdit(hwnd);
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT face{};
            WarmComboClosedFaceRect(hwnd, &face);
            int fw = face.right - face.left;
            int fh = face.bottom - face.top;
            if (fw > 0 && fh > 0) {
                HDC mem = CreateCompatibleDC(hdc);
                HBITMAP bmp = CreateCompatibleBitmap(hdc, fw, fh);
                HGDIOBJ oldBmp = SelectObject(mem, bmp);
                SetWindowOrgEx(mem, face.left, face.top, nullptr);
                PaintWarmCombo(hwnd, mem, st && st->hot);
                BitBlt(hdc, face.left, face.top, fw, fh, mem, face.left, face.top, SRCCOPY);
                SelectObject(mem, oldBmp);
                DeleteObject(bmp);
                DeleteDC(mem);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_PRINTCLIENT:
            PaintWarmCombo(hwnd, (HDC)wp, st && st->hot);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_NCPAINT:
            // Our WM_PAINT face is the border. The unthemed combo frame is a
            // second, square rim and is what the screenshots mark as broken.
            return 0;
        case WM_CTLCOLOREDIT: {
            COLORREF fill = AppDialogEditBackgroundColor();
            SetTextColor((HDC)wp, IsWindowEnabled(hwnd) ? ThemeWindowTextColor() : ThemeWindowTextDisabledColor());
            SetBkColor((HDC)wp, fill);
            HBRUSH br = WarmComboBrush(st, fill);
            return (LRESULT)br;
        }
        case WM_CTLCOLORLISTBOX: {
            COLORREF fill = ThemeWindowControlBackgroundColor();
            SetTextColor((HDC)wp, ThemeWindowTextColor());
            SetBkColor((HDC)wp, fill);
            HBRUSH br = WarmComboBrush(st, fill);
            return (LRESULT)br;
        }
        case WM_MOUSEMOVE: {
            // TrackMouseEvent cancels on the next mouse message. Re-arm every
            // move or we get leave→enter loops and the closed face shakes.
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            if (st && !st->hot) {
                st->hot = true;
                // Light themes keep a constant closed face; only dark paints hover.
                if (ThemeUsesDarkChrome()) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            // Native combo paints its own hot face from mouse-move; skip it so
            // our closed face is the only paint.
            return 0;
        }
        case WM_MOUSELEAVE:
            if (st && st->hot) {
                st->hot = false;
                if (ThemeUsesDarkChrome()) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_ENABLE:
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, WarmComboProc, id);
            RemovePropW(hwnd, kWarmComboProp);
            if (st) {
                DeleteObject(st->brush);
                free(st);
            }
            return DefSubclassProc(hwnd, msg, wp, lp);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void ThemeWarmComboListScrollBar(HWND combo) {
    InstallCustomComboDropdown(combo);
}

static void InstallWarmCombo(HWND hwnd) {
    WCHAR ownClass[32]{};
    GetClassNameW(hwnd, ownClass, dimof(ownClass));
    if (str::Eq(ownClass, L"SumatraCombo")) {
        InvalidateRect(hwnd, nullptr, TRUE);
        return;
    }
    if (!IsDropDownList(hwnd)) {
        return;
    }
    // Only the closed-face painter owns the frame. Native styles can leave
    // a square rim outside its rounded stroke, even with WM_NCPAINT handled.
    DarkMode::removeComboBoxCtrlSubclass(hwnd);
    SetWindowTheme(hwnd, L"", L"");
    SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) & ~WS_BORDER);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE,
                      GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & ~(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_WINDOWEDGE));
    AlignComboEditText(hwnd);
    if (auto* existing = (WarmComboState*)GetPropW(hwnd, kWarmComboProp)) {
        // Theme refresh may have put another painter above us. Reinstall at
        // the top so all controls on the page keep the same final painter.
        RemoveWindowSubclass(hwnd, WarmComboProc, kWarmComboSubclassId);
        SetWindowSubclass(hwnd, WarmComboProc, kWarmComboSubclassId, (DWORD_PTR)existing);
        ThemeWarmComboListScrollBar(hwnd);
        InvalidateRect(hwnd, nullptr, TRUE);
        return;
    }
    // Configure the separate list window once. Changing its theme from
    // WM_CTLCOLORLISTBOX triggers another repaint and makes hovered rows flicker.
    ThemeWarmComboListScrollBar(hwnd);
    auto* st = AllocStruct<WarmComboState>();
    if (!SetWindowSubclass(hwnd, WarmComboProc, kWarmComboSubclassId, (DWORD_PTR)st)) {
        free(st);
        return;
    }
    SetPropW(hwnd, kWarmComboProp, (HANDLE)st);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    InvalidateRect(hwnd, nullptr, TRUE);
}

static void PaintWarmCheckbox(HWND hwnd, HDC dc) {
    Rect client = ClientRect(hwnd);
    if (!IsWindowEnabled(hwnd)) {
        COLORREF bg = AppDialogPanelBackgroundColor();
        COLORREF fg = ThemeWindowTextColor();
        auto mix = [](int a, int b, int amount) { return (a * (100 - amount) + b * amount) / 100; };
        auto tint = [&](int amount) {
            return RGB(mix(GetRValue(bg), GetRValue(fg), amount), mix(GetGValue(bg), GetGValue(fg), amount),
                       mix(GetBValue(bg), GetBValue(fg), amount));
        };
        RECT rc = ToRECT(client);
        ScopedGdiObj<HBRUSH> brush(CreateSolidBrush(bg));
        FillRect(dc, &rc, brush);
        int size = DpiScale(hwnd, 13);
        int y = std::max(0, (client.dy - size) / 2);
        DWORD style = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE);
        int x = (style & BS_LEFTTEXT) ? client.dx - size : 0;
        ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, tint(28)));
        ScopedSelectObject selectPen(dc, pen);
        ScopedSelectObject selectBrush(dc, brush);
        UINT type = style & BS_TYPEMASK;
        if (type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON)
            Ellipse(dc, x, y, x + size, y + size);
        else
            RoundRect(dc, x, y, x + size, y + size, DpiScale(hwnd, 3), DpiScale(hwnd, 3));
        WCHAR label[512]{};
        GetWindowTextW(hwnd, label, dimof(label));
        if (style & BS_LEFTTEXT)
            rc.right -= size + DpiScale(hwnd, 4);
        else
            rc.left += size + DpiScale(hwnd, 4);
        ScopedSelectFont font(dc, GetWindowFont(hwnd));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, tint(48));
        DrawTextW(dc, label, -1, &rc, DT_SINGLELINE | DT_VCENTER);
        return;
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = client.dx;
    info.bmiHeader.biHeight = -client.dy;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    HDC memory = CreateCompatibleDC(dc);
    if (!bitmap || !memory) {
        if (bitmap) DeleteObject(bitmap);
        if (memory) DeleteDC(memory);
        DefSubclassProc(hwnd, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT);
        return;
    }
    HGDIOBJ old = SelectObject(memory, bitmap);
    RECT rect{0, 0, client.dx, client.dy};
    ScopedGdiObj<HBRUSH> background(CreateSolidBrush(AppDialogPanelBackgroundColor()));
    FillRect(memory, &rect, background);
    // Keep the native glyph, label, focus cue and all native interaction states.
    DefSubclassProc(hwnd, WM_PRINTCLIENT, (WPARAM)memory, PRF_CLIENT);
    GdiFlush();
    SIZE glyph{DpiScale(hwnd, 13), DpiScale(hwnd, 13)};
    HTHEME theme = OpenThemeData(hwnd, L"Button");
    if (theme) {
        UINT type = (UINT)GetWindowLongPtrW(hwnd, GWL_STYLE) & BS_TYPEMASK;
        int part = (type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON) ? BP_RADIOBUTTON : BP_CHECKBOX;
        GetThemePartSize(theme, memory, part, CBS_UNCHECKEDNORMAL, nullptr, TS_TRUE, &glyph);
        CloseThemeData(theme);
    }
    DWORD style = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE);
    int left = (style & BS_LEFTTEXT) ? client.dx - glyph.cx : 0;
    int top = (client.dy - glyph.cy) / 2;
    COLORREF paper = ThemeWindowControlBackgroundColor();
    auto* pixels = (DWORD*)bits;
    for (int y = std::max(0, top); y < std::min(client.dy, top + (int)glyph.cy); y++) {
        for (int x = std::max(0, left); x < std::min(client.dx, left + (int)glyph.cx); x++) {
            DWORD& pixel = pixels[y * client.dx + x];
            int b = pixel & 255, g = (pixel >> 8) & 255, r = (pixel >> 16) & 255;
            int low = std::min(r, std::min(g, b)), high = std::max(r, std::max(g, b));
            if (low < 210 || high - low > 8) continue;
            // Tint light gray interiors as well as pure white.
            auto tint = [](int value, int target) { return value * target / 255; };
            pixel = (pixel & 0xff000000) | ((DWORD)tint(r, GetRValue(paper)) << 16) |
                    ((DWORD)tint(g, GetGValue(paper)) << 8) | (DWORD)tint(b, GetBValue(paper));
        }
    }
    BitBlt(dc, 0, 0, client.dx, client.dy, memory, 0, 0, SRCCOPY);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

static LRESULT CALLBACK WarmCheckboxProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    bool painting = msg == WM_PAINT || msg == WM_PRINTCLIENT || msg == WM_ERASEBKGND;
    bool unchecked = painting && DefSubclassProc(hwnd, BM_GETCHECK, 0, 0) == BST_UNCHECKED;
    if (ThemeUsesEyeCareChrome() && unchecked) {
        if (msg == WM_ERASEBKGND) return 1;
        if (msg == WM_PAINT) {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            Rect rect = ClientRect(hwnd);
            if (rect.dx > 0 && rect.dy > 0) {
                DoubleBuffer buffer(hwnd, rect);
                PaintWarmCheckbox(hwnd, buffer.GetDC());
                buffer.Flush(dc, &ps.rcPaint);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        if (msg == WM_PRINTCLIENT) {
            PaintWarmCheckbox(hwnd, (HDC)wp);
            return 0;
        }
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, WarmCheckboxProc, id);
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == BM_SETCHECK || msg == BM_SETSTATE || msg == WM_ENABLE || msg == WM_SETFOCUS || msg == WM_KILLFOCUS ||
        msg == WM_UPDATEUISTATE)
        InvalidateRect(hwnd, nullptr, FALSE);
    return result;
}

static LRESULT CALLBACK WarmGroupboxProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, WarmGroupboxProc, id);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (ThemeUsesEyeCareChrome() && msg == WM_ERASEBKGND) return 1;
    if (ThemeUsesEyeCareChrome() && (msg == WM_PAINT || msg == WM_PRINTCLIENT)) {
        PAINTSTRUCT ps{};
        HDC dc = msg == WM_PAINT ? BeginPaint(hwnd, &ps) : (HDC)wp;
        RECT client{};
        GetClientRect(hwnd, &client);
        ScopedSelectObject font(dc, GetWindowFont(hwnd));
        TEXTMETRICW metrics{};
        GetTextMetricsW(dc, &metrics);
        RECT border = client;
        border.top += metrics.tmHeight / 2;
        border.right--;
        border.bottom--;
        COLORREF panel = AppDialogPanelBackgroundColor();
        ScopedGdiObj<HBRUSH> background(CreateSolidBrush(panel));
        // Clear only the rim and caption band, leaving sibling controls intact.
        RECT top = client;
        top.bottom = std::min(client.bottom, metrics.tmHeight + 2);
        FillRect(dc, &top, background);
        RECT left{client.left, top.bottom, client.left + 3, client.bottom};
        RECT right{client.right - 3, top.bottom, client.right, client.bottom};
        RECT bottom{client.left, client.bottom - 3, client.right, client.bottom};
        FillRect(dc, &left, background);
        FillRect(dc, &right, background);
        FillRect(dc, &bottom, background);
        ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, AccentColor(panel, 18)));
        {
            ScopedSelectObject selectPen(dc, pen);
            ScopedSelectObject selectBrush(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, border.left, border.top, border.right, border.bottom);
        }
        WCHAR text[256]{};
        GetWindowTextW(hwnd, text, dimof(text));
        RECT label{DpiScale(hwnd, 6), 0, client.right, metrics.tmHeight};
        DrawTextW(dc, text, -1, &label, DT_CALCRECT | DT_SINGLELINE);
        label.right += DpiScale(hwnd, 4);
        FillRect(dc, &label, background);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, IsWindowEnabled(hwnd) ? ThemeWindowTextColor() : ThemeWindowTextDisabledColor());
        UINT flags = DT_SINGLELINE;
        if (SendMessageW(hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL) flags |= DT_HIDEPREFIX;
        DrawTextW(dc, text, -1, &label, flags);
        if (msg == WM_PAINT) EndPaint(hwnd, &ps);
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}
void AppDialogUseRoundedButtons(HWND hwnd) {
    SetPropW(hwnd, L"SumatraRoundedDialogButtons", (HANDLE)1);
    AppDialogSyncWarmPushButtons(hwnd);
}

void AppDialogSyncWarmPushButtons(HWND hwnd) {
    if (!hwnd) {
        return;
    }
    // Light-Warm: replace paper-white Win11 chips. Dark: replace the white
    // system push-button rim (Delete / Export / Save / Options OK).
    bool paintPush =
        ThemeUsesEyeCareChrome() || ThemeUsesDarkChrome() || GetPropW(hwnd, L"SumatraRoundedDialogButtons");
    EnumChildWindows(
        hwnd,
        [](HWND child, LPARAM) -> BOOL {
            WCHAR cls[32]{};
            GetClassNameW(child, cls, dimof(cls));
            if (str::EqI(cls, L"SumatraCombo")) InstallCustomComboDropdown(child);
            return TRUE;
        },
        0);
    EnumChildWindows(hwnd, SyncWarmPushButton, paintPush ? 1 : 0);
    EnumChildWindows(
        hwnd,
        [](HWND child, LPARAM) -> BOOL {
            WCHAR cls[32]{};
            if (GetClassNameW(child, cls, dimof(cls)) <= 0 || !str::EqI(cls, L"Button")) return TRUE;
            UINT type = (UINT)GetWindowLongPtrW(child, GWL_STYLE) & BS_TYPEMASK;
            if (type == BS_GROUPBOX) {
                if (ThemeUsesEyeCareChrome())
                    SetWindowSubclass(child, WarmGroupboxProc, 0xA124, 0);
                else
                    RemoveWindowSubclass(child, WarmGroupboxProc, 0xA124);
                InvalidateRect(child, nullptr, FALSE);
                return TRUE;
            }
            if (type != BS_CHECKBOX && type != BS_AUTOCHECKBOX && type != BS_3STATE && type != BS_AUTO3STATE &&
                type != BS_RADIOBUTTON && type != BS_AUTORADIOBUTTON)
                return TRUE;
            if (ThemeUsesEyeCareChrome())
                SetWindowSubclass(child, WarmCheckboxProc, 0xA122, 0);
            else
                RemoveWindowSubclass(child, WarmCheckboxProc, 0xA122);
            InvalidateRect(child, nullptr, FALSE);
            return TRUE;
        },
        0);
}

void AppDialogFonts::CreateForHwnd(HWND hwnd) {
    CreateForDpi(DpiGetForHwnd(hwnd));
}

void AppDialogFonts::CreateForDpi(int dpi) {
    Destroy();
    if (dpi <= 0) {
        dpi = 96;
    }
    LOGFONTW lf{};
    if (GetObjectW(GetAppFontForDpi(dpi), sizeof(lf), &lf) != sizeof(lf)) {
        return;
    }
    lf.lfWeight = FW_NORMAL;
    body = CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    semibold = CreateFontIndirectW(&lf);
    if (!body || !semibold) {
        Destroy();
    }
}

void AppDialogFonts::Destroy() {
    DeleteObject(body);
    DeleteObject(semibold);
    body = semibold = nullptr;
}

void AppDialogBrushes::Create() {
    Destroy();
    background = CreateSolidBrush(AppDialogPanelBackgroundColor());
    control = CreateSolidBrush(ThemeWindowControlBackgroundColor());
}

void AppDialogBrushes::Destroy() {
    DeleteObject(background);
    DeleteObject(control);
    background = control = nullptr;
}

void AppDialogBrushes::Recreate() {
    Create();
}

struct AppDialogThemeEntry {
    HWND hwnd = nullptr;
    AppDialogThemeRefreshFn fn = nullptr;
    void* ctx = nullptr;
};

static Vec<AppDialogThemeEntry> gAppDialogThemeEntries;

void RegisterAppDialogForTheme(HWND hwnd, AppDialogThemeRefreshFn fn, void* ctx) {
    if (!hwnd || !fn) {
        return;
    }
    for (int i = 0; i < gAppDialogThemeEntries.Size(); i++) {
        if (gAppDialogThemeEntries[i].hwnd == hwnd) {
            gAppDialogThemeEntries[i].fn = fn;
            gAppDialogThemeEntries[i].ctx = ctx;
            return;
        }
    }
    AppDialogThemeEntry e;
    e.hwnd = hwnd;
    e.fn = fn;
    e.ctx = ctx;
    gAppDialogThemeEntries.Append(e);
}

void UnregisterAppDialogForTheme(HWND hwnd) {
    for (int i = gAppDialogThemeEntries.Size() - 1; i >= 0; i--) {
        if (gAppDialogThemeEntries[i].hwnd == hwnd) {
            gAppDialogThemeEntries.RemoveAt(i);
        }
    }
}

void RefreshAllAppDialogsTheme() {
    Vec<AppDialogThemeEntry> snap = gAppDialogThemeEntries;
    for (int i = 0; i < snap.Size(); i++) {
        HWND hwnd = snap[i].hwnd;
        if (!hwnd || !IsWindow(hwnd)) {
            UnregisterAppDialogForTheme(hwnd);
            continue;
        }
        snap[i].fn(hwnd, snap[i].ctx);
    }
}

COLORREF AppDialogPanelBackgroundColor() {
    return ThemeUsesDarkChrome() ? ThemeWindowBackgroundColor() : ThemeWindowControlBackgroundColor();
}

struct StandardDialogControls {
    bool registerForTheme = true;
    AppDialogFonts fonts;
    HBRUSH panel = nullptr;
    HBRUSH control = nullptr;
};

static LRESULT CALLBACK StandardDialogControlsProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                                   DWORD_PTR refData) {
    auto data = (StandardDialogControls*)refData;
    if ((msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX) && !ThemeUsesDarkChrome()) {
        SetTextColor((HDC)wp, ThemeWindowTextColor());
        SetBkColor((HDC)wp, ThemeWindowControlBackgroundColor());
        // Warm edits paint their own rounded fill. An opaque text background
        // would stamp a square over the corners.
        if (msg == WM_CTLCOLOREDIT && GetPropW((HWND)lp, L"SumatraWarmEdit")) {
            SetBkMode((HDC)wp, TRANSPARENT);
        }
        return (LRESULT)data->control;
    }
    if (msg == WM_CTLCOLORDLG || msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
        SetTextColor((HDC)wp, ThemeWindowTextColor());
        SetBkColor((HDC)wp, AppDialogPanelBackgroundColor());
        return (LRESULT)data->panel;
    }
    if (msg == WM_ERASEBKGND) {
        return AppDialogHandleEraseBkgnd(wp, hwnd, data->panel);
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, StandardDialogControlsProc, id);
        RemovePropW(hwnd, L"SumatraStandardDialogControls");
        RemovePropW(hwnd, L"SumatraRoundedDialogButtons");
        if (data->registerForTheme) UnregisterAppDialogForTheme(hwnd);
        LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
        data->fonts.Destroy();
        DeleteObject(data->panel);
        DeleteObject(data->control);
        delete data;
        return result;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void AppDialogUseStandardControls(HWND hwnd, bool registerForTheme) {
    auto data = (StandardDialogControls*)GetPropW(hwnd, L"SumatraStandardDialogControls");
    if (!data) {
        data = new StandardDialogControls();
        data->registerForTheme = registerForTheme;
        data->fonts.CreateForHwnd(hwnd);
        SetPropW(hwnd, L"SumatraStandardDialogControls", (HANDLE)data);
        EnumChildWindows(
            hwnd,
            [](HWND child, LPARAM ctx) -> BOOL {
                auto fonts = (AppDialogFonts*)ctx;
                LOGFONTW lf{};
                HFONT current = GetWindowFont(child);
                GetObjectW(current, sizeof(lf), &lf);
                HFONT font = lf.lfWeight >= FW_SEMIBOLD ? fonts->semibold : fonts->body;
                if (font) SendMessageW(child, WM_SETFONT, (WPARAM)font, TRUE);
                return TRUE;
            },
            (LPARAM)&data->fonts);
        if (data->registerForTheme) {
            bool registered = false;
            for (auto& entry : gAppDialogThemeEntries) {
                if (entry.hwnd == hwnd) registered = true;
            }
            if (!registered) {
                RegisterAppDialogForTheme(
                    hwnd,
                    [](HWND dialog, void*) {
                        if (gWarmColorPreview) {
                            AppDialogRefreshPalette(dialog);
                            RedrawWindow(dialog, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
                        } else {
                            AppDialogApplyChrome(dialog);
                            RedrawWindow(dialog, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
                        }
                    },
                    nullptr);
            }
        }
    }
    DeleteObject(data->panel);
    data->panel = CreateSolidBrush(AppDialogPanelBackgroundColor());
    DeleteObject(data->control);
    data->control = CreateSolidBrush(ThemeWindowControlBackgroundColor());
    RemoveWindowSubclass(hwnd, StandardDialogControlsProc, 0xA121);
    SetWindowSubclass(hwnd, StandardDialogControlsProc, 0xA121, (DWORD_PTR)data);
}

void AppDialogRefreshPalette(HWND hwnd) {
    auto data = (StandardDialogControls*)GetPropW(hwnd, L"SumatraStandardDialogControls");
    if (data) {
        DeleteObject(data->panel);
        data->panel = CreateSolidBrush(AppDialogPanelBackgroundColor());
        DeleteObject(data->control);
        data->control = CreateSolidBrush(ThemeWindowControlBackgroundColor());
    }
    UpdateWindowCaptionTheme(hwnd);
    AppDialogSyncWarmPushButtons(hwnd);
}

void AppDialogApplyChrome(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) {
        return;
    }
    if (UseDarkModeLib()) {
        // setDarkWndSafe installs WindowCtlColorSubclass — required for
        // WM_CTLCOLORLISTBOX (Settings category list stays white without it).
        if (ThemeUsesDarkChrome()) {
            DarkMode::setDarkWndSafe(hwnd);
        } else {
            DarkMode::setChildCtrlsSubclassAndTheme(hwnd);
            DarkMode::setWindowEraseBgSubclass(hwnd);
        }
    }
    UpdateWindowCaptionTheme(hwnd);
    AppDialogSyncWarmPushButtons(hwnd);
    if (GetPropW(hwnd, L"SumatraStandardDialogControls")) {
        AppDialogUseStandardControls(hwnd);
    }
}

HBRUSH AppDialogCtlColorBrush(UINT msg, WPARAM wp, LPARAM lp, HBRUSH bgBrush, HBRUSH ctrlBrush, HWND editHwnd) {
    if (msg != WM_CTLCOLORDLG && msg != WM_CTLCOLORSTATIC && msg != WM_CTLCOLORBTN && msg != WM_CTLCOLOREDIT &&
        msg != WM_CTLCOLORLISTBOX) {
        return nullptr;
    }
    if (!bgBrush) {
        return nullptr;
    }
    // Dark chrome: DarkModeLib's WindowCtlColorSubclass owns CTLCOLOR*; returning
    // our brushes here would fight listbox/combo painting.
    if (ThemeUsesDarkChrome() && UseDarkModeLib()) {
        return nullptr;
    }
    HDC dc = (HDC)wp;
    HWND ctrl = (HWND)lp;
    bool recessed = (msg == WM_CTLCOLOREDIT && ctrlBrush) || (editHwnd && ctrl == editHwnd && ctrlBrush) ||
                    (msg == WM_CTLCOLORLISTBOX && ctrlBrush);
    SetTextColor(dc, ThemeWindowTextColor());
    SetBkColor(dc, recessed ? ThemeWindowControlBackgroundColor() : AppDialogPanelBackgroundColor());
    if (msg == WM_CTLCOLOREDIT && GetPropW(ctrl, L"SumatraWarmEdit")) {
        SetBkMode(dc, TRANSPARENT);
    }
    return recessed ? ctrlBrush : bgBrush;
}

bool AppDialogHandleEraseBkgnd(WPARAM wp, HWND hwnd, HBRUSH bgBrush) {
    if (!bgBrush || !hwnd) {
        return false;
    }
    RECT rc{};
    GetClientRect(hwnd, &rc);
    FillRect((HDC)wp, &rc, bgBrush);
    return true;
}

void AppDialogApplyFontToChildren(HWND hwnd, HFONT font) {
    if (!hwnd || !font) {
        return;
    }
    EnumChildWindows(
        hwnd,
        [](HWND child, LPARAM fontLp) -> BOOL {
            SendMessageW(child, WM_SETFONT, (WPARAM)fontLp, TRUE);
            return TRUE;
        },
        (LPARAM)font);
}

Size AppDialogButtonSize(HWND button, int dpi) {
    Size text = HwndMeasureText(button, HwndGetTextTemp(button), GetWindowFont(button));
    return {std::max(MulDiv(72, dpi, 96), text.dx + MulDiv(24, dpi, 96)),
            std::max(MulDiv(28, dpi, 96), text.dy + MulDiv(10, dpi, 96))};
}

constexpr int kMessageIconCtrlId = 0x4A30;
constexpr int kMessageIconGapDip = 12;

int AppDialogMessageIconPx(int dpi) {
    return std::max(16, MulDiv(32, dpi, 96));
}

int AppDialogMessageIconGap(int dpi) {
    return std::max(8, MulDiv(kMessageIconGapDip, dpi, 96));
}

void AppDialogPlaceMessageIcon(HWND hwnd, const WCHAR* stockIcon, int x, int y, int px) {
    if (!hwnd || !stockIcon || px <= 0) {
        return;
    }
    HWND icon = GetDlgItem(hwnd, kMessageIconCtrlId);
    if (!icon) {
        icon = CreateWindowExW(0, L"Static", L"", WS_CHILD | WS_VISIBLE | SS_ICON, x, y, px, px, hwnd,
                               (HMENU)(INT_PTR)kMessageIconCtrlId, GetModuleHandleW(nullptr), nullptr);
    }
    if (!icon) {
        return;
    }
    HICON image = (HICON)LoadImageW(nullptr, stockIcon, IMAGE_ICON, px, px, LR_SHARED | LR_DEFAULTCOLOR);
    if (!image) {
        image = (HICON)LoadImageW(nullptr, stockIcon, IMAGE_ICON, 0, 0, LR_SHARED | LR_DEFAULTSIZE);
    }
    if (image) {
        SendMessageW(icon, STM_SETICON, (WPARAM)image, 0);
    }
    SetWindowPos(icon, nullptr, x, y, px, px, SWP_NOZORDER | SWP_NOACTIVATE);
}

static bool IsMessageTextStatic(HWND hwnd) {
    WCHAR cls[32]{};
    if (GetClassNameW(hwnd, cls, dimof(cls)) <= 0 || !str::EqI(cls, L"Static")) {
        return false;
    }
    return (GetWindowLongPtrW(hwnd, GWL_STYLE) & SS_TYPEMASK) != SS_ICON;
}

// IsWindowVisible is false during WM_INITDIALOG, before the dialog is shown.
static bool StyleIsVisible(HWND hwnd) {
    return (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE) != 0;
}

void AppDialogInsertMessageIcon(HWND hwnd, const WCHAR* stockIcon) {
    if (!hwnd || !stockIcon || GetDlgItem(hwnd, kMessageIconCtrlId)) {
        return;
    }
    int dpi = DpiGet(hwnd);
    int px = AppDialogMessageIconPx(dpi);
    int extra = px + AppDialogMessageIconGap(dpi);
    int left = 0;
    int top = 0;
    int textBottom = 0;
    bool found = false;
    for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (!StyleIsVisible(child) || !IsMessageTextStatic(child)) {
            continue;
        }
        Rect rc = ChildPosWithinParent(child);
        if (rc.dx <= 0 || rc.dy <= 0) {
            continue;
        }
        if (!found || rc.x < left) {
            left = rc.x;
        }
        if (!found || rc.y < top) {
            top = rc.y;
        }
        textBottom = std::max(textBottom, rc.Bottom());
        found = true;
    }
    if (!found) {
        return;
    }

    Rect window = WindowRect(hwnd);
    int overflow = std::max(0, top + px - textBottom);
    SetWindowPos(hwnd, nullptr, 0, 0, window.dx + extra, window.dy + overflow,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (!StyleIsVisible(child)) {
            continue;
        }
        Rect rc = ChildPosWithinParent(child);
        if (IsMessageTextStatic(child)) {
            MoveWindow(child, rc.x + extra, rc.y, rc.dx, rc.dy, FALSE);
        } else if (IsPushButton(child)) {
            MoveWindow(child, rc.x + extra, rc.y + overflow, rc.dx, rc.dy, FALSE);
        }
    }
    AppDialogPlaceMessageIcon(hwnd, stockIcon, left, top, px);
}

// ids run left to right. A commit row ends with Cancel, so the affirmative button is not the rightmost.
void AppDialogLayoutRightButtons(HWND hwnd, const int* ids, int count, int offsetY) {
    if (count < 1) return;
    int dpi = DpiGet(hwnd);
    Vec<Size> sizes;
    int height = 0;
    for (int i = 0; i < count; i++) {
        Size size = AppDialogButtonSize(GetDlgItem(hwnd, ids[i]), dpi);
        sizes.Append(size);
        height = std::max(height, size.dy);
    }
    RECT row{};
    GetWindowRect(GetDlgItem(hwnd, ids[count - 1]), &row);
    MapWindowPoints(nullptr, hwnd, (POINT*)&row, 2);
    int y = row.top + (row.bottom - row.top - height) / 2 + offsetY;
    int x = row.right;
    int gap = DpiScale(hwnd, 10);
    for (int i = count - 1; i >= 0; i--) {
        x -= sizes[i].dx;
        MoveWindow(GetDlgItem(hwnd, ids[i]), x, y, sizes[i].dx, height, FALSE);
        x -= gap;
    }
}

// Native MessageBox buttons otherwise follow the Windows display language,
// which can differ from the language selected in the application.
static void TranslateMessageBoxButtons(HWND hwnd) {
    struct ButtonLabel {
        int id;
        const WCHAR* text;
    };
    ButtonLabel labels[] = {
        {IDOK, _TRW("OK")},         {IDCANCEL, _TRW("Cancel")},      {IDYES, _TRW("Yes")},
        {IDNO, _TRW("No")},         {IDRETRY, _TRW("&Retry")},       {IDABORT, _TRW("Abort")},
        {IDIGNORE, _TRW("Ignore")}, {IDTRYAGAIN, _TRW("Try again")}, {IDCONTINUE, _TRW("Continue")}};
    for (auto& label : labels) {
        HWND button = GetDlgItem(hwnd, label.id);
        if (button && IsPushButton(button)) SetWindowTextW(button, label.text);
    }
}

// Windows commit order, left to right: OK/Yes/Abort, Retry/Try again, Continue, No, Ignore, Cancel.
static int MessageBoxCommitRank(HWND button) {
    switch (GetDlgCtrlID(button)) {
        case IDOK:
        case IDYES:
        case IDABORT:
            return 0;
        case IDRETRY:
        case IDTRYAGAIN:
            return 1;
        case IDCONTINUE:
            return 2;
        case IDNO:
            return 3;
        case IDIGNORE:
            return 4;
        case IDCANCEL:
            return 5;
        default:
            return 6;
    }
}

static void LayoutMessageBoxButtons(HWND hwnd, int contentWidth) {
    Vec<HWND> buttons;
    int dpi = DpiGet(hwnd);
    int gap = MulDiv(8, dpi, 96), width = 0, height = 0;
    Rect oldRow;
    bool first = true;
    for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (!IsPushButton(child) || !(GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE)) continue;
        buttons.Append(child);
        Size size = AppDialogButtonSize(child, dpi);
        width += size.dx;
        height = std::max(height, size.dy);
        Rect rect = MapRectToWindow(WindowRect(child), HWND_DESKTOP, hwnd);
        oldRow = first ? rect : oldRow.Union(rect);
        first = false;
    }
    if (buttons.IsEmpty()) return;
    // Child Z-order is not the commit order. Place by the Windows button order.
    HWND ordered[8];
    int n = 0;
    for (HWND button : buttons) {
        if (n < dimofi(ordered)) {
            ordered[n++] = button;
        }
    }
    for (int i = 1; i < n; i++) {
        HWND button = ordered[i];
        int rank = MessageBoxCommitRank(button);
        int j = i;
        while (j > 0 && MessageBoxCommitRank(ordered[j - 1]) > rank) {
            ordered[j] = ordered[j - 1];
            j--;
        }
        ordered[j] = button;
    }
    buttons.Reset();
    for (int i = 0; i < n; i++) {
        buttons.Append(ordered[i]);
    }
    width = 0;
    for (HWND button : buttons) {
        width += AppDialogButtonSize(button, dpi).dx;
    }
    width += gap * (buttons.Size() - 1);
    Rect client = ClientRect(hwnd), window = WindowRect(hwnd);
    int extraW = std::max(0, width + MulDiv(32, dpi, 96) - contentWidth);
    int extraH = std::max(0, height - oldRow.dy);
    SetWindowPos(hwnd, nullptr, window.x - extraW / 2, window.y - extraH / 2, window.dx + extraW, window.dy + extraH,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    int x = contentWidth + extraW - MulDiv(20, dpi, 96) - width;
    for (HWND button : buttons) {
        Size size = AppDialogButtonSize(button, dpi);
        MoveWindow(button, x, oldRow.y, size.dx, height, TRUE);
        x += size.dx + gap;
    }
}

static volatile LONG gNativeDialogThemeReady = 0;

void InitAppMessageBoxTheme() {
    InterlockedExchange(&gNativeDialogThemeReady, 1);
    SetNativeMessageBoxHandler(AppMessageBoxW);
}

constexpr UINT_PTR kFileDialogFlashSubclassId = 0x5A17;

static LRESULT CALLBACK FileDialogFlashProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_WINDOWPOSCHANGED && lp && (((WINDOWPOS*)lp)->flags & SWP_SHOWWINDOW)) {
        LRESULT res = DefSubclassProc(hwnd, msg, wp, lp);
        RemoveWindowSubclass(hwnd, FileDialogFlashProc, id);
        // Paint before DWM's open animation samples the window; cloaking instead
        // would skip that animation and make the dialog pop in.
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        return res;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, FileDialogFlashProc, id);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK FileDialogFlashCbtProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_CREATEWND) {
        HWND hwnd = (HWND)wp;
        auto* created = (CBT_CREATEWNDW*)lp;
        WCHAR cls[32]{};
        bool topLevel = created && created->lpcs && !(created->lpcs->style & WS_CHILD);
        if (topLevel && GetClassNameW(hwnd, cls, dimof(cls)) && str::Eq(cls, L"#32770")) {
            SetWindowSubclass(hwnd, FileDialogFlashProc, kFileDialogFlashSubclassId, 0);
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

ScopedFileDialogFlashGuard::ScopedFileDialogFlashGuard() {
    hook = SetWindowsHookExW(WH_CBT, FileDialogFlashCbtProc, nullptr, GetCurrentThreadId());
}

ScopedFileDialogFlashGuard::~ScopedFileDialogFlashGuard() {
    if (hook) UnhookWindowsHookEx(hook);
}

BOOL AppGetOpenFileNameW(OPENFILENAMEW* ofn) {
    ScopedFileDialogFlashGuard guard;
    return GetOpenFileNameW(ofn);
}

struct ReplaceFileData {
    const WCHAR* name = nullptr;
    AppDialogFonts fonts;
};

static void GrowReplaceFileName(HWND hwnd) {
    HWND label = GetDlgItem(hwnd, IDC_REPLACE_NAME);
    if (!label) {
        return;
    }
    Rect rc = ChildPosWithinParent(label);
    TempWStr text = ToWStrTemp(HwndGetTextTemp(label));
    if (!text || !*text || rc.dx <= 0) {
        return;
    }
    RECT needed{0, 0, rc.dx, 0};
    HDC dc = GetDC(label);
    HGDIOBJ old = SelectObject(dc, GetWindowFont(label));
    DrawTextW(dc, text, -1, &needed, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS);
    SelectObject(dc, old);
    ReleaseDC(label, dc);
    int extra = (int)needed.bottom - rc.dy;
    int cap = DpiScale(hwnd, 96);
    if (extra < 4) {
        return;
    }
    if (extra > cap) {
        extra = cap;
    }
    SetWindowPos(label, nullptr, rc.x, rc.y, rc.dx, rc.dy + extra, SWP_NOZORDER | SWP_NOACTIVATE);
    const int buttons[] = {IDYES, IDCANCEL};
    for (int id : buttons) {
        HWND button = GetDlgItem(hwnd, id);
        Rect b = ChildPosWithinParent(button);
        SetWindowPos(button, nullptr, b.x, b.y + extra, b.dx, b.dy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    Rect bounds = WindowRect(hwnd);
    SetWindowPos(hwnd, nullptr, 0, 0, bounds.dx, bounds.dy + extra, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static INT_PTR CALLBACK ReplaceFileProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* data = (ReplaceFileData*)GetWindowLongPtrW(hwnd, DWLP_USER);
    switch (msg) {
        case WM_INITDIALOG: {
            data = (ReplaceFileData*)lp;
            SetWindowLongPtrW(hwnd, DWLP_USER, (LONG_PTR)data);
            SetWindowTextW(hwnd, _TRW("Confirm Save As"));
            SetDlgItemTextW(hwnd, IDC_REPLACE_HEADING, _TRW("This file already exists"));
            SetDlgItemTextW(hwnd, IDC_REPLACE_NAME, data && data->name ? data->name : L"");
            SetDlgItemTextW(hwnd, IDCANCEL, _TRW("Don't replace"));
            SetDlgItemTextW(hwnd, IDYES, _TRW("Replace"));
            if (data) {
                data->fonts.CreateForHwnd(hwnd);
                if (data->fonts.semibold) {
                    SendDlgItemMessageW(hwnd, IDC_REPLACE_HEADING, WM_SETFONT, (WPARAM)data->fonts.semibold, FALSE);
                }
            }
            // Apply themed fonts before measuring, so a larger reading font still wraps.
            AppDialogUseStandardControls(hwnd);
            if (data && data->fonts.semibold) {
                SendDlgItemMessageW(hwnd, IDC_REPLACE_HEADING, WM_SETFONT, (WPARAM)data->fonts.semibold, FALSE);
            }
            GrowReplaceFileName(hwnd);
            AppDialogInsertMessageIcon(hwnd, IDI_WARNING);
            const int buttons[] = {IDYES, IDCANCEL};
            AppDialogLayoutRightButtons(hwnd, buttons, dimofi(buttons));
            AppDialogUseRoundedButtons(hwnd);
            CenterDialog(hwnd, GetParent(hwnd));
            SetFocus(GetDlgItem(hwnd, IDYES));
            return FALSE;
        }
        case WM_SHOWWINDOW:
            if (wp) {
                dwm::SetWindowCornerPreference(hwnd, true);
                if (ThemeUsesDarkChrome()) {
                    dwm::SetWindowCaptionColors(hwnd, ThemeChromeBackgroundColor(), ThemeWindowTextColor());
                }
            }
            break;
        case WM_COMMAND:
            if (LOWORD(wp) == IDYES || LOWORD(wp) == IDCANCEL) {
                EndDialog(hwnd, LOWORD(wp));
                return TRUE;
            }
            break;
    }
    return FALSE;
}

static bool ConfirmReplaceExistingFile(HWND owner, const WCHAR* path) {
    const WCHAR* name = path ? wcsrchr(path, L'\\') : nullptr;
    name = name && name[1] ? name + 1 : path;
    ReplaceFileData data;
    data.name = name;
    INT_PTR result = CreateAppDialogBox(IDD_DIALOG_REPLACE_FILE, owner, ReplaceFileProc, (LPARAM)&data);
    data.fonts.Destroy();
    return result == IDYES;
}

BOOL AppGetSaveFileNameW(OPENFILENAMEW* ofn) {
    if (!ofn) {
        return FALSE;
    }
    DWORD flags = ofn->Flags;
    const WCHAR* originalDir = ofn->lpstrInitialDir;
    bool confirm = (flags & OFN_OVERWRITEPROMPT) != 0;
    if (confirm) {
        ofn->Flags &= ~OFN_OVERWRITEPROMPT;
    }
    BOOL ok = FALSE;
    WCHAR retryDir[MAX_PATH]{};
    for (;;) {
        {
            ScopedFileDialogFlashGuard guard;
            ok = GetSaveFileNameW(ofn);
        }
        if (!ok || !confirm || !ofn->lpstrFile || !ofn->lpstrFile[0] || !file::Exists(ToUtf8Temp(ofn->lpstrFile))) {
            break;
        }
        if (ConfirmReplaceExistingFile(ofn->hwndOwner, ofn->lpstrFile)) {
            break;
        }
        const WCHAR* base = wcsrchr(ofn->lpstrFile, L'\\');
        if (base && base != ofn->lpstrFile && ofn->nMaxFile > 1) {
            size_t dirLen = (size_t)(base - ofn->lpstrFile);
            if (dirLen > 0 && dirLen < MAX_PATH) {
                memcpy(retryDir, ofn->lpstrFile, dirLen * sizeof(WCHAR));
                retryDir[dirLen] = 0;
                ofn->lpstrInitialDir = retryDir;
            }
            lstrcpynW(ofn->lpstrFile, base + 1, (int)ofn->nMaxFile);
        }
    }
    ofn->Flags = flags;
    ofn->lpstrInitialDir = originalDir;
    return ok;
}

static LRESULT CALLBACK WarmMessageWindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, WarmMessageWindowProc, id);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    if (ThemeUsesEyeCareChrome() && (msg == WM_PAINT || msg == WM_PRINTCLIENT)) {
        RECT footer{};
        GetClientRect(hwnd, &footer);
        int firstButton = footer.bottom;
        for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            WCHAR cls[32]{};
            GetClassNameW(child, cls, dimof(cls));
            if (!str::EqI(cls, L"Button") || !IsWindowVisible(child)) continue;
            RECT rc{};
            GetWindowRect(child, &rc);
            MapWindowPoints(nullptr, hwnd, (POINT*)&rc, 2);
            firstButton = std::min(firstButton, (int)rc.top);
        }
        if (firstButton < footer.bottom) {
            footer.top = 0;

            HDC dc = msg == WM_PRINTCLIENT ? (HDC)wp : GetDC(hwnd);
            int saved = SaveDC(dc);
            for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
                if (!IsWindowVisible(child)) continue;
                RECT rc{};
                GetWindowRect(child, &rc);
                MapWindowPoints(nullptr, hwnd, (POINT*)&rc, 2);
                ExcludeClipRect(dc, rc.left, rc.top, rc.right, rc.bottom);
            }
            ScopedGdiObj<HBRUSH> brush(CreateSolidBrush(AppDialogPanelBackgroundColor()));
            FillRect(dc, &footer, brush);
            RestoreDC(dc, saved);
            if (msg != WM_PRINTCLIENT) ReleaseDC(hwnd, dc);
        }
    }
    return result;
}

static void AppThemeNativeMessageWindow(HWND hwnd) {
    // Modal windows can be opened on worker threads; their resources stay with
    // the window instead of entering the UI thread's live-dialog registry.
    AppDialogUseStandardControls(hwnd, false);
    AppDialogApplyChrome(hwnd);
    if (ThemeUsesEyeCareChrome()) {
        int footerTop = ClientRect(hwnd).dy;
        for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            WCHAR cls[32]{};
            GetClassNameW(child, cls, dimof(cls));
            if (str::EqI(cls, L"Button")) footerTop = std::min(footerTop, ChildPosWithinParent(child).y);
        }
        footerTop = std::max(0, footerTop - DpiScale(hwnd, 16));
        SetWindowSubclass(hwnd, WarmMessageWindowProc, 0xA131, footerTop + 1);
    }
}

static int LayoutMessageBoxContent(HWND hwnd) {
    Rect oldClient = ClientRect(hwnd), oldWindow = WindowRect(hwnd);
    int padding = DpiScale(hwnd, 20);
    int clientWidth = DpiScale(hwnd, 300);
    int maxWidth = DpiScale(hwnd, 640);
    MONITORINFO monitor{sizeof(monitor)};
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
        maxWidth = std::min(maxWidth, (int)(monitor.rcWork.right - monitor.rcWork.left) * 3 / 4);
    clientWidth = std::min(clientWidth, maxWidth);
    for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        WCHAR cls[32]{};
        GetClassNameW(child, cls, dimof(cls));
        if (!str::EqI(cls, L"Static") || (GetWindowLongPtrW(child, GWL_STYLE) & SS_TYPEMASK) == SS_ICON) continue;
        TempWStr text = ToWStrTemp(HwndGetTextTemp(child));
        if (!text || !*text) continue;
        HDC dc = GetDC(child);
        HGDIOBJ oldFont = SelectObject(dc, GetWindowFont(child));
        RECT natural{};
        DrawTextW(dc, text, -1, &natural, DT_CALCRECT | DT_NOPREFIX | DT_EXPANDTABS);
        SelectObject(dc, oldFont);
        ReleaseDC(child, dc);
        clientWidth =
            std::max(clientWidth, std::min(maxWidth, ChildPosWithinParent(child).x + (int)natural.right + padding));
    }
    int contentBottom = padding;
    for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        WCHAR cls[32]{};
        GetClassNameW(child, cls, dimof(cls));
        if (!str::EqI(cls, L"Static")) continue;
        Rect rc = ChildPosWithinParent(child);
        if ((GetWindowLongPtrW(child, GWL_STYLE) & SS_TYPEMASK) != SS_ICON) {
            TempWStr text = ToWStrTemp(HwndGetTextTemp(child));
            if (!text || !*text) continue;
            RECT needed{0, 0, std::max(1, clientWidth - rc.x - padding), 0};
            HDC dc = GetDC(child);
            HGDIOBJ oldFont = SelectObject(dc, GetWindowFont(child));
            DrawTextW(dc, text, -1, &needed, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS);
            SelectObject(dc, oldFont);
            ReleaseDC(child, dc);
            rc.dx = clientWidth - rc.x - padding;
            rc.dy = needed.bottom;
            SetWindowPos(child, nullptr, rc.x, rc.y, rc.dx, rc.dy, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        contentBottom = std::max(contentBottom, rc.Bottom());
    }
    int buttonY = contentBottom + padding;
    int buttonHeight = 0;
    for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (!IsPushButton(child)) continue;
        Rect rc = ChildPosWithinParent(child);
        buttonHeight = std::max(buttonHeight, rc.dy);
        SetWindowPos(child, nullptr, rc.x, buttonY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    int width = clientWidth + oldWindow.dx - oldClient.dx;
    int height = buttonY + buttonHeight + DpiScale(hwnd, 16) + oldWindow.dy - oldClient.dy;
    SetWindowPos(hwnd, nullptr, oldWindow.x - (width - oldWindow.dx) / 2, oldWindow.y - (height - oldWindow.dy) / 2,
                 width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    return clientWidth;
}
static LRESULT CALLBACK MessageBoxLayoutProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_APP + 0x373) {
        int contentWidth = LayoutMessageBoxContent(hwnd);
        LayoutMessageBoxButtons(hwnd, contentWidth);
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, MessageBoxLayoutProc, id);
    return DefSubclassProc(hwnd, msg, wp, lp);
}
static LRESULT CALLBACK AppMessageBoxCbtProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_ACTIVATE) {
        HWND hwnd = (HWND)wp;
        WCHAR cls[32]{};
        GetClassNameW(hwnd, cls, dimof(cls));
        if (wcscmp(cls, L"#32770") == 0 && !GetPropW(hwnd, L"SumatraStandardDialogControls")) {
            AppThemeNativeMessageWindow(hwnd);
            TranslateMessageBoxButtons(hwnd);
            // MessageBox finishes arranging its buttons after CBT activation.
            // Apply our layout once its native initialization has completed.
            SetWindowSubclass(hwnd, MessageBoxLayoutProc, 0xA132, 0);
            PostMessageW(hwnd, WM_APP + 0x373, 0, 0);
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

static int AppMessageBoxFallbackW(HWND owner, const WCHAR* text, const WCHAR* caption, UINT flags) {
    struct ScopedHook {
        HHOOK hook = SetWindowsHookExW(WH_CBT, AppMessageBoxCbtProc, nullptr, GetCurrentThreadId());
        ~ScopedHook() {
            if (hook) {
                UnhookWindowsHookEx(hook);
            }
        }
    } hook;
    return MessageBoxW(owner, text, caption, flags);
}

// Classic MessageBox leaves a paper-white button strip under dark chrome and
// clips long lines after we swap fonts. Task Dialog sizes to content and takes
// the same AppTaskDialogIndirect theme path as the rest of the app.
static void AppMessageBoxFillTaskDialog(TASKDIALOGCONFIG* tdc, HWND owner, const WCHAR* text, const WCHAR* caption,
                                        UINT flags) {
    *tdc = {};
    tdc->cbSize = sizeof(*tdc);
    tdc->hwndParent = owner;
    tdc->dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    tdc->pszWindowTitle = caption;
    tdc->pszContent = text;
    tdc->lpCallbackData = (LONG_PTR)flags;

    switch (flags & MB_TYPEMASK) {
        case MB_OKCANCEL:
            tdc->dwCommonButtons = TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON;
            tdc->nDefaultButton = ((flags & MB_DEFMASK) == MB_DEFBUTTON2) ? IDCANCEL : IDOK;
            break;
        case MB_YESNOCANCEL:
            tdc->dwCommonButtons = TDCBF_YES_BUTTON | TDCBF_NO_BUTTON | TDCBF_CANCEL_BUTTON;
            if ((flags & MB_DEFMASK) == MB_DEFBUTTON2) {
                tdc->nDefaultButton = IDNO;
            } else if ((flags & MB_DEFMASK) == MB_DEFBUTTON3) {
                tdc->nDefaultButton = IDCANCEL;
            } else {
                tdc->nDefaultButton = IDYES;
            }
            break;
        case MB_YESNO:
            tdc->dwCommonButtons = TDCBF_YES_BUTTON | TDCBF_NO_BUTTON;
            tdc->nDefaultButton = ((flags & MB_DEFMASK) == MB_DEFBUTTON2) ? IDNO : IDYES;
            break;
        case MB_RETRYCANCEL:
            tdc->dwCommonButtons = TDCBF_RETRY_BUTTON | TDCBF_CANCEL_BUTTON;
            tdc->nDefaultButton = ((flags & MB_DEFMASK) == MB_DEFBUTTON2) ? IDCANCEL : IDRETRY;
            break;
        case MB_OK:
        default:
            tdc->dwCommonButtons = TDCBF_OK_BUTTON;
            break;
    }

    switch (flags & MB_ICONMASK) {
        case MB_ICONERROR:
            tdc->pszMainIcon = TD_ERROR_ICON;
            break;
        case MB_ICONWARNING:
            tdc->pszMainIcon = TD_WARNING_ICON;
            break;
        case MB_ICONINFORMATION:
            tdc->pszMainIcon = TD_INFORMATION_ICON;
            break;
        case MB_ICONQUESTION:
            tdc->dwFlags |= TDF_USE_HICON_MAIN;
            tdc->hMainIcon = (HICON)LoadImageW(nullptr, IDI_QUESTION, IMAGE_ICON, 0, 0, LR_SHARED);
            break;
        default:
            break;
    }

    if (flags & MB_RTLREADING) {
        tdc->dwFlags |= TDF_RTL_LAYOUT;
    }
}

static HRESULT CALLBACK AppMessageBoxTaskDialogExtra(HWND hwnd, UINT notification, WPARAM, LPARAM, LONG_PTR data) {
    if (notification == TDN_DIALOG_CONSTRUCTED) {
        UINT flags = (UINT)data;
        if (flags & (MB_SYSTEMMODAL | MB_TOPMOST)) {
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        }
        if (flags & MB_SETFOREGROUND) {
            SetForegroundWindow(hwnd);
        }
        TranslateMessageBoxButtons(hwnd);
    }
    return S_OK;
}

// Callers that already name an icon keep it. A bare OK is a notice; a question
// with Yes/No is a question; a failed operation (Retry / Abort) is a warning.
static UINT EnsureMessageBoxIcon(UINT flags) {
    if ((flags & MB_ICONMASK) != 0) {
        return flags;
    }
    switch (flags & MB_TYPEMASK) {
        case MB_OKCANCEL:
        case MB_YESNO:
        case MB_YESNOCANCEL:
            return flags | MB_ICONQUESTION;
        case MB_RETRYCANCEL:
        case MB_ABORTRETRYIGNORE:
        case MB_CANCELTRYCONTINUE:
            return flags | MB_ICONWARNING;
        case MB_OK:
        default:
            return flags | MB_ICONINFORMATION;
    }
}

int AppMessageBoxW(HWND owner, const WCHAR* text, const WCHAR* caption, UINT flags) {
    flags = EnsureMessageBoxIcon(flags);
    if (!InterlockedCompareExchange(&gNativeDialogThemeReady, 0, 0)) {
        return MessageBoxW(owner, text, caption, flags);
    }
    // DirectUI task-dialog text surfaces ignore warm CTLCOLOR brushes. The
    // classic message box exposes real static/button windows to our theme hook.
    if (ThemeUsesEyeCareChrome()) {
        return AppMessageBoxFallbackW(owner, text, caption, flags);
    }
    // Custom button sets (Abort/Retry/Ignore, Cancel/Try/Continue) stay on the
    // classic MessageBox path; everything Options uses is OK / YesNo / etc.
    UINT type = flags & MB_TYPEMASK;
    if (type == MB_ABORTRETRYIGNORE || type == MB_CANCELTRYCONTINUE) {
        return AppMessageBoxFallbackW(owner, text, caption, flags);
    }
    TASKDIALOGCONFIG tdc{};
    AppMessageBoxFillTaskDialog(&tdc, owner, text, caption, flags);
    // Common TaskDialog buttons can be DirectUI elements with no child HWND.
    // Supply translated labels when constructing the dialog.
    TASKDIALOG_BUTTON buttons[6]{};
    struct CommonButton {
        DWORD flag;
        int id;
        const WCHAR* label;
    };
    CommonButton labels[] = {
        {TDCBF_OK_BUTTON, IDOK, _TRW("OK")},           {TDCBF_YES_BUTTON, IDYES, _TRW("Yes")},
        {TDCBF_NO_BUTTON, IDNO, _TRW("No")},           {TDCBF_CANCEL_BUTTON, IDCANCEL, _TRW("Cancel")},
        {TDCBF_RETRY_BUTTON, IDRETRY, _TRW("&Retry")}, {TDCBF_CLOSE_BUTTON, IDCLOSE, _TRW("Close")},
    };
    for (const auto& label : labels) {
        if (tdc.dwCommonButtons & label.flag) {
            buttons[tdc.cButtons++] = {label.id, label.label};
        }
    }
    tdc.pButtons = buttons;
    tdc.dwCommonButtons = 0;
    tdc.pfCallback = AppMessageBoxTaskDialogExtra;
    tdc.lpCallbackData = (LONG_PTR)flags;
    int button = 0;
    if (SUCCEEDED(AppTaskDialogIndirect(&tdc, &button, nullptr, nullptr)) && button != 0) {
        return button;
    }
    return AppMessageBoxFallbackW(owner, text, caption, flags);
}

struct AppTaskDialogCallbackContext {
    PFTASKDIALOGCALLBACK original = nullptr;
    LONG_PTR originalData = 0;
};

static HRESULT CALLBACK AppTaskDialogCallback(HWND hwnd, UINT notification, WPARAM wp, LPARAM lp, LONG_PTR data) {
    auto* ctx = (AppTaskDialogCallbackContext*)data;
    if (notification == TDN_DIALOG_CONSTRUCTED || notification == TDN_NAVIGATED) {
        if (UseDarkModeLib() && ThemeUsesDarkChrome()) {
            DarkMode::setDarkTaskDlg(hwnd);
        }
        AppThemeNativeMessageWindow(hwnd);
        // Task dialogs route text and link colors through nested notify sinks.
        EnumChildWindows(
            hwnd,
            [](HWND child, LPARAM) -> BOOL {
                WCHAR cls[64]{};
                GetClassNameW(child, cls, dimof(cls));
                if (wcscmp(cls, L"CtrlNotifySink") == 0 || wcscmp(cls, L"DirectUIHWND") == 0) {
                    AppDialogUseStandardControls(child, false);
                    AppDialogApplyChrome(child);
                }
                return TRUE;
            },
            0);
        // DirectUI often paints a system button strip; force our panel color
        // after construction so Warm / dark themes do not keep a white band.
        InvalidateRect(hwnd, nullptr, TRUE);
    }
    return ctx->original ? ctx->original(hwnd, notification, wp, lp, ctx->originalData) : S_OK;
}

HRESULT AppTaskDialogIndirect(const TASKDIALOGCONFIG* config, int* button, int* radio, BOOL* verification) {
    if (!config || !InterlockedCompareExchange(&gNativeDialogThemeReady, 0, 0))
        return TaskDialogIndirect(config, button, radio, verification);
    TASKDIALOGCONFIG themed = *config;
    AppTaskDialogCallbackContext ctx{config->pfCallback, config->lpCallbackData};
    themed.pfCallback = AppTaskDialogCallback;
    themed.lpCallbackData = (LONG_PTR)&ctx;
    if (UseDarkModeLib() && ThemeUsesDarkChrome())
        return DarkMode::darkTaskDialogIndirect(&themed, button, radio, verification);
    return TaskDialogIndirect(&themed, button, radio, verification);
}
