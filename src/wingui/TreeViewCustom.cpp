/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

// This is a Sumatra window, not a subclass of SysTreeView32.
// The TVM interface keeps the TOC's editing,
// filtering and drag/drop code independent of the control implementation.
#include "utils/BaseUtil.h"
#include "utils/WinUtil.h"
#include "utils/Dpi.h"
#include "wingui/UIModels.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"
#include "wingui/TreeViewCustom.h"
#include "Theme.h"
#include "Translations.h"
#include "OverlayScrollbar.h"
#include <oleacc.h>

static constexpr WCHAR kCustomTreeClass[] = L"SumatraTocTree";
static constexpr WCHAR kCustomTreeProperty[] = L"SumatraCustomTree";

struct CustomTreeNode {
    CustomTreeNode* parent = nullptr;
    CustomTreeNode* child = nullptr;
    CustomTreeNode* next = nullptr;
    CustomTreeNode* prev = nullptr;
    WCHAR* text = nullptr;
    LPARAM param = 0;
    UINT state = 0;
    LONG accessibleId = 0;
    int integral = 1;
    int depth = 0;
    // Set before children are inserted. Collapsed PDF bookmarks keep this
    // so the expander is visible and the first expand can fill them in.
    int childCount = 0;
    int top = -1;
    bool alive = true;
    ~CustomTreeNode() { free(text); }
};

struct CustomTree {
    HWND hwnd = nullptr;
    HWND tips = nullptr;
    HWND edit = nullptr;
    CustomTreeNode root;
    Vec<CustomTreeNode*> nodes;
    Vec<CustomTreeNode*> rows;
    CustomTreeNode* selected = nullptr;
    CustomTreeNode* hot = nullptr;
    CustomTreeNode* editing = nullptr;
    u64 deletionGeneration = 0;
    HFONT font = nullptr;
    COLORREF bg = CLR_DEFAULT;
    COLORREF fg = CLR_DEFAULT;
    int rowHeight = 20;
    int indent = 16;
    int scrollY = 0;
    int contentHeight = 0;
    int contentRight = 0;
    int wheelRemainder = 0;
    int viewportWidth = -1;
    int viewportHeight = -1;
    int syncedScrollY = -1;
    bool dirty = true;
    bool redraw = true;
    bool layingOut = false;
    bool endingEdit = false;
    WCHAR tooltip[INFOTIPSIZE + 1]{};
    WCHAR search[128]{};
    DWORD searchTime = 0;
    // Pixels for the pending repaint, rendered ahead of WM_PAINT by
    // CustomTreeViewPrerender(). The next WM_PAINT consumes them.
    HBITMAP prerendered = nullptr;
    SIZE prerenderedSize{};
    ~CustomTree() {
        for (auto* n : nodes) delete n;
        if (prerendered) DeleteObject(prerendered);
    }
};

static CustomTree* CustomTreeFor(HWND hwnd) {
    return (CustomTree*)GetPropW(hwnd, kCustomTreeProperty);
}
bool IsCustomTreeView(HWND hwnd) {
    return CustomTreeFor(hwnd) != nullptr;
}

static bool CustomTreeCanExpand(const CustomTreeNode* n) {
    return n && (n->child || n->childCount > 0);
}
static HTREEITEM CustomTreeHandle(CustomTreeNode* n) {
    return (HTREEITEM)n;
}
static CustomTreeNode* CustomTreeItem(LPARAM value) {
    return (CustomTreeNode*)value;
}
static COLORREF CustomTreeBackground(CustomTree* t) {
    return t->bg == CLR_DEFAULT ? ThemeSidebarBackgroundColor() : t->bg;
}
static COLORREF CustomTreeText(CustomTree* t) {
    return t->fg == CLR_DEFAULT ? ThemeWindowTextColor() : t->fg;
}
static void CustomTreeFill(HDC dc, const RECT& rc, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
}
static LRESULT CustomTreeNotify(CustomTree* t, NMHDR* hdr, UINT code) {
    hdr->hwndFrom = t->hwnd;
    hdr->idFrom = GetDlgCtrlID(t->hwnd);
    hdr->code = code;
    return SendMessageW(GetParent(t->hwnd), WM_NOTIFY, hdr->idFrom, (LPARAM)hdr);
}
static TVITEMW CustomTreeNotifyItem(CustomTreeNode* n) {
    TVITEMW item{};
    if (n) {
        item.mask = TVIF_HANDLE | TVIF_PARAM | TVIF_STATE | TVIF_TEXT;
        item.hItem = CustomTreeHandle(n);
        item.lParam = n->param;
        item.state = n->state;
        item.pszText = n->text;
    }
    return item;
}
static void CustomTreeDropPrerendered(CustomTree* t);
static void CustomTreeInvalidate(CustomTree* t, bool layout = false) {
    CustomTreeDropPrerendered(t);
    if (layout) t->dirty = true;
    if (t->redraw) InvalidateRect(t->hwnd, nullptr, FALSE);
}
static CustomTreeNode* CustomTreeNext(CustomTreeNode* n) {
    if (!n) return nullptr;
    if (n->child && (n->state & TVIS_EXPANDED)) return n->child;
    while (n && !n->next) n = n->parent;
    return n ? n->next : nullptr;
}
// The rectangle of this tree that the sidebar actually shows. Fullscreen can
// leave the child taller than the column (WM_DPICHANGED's screen rect). The
// extra height still counts as the page, so an outline that does not fit on
// screen never gets a scrollbar.
static RECT CustomTreeVisibleClient(HWND hwnd) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    HWND parent = GetParent(hwnd);
    if (!parent) {
        return rc;
    }
    RECT parentRc{};
    GetClientRect(parent, &parentRc);
    MapWindowPoints(parent, hwnd, (LPPOINT)&parentRc, 2);
    RECT shown{};
    if (!IntersectRect(&shown, &rc, &parentRc) || shown.right <= shown.left || shown.bottom <= shown.top) {
        return rc;
    }
    return shown;
}

