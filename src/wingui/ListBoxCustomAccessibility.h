/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */
#pragma once
#include <oleacc.h>
#pragma comment(lib, "oleacc.lib")

struct CustomListAccessible final : IAccessible {
    LONG refs = 1;
    HWND hwnd;
    explicit CustomListAccessible(HWND window) : hwnd(window) {}
    CustomListState* State() {
        WCHAR cls[32]{};
        GetClassNameW(hwnd, cls, dimof(cls));
        return str::Eq(cls, kCustomListClass) ? (CustomListState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA) : nullptr;
    }
    bool Valid(VARIANT child) {
        auto* s = State();
        return s && child.vt == VT_I4 && child.lVal >= 0 && child.lVal <= s->items.Size();
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IDispatch && iid != IID_IAccessible) return E_NOINTERFACE;
        *out = static_cast<IAccessible*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG count = InterlockedDecrement(&refs);
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* count) override {
        if (!count) return E_POINTER;
        *count = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*, EXCEPINFO*, UINT*) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** parent) override {
        if (!parent) return E_POINTER;
        *parent = nullptr;
        return State() ? AccessibleObjectFromWindow(GetParent(hwnd), (DWORD)OBJID_CLIENT, IID_IDispatch, (void**)parent)
                       : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accChildCount(LONG* count) override {
        if (!count) return E_POINTER;
        auto* s = State();
        *count = s ? s->items.Size() : 0;
        return s ? S_OK : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT child, IDispatch** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        return Valid(child) ? S_FALSE : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT child, BSTR* name) override {
        if (!name) return E_POINTER;
        *name = nullptr;
        if (!Valid(child)) return E_INVALIDARG;
        const WCHAR* text = child.lVal ? State()->items[child.lVal - 1] : L"List";
        *name = SysAllocString(text);
        return *name ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT, BSTR* text) override {
        if (!text) return E_POINTER;
        *text = nullptr;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT child, BSTR* text) override {
        return get_accValue(child, text);
    }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT child, BSTR* text) override { return get_accValue(child, text); }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT child, BSTR* text) override {
        return get_accValue(child, text);
    }
    HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR* file, VARIANT, LONG* topic) override {
        if (file) *file = nullptr;
        if (topic) *topic = -1;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT child, VARIANT* role) override {
        if (!role) return E_POINTER;
        VariantInit(role);
        if (!Valid(child)) return E_INVALIDARG;
        role->vt = VT_I4;
        role->lVal = child.lVal ? ROLE_SYSTEM_LISTITEM : ROLE_SYSTEM_LIST;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT child, VARIANT* state) override {
        if (!state) return E_POINTER;
        VariantInit(state);
        if (!Valid(child)) return E_INVALIDARG;
        auto* s = State();
        state->vt = VT_I4;
        state->lVal = STATE_SYSTEM_FOCUSABLE;
        if (!IsWindowEnabled(hwnd)) state->lVal |= STATE_SYSTEM_UNAVAILABLE;
        if (!IsWindowVisible(hwnd)) state->lVal |= STATE_SYSTEM_INVISIBLE;
        if (child.lVal) {
            int index = child.lVal - 1;
            state->lVal |= STATE_SYSTEM_SELECTABLE;
            if (CustomListIsSelected(s, index)) state->lVal |= STATE_SYSTEM_SELECTED;
            if (index < s->top || index >= s->top + CustomListPage(s)) state->lVal |= STATE_SYSTEM_OFFSCREEN;
            if (index == s->selected && GetFocus() == hwnd) state->lVal |= STATE_SYSTEM_FOCUSED;
        } else {
            if (s->extended) state->lVal |= STATE_SYSTEM_EXTSELECTABLE | STATE_SYSTEM_MULTISELECTABLE;
            if (GetFocus() == hwnd) state->lVal |= STATE_SYSTEM_FOCUSED;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* focus) override {
        if (!focus) return E_POINTER;
        VariantInit(focus);
        auto* s = State();
        if (!s || GetFocus() != hwnd) return S_FALSE;
        focus->vt = VT_I4;
        focus->lVal = s->selected + 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* selection) override {
        if (!selection) return E_POINTER;
        VariantInit(selection);
        auto* s = State();
        if (!s) return S_FALSE;
        int row = s->selected;
        if (s->extended && !CustomListIsSelected(s, row)) {
            int first = -1;
            if (SendMessageW(hwnd, LB_GETSELITEMS, 1, (LPARAM)&first) != 1) return S_FALSE;
            row = first;
        }
        if (row < 0) return S_FALSE;
        selection->vt = VT_I4;
        selection->lVal = row + 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT child, BSTR* text) override {
        if (!text) return E_POINTER;
        *text = nullptr;
        if (!Valid(child) || !child.lVal) return S_FALSE;
        *text = SysAllocString(L"Select");
        return *text ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE accSelect(LONG flags, VARIANT child) override {
        if (!Valid(child)) return E_INVALIDARG;
        if (flags & SELFLAG_TAKEFOCUS) SetFocus(hwnd);
        if (flags & SELFLAG_TAKESELECTION) CustomListSelect(State(), child.lVal - 1, true);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accLocation(LONG* x, LONG* y, LONG* width, LONG* height, VARIANT child) override {
        if (!x || !y || !width || !height) return E_POINTER;
        if (!Valid(child)) return E_INVALIDARG;
        auto* s = State();
        Rect rc = ClientRect(hwnd);
        if (child.lVal) rc = {0, (child.lVal - 1 - s->top) * s->height, rc.dx - DpiScale(hwnd, 16), s->height};
        POINT pt{rc.x, rc.y};
        ClientToScreen(hwnd, &pt);
        *x = pt.x;
        *y = pt.y;
        *width = rc.dx;
        *height = rc.dy;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accNavigate(LONG direction, VARIANT child, VARIANT* result) override {
        if (!result) return E_POINTER;
        VariantInit(result);
        if (!Valid(child)) return E_INVALIDARG;
        int index = child.lVal;
        if (direction == NAVDIR_FIRSTCHILD && !index)
            index = 1;
        else if (direction == NAVDIR_LASTCHILD && !index)
            index = State()->items.Size();
        else if ((direction == NAVDIR_NEXT || direction == NAVDIR_DOWN) && index)
            ++index;
        else if ((direction == NAVDIR_PREVIOUS || direction == NAVDIR_UP) && index)
            --index;
        else
            return S_FALSE;
        if (index < 1 || index > State()->items.Size()) return S_FALSE;
        result->vt = VT_I4;
        result->lVal = index;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accHitTest(LONG x, LONG y, VARIANT* result) override {
        if (!result) return E_POINTER;
        VariantInit(result);
        if (!State()) return CO_E_OBJNOTCONNECTED;
        POINT pt{x, y};
        ScreenToClient(hwnd, &pt);
        Rect rc = ClientRect(hwnd);
        if (!rc.Contains(pt.x, pt.y)) return S_FALSE;
        int index = State()->top + pt.y / State()->height;
        result->vt = VT_I4;
        result->lVal = pt.x < rc.dx - DpiScale(hwnd, 16) && index < State()->items.Size() ? index + 1 : CHILDID_SELF;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT child) override {
        return accSelect(SELFLAG_TAKEFOCUS | SELFLAG_TAKESELECTION, child);
    }
    HRESULT STDMETHODCALLTYPE put_accName(VARIANT, BSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE put_accValue(VARIANT, BSTR) override { return E_NOTIMPL; }
};
