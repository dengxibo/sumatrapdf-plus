/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

// MSAA simple children expose stable node IDs to screen readers. The object
// only retains an HWND: clients may keep it after a document or window closes.
#include <oleacc.h>
#pragma comment(lib, "oleacc.lib")

// Enumeration follows hierarchy order rather than allocation order (the model
// deliberately inserts nodes backwards for the native-compatible API).
struct CustomTreeAccessibleEnumerator final : IEnumVARIANT {
    LONG refs = 1;
    Vec<LONG> ids;
    ULONG cursor = 0;
    explicit CustomTreeAccessibleEnumerator(CustomTree* t) {
        for (auto* n = t->root.child; n;) {
            ids.Append(n->accessibleId);
            if (n->child)
                n = n->child;
            else {
                while (n && !n->next) n = n->parent;
                n = n ? n->next : nullptr;
            }
        }
    }
    CustomTreeAccessibleEnumerator() = default;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IEnumVARIANT) return E_NOINTERFACE;
        *out = static_cast<IEnumVARIANT*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG remaining = InterlockedDecrement(&refs);
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE Next(ULONG count, VARIANT* result, ULONG* fetched) override {
        if (!result || (!fetched && count != 1)) return E_POINTER;
        ULONG done = 0;
        while (done < count && cursor < (ULONG)ids.Size()) {
            VariantInit(&result[done]);
            result[done].vt = VT_I4;
            result[done].lVal = ids.At(cursor++);
            done++;
        }
        if (fetched) *fetched = done;
        return done == count ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG count) override {
        ULONG remaining = (ULONG)ids.Size() - cursor;
        cursor += std::min(count, remaining);
        return count <= remaining ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Reset() override {
        cursor = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IEnumVARIANT** result) override {
        if (!result) return E_POINTER;
        auto* copy = new CustomTreeAccessibleEnumerator();
        for (LONG id : ids) copy->ids.Append(id);
        copy->cursor = cursor;
        *result = copy;
        return S_OK;
    }
};

