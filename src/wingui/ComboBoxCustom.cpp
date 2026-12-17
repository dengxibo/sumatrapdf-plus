/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */
#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"
#include "utils/WinDynCalls.h"
#include "utils/Dpi.h"
#include "wingui/UIModels.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"
#include "wingui/ComboBoxCustom.h"
#include "AppDialogTheme.h"
#include "Theme.h"
#include "wingui/ImeCustom.h"

static constexpr WCHAR kComboPopupState[] = L"SumatraComboPopupState";
static constexpr UINT_PTR kComboPopupSubclass = 0x434250;
static constexpr UINT kComboCheckFocus = WM_APP + 0x372;
struct ComboPopupState {
    HWND combo = nullptr;
    HWND popup = nullptr;
    bool active = false;
    bool opening = false;
    bool rebuilding = false;
    bool destroying = false;
    bool redraw = true;
    int refs = 1;
};
struct KeepComboPopup {
    ComboPopupState* state;
    explicit KeepComboPopup(ComboPopupState* s) : state(s) { ++state->refs; }
    ~KeepComboPopup() {
        if (!--state->refs) delete state;
    }
};

static void ComboPopupNotify(ComboPopupState* s, UINT code) {
    if (s->destroying || !IsWindow(s->combo)) return;
    SendMessageW(GetParent(s->combo), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(s->combo), code), (LPARAM)s->combo);
}
static bool ComboPopupOwnsFocus(ComboPopupState* s) {
    HWND focus = GetFocus();
    return focus == s->combo || IsChild(s->combo, focus) || focus == s->popup || IsChild(s->popup, focus);
}
static void ComboPopupClose(ComboPopupState* s, bool commit) {
    if (!s->active) return;
    s->active = false;
    KillTimer(s->popup, kComboPopupSubclass);
    int selection = (int)SendMessageW(s->popup, LB_GETCURSEL, 0, 0);
    bool focused = GetFocus() == s->popup || IsChild(s->popup, GetFocus());
    ShowWindow(s->popup, SW_HIDE);
    if (focused && !s->destroying) {
        COMBOBOXINFO info{sizeof(info)};
        GetAppComboBoxInfo(s->combo, &info);
        SetFocus(info.hwndItem ? info.hwndItem : s->combo);
    }
    InvalidateRect(s->combo, nullptr, FALSE);
    if (s->destroying) return;
    if (commit && selection >= 0) {
        SendMessageW(s->combo, CB_SETCURSEL, selection, 0);
        ComboPopupNotify(s, CBN_SELCHANGE);
        ComboPopupNotify(s, CBN_SELENDOK);
    } else
        ComboPopupNotify(s, CBN_SELENDCANCEL);
    ComboPopupNotify(s, CBN_CLOSEUP);
}
static void ComboPopupRebuild(ComboPopupState* s) {
    if (!s->popup || s->rebuilding || !s->redraw) return;
    s->rebuilding = true;
    int top = (int)SendMessageW(s->popup, LB_GETTOPINDEX, 0, 0);
    SendMessageW(s->popup, WM_SETREDRAW, FALSE, 0);
    SendMessageW(s->popup, LB_RESETCONTENT, 0, 0);
    int count = (int)SendMessageW(s->combo, CB_GETCOUNT, 0, 0);
    for (int i = 0; i < count; i++) {
        int len = (int)SendMessageW(s->combo, CB_GETLBTEXTLEN, i, 0);
        WCHAR* text = AllocArrayTemp<WCHAR>(std::max(1, len + 1));
        *text = 0;
        if (len >= 0) SendMessageW(s->combo, CB_GETLBTEXT, i, (LPARAM)text);
        int row = (int)SendMessageW(s->popup, LB_ADDSTRING, 0, (LPARAM)text);
        SendMessageW(s->popup, LB_SETITEMDATA, row, SendMessageW(s->combo, CB_GETITEMDATA, i, 0));
    }
    int height = std::max(1, (int)SendMessageW(s->combo, CB_GETITEMHEIGHT, 0, 0));
    SendMessageW(s->popup, LB_SETITEMHEIGHT, 0, height);
    SendMessageW(s->popup, WM_SETREDRAW, TRUE, 0);
    SendMessageW(s->popup, LB_SETTOPINDEX, top, 0);
    SendMessageW(s->popup, LB_SETCURSEL, SendMessageW(s->combo, CB_GETCURSEL, 0, 0), 0);
    InvalidateRect(s->popup, nullptr, FALSE);
    s->rebuilding = false;
}