static void CustomTreeLayout(CustomTree* t) {
    if (t->layingOut) return;
    RECT rc = CustomTreeVisibleClient(t->hwnd);
    int viewW = std::max(1L, rc.right - rc.left);
    int viewH = std::max(1L, rc.bottom - rc.top);
    if (!t->dirty && t->viewportWidth == viewW && t->viewportHeight == viewH && t->syncedScrollY == t->scrollY) return;
    t->layingOut = true;
    if (t->dirty) {
        t->rows.Reset();
        t->contentHeight = 0;
        for (auto* n : t->nodes) n->top = -1;
        for (auto* n = t->root.child; n; n = CustomTreeNext(n)) {
            n->top = t->contentHeight;
            t->contentHeight += t->rowHeight * n->integral;
            t->rows.Append(n);
        }
        t->dirty = false;
    }
    int width = DpiScale(t->hwnd, 16);
    t->contentRight = rc.right - (t->contentHeight > viewH ? width : 0);
    t->scrollY = std::clamp(t->scrollY, 0, std::max(0, t->contentHeight - viewH));
    SCROLLINFO si{sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS};
    si.nMax = std::max(0, t->contentHeight - 1);
    si.nPage = std::max(1L, (LONG)viewH);
    si.nPos = t->scrollY;
    SidebarScrollbarSetInfo(t->hwnd, si, width);
    t->viewportWidth = viewW;
    t->viewportHeight = viewH;
    t->syncedScrollY = t->scrollY;
    t->layingOut = false;
}
int CustomTreeViewContentRight(HWND hwnd) {
    auto* t = CustomTreeFor(hwnd);
    if (!t) return ClientRect(hwnd).dx;
    CustomTreeLayout(t);
    return t->contentRight;
}
static int CustomTreeLabelLeft(const CustomTree* t, const CustomTreeNode* n) {
    return (n->depth + 1) * t->indent;
}

static RECT CustomTreeRect(CustomTree* t, CustomTreeNode* n, bool text) {
    CustomTreeLayout(t);
    if (!n || n->top < 0) return {};
    RECT rc{0, n->top - t->scrollY, t->contentRight, n->top - t->scrollY + t->rowHeight * n->integral};
    if (text) rc.left = CustomTreeLabelLeft(t, n);
    return rc;
}
static CustomTreeNode* CustomTreeHit(CustomTree* t, TVHITTESTINFO* hit) {
    CustomTreeLayout(t);
    RECT rc{};
    GetClientRect(t->hwnd, &rc);
    hit->hItem = nullptr;
    hit->flags = TVHT_NOWHERE;
    if (hit->pt.y < 0)
        hit->flags = TVHT_ABOVE;
    else if (hit->pt.y >= rc.bottom)
        hit->flags = TVHT_BELOW;
    else if (hit->pt.x < 0)
        hit->flags = TVHT_TOLEFT;
    else if (hit->pt.x >= t->contentRight)
        hit->flags = TVHT_TORIGHT;
    else {
        int y = hit->pt.y + t->scrollY;
        // Rows are ordered by their top; only inspect the candidate row.
        int lo = 0, hi = t->rows.Size();
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            if (t->rows.At(mid)->top <= y)
                lo = mid + 1;
            else
                hi = mid;
        }
        if (lo > 0) {
            auto* n = t->rows.At(lo - 1);
            if (y < n->top + t->rowHeight * n->integral) {
                int left = CustomTreeLabelLeft(t, n);
                hit->hItem = CustomTreeHandle(n);
                hit->flags = hit->pt.x >= left                                         ? TVHT_ONITEMLABEL
                             : CustomTreeCanExpand(n) && hit->pt.x >= left - t->indent ? TVHT_ONITEMBUTTON
                                                                                       : TVHT_ONITEMINDENT;
                return n;
            }
        }
    }
    return nullptr;
}
static void CustomTreeScroll(CustomTree* t, int pos) {
    CustomTreeLayout(t);
    int old = t->scrollY;
    t->scrollY = pos;
    CustomTreeLayout(t);
    if (old != t->scrollY) CustomTreeInvalidate(t);
}
static void CustomTreeEnsure(CustomTree* t, CustomTreeNode* n) {
    if (!n) return;
    bool expanded = false;
    for (auto* parent = n->parent; parent && parent != &t->root; parent = parent->parent) {
        if (!(parent->state & TVIS_EXPANDED)) {
            parent->state |= TVIS_EXPANDED;
            t->dirty = true;
            expanded = true;
        }
    }
    if (expanded) CustomTreeInvalidate(t);
    CustomTreeLayout(t);
    RECT rc = CustomTreeVisibleClient(t->hwnd);
    int viewH = std::max(1L, rc.bottom - rc.top);
    int bottom = n->top + t->rowHeight * n->integral;
    if (n->top < t->scrollY)
        CustomTreeScroll(t, n->top);
    else if (bottom > t->scrollY + viewH)
        CustomTreeScroll(t, std::min(n->top, bottom - viewH));
}
static bool CustomTreeSelect(CustomTree* t, CustomTreeNode* n, UINT action) {
    if (n == t->selected) return true;
    HWND hwnd = t->hwnd;
    u64 generation = t->deletionGeneration;
    NMTREEVIEWW nm{};
    nm.action = action;
    nm.itemOld = CustomTreeNotifyItem(t->selected);
    nm.itemNew = CustomTreeNotifyItem(n);
    if (CustomTreeNotify(t, &nm.hdr, TVN_SELCHANGINGW)) return false;
    if (CustomTreeFor(hwnd) != t || t->deletionGeneration != generation) return false;
    if (t->selected) t->selected->state &= ~TVIS_SELECTED;
    t->selected = n;
    if (n) n->state |= TVIS_SELECTED;
    nm.itemNew = CustomTreeNotifyItem(n);
    CustomTreeInvalidate(t);
    CustomTreeNotify(t, &nm.hdr, TVN_SELCHANGEDW);
    if (CustomTreeFor(hwnd) != t || t->deletionGeneration != generation) return false;
    if (n) {
        LONG id = n->accessibleId;
        NotifyWinEvent(EVENT_OBJECT_SELECTION, t->hwnd, OBJID_CLIENT, id);
        if (GetFocus() == t->hwnd) NotifyWinEvent(EVENT_OBJECT_FOCUS, t->hwnd, OBJID_CLIENT, id);
    }
    return true;
}
static bool CustomTreeExpand(CustomTree* t, CustomTreeNode* n, UINT action) {
    if (!CustomTreeCanExpand(n)) return false;
    bool expand = (action & TVE_TOGGLE) == TVE_TOGGLE ? !(n->state & TVIS_EXPANDED) : (action & TVE_EXPAND) != 0;
    if (expand == ((n->state & TVIS_EXPANDED) != 0)) return true;
    NMTREEVIEWW nm{};
    nm.action = expand ? TVE_EXPAND : TVE_COLLAPSE;
    nm.itemNew = CustomTreeNotifyItem(n);
    // Expanding notifies first so a collapsed bookmark can insert its children
    // before this node is marked open.
    if (CustomTreeNotify(t, &nm.hdr, TVN_ITEMEXPANDINGW)) return false;
    if (expand && !n->child) return false;
    if (expand)
        n->state |= TVIS_EXPANDED | TVIS_EXPANDEDONCE;
    else
        n->state &= ~TVIS_EXPANDED;
    CustomTreeInvalidate(t, true);
    if (!expand && t->selected) {
        for (auto* ancestor = t->selected->parent; ancestor && ancestor != &t->root; ancestor = ancestor->parent) {
            if (ancestor == n) {
                CustomTreeSelect(t, n, TVC_UNKNOWN);
                break;
            }
        }
    }
    nm.itemNew = CustomTreeNotifyItem(n);
    CustomTreeNotify(t, &nm.hdr, TVN_ITEMEXPANDEDW);
    NotifyWinEvent(EVENT_OBJECT_STATECHANGE, t->hwnd, OBJID_CLIENT, n->accessibleId);
    NotifyWinEvent(EVENT_OBJECT_REORDER, t->hwnd, OBJID_CLIENT, CHILDID_SELF);
    return true;
}
static void CustomTreeSetItem(CustomTree* t, CustomTreeNode* n, const TVITEMEXW* item) {
    if (item->mask & TVIF_TEXT) {
        free(n->text);
        n->text = str::Dup(item->pszText && item->pszText != LPSTR_TEXTCALLBACKW ? item->pszText : L"");
    }
    if (item->mask & TVIF_PARAM) n->param = item->lParam;
    if (item->mask & TVIF_STATE) {
        n->state = (n->state & ~item->stateMask) | (item->state & item->stateMask);
    }
    if (item->mask & TVIF_INTEGRAL) n->integral = std::max(1, item->iIntegral);
    if (item->mask & TVIF_CHILDREN) n->childCount = item->cChildren;
    CustomTreeInvalidate(t, true);
}
static void CustomTreeDeleteNode(CustomTree* t, CustomTreeNode* n) {
    if (!n || !n->alive) return;
    while (n->child) CustomTreeDeleteNode(t, n->child);
    if (n->prev)
        n->prev->next = n->next;
    else
        n->parent->child = n->next;
    if (n->next) n->next->prev = n->prev;
    if (t->selected == n) t->selected = nullptr;
    if (t->hot == n) t->hot = nullptr;
    n->alive = false;
    t->deletionGeneration++;
    n->top = -1;
    NMTREEVIEWW nm{};
    nm.itemOld = CustomTreeNotifyItem(n);
    CustomTreeNotify(t, &nm.hdr, TVN_DELETEITEMW);
}
static void CustomTreeEndEdit(CustomTree* t, bool cancel) {
    if (!t->edit || t->endingEdit) return;
    t->endingEdit = true;
    HWND edit = t->edit;
    auto* node = t->editing;
    int len = GetWindowTextLengthW(edit);
    WCHAR* text = AllocArray<WCHAR>(len + 1);
    GetWindowTextW(edit, text, len + 1);
    NMTVDISPINFOW nm{};
    nm.item = CustomTreeNotifyItem(node);
    nm.item.pszText = cancel ? nullptr : text;
    t->edit = nullptr;
    t->editing = nullptr;
    bool accept = CustomTreeNotify(t, &nm.hdr, TVN_ENDLABELEDITW) != 0;
    if (accept && !cancel && node && node->alive) {
        free(node->text);
        node->text = str::Dup(text);
    }
    free(text);
    if (IsWindow(edit)) DestroyWindow(edit);
    t->endingEdit = false;
    CustomTreeInvalidate(t, true);
}
static LRESULT CALLBACK CustomTreeEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto* t = (CustomTree*)data;
    if (msg == WM_GETDLGCODE) return DLGC_WANTALLKEYS;
    if (msg == WM_KEYDOWN && (wp == VK_ESCAPE || wp == VK_RETURN)) {
        CustomTreeEndEdit(t, wp == VK_ESCAPE);
        SetFocus(t->hwnd);
        return 0;
    }
    if (msg == WM_KILLFOCUS && !t->endingEdit) {
        CustomTreeEndEdit(t, false);
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, CustomTreeEditProc, 1);
    return DefSubclassProc(hwnd, msg, wp, lp);
}
static HWND CustomTreeBeginEdit(CustomTree* t, CustomTreeNode* n) {
    if (!n || !n->alive) return nullptr;
    CustomTreeEndEdit(t, false);
    CustomTreeEnsure(t, n);
    RECT rc = CustomTreeRect(t, n, true);
    t->editing = n;
    t->edit = CreateWindowExW(0, WC_EDITW, n->text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, rc.left,
                              rc.top, std::max(40L, rc.right - rc.left), rc.bottom - rc.top, t->hwnd, nullptr,
                              GetModuleHandleW(nullptr), nullptr);
    if (!t->edit) {
        t->editing = nullptr;
        return nullptr;
    }
    SendMessageW(t->edit, WM_SETFONT, (WPARAM)t->font, FALSE);
    SetWindowSubclass(t->edit, CustomTreeEditProc, 1, (DWORD_PTR)t);
    NMTVDISPINFOW nm{};
    nm.item = CustomTreeNotifyItem(n);
    if (CustomTreeNotify(t, &nm.hdr, TVN_BEGINLABELEDITW)) {
        CustomTreeEndEdit(t, true);
        return nullptr;
    }
    if (t->edit) {
        SetFocus(t->edit);
        SendMessageW(t->edit, EM_SETSEL, 0, -1);
    }
    return t->edit;
}

