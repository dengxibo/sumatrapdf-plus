/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */
#pragma once
#include <oleacc.h>

// Implementation shared by the ListBox wrapper's custom-window backend.
// There is no native LISTBOX window, non-client scrollbar, or scroll range.
static constexpr WCHAR kCustomListClass[] = L"SumatraList";
static constexpr UINT kCustomListSync = WM_APP + 0x371;
struct CustomListState {
    HWND hwnd = nullptr;
    HFONT font = nullptr;
    Vec<WCHAR*> items;
    Vec<LPARAM> data;
    Vec<u8> selection;
    int selected = -1;
    int anchor = -1;
    bool extended = false;
    int top = 0;
    int height = 20;
    int wheel = 0;
    bool redraw = true;
    WCHAR prefix[64]{};
    int prefixLen = 0;
    ULONGLONG typedAt = 0;
    IAccessible* accessible = nullptr;
    ~CustomListState() {
        Clear();
        if (accessible) accessible->Release();
    }
    void Clear() {
        for (WCHAR* item : items) free(item);
        items.Reset();
        data.Reset();
        selection.Reset();
        selected = -1;
        anchor = -1;
        top = 0;
    }
};

static int CustomListPage(CustomListState* s) {
    return std::max(1, ClientRect(s->hwnd).dy / s->height);
}
static void CustomListSync(CustomListState* s) {
    if (!s->redraw) return;
    s->top = std::clamp(s->top, 0, std::max(0, s->items.Size() - CustomListPage(s)));
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS};
    info.nMax = std::max(0, s->items.Size() - 1);
    info.nPage = CustomListPage(s);
    info.nPos = s->top;
    SidebarScrollbarSetInfo(s->hwnd, info, DpiScale(s->hwnd, 16));
}
static void CustomListInvalidate(CustomListState* s) {
    if (s->redraw) InvalidateRect(s->hwnd, nullptr, FALSE);
}
static void CustomListScroll(CustomListState* s, int top) {
    top = std::clamp(top, 0, std::max(0, s->items.Size() - CustomListPage(s)));
    if (top == s->top) return;
    s->top = top;
    CustomListSync(s);
    CustomListInvalidate(s);
}
static bool CustomListIsSelected(CustomListState* s, int index) {
    if (!s->items.isValidIndex(index)) return false;
    return s->extended ? s->selection[index] != 0 : index == s->selected;
}

static void CustomListSetCaret(CustomListState* s, int selected) {
    bool moved = selected != s->selected;
    s->selected = selected;
    if (selected >= 0) {
        if (selected < s->top) CustomListScroll(s, selected);
        if (selected >= s->top + CustomListPage(s)) CustomListScroll(s, selected - CustomListPage(s) + 1);
    }
    if (moved) CustomListInvalidate(s);
}

static void CustomListSelectionChanged(CustomListState* s, bool notify) {
    CustomListInvalidate(s);
    NotifyWinEvent(s->extended ? EVENT_OBJECT_SELECTIONWITHIN : EVENT_OBJECT_SELECTION, s->hwnd, OBJID_CLIENT,
                   s->extended ? CHILDID_SELF : s->selected + 1);
    if (notify)
        SendMessageW(GetParent(s->hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(s->hwnd), LBN_SELCHANGE), (LPARAM)s->hwnd);
}