static LRESULT CALLBACK ComboPopupListProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto* s = (ComboPopupState*)data;
    KeepComboPopup keep(s);
    if (msg == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_F4 || wp == VK_TAB)) {
        ComboPopupClose(s, wp == VK_RETURN || wp == VK_TAB);
        return 0;
    }
    if (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) PostMessageW(s->combo, kComboCheckFocus, 0, 0);
    if (msg == WM_TIMER && wp == kComboPopupSubclass && s->active) {
        HWND foreground = GetForegroundWindow();
        HWND owner = GetAncestor(s->combo, GA_ROOT);
        if (!IsWindowVisible(s->combo) || !IsWindowEnabled(s->combo) || (foreground != owner && foreground != hwnd) ||
            !ComboPopupOwnsFocus(s))
            ComboPopupClose(s, false);
        return 0;
    }
    if (msg == WM_MOUSEMOVE && !GetCapture()) {
        LRESULT hit = SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, lp);
        if (!HIWORD(hit)) SendMessageW(hwnd, LB_SETCURSEL, LOWORD(hit), 0);
    }
    if (msg == WM_LBUTTONUP) {
        LRESULT hit = SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, lp);
        if (!HIWORD(hit)) ComboPopupClose(s, true);
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, ComboPopupListProc, id);
        s->popup = nullptr;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void ComboPopupOpen(ComboPopupState* s) {
    if (s->active || s->opening || !IsWindowEnabled(s->combo)) return;
    s->opening = true;
    // We consume the arrow's mouse-down, so the native combo never gets its
    // usual opportunity to focus its edit. Keep focus in the editable combo
    // before opening, otherwise our focus check closes the popup immediately.
    COMBOBOXINFO info{sizeof(info)};
    GetAppComboBoxInfo(s->combo, &info);
    SetFocus(info.hwndItem ? info.hwndItem : s->combo);
    if (s->destroying) return;
    ComboPopupNotify(s, CBN_DROPDOWN);
    if (s->destroying) return;
    LONG_PTR style = GetWindowLongPtrW(s->combo, GWL_STYLE);
    if (!s->popup) {
        DWORD popupStyle = WS_POPUP | WS_BORDER | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
        if (style & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) popupStyle |= LBS_OWNERDRAWFIXED;
        s->popup = CreateWindowExW(WS_EX_TOOLWINDOW, RegisterCustomListBox(), L"", popupStyle, 0, 0, 1, 1,
                                   GetAncestor(s->combo, GA_ROOT), nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!s->popup) {
            s->opening = false;
            return;
        }
        SetPropW(s->popup, L"SumatraComboOwner", s->combo);
        SetWindowSubclass(s->popup, ComboPopupListProc, kComboPopupSubclass, (DWORD_PTR)s);
    }
    SendMessageW(s->popup, WM_SETFONT, SendMessageW(s->combo, WM_GETFONT, 0, 0), FALSE);
    ComboPopupRebuild(s);
    RECT face{};
    AppDialogComboClosedFaceRect(s->combo, &face);
    MapWindowPoints(s->combo, HWND_DESKTOP, (POINT*)&face, 2);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(s->combo, MONITOR_DEFAULTTONEAREST), &monitor);
    int count = (int)SendMessageW(s->combo, CB_GETCOUNT, 0, 0);
    int row = std::max(1, (int)SendMessageW(s->combo, CB_GETITEMHEIGHT, 0, 0));
    int rows = (int)SendMessageW(s->combo, CB_GETMINVISIBLE, 0, 0);
    if (rows < 1) rows = 12;
    int height = std::min(std::max(1, count), rows) * row + 2;
    int below = monitor.rcWork.bottom - face.bottom;
    int above = face.top - monitor.rcWork.top;
    bool upwards = height > below && above > below;
    height = std::min(height, std::max(row + 2, upwards ? above : below));
    int width = std::max((int)(face.right - face.left), (int)SendMessageW(s->combo, CB_GETDROPPEDWIDTH, 0, 0));
    width = std::min(width, (int)(monitor.rcWork.right - monitor.rcWork.left));
    int x = std::clamp((int)face.left, (int)monitor.rcWork.left, (int)monitor.rcWork.right - width);
    int y = upwards ? face.top - height : face.bottom;
    SetWindowPos(s->popup, HWND_TOP, x, y, width, height, SWP_NOACTIVATE);
    s->active = true;
    s->opening = false;
    // The list skips WM_ERASEBKGND and owner-drawn rows (e.g. font previews) can
    // take a while to paint, so DWM would briefly show a blank white surface.
    // Stay cloaked until the first frame has been painted.
    BOOL cloak = TRUE;
    bool cloaked = SUCCEEDED(dwm::SetWindowAttribute(s->popup, DWMWA_CLOAK, &cloak, sizeof(cloak)));
    ShowWindow(s->popup, SW_SHOWNOACTIVATE);
    SendMessageW(s->popup, LB_SETCURSEL, SendMessageW(s->combo, CB_GETCURSEL, 0, 0), 0);
    if (cloaked) {
        RedrawWindow(s->popup, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
        cloak = FALSE;
        dwm::SetWindowAttribute(s->popup, DWMWA_CLOAK, &cloak, sizeof(cloak));
    }
    if ((style & CBS_DROPDOWNLIST) == CBS_DROPDOWNLIST) SetFocus(s->popup);
    SetTimer(s->popup, kComboPopupSubclass, 100, nullptr);
    InvalidateRect(s->combo, nullptr, FALSE);
}