struct CustomTreeAccessible final : IAccessible {
    LONG refs = 1;
    HWND hwnd;
    explicit CustomTreeAccessible(HWND window) : hwnd(window) {}
    CustomTree* Tree() { return IsWindow(hwnd) ? CustomTreeFor(hwnd) : nullptr; }
    CustomTreeNode* Node(VARIANT child) {
        auto* t = Tree();
        if (!t || child.vt != VT_I4 || child.lVal <= 0 || child.lVal > t->nodes.Size()) return nullptr;
        auto* n = t->nodes.At(child.lVal - 1);
        return n->alive ? n : nullptr;
    }
    LONG Id(CustomTreeNode* node) {
        auto* t = Tree();
        return t && node ? node->accessibleId : CHILDID_SELF;
    }
    static HRESULT String(const WCHAR* value, BSTR* result) {
        if (!result) return E_POINTER;
        *result = SysAllocString(value ? value : L"");
        return *result ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IEnumVARIANT) {
            auto* t = Tree();
            if (!t) return CO_E_OBJNOTCONNECTED;
            *out = static_cast<IEnumVARIANT*>(new CustomTreeAccessibleEnumerator(t));
            return S_OK;
        }
        if (iid != IID_IUnknown && iid != IID_IDispatch && iid != IID_IAccessible) return E_NOINTERFACE;
        *out = static_cast<IAccessible*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG remaining = InterlockedDecrement(&refs);
        if (!remaining) delete this;
        return remaining;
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
        if (!Tree()) return CO_E_OBJNOTCONNECTED;
        return AccessibleObjectFromWindow(GetParent(hwnd), (DWORD)OBJID_CLIENT, IID_IDispatch, (void**)parent);
    }
    HRESULT STDMETHODCALLTYPE get_accChildCount(LONG* count) override {
        if (!count) return E_POINTER;
        auto* t = Tree();
        *count = 0;
        if (t)
            for (auto* n : t->nodes)
                if (n->alive) (*count)++;
        return t ? S_OK : CO_E_OBJNOTCONNECTED;
    }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT child, IDispatch** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        return Node(child) ? S_FALSE : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT child, BSTR* name) override {
        auto* t = Tree();
        if (!t) return CO_E_OBJNOTCONNECTED;
        if (child.vt == VT_I4 && child.lVal == CHILDID_SELF) return String(_TRW("Bookmarks"), name);
        auto* n = Node(child);
        return n ? String(n->text, name) : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT child, BSTR* value) override {
        if (!value) return E_POINTER;
        *value = nullptr;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT, BSTR* result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT child, VARIANT* role) override {
        if (!role) return E_POINTER;
        VariantInit(role);
        if (!Tree()) return CO_E_OBJNOTCONNECTED;
        if (child.vt != VT_I4 || (child.lVal != CHILDID_SELF && !Node(child))) return E_INVALIDARG;
        role->vt = VT_I4;
        role->lVal = child.lVal == CHILDID_SELF ? ROLE_SYSTEM_OUTLINE : ROLE_SYSTEM_OUTLINEITEM;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT child, VARIANT* state) override {
        if (!state) return E_POINTER;
        VariantInit(state);
        auto* t = Tree();
        if (!t) return CO_E_OBJNOTCONNECTED;
        LONG flags = STATE_SYSTEM_FOCUSABLE;
        if (child.vt != VT_I4) return E_INVALIDARG;
        if (child.lVal != CHILDID_SELF) {
            auto* n = Node(child);
            if (!n) return E_INVALIDARG;
            CustomTreeLayout(t);
            flags |= STATE_SYSTEM_SELECTABLE;
            if (n->child) flags |= n->state & TVIS_EXPANDED ? STATE_SYSTEM_EXPANDED : STATE_SYSTEM_COLLAPSED;
            if (n == t->selected) flags |= STATE_SYSTEM_SELECTED;
            if (GetFocus() == hwnd && n == t->selected) flags |= STATE_SYSTEM_FOCUSED;
            if (n->top < 0)
                flags |= STATE_SYSTEM_INVISIBLE;
            else {
                RECT rc = CustomTreeRect(t, n, false);
                if (rc.bottom <= 0 || rc.top >= ClientRect(hwnd).dy) flags |= STATE_SYSTEM_OFFSCREEN;
            }
        } else if (GetFocus() == hwnd)
            flags |= STATE_SYSTEM_FOCUSED;
        if (!IsWindowEnabled(hwnd)) flags |= STATE_SYSTEM_UNAVAILABLE;
        if (!IsWindowVisible(hwnd)) flags |= STATE_SYSTEM_INVISIBLE;
        state->vt = VT_I4;
        state->lVal = flags;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT, BSTR* help) override {
        if (!help) return E_POINTER;
        *help = nullptr;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR* file, VARIANT, LONG* topic) override {
        if (!file || !topic) return E_POINTER;
        *file = nullptr;
        *topic = 0;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT, BSTR* result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* focus) override {
        if (!focus) return E_POINTER;
        VariantInit(focus);
        auto* t = Tree();
        if (!t) return CO_E_OBJNOTCONNECTED;
        if (GetFocus() != hwnd) return S_FALSE;
        focus->vt = VT_I4;
        focus->lVal = Id(t->selected);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* selection) override {
        if (!selection) return E_POINTER;
        VariantInit(selection);
        auto* t = Tree();
        if (!t) return CO_E_OBJNOTCONNECTED;
        if (!t->selected) return S_FALSE;
        selection->vt = VT_I4;
        selection->lVal = Id(t->selected);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT child, BSTR* action) override {
        if (!action) return E_POINTER;
        *action = nullptr;
        return Node(child) ? S_FALSE : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE accSelect(LONG flags, VARIANT child) override {
        auto* t = Tree();
        auto* n = Node(child);
        if (!t || !n) return E_INVALIDARG;
        if (flags & SELFLAG_TAKEFOCUS) SetFocus(hwnd);
        if (flags & (SELFLAG_TAKESELECTION | SELFLAG_TAKEFOCUS)) {
            CustomTreeEnsure(t, n);
            CustomTreeSelect(t, n, TVC_BYKEYBOARD);
            return S_OK;
        }
        return E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE accLocation(LONG* x, LONG* y, LONG* width, LONG* height, VARIANT child) override {
        if (!x || !y || !width || !height) return E_POINTER;
        auto* t = Tree();
        if (!t || child.vt != VT_I4) return E_INVALIDARG;
        RECT rc{};
        if (child.lVal == CHILDID_SELF)
            GetClientRect(hwnd, &rc);
        else {
            auto* n = Node(child);
            if (!n) return E_INVALIDARG;
            rc = CustomTreeRect(t, n, false);
        }
        MapWindowPoints(hwnd, HWND_DESKTOP, (POINT*)&rc, 2);
        *x = rc.left;
        *y = rc.top;
        *width = rc.right - rc.left;
        *height = rc.bottom - rc.top;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accNavigate(LONG direction, VARIANT start, VARIANT* result) override {
        if (!result) return E_POINTER;
        VariantInit(result);
        auto* t = Tree();
        if (!t || start.vt != VT_I4) return E_INVALIDARG;
        auto* n = Node(start);
        if (start.lVal != CHILDID_SELF && !n) return E_INVALIDARG;
        CustomTreeNode* next = nullptr;
        switch (direction) {
            case NAVDIR_FIRSTCHILD:
                next = n ? n->child : t->root.child;
                break;
            case NAVDIR_LASTCHILD:
                next = n ? n->child : t->root.child;
                while (next && next->next) next = next->next;
                break;
            case NAVDIR_NEXT:
                next = n ? n->next : nullptr;
                break;
            case NAVDIR_PREVIOUS:
                next = n ? n->prev : nullptr;
                break;
            case NAVDIR_DOWN:
                next = CustomTreeNext(n);
                break;
            case NAVDIR_UP: {
                CustomTreeLayout(t);
                int at = t->rows.Find(n);
                if (at > 0) next = t->rows.At(at - 1);
                break;
            }
            default:
                return E_INVALIDARG;
        }
        if (!next) return S_FALSE;
        result->vt = VT_I4;
        result->lVal = Id(next);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accHitTest(LONG x, LONG y, VARIANT* result) override {
        if (!result) return E_POINTER;
        VariantInit(result);
        auto* t = Tree();
        if (!t) return CO_E_OBJNOTCONNECTED;
        POINT pt{x, y};
        ScreenToClient(hwnd, &pt);
        RECT client{};
        GetClientRect(hwnd, &client);
        if (!PtInRect(&client, pt)) return S_FALSE;
        TVHITTESTINFO hit{};
        hit.pt = pt;
        auto* n = CustomTreeHit(t, &hit);
        result->vt = VT_I4;
        result->lVal = Id(n);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT child) override {
        auto* t = Tree();
        auto* n = Node(child);
        if (!t || !n) return E_INVALIDARG;
        if (n->child)
            CustomTreeExpand(t, n, TVE_TOGGLE);
        else {
            CustomTreeEnsure(t, n);
            CustomTreeSelect(t, n, TVC_BYKEYBOARD);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_accName(VARIANT, BSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE put_accValue(VARIANT, BSTR) override { return E_NOTIMPL; }
};

static LRESULT CustomTreeAccessibleResult(HWND hwnd, WPARAM wp) {
    auto* accessible = new CustomTreeAccessible(hwnd);
    LRESULT result = LresultFromObject(IID_IAccessible, wp, accessible);
    accessible->Release();
    return result;
}