static void CustomListSelect(CustomListState* s, int selected, bool notify, bool shift = false, bool ctrl = false) {
    bool changed = selected != s->selected;
    if (s->extended) {
        changed = false;
        if (!shift || s->anchor < 0) s->anchor = selected;
        int first = std::min(selected, s->anchor);
        int last = std::max(selected, s->anchor);
        for (int i = 0; i < s->selection.Size(); i++) {
            bool previous = s->selection[i] != 0;
            bool next = i == selected;
            if (shift) {
                next = (i >= first && i <= last) || (ctrl && previous);
            } else if (ctrl) {
                next = i == selected ? !previous : previous;
            }
            s->selection[i] = next;
            changed |= next != previous;
        }
    }
    CustomListSetCaret(s, selected);
    if (changed) CustomListSelectionChanged(s, notify);
}
static void CustomListPaint(CustomListState* s, HDC target, const RECT& dirty) {
    Rect client = ClientRect(s->hwnd);
    if (client.dx <= 0 || client.dy <= 0) return;
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, client.dx, client.dy);
    if (!dc || !bitmap) {
        if (dc) DeleteDC(dc);
        if (bitmap) DeleteObject(bitmap);
        return;
    }
    HGDIOBJ old = SelectObject(dc, bitmap);
    RECT bounds = ToRECT(client);
    Wnd* control = WndListFindByHwnd(s->hwnd);
    HWND combo = (HWND)GetPropW(s->hwnd, L"SumatraComboOwner");
    COLORREF color = control && !IsSpecialColor(control->bgColor) ? control->bgColor
                     : combo                                      ? ThemeWindowControlBackgroundColor()
                                                                  : ThemeSidebarBackgroundColor();
    ScopedGdiObj<HBRUSH> background(CreateSolidBrush(color));
    FillRect(dc, &bounds, background);
    HFONT oldFont = s->font ? SelectFont(dc, s->font) : nullptr;
    SetBkMode(dc, TRANSPARENT);
    int end = std::min(s->items.Size(), s->top + CustomListPage(s) + 1);
    for (int i = s->top; i < end; i++) {
        DRAWITEMSTRUCT item{};
        item.CtlType = ODT_LISTBOX;
        item.CtlID = GetDlgCtrlID(s->hwnd);
        item.itemID = i;
        item.itemAction = ODA_DRAWENTIRE;
        bool selected = CustomListIsSelected(s, i);
        item.itemState = selected ? ODS_SELECTED : 0;
        if (i == s->selected && GetFocus() == s->hwnd) item.itemState |= ODS_FOCUS;
        if (combo) item.itemState |= ODS_NOFOCUSRECT;
        item.hwndItem = s->hwnd;
        item.hDC = dc;
        int y = (i - s->top) * s->height;
        item.rcItem = {0, y, client.dx, y + s->height};
        if (combo) item.rcItem.right = std::max(0, (int)item.rcItem.right - DpiScale(s->hwnd, 16));
        item.itemData = s->data[i];
        int saved = SaveDC(dc);
        IntersectClipRect(dc, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom);
        if (GetWindowLongPtrW(s->hwnd, GWL_STYLE) & LBS_OWNERDRAWFIXED) {
            if (combo) {
                item.CtlType = ODT_COMBOBOX;
                item.CtlID = GetDlgCtrlID(combo);
                item.hwndItem = combo;
            }
            SendMessageW(GetParent(combo ? combo : s->hwnd), WM_DRAWITEM, item.CtlID, (LPARAM)&item);
        } else {
            RECT text = item.rcItem;
            text.right -= DpiScale(s->hwnd, 16);
            if (selected) {
                ScopedGdiObj<HBRUSH> brush(CreateSolidBrush(ThemeInspectorSelectedBackgroundColor()));
                FillRect(dc, &text, brush);
            }
            SetTextColor(dc, selected ? ThemeInspectorSelectedTextColor() : ThemeWindowTextColor());
            text.left += DpiScale(s->hwnd, 4);
            DrawTextW(dc, s->items[i], -1, &text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        RestoreDC(dc, saved);
    }
    if (oldFont) SelectFont(dc, oldFont);
    BitBlt(target, dirty.left, dirty.top, dirty.right - dirty.left, dirty.bottom - dirty.top, dc, dirty.left, dirty.top,
           SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}
#include "wingui/ListBoxCustomAccessibility.h"

static LRESULT CALLBACK CustomListProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* s = (CustomListState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        // USER32 marshals LB_GETTEXT according to this style even for a custom
        // class. Our owner-drawn lists store strings, never pointer-only items.
        SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) | LBS_HASSTRINGS);
        s = new CustomListState();
        s->hwnd = hwnd;
        s->extended = (GetWindowLongPtrW(hwnd, GWL_STYLE) & LBS_EXTENDEDSEL) != 0;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)s);
    }
    if (!s) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
        case WM_NCCALCSIZE:
            if (lp && (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_BORDER))
                InflateRect(wp ? &((NCCALCSIZE_PARAMS*)lp)->rgrc[0] : (RECT*)lp, -1, -1);
            return 0;
        case WM_NCPAINT:
            if (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_BORDER) {
                HDC dc = GetWindowDC(hwnd);
                RECT rc{};
                GetWindowRect(hwnd, &rc);
                OffsetRect(&rc, -rc.left, -rc.top);
                ScopedGdiObj<HBRUSH> brush(CreateSolidBrush(ThemeMenuColors().border));
                FrameRect(dc, &rc, brush);
                ReleaseDC(hwnd, dc);
            }
            return 0;
        case WM_GETOBJECT:
            if ((LONG)lp == OBJID_CLIENT) {
                if (!s->accessible) s->accessible = new CustomListAccessible(hwnd);
                return LresultFromObject(IID_IAccessible, wp, s->accessible);
            }
            break;
        case LB_ADDSTRING:
        case LB_INSERTSTRING: {
            int index = msg == LB_ADDSTRING || (int)wp < 0 ? s->items.Size() : std::min((int)wp, s->items.Size());
            s->items.InsertAt(index, str::Dup(lp ? (WCHAR*)lp : L""));
            s->data.InsertAt(index, 0);
            if (s->extended) s->selection.InsertAt(index, 0);
            if (s->selected >= index) ++s->selected;
            if (s->anchor >= index) ++s->anchor;
            CustomListSync(s);
            if (index >= s->top && index <= s->top + CustomListPage(s)) CustomListInvalidate(s);
            return index;
        }
        case LB_DELETESTRING:
            if ((int)wp < 0 || (int)wp >= s->items.Size()) return LB_ERR;
            free(s->items[(int)wp]);
            s->items.RemoveAt((int)wp);
            s->data.RemoveAt((int)wp);
            if (s->extended) s->selection.RemoveAt((int)wp);
            if (s->selected == (int)wp)
                s->selected = -1;
            else if (s->selected > (int)wp)
                --s->selected;
            if (s->anchor == (int)wp)
                s->anchor = -1;
            else if (s->anchor > (int)wp)
                --s->anchor;
            CustomListSync(s);
            CustomListInvalidate(s);
            return s->items.Size();
        case LB_RESETCONTENT:
            SidebarScrollbarCancelTracking(hwnd);
            s->Clear();
            CustomListSync(s);
            CustomListInvalidate(s);
            return 0;
        case LB_INITSTORAGE:
            s->items.EnsureCap((int)wp);
            s->data.EnsureCap((int)wp);
            return wp;
        case LB_GETCOUNT:
            return s->items.Size();
        case LB_GETCURSEL:
        case LB_GETCARETINDEX:
            return s->selected;
        case LB_SETCURSEL:
            if ((int)wp < -1 || (int)wp >= s->items.Size()) return LB_ERR;
            CustomListSelect(s, (int)wp, false);
            return s->selected;
        case LB_GETSEL:
            return CustomListIsSelected(s, (int)wp);
        case LB_GETSELCOUNT: {
            if (!s->extended) return LB_ERR;
            int count = 0;
            for (u8 selected : s->selection) count += selected != 0;
            return count;
        }
        case LB_GETSELITEMS: {
            if (!s->extended || !lp) return LB_ERR;
            int count = 0;
            auto* rows = (int*)lp;
            for (int i = 0; i < s->selection.Size() && count < (int)wp; i++) {
                if (s->selection[i]) rows[count++] = i;
            }
            return count;
        }
        case LB_SETSEL: {
            int index = (int)lp;
            if (!s->extended || index < -1 || index >= s->items.Size()) return LB_ERR;
            bool changed = false;
            int start = index < 0 ? 0 : index;
            int end = index < 0 ? s->selection.Size() : index + 1;
            for (int i = start; i < end; i++) {
                changed |= s->selection[i] != (wp != 0);
                s->selection[i] = wp != 0;
            }
            if (changed) CustomListSelectionChanged(s, false);
            return 0;
        }
        case LB_GETTOPINDEX:
            return s->top;
        case LB_SETTOPINDEX:
            CustomListScroll(s, (int)wp);
            return 0;
        case LB_GETITEMHEIGHT:
            return s->height;
        case LB_SETITEMHEIGHT:
            s->height = std::max(1, (int)lp);
            CustomListSync(s);
            CustomListInvalidate(s);
            return 0;
        case LB_GETITEMRECT: {
            if (!lp || (int)wp < 0 || (int)wp >= s->items.Size()) return LB_ERR;
            int y = ((int)wp - s->top) * s->height;
            *(RECT*)lp = {0, y, ClientRect(hwnd).dx, y + s->height};
            return 0;
        }
        case LB_ITEMFROMPOINT: {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            Rect client = ClientRect(hwnd);
            int index = s->top + std::max(0, y) / s->height;
            bool outside =
                x < 0 || x >= client.dx - DpiScale(hwnd, 16) || y < 0 || y >= client.dy || index >= s->items.Size();
            return MAKELRESULT(std::clamp(index, 0, std::max(0, s->items.Size() - 1)), outside);
        }
        case LB_GETTEXTLEN:
        case LB_GETTEXT:
            if ((int)wp < 0 || (int)wp >= s->items.Size()) return LB_ERR;
            if (msg == LB_GETTEXT && lp) wcscpy((WCHAR*)lp, s->items[(int)wp]);
            return wcslen(s->items[(int)wp]);
        case LB_GETITEMDATA:
        case LB_SETITEMDATA:
            if ((int)wp < 0 || (int)wp >= s->data.Size()) return LB_ERR;
            if (msg == LB_SETITEMDATA) s->data[(int)wp] = lp;
            return msg == LB_SETITEMDATA ? 0 : s->data[(int)wp];
        case LB_GETHORIZONTALEXTENT:
            return 0;
        case LB_SETHORIZONTALEXTENT:
            return 0;
        case kCustomListSync:
            CustomListSync(s);
            return 0;
        case WM_GETFONT:
            return (LRESULT)s->font;
        case WM_SETFONT:
            s->font = (HFONT)wp;
            s->height = std::max(1, HwndMeasureText(hwnd, "Ag", s->font).dy + DpiScale(hwnd, 4));
            CustomListSync(s);
            if (lp) CustomListInvalidate(s);
            return 0;
        case WM_SETREDRAW:
            s->redraw = wp != 0;
            if (s->redraw) CustomListSync(s);
            return 0;
        case WM_ERASEBKGND:
            return TRUE;
        case WM_SIZE:
        case WM_THEMECHANGED:
            CustomListSync(s);
            CustomListInvalidate(s);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            if (s->redraw) CustomListPaint(s, dc, ps.rcPaint);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_PRINTCLIENT: {
            RECT rc = ToRECT(ClientRect(hwnd));
            CustomListPaint(s, (HDC)wp, rc);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            s->wheel += GET_WHEEL_DELTA_WPARAM(wp);
            int ticks = s->wheel / WHEEL_DELTA;
            s->wheel %= WHEEL_DELTA;
            UINT lines = 3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
            CustomListScroll(s, s->top - ticks * (lines == WHEEL_PAGESCROLL ? CustomListPage(s) : (int)lines));
            return 0;
        }
        case WM_VSCROLL: {
            int top = s->top;
            switch (LOWORD(wp)) {
                case SB_TOP:
                    top = 0;
                    break;
                case SB_BOTTOM:
                    top = s->items.Size();
                    break;
                case SB_LINEUP:
                    --top;
                    break;
                case SB_LINEDOWN:
                    ++top;
                    break;
                case SB_PAGEUP:
                    top -= CustomListPage(s);
                    break;
                case SB_PAGEDOWN:
                    top += CustomListPage(s);
                    break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION:
                    if (!SidebarScrollbarTrackPosition(hwnd, &top)) top = HIWORD(wp);
                    break;
            }
            CustomListScroll(s, top);
            return 0;
        }
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DLGC_WANTCHARS;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            CustomListInvalidate(s);
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            SetFocus(hwnd);
            int index = s->top + GET_Y_LPARAM(lp) / s->height;
            if (index < 0 || index >= s->items.Size()) return 0;
            if (msg == WM_LBUTTONDOWN)
                CustomListSelect(s, index, true, (wp & MK_SHIFT) != 0, (wp & MK_CONTROL) != 0);
            else
                SendMessageW(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwnd), LBN_DBLCLK), (LPARAM)hwnd);
            return 0;
        }
        case WM_KEYDOWN: {
            if (s->items.IsEmpty()) return 0;
            bool shift = s->extended && IsShiftPressed();
            bool ctrl = s->extended && IsCtrlPressed();
            int index = s->selected < 0 ? 0 : s->selected;
            switch (wp) {
                case VK_SPACE:
                    if (!s->extended) return DefWindowProcW(hwnd, msg, wp, lp);
                    CustomListSelect(s, index, true, shift, ctrl);
                    return 0;
                case VK_UP:
                    --index;
                    break;
                case VK_DOWN:
                    ++index;
                    break;
                case VK_PRIOR:
                    index -= CustomListPage(s);
                    break;
                case VK_NEXT:
                    index += CustomListPage(s);
                    break;
                case VK_HOME:
                    index = 0;
                    break;
                case VK_END:
                    index = s->items.Size() - 1;
                    break;
                default:
                    return DefWindowProcW(hwnd, msg, wp, lp);
            }
            index = std::clamp(index, 0, s->items.Size() - 1);
            if (ctrl && !shift)
                CustomListSetCaret(s, index);
            else
                CustomListSelect(s, index, true, shift, ctrl);
            return 0;
        }
        case WM_CHAR: {
            if (wp < 32) return 0;
            ULONGLONG now = GetTickCount64();
            if (now - s->typedAt > 1000) s->prefixLen = 0;
            s->typedAt = now;
            if (s->prefixLen >= dimof(s->prefix) - 1) s->prefixLen = 0;
            s->prefix[s->prefixLen++] = (WCHAR)wp;
            s->prefix[s->prefixLen] = 0;
            for (int n = 1; n <= s->items.Size(); n++) {
                int index = (std::max(0, s->selected) + n) % s->items.Size();
                if (_wcsnicmp(s->items[index], s->prefix, s->prefixLen) == 0) {
                    CustomListSelect(s, index, true);
                    break;
                }
            }
            return 0;
        }
        case WM_DESTROY:
            SidebarScrollbarCancelTracking(hwnd);
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            delete s;
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
const WCHAR* RegisterCustomListBox() {
    static ATOM atom = 0;
    if (!atom) {
        WNDCLASSW cls{};
        cls.style = CS_DBLCLKS;
        cls.lpfnWndProc = CustomListProc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = kCustomListClass;
        atom = RegisterClassW(&cls);
    }
    return atom ? kCustomListClass : nullptr;
}