static void AppComboFocusEdit(HWND combo);

static LRESULT CALLBACK CustomComboProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto* s = (ComboPopupState*)data;
    KeepComboPopup keep(s);
    if (msg == CB_SHOWDROPDOWN) {
        if (wp)
            ComboPopupOpen(s);
        else
            ComboPopupClose(s, false);
        return TRUE;
    }
    if (msg == CB_GETDROPPEDSTATE) return s->active;
    if (msg == CB_GETDROPPEDCONTROLRECT && s->active) return GetWindowRect(s->popup, (RECT*)lp);
    if (msg == kComboCheckFocus) {
        if (s->active && !ComboPopupOwnsFocus(s)) ComboPopupClose(s, false);
        return 0;
    }
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
        COMBOBOXINFO info{sizeof(info)};
        GetAppComboBoxInfo(hwnd, &info);
        if ((GetWindowLongPtrW(hwnd, GWL_STYLE) & CBS_DROPDOWNLIST) == CBS_DROPDOWNLIST ||
            GET_X_LPARAM(lp) >= info.rcButton.left) {
            if (s->active)
                ComboPopupClose(s, false);
            else
                ComboPopupOpen(s);
            return 0;
        }
        // The text window is only one line, centered in the face. A click in
        // the padding above or below it still belongs to that edit.
        AppComboFocusEdit(hwnd);
    }
    if (msg == WM_LBUTTONUP) {
        COMBOBOXINFO info{sizeof(info)};
        GetAppComboBoxInfo(hwnd, &info);
        if ((GetWindowLongPtrW(hwnd, GWL_STYLE) & 3) == CBS_DROPDOWNLIST || GET_X_LPARAM(lp) >= info.rcButton.left)
            return 0;
    }
    if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) &&
        (wp == VK_F4 || (wp == VK_DOWN && (GetKeyState(VK_MENU) & 0x8000)))) {
        if (s->active)
            ComboPopupClose(s, false);
        else
            ComboPopupOpen(s);
        return 0;
    }
    if (msg == WM_SETREDRAW) s->redraw = wp != 0;
    if (msg == WM_NCDESTROY) {
        s->destroying = true;
        ComboPopupClose(s, false);
        if (s->popup) DestroyWindow(s->popup);
        RemovePropW(hwnd, kComboPopupState);
        RemoveWindowSubclass(hwnd, CustomComboProc, id);
        --s->refs;
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    if (!s->destroying && s->active &&
        (msg == CB_RESETCONTENT || msg == CB_ADDSTRING || msg == CB_INSERTSTRING || msg == CB_DELETESTRING ||
         msg == CB_SETITEMDATA || msg == CB_SETITEMHEIGHT || msg == WM_SETFONT || (msg == WM_SETREDRAW && wp)))
        ComboPopupRebuild(s);
    return result;
}