#include "wingui/TreeViewCustomAccessibility.h"

void DrawTreeExpandChevron(HDC dc, HWND hwnd, const RECT& bounds, bool expanded, COLORREF color) {
    float stroke = std::max(1.f, DpiScale(hwnd, 10) / 10.f);
    float half = std::min((float)DpiScale(hwnd, 3),
                          std::min(bounds.right - bounds.left, bounds.bottom - bounds.top) * 0.5f - stroke);
    if (half <= 0.f) return;

    float x = (bounds.left + bounds.right) * 0.5f;
    float y = (bounds.top + bounds.bottom) * 0.5f;
    Gdiplus::PointF points[3];
    if (expanded) {
        points[0] = {x - half, y - half * 0.5f};
        points[1] = {x, y + half * 0.5f};
        points[2] = {x + half, y - half * 0.5f};
    } else {
        points[0] = {x - half * 0.5f, y - half};
        points[1] = {x + half * 0.5f, y};
        points[2] = {x - half * 0.5f, y + half};
    }
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color)), stroke);
    graphics.DrawLines(&pen, points, dimof(points));
}

static void CustomTreePaint(CustomTree* t, HDC dc, RECT client) {
    CustomTreeLayout(t);
    CustomTreeFill(dc, client, CustomTreeBackground(t));
    client.right = t->contentRight;
    int saved = SaveDC(dc);
    IntersectClipRect(dc, client.left, client.top, client.right, client.bottom);
    SelectObject(dc, t->font ? t->font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    NMTVCUSTOMDRAW pre{};
    pre.nmcd.hdc = dc;
    pre.nmcd.rc = client;
    pre.nmcd.dwDrawStage = CDDS_PREPAINT;
    LRESULT preFlags = CustomTreeNotify(t, &pre.nmcd.hdr, NM_CUSTOMDRAW);
    for (auto* n : t->rows) {
        RECT row = CustomTreeRect(t, n, false);
        if (row.bottom <= 0) continue;
        if (row.top >= client.bottom) break;
        int rowState = SaveDC(dc);
        NMTVCUSTOMDRAW cd{};
        cd.nmcd.hdc = dc;
        cd.nmcd.rc = row;
        cd.nmcd.dwItemSpec = (DWORD_PTR)CustomTreeHandle(n);
        cd.nmcd.lItemlParam = n->param;
        cd.nmcd.uItemState = (n == t->selected ? CDIS_SELECTED : 0) | (n == t->hot ? CDIS_HOT : 0);
        cd.clrText = CustomTreeText(t);
        cd.clrTextBk = CustomTreeBackground(t);
        cd.iLevel = n->depth;
        cd.nmcd.dwDrawStage = CDDS_ITEMPREPAINT;
        LRESULT flags = (preFlags & CDRF_NOTIFYITEMDRAW) ? CustomTreeNotify(t, &cd.nmcd.hdr, NM_CUSTOMDRAW) : 0;
        if (!(flags & CDRF_SKIPDEFAULT)) {
            COLORREF bg = cd.clrTextBk;
            if (n == t->selected || n == t->hot) bg = AccentColor(bg, n == t->selected ? 25 : 12);
            CustomTreeFill(dc, row, bg);
            RECT label = CustomTreeRect(t, n, true);
            label.left += 2;
            label.right -= 2;
            SetTextColor(dc, cd.clrText);
            if (t->editing != n && !(flags & kCustomTreeDrawSkipText))
                DrawTextW(dc, n->text ? n->text : L"", -1, &label,
                          DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
            if (CustomTreeCanExpand(n)) {
                int right = CustomTreeLabelLeft(t, n);
                RECT bounds{right - t->indent, row.top, std::min<LONG>(right, client.right), row.bottom};
                DrawTreeExpandChevron(dc, t->hwnd, bounds, (n->state & TVIS_EXPANDED) != 0, cd.clrText);
            }
        }
        if (flags & CDRF_NOTIFYPOSTPAINT) {
            cd.nmcd.dwDrawStage = CDDS_ITEMPOSTPAINT;
            CustomTreeNotify(t, &cd.nmcd.hdr, NM_CUSTOMDRAW);
        }
        RestoreDC(dc, rowState);
    }
    if (preFlags & CDRF_NOTIFYPOSTPAINT) {
        pre.nmcd.dwDrawStage = CDDS_POSTPAINT;
        CustomTreeNotify(t, &pre.nmcd.hdr, NM_CUSTOMDRAW);
    }
    RestoreDC(dc, saved);
}

static HBITMAP CustomTreeRender(CustomTree* t, HDC dc, RECT rc) {
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
    HGDIOBJ old = SelectObject(mem, bmp);
    CustomTreePaint(t, mem, rc);
    SelectObject(mem, old);
    DeleteDC(mem);
    return bmp;
}

static void CustomTreeDropPrerendered(CustomTree* t) {
    if (t->prerendered) DeleteObject(t->prerendered);
    t->prerendered = nullptr;
}

void CustomTreeViewPrerender(HWND hwnd) {
    auto* t = CustomTreeFor(hwnd);
    if (!t || !t->redraw || !GetUpdateRect(hwnd, nullptr, FALSE)) return;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;
    CustomTreeDropPrerendered(t);
    HDC dc = GetDC(hwnd);
    t->prerendered = CustomTreeRender(t, dc, rc);
    t->prerenderedSize = {rc.right, rc.bottom};
    ReleaseDC(hwnd, dc);
}

static LRESULT CALLBACK CustomTreeProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* t = CustomTreeFor(hwnd);
    if (msg == WM_NCCREATE) {
        t = new CustomTree();
        t->hwnd = hwnd;
        t->rowHeight = DpiScale(hwnd, 20);
        t->indent = DpiScale(hwnd, 16);
        SetPropW(hwnd, kCustomTreeProperty, t);
    }
    if (!t) return DefWindowProcW(hwnd, msg, wp, lp);
    auto* n = CustomTreeItem(lp);
    switch (msg) {
        case WM_GETOBJECT:
            if ((LONG)lp == OBJID_CLIENT) return CustomTreeAccessibleResult(hwnd, wp);
            break;
        case WM_CREATE: {
            t->tips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                                      CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, hwnd, nullptr,
                                      GetModuleHandleW(nullptr), nullptr);
            TOOLINFOW tool{sizeof(tool)};
            tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
            tool.hwnd = hwnd;
            tool.uId = (UINT_PTR)hwnd;
            tool.lpszText = LPSTR_TEXTCALLBACKW;
            SendMessageW(t->tips, TTM_ADDTOOLW, 0, (LPARAM)&tool);
            SendMessageW(t->tips, TTM_SETMAXTIPWIDTH, 0, DpiScale(hwnd, 500));
            ThemeTooltip(t->tips);
            return 0;
        }
        case WM_ERASEBKGND:
            return TRUE;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            HBITMAP bmp = t->prerendered;
            t->prerendered = nullptr;
            if (bmp && (t->prerenderedSize.cx != rc.right || t->prerenderedSize.cy != rc.bottom)) {
                DeleteObject(bmp);
                bmp = nullptr;
            }
            if (t->redraw && rc.right > 0 && rc.bottom > 0) {
                if (!bmp) bmp = CustomTreeRender(t, dc, rc);
                HDC mem = CreateCompatibleDC(dc);
                HGDIOBJ old = SelectObject(mem, bmp);
                BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
                DeleteDC(mem);
            }
            if (bmp) DeleteObject(bmp);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_PRINTCLIENT: {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            CustomTreePaint(t, (HDC)wp, rc);
            return 0;
        }
        case WM_SIZE:
            CustomTreeLayout(t);
            CustomTreeInvalidate(t);
            return 0;
        case WM_DPICHANGED:
            // lParam is a screen rect. DefWindowProc would resize this child to
            // the monitor. Fullscreen then clips the outline and, because the
            // page is the whole monitor, never shows a scrollbar. The sidebar
            // column owns this window's size.
            t->indent = DpiScale(hwnd, 16);
            CustomTreeInvalidate(t, true);
            return 0;
        case WM_SETFONT: {
            t->font = (HFONT)wp;
            HDC dc = GetDC(hwnd);
            HGDIOBJ old = SelectObject(dc, t->font ? t->font : GetStockObject(DEFAULT_GUI_FONT));
            TEXTMETRICW metrics{};
            GetTextMetricsW(dc, &metrics);
            t->rowHeight = metrics.tmHeight + DpiScale(hwnd, 2);
            SelectObject(dc, old);
            ReleaseDC(hwnd, dc);
            CustomTreeInvalidate(t, true);
            return 0;
        }
        case WM_GETFONT:
            return (LRESULT)t->font;
        case WM_SETREDRAW:
            t->redraw = wp != 0;
            if (t->redraw) {
                CustomTreeLayout(t);
                CustomTreeInvalidate(t);
            }
            return 0;
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DLGC_WANTCHARS;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            CustomTreeInvalidate(t);
            return 0;
        case WM_MOUSEWHEEL: {
            UINT lines = 3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
            t->wheelRemainder += GET_WHEEL_DELTA_WPARAM(wp);
            int notches = t->wheelRemainder / WHEEL_DELTA;
            t->wheelRemainder %= WHEEL_DELTA;
            int step = lines == WHEEL_PAGESCROLL ? ClientRect(hwnd).dy : (int)lines * t->rowHeight;
            CustomTreeScroll(t, t->scrollY - notches * step);
            return 0;
        }
        case WM_VSCROLL: {
            int pos = t->scrollY;
            int page = ClientRect(hwnd).dy;
            switch (LOWORD(wp)) {
                case SB_LINEUP:
                    pos -= t->rowHeight;
                    break;
                case SB_LINEDOWN:
                    pos += t->rowHeight;
                    break;
                case SB_PAGEUP:
                    pos -= page;
                    break;
                case SB_PAGEDOWN:
                    pos += page;
                    break;
                case SB_TOP:
                    pos = 0;
                    break;
                case SB_BOTTOM:
                    pos = t->contentHeight;
                    break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION:
                    if (!SidebarScrollbarTrackPosition(hwnd, &pos)) pos = HIWORD(wp);
                    break;
                default:
                    return 0;
            }
            CustomTreeScroll(t, pos);
            return 0;
        }
        case WM_MOUSEMOVE: {
            TVHITTESTINFO hit{};
            hit.pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            auto* hot = CustomTreeHit(t, &hit);
            if (hot != t->hot) {
                t->hot = hot;
                SendMessageW(t->tips, TTM_POP, 0, 0);
                CustomTreeInvalidate(t);
            }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE:
            t->hot = nullptr;
            CustomTreeInvalidate(t);
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            CustomTreeEndEdit(t, false);
            if (CustomTreeFor(hwnd) != t) return 0;
            SetFocus(hwnd);
            if (CustomTreeFor(hwnd) != t) return 0;
            TVHITTESTINFO hit{};
            hit.pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            auto* node = CustomTreeHit(t, &hit);
            NMHDR nm{};
            // A click handler can navigate and synchronously replace the tree model.
            u64 generation = t->deletionGeneration;
            if (CustomTreeNotify(t, &nm, msg == WM_LBUTTONDBLCLK ? NM_DBLCLK : NM_CLICK)) return 0;
            if (CustomTreeFor(hwnd) != t || t->deletionGeneration != generation) return 0;
            if (!node) return 0;
            if (hit.flags & TVHT_ONITEMBUTTON) {
                if (msg == WM_LBUTTONDOWN) CustomTreeExpand(t, node, TVE_TOGGLE);
            } else {
                if (CustomTreeSelect(t, node, TVC_BYMOUSE) && msg == WM_LBUTTONDBLCLK)
                    CustomTreeExpand(t, node, TVE_TOGGLE);
            }
            return 0;
        }
        case WM_KEYDOWN: {
            NMTVKEYDOWN key{};
            key.wVKey = (WORD)wp;
            key.flags = (UINT)lp;
            if (CustomTreeNotify(t, &key.hdr, TVN_KEYDOWN)) return 0;
            CustomTreeLayout(t);
            auto* target = t->selected;
            int at = t->rows.Find(target);
            int page = std::max(1, ClientRect(hwnd).dy / t->rowHeight - 1);
            int count = t->rows.Size();
            if (!count) return 0;
            switch (wp) {
                case VK_UP:
                    at = std::max(0, at - 1);
                    break;
                case VK_DOWN:
                    at = std::min(count - 1, at + 1);
                    break;
                case VK_HOME:
                    at = 0;
                    break;
                case VK_END:
                    at = count - 1;
                    break;
                case VK_PRIOR:
                    at = std::max(0, at - page);
                    break;
                case VK_NEXT:
                    at = std::min(count - 1, at + page);
                    break;
                case VK_LEFT:
                    if (target && (target->state & TVIS_EXPANDED))
                        CustomTreeExpand(t, target, TVE_COLLAPSE);
                    else if (target && target->parent != &t->root)
                        target = target->parent;
                    at = t->rows.Find(target);
                    break;
                case VK_RIGHT:
                    if (target && !(target->state & TVIS_EXPANDED))
                        CustomTreeExpand(t, target, TVE_EXPAND);
                    else if (target && target->child)
                        target = target->child;
                    CustomTreeLayout(t);
                    at = t->rows.Find(target);
                    break;
                default:
                    return 0;
            }
            if (at >= 0 && at < t->rows.Size()) {
                target = t->rows.At(at);
                if (IsCtrlPressed() && !IsShiftPressed())
                    CustomTreeScroll(t, target->top);
                else {
                    CustomTreeEnsure(t, target);
                    CustomTreeSelect(t, target, TVC_BYKEYBOARD);
                }
            }
            return 0;
        }
        case WM_CHAR: {
            if (wp < 32 || IsCtrlPressed() || IsAltPressed()) return 0;
            DWORD now = GetTickCount();
            int len = now - t->searchTime < 1000 ? (int)wcslen(t->search) : 0;
            if (len >= dimof(t->search) - 1) len = 0;
            t->search[len++] = (WCHAR)wp;
            t->search[len] = 0;
            t->searchTime = now;
            CustomTreeLayout(t);
            int count = t->rows.Size();
            int start = t->rows.Find(t->selected) + (len == 1 ? 1 : 0);
            for (int i = 0; i < count; i++) {
                auto* node = t->rows.At((std::max(0, start) + i) % count);
                if (node->text && _wcsnicmp(node->text, t->search, len) == 0) {
                    CustomTreeEnsure(t, node);
                    CustomTreeSelect(t, node, TVC_BYKEYBOARD);
                    break;
                }
            }
            return 0;
        }
        case WM_NOTIFY: {
            auto* hdr = (NMHDR*)lp;
            if (hdr && hdr->hwndFrom == t->tips && hdr->code == TTN_GETDISPINFOW) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                TVHITTESTINFO hit{};
                hit.pt = pt;
                auto* node = CustomTreeHit(t, &hit);
                t->tooltip[0] = 0;
                if (node) {
                    NMTVGETINFOTIPW tip{};
                    tip.pszText = t->tooltip;
                    tip.cchTextMax = dimof(t->tooltip);
                    tip.hItem = CustomTreeHandle(node);
                    tip.lParam = node->param;
                    CustomTreeNotify(t, &tip.hdr, TVN_GETINFOTIPW);
                }
                ((NMTTDISPINFOW*)lp)->lpszText = t->tooltip;
                return 0;
            }
            break;
        }
        case TVM_INSERTITEMW: {
            auto* insert = (TVINSERTSTRUCTW*)lp;
            auto* parent = insert->hParent && insert->hParent != TVI_ROOT ? (CustomTreeNode*)insert->hParent : &t->root;
            auto* node = new CustomTreeNode();
            node->parent = parent;
            node->depth = parent == &t->root ? 0 : parent->depth + 1;
            CustomTreeSetItem(t, node, &insert->itemex);
            auto* after = (CustomTreeNode*)insert->hInsertAfter;
            if (after == (CustomTreeNode*)TVI_LAST || after == (CustomTreeNode*)TVI_SORT) {
                after = parent->child;
                while (after && after->next) after = after->next;
            } else if (after == (CustomTreeNode*)TVI_FIRST)
                after = nullptr;
            if (!after) {
                node->next = parent->child;
                parent->child = node;
            } else {
                node->next = after->next;
                node->prev = after;
                after->next = node;
            }
            if (node->next) node->next->prev = node;
            node->accessibleId = t->nodes.Size() + 1;
            t->nodes.Append(node);
            return (LRESULT)CustomTreeHandle(node);
        }
        case TVM_DELETEITEM:
            SidebarScrollbarCancelTracking(hwnd);
            CustomTreeEndEdit(t, true);
            if ((HTREEITEM)lp == TVI_ROOT || !lp) {
                // Retire handles after the batch's delete notifications finish.
                while (t->root.child) CustomTreeDeleteNode(t, t->root.child);
                for (auto* node : t->nodes) delete node;
                t->nodes.Reset();
                t->rows.Reset();
                t->selected = t->hot = nullptr;
                t->scrollY = 0;
            } else
                CustomTreeDeleteNode(t, n);
            CustomTreeInvalidate(t, true);
            return TRUE;
        case TVM_GETITEMW: {
            auto* item = (TVITEMEXW*)lp;
            auto* node = (CustomTreeNode*)item->hItem;
            if (!node || !node->alive) return FALSE;
            if ((item->mask & TVIF_TEXT) && item->pszText && item->cchTextMax > 0)
                lstrcpynW(item->pszText, node->text ? node->text : L"", item->cchTextMax);
            if (item->mask & TVIF_PARAM) item->lParam = node->param;
            if (item->mask & TVIF_STATE) item->state = node->state & item->stateMask;
            if (item->mask & TVIF_CHILDREN) item->cChildren = CustomTreeCanExpand(node) ? 1 : 0;
            if (item->mask & TVIF_IMAGE) item->iImage = 0;
            if (item->mask & TVIF_SELECTEDIMAGE) item->iSelectedImage = 0;
            if (item->mask & TVIF_INTEGRAL) item->iIntegral = node->integral;
            return TRUE;
        }
        case TVM_SETITEMW: {
            auto* item = (TVITEMEXW*)lp;
            auto* node = (CustomTreeNode*)item->hItem;
            if (!node || !node->alive) return FALSE;
            CustomTreeSetItem(t, node, item);
            return TRUE;
        }
        case TVM_GETITEMSTATE:
            return wp && ((CustomTreeNode*)wp)->alive ? ((CustomTreeNode*)wp)->state & lp : 0;
        case TVM_GETCOUNT: {
            int count = 0;
            for (auto* node : t->nodes)
                if (node->alive) count++;
            return count;
        }
        case TVM_GETNEXTITEM: {
            CustomTreeNode* result = nullptr;
            switch (wp) {
                case TVGN_ROOT:
                    result = t->root.child;
                    break;
                case TVGN_CARET:
                    result = t->selected;
                    break;
                case TVGN_CHILD:
                    result = n ? n->child : t->root.child;
                    break;
                case TVGN_NEXT:
                    result = n ? n->next : nullptr;
                    break;
                case TVGN_PREVIOUS:
                    result = n ? n->prev : nullptr;
                    break;
                case TVGN_PARENT:
                    result = n && n->parent != &t->root ? n->parent : nullptr;
                    break;
                case TVGN_NEXTVISIBLE:
                    result = CustomTreeNext(n);
                    break;
                case TVGN_PREVIOUSVISIBLE: {
                    if (n && n->prev) {
                        result = n->prev;
                        while (result->child && (result->state & TVIS_EXPANDED)) {
                            result = result->child;
                            while (result->next) result = result->next;
                        }
                    } else if (n && n->parent != &t->root)
                        result = n->parent;
                    break;
                }
                case TVGN_FIRSTVISIBLE:
                    CustomTreeLayout(t);
                    for (auto* node : t->rows) {
                        if (node->top + node->integral * t->rowHeight > t->scrollY) {
                            result = node;
                            break;
                        }
                    }
                    break;
                case TVGN_LASTVISIBLE:
                    CustomTreeLayout(t);
                    if (!t->rows.IsEmpty()) result = t->rows.Last();
                    break;
            }
            return (LRESULT)CustomTreeHandle(result);
        }
        case TVM_GETITEMRECT: {
            auto* rect = (RECT*)lp;
            auto* node = *(CustomTreeNode**)rect;
            CustomTreeLayout(t);
            if (!node || !node->alive || node->top < 0) return FALSE;
            *rect = CustomTreeRect(t, node, wp != 0);
            return TRUE;
        }
        case TVM_HITTEST:
            return (LRESULT)CustomTreeHandle(CustomTreeHit(t, (TVHITTESTINFO*)lp));
        case TVM_EXPAND:
            return CustomTreeExpand(t, n, (UINT)wp);
        case TVM_ENSUREVISIBLE:
            CustomTreeEnsure(t, n);
            return TRUE;
        case TVM_SELECTITEM:
            if (wp == TVGN_FIRSTVISIBLE) {
                CustomTreeEnsure(t, n);
                if (n) CustomTreeScroll(t, n->top);
                return TRUE;
            }
            if (wp == TVGN_CARET) {
                CustomTreeEnsure(t, n);
                return CustomTreeSelect(t, n, TVC_UNKNOWN);
            }
            return FALSE;
        case TVM_GETINDENT:
            return t->indent;
        case TVM_SETINDENT:
            t->indent = std::max(1, (int)wp);
            CustomTreeInvalidate(t);
            return 0;
        case TVM_GETITEMHEIGHT:
            return t->rowHeight;
        case TVM_SETITEMHEIGHT: {
            int old = t->rowHeight;
            t->rowHeight = std::max(1, (int)wp);
            CustomTreeInvalidate(t, true);
            return old;
        }
        case TVM_GETVISIBLECOUNT:
            return ClientRect(hwnd).dy / t->rowHeight;
        case TVM_GETBKCOLOR:
            return t->bg;
        case TVM_GETTEXTCOLOR:
            return t->fg;
        case TVM_SETBKCOLOR: {
            COLORREF old = t->bg;
            t->bg = (COLORREF)lp;
            CustomTreeInvalidate(t);
            return old;
        }
        case TVM_SETTEXTCOLOR: {
            COLORREF old = t->fg;
            t->fg = (COLORREF)lp;
            CustomTreeInvalidate(t);
            return old;
        }
        case TVM_GETTOOLTIPS:
            return (LRESULT)t->tips;
        case TVM_SETTOOLTIPS: {
            HWND old = t->tips;
            t->tips = (HWND)wp;
            return (LRESULT)old;
        }
        case TVM_GETEDITCONTROL:
            return (LRESULT)t->edit;
        case TVM_EDITLABELW:
            return (LRESULT)CustomTreeBeginEdit(t, n);
        case TVM_ENDEDITLABELNOW:
            CustomTreeEndEdit(t, wp != 0);
            return TRUE;
        case TVM_SETEXTENDEDSTYLE:
            return 0;
        case CCM_SETUNICODEFORMAT:
        case CCM_GETUNICODEFORMAT:
            return TRUE;
        case WM_DESTROY:
            SidebarScrollbarCancelTracking(hwnd);
            CustomTreeEndEdit(t, true);
            if (t->tips) DestroyWindow(t->tips);
            t->tips = nullptr;
            return 0;
        case WM_NCDESTROY:
            RemovePropW(hwnd, kCustomTreeProperty);
            delete t;
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

const WCHAR* RegisterCustomTreeView() {
    static ATOM atom = 0;
    if (!atom) {
        WNDCLASSW wc{};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = CustomTreeProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kCustomTreeClass;
        atom = RegisterClassW(&wc);
    }
    return atom ? kCustomTreeClass : nullptr;
}

static LRESULT CALLBACK CustomTreeTestParentProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    if (msg == WM_NOTIFY) {
        auto* hdr = (NMHDR*)lp;
        auto* clearOnNotify = (UINT*)data;
        if (*clearOnNotify != 0 && hdr->code == *clearOnNotify) {
            *clearOnNotify = 0;
            TreeView_DeleteAllItems(hdr->hwndFrom);
        }
        if (hdr->code == TVN_ENDLABELEDITW) return TRUE;
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

bool TestCustomTreeView() {
    HWND parent = CreateWindowExW(0, WC_STATICW, L"Custom TOC test", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, nullptr,
                                  nullptr, GetModuleHandleW(nullptr), nullptr);
    UINT clearOnNotify = 0;
    SetWindowSubclass(parent, CustomTreeTestParentProc, 1, (DWORD_PTR)&clearOnNotify);
    bool ok = true;
    auto check = [&](bool pass, const char* name) {
        printf("Custom TOC %s: %s\n", name, pass ? "PASS" : "FAIL");
        ok = pass && ok;
    };
    {
        TreeView tree;
        TreeView::CreateArgs args;
        args.parent = parent;
        args.custom = true;
        args.fullRowSelect = true;
        args.editLabels = true;
        tree.Create(args);
        HWND hwnd = tree.hwnd;
        SetWindowPos(hwnd, nullptr, 0, 0, 300, 200, SWP_NOZORDER | SWP_NOACTIVATE);
        auto* t = CustomTreeFor(hwnd);
        check(t && !(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VSCROLL), "owns window without native scrollbar");
        TVINSERTSTRUCTW insert{};
        insert.hParent = TVI_ROOT;
        insert.hInsertAfter = TVI_LAST;
        insert.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_STATE;
        insert.item.pszText = (WCHAR*)L"Chapter";
        insert.item.lParam = 101;
        insert.item.state = TVIS_EXPANDED;
        insert.item.stateMask = TVIS_EXPANDED;
        HTREEITEM root = TreeView_InsertItem(hwnd, &insert);
        HTREEITEM last = nullptr;
        for (int i = 0; i < 120; i++) {
            insert.hParent = root;
            insert.item.lParam = i + 200;
            insert.item.pszText = (WCHAR*)L"Child title";
            insert.item.state = 0;
            last = TreeView_InsertItem(hwnd, &insert);
        }
        CustomTreeLayout(t);
        check(TreeView_GetCount(hwnd) == 121 && t->rows.Size() == 121, "hierarchy and expanded rows");
        TreeView_SelectItem(hwnd, last);
        RECT row{};
        TreeView_GetItemRect(hwnd, last, &row, FALSE);
        check(TreeView_GetSelection(hwnd) == last && row.top >= 0 && row.bottom <= 200 && t->scrollY > 0,
              "select and reveal final row");
        auto* accessible = new CustomTreeAccessible(hwnd);
        VARIANT selected{}, role{};
        accessible->get_accSelection(&selected);
        accessible->get_accRole(selected, &role);
        BSTR name = nullptr;
        accessible->get_accName(selected, &name);
        check(selected.vt == VT_I4 && role.vt == VT_I4 && role.lVal == ROLE_SYSTEM_OUTLINEITEM && name &&
                  lstrcmpW(name, L"Child title") == 0,
              "accessibility exposes selected outline item");
        SysFreeString(name);
        accessible->Release();
        insert.hParent = TVI_ROOT;
        insert.hInsertAfter = TVI_FIRST;
        insert.item.pszText = (WCHAR*)L"First root";
        HTREEITEM firstRoot = TreeView_InsertItem(hwnd, &insert);
        accessible = new CustomTreeAccessible(hwnd);
        IEnumVARIANT* enumeration = nullptr;
        accessible->QueryInterface(IID_IEnumVARIANT, (void**)&enumeration);
        VARIANT first{};
        bool enumerated = enumeration && enumeration->Next(1, &first, nullptr) == S_OK;
        check(enumerated && first.vt == VT_I4 && first.lVal == ((CustomTreeNode*)firstRoot)->accessibleId,
              "accessibility enumerates in hierarchy order");
        if (enumeration) enumeration->Release();
        accessible->Release();
        TreeView_DeleteItem(hwnd, firstRoot);
        int before = t->scrollY;
        SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0);
        check(t->scrollY < before, "wheel scroll");
        TreeView_Expand(hwnd, root, TVE_COLLAPSE);
        CustomTreeLayout(t);
        check(t->rows.Size() == 1 && t->scrollY == 0 && t->contentRight == 300, "collapse removes scroll gutter");
        check(TreeView_GetSelection(hwnd) == root, "collapse keeps keyboard caret visible");
        TreeView_EnsureVisible(hwnd, last);
        check(TreeView_GetItemState(hwnd, root, TVIS_EXPANDED) && t->rows.Size() == 121, "reveal expands ancestors");
        SendMessageW(hwnd, WM_KEYDOWN, VK_HOME, 0);
        check(TreeView_GetSelection(hwnd) == root, "keyboard Home");
        RECT rootLabel{};
        TreeView_GetItemRect(hwnd, root, &rootLabel, TRUE);
        int glyphLeft = rootLabel.left - t->indent;
        int glyphCenter = glyphLeft + t->indent / 2;
        TVHITTESTINFO glyphHit{};
        glyphHit.pt = {glyphCenter, (rootLabel.top + rootLabel.bottom) / 2};
        check(glyphLeft == 0 && TreeView_HitTest(hwnd, &glyphHit) == root && (glyphHit.flags & TVHT_ONITEMBUTTON),
              "root expander keeps the original indent and remains clickable");
        SendMessageW(hwnd, WM_KEYDOWN, VK_END, 0);
        check(TreeView_GetSelection(hwnd) == last, "keyboard End");
        TVHITTESTINFO hit{};
        TreeView_GetItemRect(hwnd, last, &row, TRUE);
        hit.pt = {row.left + 3, row.top + 3};
        check(TreeView_HitTest(hwnd, &hit) == last && (hit.flags & TVHT_ONITEMLABEL), "hit testing after scroll");
        TVITEMEXW item{};
        item.hItem = last;
        item.mask = TVIF_INTEGRAL;
        item.iIntegral = 3;
        TreeView_SetItem(hwnd, &item);
        TreeView_GetItemRect(hwnd, last, &row, TRUE);
        check(row.bottom - row.top == 3 * TreeView_GetItemHeight(hwnd), "wrapped row height");
        HWND edit = TreeView_EditLabel(hwnd, last);
        check(edit && TreeView_GetEditControl(hwnd) == edit, "begin label edit");
        if (edit) SetWindowTextW(edit, L"Renamed child");
        TreeView_EndEditLabelNow(hwnd, FALSE);
        WCHAR text[80]{};
        item.mask = TVIF_TEXT | TVIF_PARAM;
        item.pszText = text;
        item.cchTextMax = dimof(text);
        TreeView_GetItem(hwnd, &item);
        check(lstrcmpW(text, L"Renamed child") == 0 && item.lParam == 319, "commit label and retain model identity");
        edit = TreeView_EditLabel(hwnd, last);
        if (edit) SetWindowTextW(edit, L"Canceled");
        TreeView_EndEditLabelNow(hwnd, TRUE);
        TreeView_GetItem(hwnd, &item);
        check(lstrcmpW(text, L"Renamed child") == 0, "cancel label edit");
        // More than 64K pixels exercises the custom scrollbar's full position.
        item.mask = TVIF_INTEGRAL;
        item.iIntegral = 80;
        for (auto* node : t->nodes) {
            item.hItem = CustomTreeHandle(node);
            TreeView_SetItem(hwnd, &item);
        }
        CustomTreeLayout(t);
        CustomTreeScroll(t, 70000);
        check(t->scrollY == 70000, "32-bit scroll position");
        HDC dc = GetDC(hwnd);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, 300, 200);
        HGDIOBJ old = SelectObject(mem, bmp);
        TreeView_SetBkColor(hwnd, RGB(240, 180, 120));
        SendMessageW(hwnd, WM_PRINTCLIENT, (WPARAM)mem, PRF_CLIENT);
        check(GetPixel(mem, 295, 190) == RGB(240, 180, 120), "paint theme background");

        item.hItem = root;
        item.iIntegral = 1;
        TreeView_SetItem(hwnd, &item);
        CustomTreeScroll(t, 0);
        TreeView_SetTextColor(hwnd, RGB(0, 0, 0));
        SendMessageW(hwnd, WM_PRINTCLIENT, (WPARAM)mem, PRF_CLIENT);
        bool leftWing = false, rightWing = false;
        for (int y = rootLabel.top; y < rootLabel.bottom; y++) {
            for (int x = glyphLeft; x < rootLabel.left; x++) {
                if (GetPixel(mem, x, y) == RGB(240, 180, 120)) continue;
                leftWing |= x < glyphCenter - 1;
                rightWing |= x > glyphCenter + 1;
            }
        }
        check(leftWing && rightWing, "paint both wings of expanded root");
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        ReleaseDC(hwnd, dc);
        HWND scrollbar = FindWindowExW(parent, nullptr, L"SumatraSidebarScrollbar", nullptr);
        if (scrollbar) SetCapture(scrollbar);
        tree.Clear();
        check(!scrollbar || GetCapture() != scrollbar, "clear releases scrollbar capture");
        CustomTreeLayout(t);
        check(TreeView_GetCount(hwnd) == 0 && t->rows.IsEmpty() && t->scrollY == 0, "clear and reset layout");
        check(!(GetWindowLongPtrW(hwnd, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL)), "never creates native scrollbars");

        insert.hParent = TVI_ROOT;
        insert.hInsertAfter = TVI_LAST;
        insert.item.mask = TVIF_TEXT;
        insert.item.pszText = (WCHAR*)L"Closed";
        insert.item.state = 0;
        insert.item.stateMask = 0;
        HTREEITEM closed = TreeView_InsertItem(hwnd, &insert);
        TVITEMEXW pending{};
        pending.mask = TVIF_CHILDREN;
        pending.hItem = closed;
        pending.cChildren = 1;
        TreeView_SetItem(hwnd, &pending);
        pending.cChildren = 0;
        TreeView_GetItem(hwnd, &pending);
        check(pending.cChildren == 1, "collapsed bookmark keeps a child mark");
        RECT closedLabel{};
        TreeView_GetItemRect(hwnd, closed, &closedLabel, TRUE);
        TVHITTESTINFO pendingHit{};
        pendingHit.pt = {closedLabel.left - t->indent / 2, (closedLabel.top + closedLabel.bottom) / 2};
        check(TreeView_HitTest(hwnd, &pendingHit) == closed && (pendingHit.flags & TVHT_ONITEMBUTTON),
              "collapsed bookmark expander is clickable");
        tree.Clear();

        insert.hParent = TVI_ROOT;
        insert.item.pszText = (WCHAR*)L"Favorite";
        for (UINT code : {NM_CLICK, (UINT)TVN_SELCHANGEDW}) {
            HTREEITEM favorite = TreeView_InsertItem(hwnd, &insert);
            RECT label{};
            TreeView_GetItemRect(hwnd, favorite, &label, TRUE);
            clearOnNotify = code;
            SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(label.left + 2, label.top + 2));
            check(!clearOnNotify && TreeView_GetCount(hwnd) == 0 && !TreeView_GetSelection(hwnd),
                  code == NM_CLICK ? "click can replace tree contents" : "selection notification can clear tree");
        }
    }
    DestroyWindow(parent);
    fflush(stdout);
    return ok;
}