static LRESULT CALLBACK CustomComboEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto* s = (ComboPopupState*)data;
    KeepComboPopup keep(s);
    // The native edit forwards these keys directly to the combo implementation,
    // bypassing CB_SHOWDROPDOWN and our custom popup if left unhandled.
    if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) &&
        (wp == VK_F4 || ((wp == VK_DOWN || wp == VK_UP) && (GetKeyState(VK_MENU) & 0x8000)))) {
        if (s->active)
            ComboPopupClose(s, false);
        else
            ComboPopupOpen(s);
        return 0;
    }
    if ((msg == WM_KEYUP || msg == WM_SYSKEYUP) && wp == VK_F4) return 0;
    if (s->active && msg == WM_KEYDOWN && (wp == VK_UP || wp == VK_DOWN || wp == VK_PRIOR || wp == VK_NEXT)) {
        SendMessageW(s->popup, msg, wp, lp);
        int selection = (int)SendMessageW(s->popup, LB_GETCURSEL, 0, 0);
        if (selection >= 0) SendMessageW(s->combo, CB_SETCURSEL, selection, 0);
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, CustomComboEditProc, id);
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void InstallCustomComboDropdown(HWND combo) {
    if (!combo) return;
    LONG_PTR type = GetWindowLongPtrW(combo, GWL_STYLE) & 3;
    if (type != CBS_DROPDOWN && type != CBS_DROPDOWNLIST) return;
    auto* s = (ComboPopupState*)GetPropW(combo, kComboPopupState);
    if (!s) {
        s = new ComboPopupState();
        s->combo = combo;
        SetPropW(combo, kComboPopupState, s);
        SetWindowSubclass(combo, CustomComboProc, kComboPopupSubclass, (DWORD_PTR)s);
    }
    COMBOBOXINFO info{sizeof(info)};
    if (GetAppComboBoxInfo(combo, &info) && info.hwndItem && info.hwndItem != combo)
        SetWindowSubclass(info.hwndItem, CustomComboEditProc, kComboPopupSubclass, (DWORD_PTR)s);
}
HWND GetCustomComboPopup(HWND combo) {
    auto* s = (ComboPopupState*)GetPropW(combo, kComboPopupState);
    return s && s->active ? s->popup : nullptr;
}

// The closed face, item storage and editable child are all application-owned.
struct AppComboState {
    HWND hwnd = nullptr;
    HWND edit = nullptr;
    HFONT font = nullptr;
    Vec<WCHAR*> items;
    Vec<LPARAM> data;
    WCHAR* text = nullptr;
    WCHAR* cue = nullptr;
    int selected = -1;
    int rowHeight = 20;
    int faceHeight = 0;
    int dropWidth = 0;
    int minVisible = 12;
    bool settingText = false;
    HBRUSH brush = nullptr;
    ~AppComboState() {
        for (auto* item : items) free(item);
        free(text);
        free(cue);
        DeleteObject(brush);
    }
};
static AppComboState* AppCombo(HWND hwnd) {
    return (AppComboState*)GetPropW(hwnd, L"SumatraComboData");
}
static void AppComboFocusEdit(HWND hwnd) {
    auto* s = AppCombo(hwnd);
    if (s && s->edit) {
        SetFocus(s->edit);
    }
}
bool GetAppComboBoxInfo(HWND hwnd, COMBOBOXINFO* info) {
    auto* s = AppCombo(hwnd);
    if (!s || !info) return false;
    *info = {};
    info->cbSize = sizeof(*info);
    GetClientRect(hwnd, &info->rcItem);
    info->rcButton = info->rcItem;
    info->rcButton.left = std::max(0L, info->rcButton.right - DpiScale(hwnd, 28));
    info->rcItem.left += DpiScale(hwnd, 7);
    info->rcItem.right = info->rcButton.left;
    info->hwndCombo = hwnd;
    info->hwndItem = s->edit ? s->edit : hwnd;
    info->hwndList = GetCustomComboPopup(hwnd);
    return true;
}
static void AppComboLayout(AppComboState* s) {
    if (!s->edit) return;
    COMBOBOXINFO info{};
    GetAppComboBoxInfo(s->hwnd, &info);
    int height = HwndMeasureText(s->hwnd, "Ag", s->font).dy;
    int y = std::max(1, ((int)info.rcItem.bottom - height) / 2);
    MoveWindow(s->edit, info.rcItem.left, y, std::max(1L, info.rcItem.right - info.rcItem.left), height, TRUE);
}
static void AppComboSetText(AppComboState* s, const WCHAR* value) {
    WCHAR* copy = str::Dup(value ? value : L"");
    free(s->text);
    s->text = copy;
    if (s->edit) {
        s->settingText = true;
        SetWindowTextW(s->edit, s->text);
        s->settingText = false;
    }
    InvalidateRect(s->hwnd, nullptr, FALSE);
}
static void AppComboPaint(AppComboState* s, HDC target) {
    RECT rc{};
    GetClientRect(s->hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, rc.right, rc.bottom);
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
    COLORREF bg = ThemeWindowControlBackgroundColor();
    ScopedGdiObj<HBRUSH> brush(CreateSolidBrush(bg));
    FillRect(dc, &rc, brush);
    COLORREF ink = IsWindowEnabled(s->hwnd) ? ThemeWindowTextColor() : ThemeWindowTextDisabledColor();
    ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, ThemeMenuColors().border));
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    RoundRect(dc, 0, 0, rc.right, rc.bottom, DpiScale(s->hwnd, 5), DpiScale(s->hwnd, 5));
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, ink);
    HFONT oldFont = s->font ? SelectFont(dc, s->font) : nullptr;
    COMBOBOXINFO info{};
    GetAppComboBoxInfo(s->hwnd, &info);
    RECT arrow = info.rcButton;
    DrawTextW(dc, L"⌄", -1, &arrow, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (!s->edit) {
        if (GetWindowLongPtrW(s->hwnd, GWL_STYLE) & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) {
            DRAWITEMSTRUCT item{};
            item.CtlType = ODT_COMBOBOX;
            item.CtlID = GetDlgCtrlID(s->hwnd);
            item.itemID = s->selected;
            item.itemData = s->selected >= 0 ? s->data[s->selected] : 0;
            item.itemAction = ODA_DRAWENTIRE;
            item.itemState = ODS_COMBOBOXEDIT | ODS_NOFOCUSRECT | (IsWindowEnabled(s->hwnd) ? 0 : ODS_DISABLED);
            item.hwndItem = s->hwnd;
            item.hDC = dc;
            item.rcItem = info.rcItem;
            InflateRect(&item.rcItem, -1, -1);
            SendMessageW(GetParent(s->hwnd), WM_DRAWITEM, item.CtlID, (LPARAM)&item);
        } else {
            DrawTextW(dc,
                      s->text && *s->text ? s->text
                      : s->cue            ? s->cue
                                          : L"",
                      -1, &info.rcItem, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
    }
    if (oldFont) SelectFont(dc, oldFont);
    BitBlt(target, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
}
static LRESULT CALLBACK AppComboProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* s = AppCombo(hwnd);
    if (msg == WM_NCCREATE) {
        s = new AppComboState();
        s->hwnd = hwnd;
        s->faceHeight = DpiScale(hwnd, 24);
        s->rowHeight = DpiScale(hwnd, 20);
        SetPropW(hwnd, L"SumatraComboData", s);
        SetWindowLongPtrW(hwnd, GWL_STYLE,
                          (GetWindowLongPtrW(hwnd, GWL_STYLE) | CBS_HASSTRINGS) & ~(WS_VSCROLL | WS_HSCROLL));
        return TRUE;
    }
    if (!s) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
        case WM_CREATE: {
            if ((GetWindowLongPtrW(hwnd, GWL_STYLE) & 3) == CBS_DROPDOWN) {
                s->edit = CreateWindowExW(0, L"Edit", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 1, 1, hwnd,
                                          (HMENU)1001, GetModuleHandleW(nullptr), nullptr);
                InstallCustomImeEditor(s->edit);
            }
            InstallCustomComboDropdown(hwnd);
            AppComboLayout(s);
            return 0;
        }
        case WM_WINDOWPOSCHANGING: {
            auto* pos = (WINDOWPOS*)lp;
            if (!(pos->flags & SWP_NOSIZE)) pos->cy = s->faceHeight;
            return 0;
        }
        case WM_SIZE:
            AppComboLayout(s);
            return 0;
        case WM_GETFONT:
            return (LRESULT)s->font;
        case WM_SETFONT: {
            s->font = (HFONT)wp;
            s->rowHeight = HwndMeasureText(hwnd, "Ag", s->font).dy + DpiScale(hwnd, 6);
            s->faceHeight = s->rowHeight;
            if (s->edit) SendMessageW(s->edit, msg, wp, lp);
            RECT faceRect{};
            GetWindowRect(hwnd, &faceRect);
            SetWindowPos(hwnd, nullptr, 0, 0, faceRect.right - faceRect.left, s->faceHeight,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            AppComboLayout(s);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_SETTEXT:
            AppComboSetText(s, (const WCHAR*)lp);
            return TRUE;
        case WM_GETTEXT:
            if (s->edit) return SendMessageW(s->edit, msg, wp, lp);
            if (wp && lp) {
                const WCHAR* text = s->text ? s->text : L"";
                size_t count = std::min((size_t)wp - 1, wcslen(text));
                memcpy((WCHAR*)lp, text, count * sizeof(WCHAR));
                ((WCHAR*)lp)[count] = 0;
                return count;
            }
            return 0;
        case WM_GETTEXTLENGTH:
            return s->edit ? GetWindowTextLengthW(s->edit) : s->text ? wcslen(s->text) : 0;
        case CB_ADDSTRING:
        case CB_INSERTSTRING: {
            const WCHAR* text = lp ? (const WCHAR*)lp : L"";
            int index = msg == CB_ADDSTRING || (int)wp < 0 ? s->items.Size() : std::min((int)wp, s->items.Size());
            if (GetWindowLongPtrW(hwnd, GWL_STYLE) & CBS_SORT) {
                index = 0;
                while (index < s->items.Size() && _wcsicmp(s->items[index], text) <= 0) ++index;
            }
            s->items.InsertAt(index, str::Dup(text));
            s->data.InsertAt(index, 0);
            if (s->selected >= index) ++s->selected;
            return index;
        }
        case CB_DELETESTRING: {
            int index = (int)wp;
            if (index < 0 || index >= s->items.Size()) return CB_ERR;
            free(s->items[index]);
            s->items.RemoveAt(index);
            s->data.RemoveAt(index);
            if (s->selected == index) {
                s->selected = -1;
                AppComboSetText(s, L"");
            } else if (s->selected > index)
                --s->selected;
            return s->items.Size();
        }
        case CB_RESETCONTENT:
            for (auto* item : s->items) free(item);
            s->items.Reset();
            s->data.Reset();
            s->selected = -1;
            AppComboSetText(s, L"");
            return 0;
        case CB_GETCOUNT:
            return s->items.Size();
        case CB_GETCURSEL:
            return s->selected;
        case CB_SETCURSEL:
            s->selected = (int)wp >= 0 && (int)wp < s->items.Size() ? (int)wp : -1;
            AppComboSetText(s, s->selected >= 0 ? s->items[s->selected] : L"");
            return s->selected;
        case CB_GETLBTEXTLEN:
        case CB_GETLBTEXT:
            if ((int)wp < 0 || (int)wp >= s->items.Size()) return CB_ERR;
            if (msg == CB_GETLBTEXT && lp) wcscpy((WCHAR*)lp, s->items[(int)wp]);
            return wcslen(s->items[(int)wp]);
        case CB_GETITEMDATA:
        case CB_SETITEMDATA:
            if ((int)wp < 0 || (int)wp >= s->data.Size()) return CB_ERR;
            if (msg == CB_SETITEMDATA) s->data[(int)wp] = lp;
            return msg == CB_SETITEMDATA ? 0 : s->data[(int)wp];
        case CB_FINDSTRING:
        case CB_FINDSTRINGEXACT:
            for (int i = 1; i <= s->items.Size(); i++) {
                int index = ((int)wp + i + s->items.Size()) % s->items.Size();
                if (msg == CB_FINDSTRINGEXACT ? _wcsicmp(s->items[index], (WCHAR*)lp) == 0
                                              : _wcsnicmp(s->items[index], (WCHAR*)lp, wcslen((WCHAR*)lp)) == 0)
                    return index;
            }
            return CB_ERR;
        case CB_GETITEMHEIGHT:
            return (int)wp == -1 ? s->faceHeight - DpiScale(hwnd, 4) : s->rowHeight;
        case CB_SETITEMHEIGHT:
            if ((int)wp == -1) {
                s->faceHeight = std::max(1, (int)lp + DpiScale(hwnd, 4));
                RECT rc{};
                GetWindowRect(hwnd, &rc);
                SetWindowPos(hwnd, nullptr, 0, 0, rc.right - rc.left, s->faceHeight,
                             SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            } else
                s->rowHeight = std::max(1, (int)lp);
            return 0;
        case CB_SETMINVISIBLE:
            s->minVisible = std::max(1, (int)wp);
            return TRUE;
        case CB_GETMINVISIBLE:
            return s->minVisible;
        case CB_SETDROPPEDWIDTH:
            s->dropWidth = (int)wp;
            return wp;
        case CB_GETDROPPEDWIDTH:
            return s->dropWidth;
        case CB_GETDROPPEDCONTROLRECT: {
            if (!lp) return FALSE;
            GetWindowRect(hwnd, (RECT*)lp);
            ((RECT*)lp)->bottom += s->rowHeight * s->minVisible;
            return TRUE;
        }
        case CB_GETEDITSEL:
            return s->edit ? SendMessageW(s->edit, EM_GETSEL, wp, lp) : CB_ERR;
        case CB_SETEDITSEL:
            return s->edit ? SendMessageW(s->edit, EM_SETSEL, LOWORD(lp), HIWORD(lp)) : CB_ERR;
        case CB_SETCUEBANNER:
            free(s->cue);
            s->cue = str::Dup((WCHAR*)lp);
            if (s->edit) SendMessageW(s->edit, EM_SETCUEBANNER, wp, lp);
            InvalidateRect(hwnd, nullptr, FALSE);
            return TRUE;
        case WM_COMMAND:
            if ((HWND)lp == s->edit && !s->settingText) {
                int code = HIWORD(wp) == EN_CHANGE      ? CBN_EDITCHANGE
                           : HIWORD(wp) == EN_SETFOCUS  ? CBN_SETFOCUS
                           : HIWORD(wp) == EN_KILLFOCUS ? CBN_KILLFOCUS
                                                        : -1;
                if (code >= 0) {
                    if (code == CBN_EDITCHANGE) s->selected = -1;
                    SendMessageW(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwnd), code), (LPARAM)hwnd);
                }
            }
            return 0;
        case WM_CTLCOLOREDIT: {
            COLORREF bg = ThemeWindowControlBackgroundColor();
            DeleteObject(s->brush);
            s->brush = CreateSolidBrush(bg);
            SetBkColor((HDC)wp, bg);
            SetTextColor((HDC)wp, ThemeWindowTextColor());
            return (LRESULT)s->brush;
        }
        case WM_ENABLE:
            if (s->edit) EnableWindow(s->edit, wp != 0);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_SETFOCUS:
            if (s->edit) SetFocus(s->edit);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_KILLFOCUS:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DLGC_WANTCHARS;
        case WM_KEYDOWN:
            if (wp == VK_DOWN || wp == VK_UP) {
                int next = std::clamp(s->selected + (wp == VK_DOWN ? 1 : -1), 0, std::max(0, s->items.Size() - 1));
                SendMessageW(hwnd, CB_SETCURSEL, next, 0);
                SendMessageW(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwnd), CBN_SELCHANGE), (LPARAM)hwnd);
                return 0;
            }
            break;
        case WM_THEMECHANGED:
            if (s->edit) InvalidateRect(s->edit, nullptr, TRUE);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            AppComboPaint(s, dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_PRINTCLIENT:
            AppComboPaint(s, (HDC)wp);
            return 0;
        case WM_NCDESTROY:
            RemovePropW(hwnd, L"SumatraComboData");
            delete s;
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
const WCHAR* RegisterCustomComboBox() {
    static ATOM atom = 0;
    if (!atom) {
        WNDCLASSW cls{};
        cls.lpfnWndProc = AppComboProc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = L"SumatraCombo";
        atom = RegisterClassW(&cls);
    }
    return atom ? L"SumatraCombo" : nullptr;
}
