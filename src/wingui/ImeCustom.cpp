/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */
#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"
#include "utils/Dpi.h"
#include "wingui/ImeCustom.h"
#include "Theme.h"
#include "OverlayScrollbar.h"
#include <imm.h>
#include <richedit.h>
#pragma comment(lib, "imm32.lib")

static constexpr WCHAR kImeState[] = L"SumatraImeEditor";
static constexpr WCHAR kPreeditClass[] = L"SumatraPreedit";
static constexpr UINT_PTR kImeSubclass = 0x494d45;
struct ImeEditorState {
    HWND editor = nullptr;
    HWND view = nullptr;
    WCHAR* text = nullptr;
    BYTE* attributes = nullptr;
    int attributeCount = 0;
    int cursor = 0;
    int offset = 0;
    int lineHeight = 16;
    POINT anchor{};
    bool active = false;
    bool caretHidden = false;
    bool blink = true;
    WCHAR* result = nullptr;
    int resultCursor = 0;
    ULONGLONG resultTime = 0;
    int refs = 1;
    ~ImeEditorState() {
        free(text);
        free(attributes);
        free(result);
    }
};
struct KeepImeState {
    ImeEditorState* state;
    explicit KeepImeState(ImeEditorState* s) : state(s) { ++state->refs; }
    ~KeepImeState() {
        if (!--state->refs) delete state;
    }
};

static int ImePrefixWidth(ImeEditorState* s, int length) {
    HDC dc = GetDC(s->editor);
    HFONT font = (HFONT)SendMessageW(s->editor, WM_GETFONT, 0, 0);
    HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
    SIZE size{};
    if (s->text && length > 0) GetTextExtentPoint32W(dc, s->text, length, &size);
    if (old) SelectObject(dc, old);
    ReleaseDC(s->editor, dc);
    return size.cx;
}
static void PaintPreedit(ImeEditorState* s, HDC dc) {
    RECT rc{};
    GetClientRect(s->view, &rc);
    ScopedGdiObj<HBRUSH> fallback(CreateSolidBrush(ThemeWindowControlBackgroundColor()));
    SetTextColor(dc, ThemeWindowTextColor());
    HBRUSH brush = (HBRUSH)SendMessageW(GetParent(s->editor), WM_CTLCOLOREDIT, (WPARAM)dc, (LPARAM)s->editor);
    LOGBRUSH info{};
    bool themed = brush && GetObjectW(brush, sizeof(info), &info) && info.lbStyle == BS_SOLID &&
                  (!ThemeUsesEyeCareChrome() || info.lbColor != RGB(255, 255, 255));
    FillRect(dc, &rc, themed ? brush : (HBRUSH)fallback);
    HFONT font = (HFONT)SendMessageW(s->editor, WM_GETFONT, 0, 0);
    HGDIOBJ oldFont = font ? SelectObject(dc, font) : nullptr;
    SetBkMode(dc, TRANSPARENT);
    int pad = DpiScale(s->editor, 1);
    int length = s->text ? (int)wcslen(s->text) : 0;
    for (int i = 0; i < length && i < s->attributeCount;) {
        int start = i;
        BYTE attr = s->attributes[i];
        while (i < length && i < s->attributeCount && s->attributes[i] == attr) ++i;
        if (attr != ATTR_TARGET_CONVERTED && attr != ATTR_TARGET_NOTCONVERTED) continue;
        RECT target{pad + ImePrefixWidth(s, start) - s->offset, 0, pad + ImePrefixWidth(s, i) - s->offset, rc.bottom};
        ScopedGdiObj<HBRUSH> selected(CreateSolidBrush(ThemeInspectorSelectedBackgroundColor()));
        FillRect(dc, &target, selected);
    }
    if (length) ExtTextOutW(dc, pad - s->offset, 0, ETO_CLIPPED, &rc, s->text, length, nullptr);
    ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, std::max(1, pad), ThemeWindowTextColor()));
    HGDIOBJ oldPen = SelectObject(dc, pen);
    int underline = rc.bottom - 1;
    MoveToEx(dc, pad - s->offset, underline, nullptr);
    LineTo(dc, std::min((int)rc.right, pad + ImePrefixWidth(s, length) - s->offset), underline);
    if (s->blink) {
        int caret = pad + ImePrefixWidth(s, s->cursor) - s->offset;
        MoveToEx(dc, caret, 0, nullptr);
        LineTo(dc, caret, std::max(1, underline));
    }
    SelectObject(dc, oldPen);
    if (oldFont) SelectObject(dc, oldFont);
}
static LRESULT CALLBACK PreeditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* s = (ImeEditorState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        s = (ImeEditorState*)((CREATESTRUCTW*)lp)->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)s);
        s->view = hwnd;
    }
    if (!s) return DefWindowProcW(hwnd, msg, wp, lp);
    KeepImeState keep(s);
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_ERASEBKGND) return TRUE;
    if (msg == WM_PAINT || msg == WM_PRINTCLIENT) {
        PAINTSTRUCT ps{};
        HDC dc = msg == WM_PRINTCLIENT ? (HDC)wp : BeginPaint(hwnd, &ps);
        PaintPreedit(s, dc);
        if (msg == WM_PAINT) EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_TIMER) {
        s->blink = !s->blink;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_NCDESTROY) s->view = nullptr;
    return DefWindowProcW(hwnd, msg, wp, lp);
}
static void EnsurePreeditView(ImeEditorState* s) {
    if (s->view) return;
    static ATOM atom = 0;
    if (!atom) {
        WNDCLASSW cls{};
        cls.lpfnWndProc = PreeditProc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = kPreeditClass;
        atom = RegisterClassW(&cls);
    }
    if (!atom) return;
    CreateWindowExW(WS_EX_NOACTIVATE, kPreeditClass, L"", WS_CHILD | WS_DISABLED | WS_CLIPSIBLINGS, 0, 0, 1, 1,
                    s->editor, nullptr, GetModuleHandleW(nullptr), s);
}
static void ImeBegin(ImeEditorState* s) {
    if (s->active) return;
    s->active = true;
    s->cursor = 0;
    s->blink = true;
    if (!GetCaretPos(&s->anchor)) s->anchor = {};
    s->caretHidden = HideCaret(s->editor) != FALSE;
    EnsurePreeditView(s);
}
static void ImeEnd(ImeEditorState* s) {
    s->active = false;
    free(s->text);
    s->text = nullptr;
    free(s->attributes);
    s->attributes = nullptr;
    s->attributeCount = 0;
    s->cursor = 0;
    if (s->view) {
        KillTimer(s->view, 1);
        ShowWindow(s->view, SW_HIDE);
    }
    if (s->caretHidden) ShowCaret(s->editor);
    s->caretHidden = false;
}
static void UpdatePreeditView(ImeEditorState* s) {
    if (!s->active || !s->text || !*s->text) {
        if (s->view) ShowWindow(s->view, SW_HIDE);
        return;
    }
    EnsurePreeditView(s);
    if (!s->view) return;
    HDC dc = GetDC(s->editor);
    HFONT font = (HFONT)SendMessageW(s->editor, WM_GETFONT, 0, 0);
    HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    if (old) SelectObject(dc, old);
    ReleaseDC(s->editor, dc);
    s->lineHeight = std::max(1, (int)metrics.tmHeight);
    int pad = DpiScale(s->editor, 1);
    int length = (int)wcslen(s->text);
    s->cursor = std::clamp(s->cursor, 0, length);
    RECT format{};
    SendMessageW(s->editor, EM_GETRECT, 0, (LPARAM)&format);
    Rect client = ClientRect(s->editor);
    format.left = std::max(0L, format.left);
    format.top = std::max(0L, format.top);
    format.right = std::min((LONG)client.dx, format.right);
    format.bottom = std::min((LONG)client.dy, format.bottom);
    int width = std::min(ImePrefixWidth(s, length) + pad * 2, std::max(1, (int)(format.right - format.left)));
    int height = std::min(s->lineHeight + pad, std::max(1, (int)(format.bottom - format.top)));
    int x = std::clamp((int)s->anchor.x, (int)format.left, std::max((int)format.left, (int)format.right - width));
    int y = std::clamp((int)s->anchor.y, (int)format.top, std::max((int)format.top, (int)format.bottom - height));
    s->offset = std::max(0, ImePrefixWidth(s, s->cursor) - width + pad * 2);
    SetWindowPos(s->view, HWND_TOP, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetWindowTextW(s->view, s->text);
    InvalidateRect(s->view, nullptr, FALSE);
    UINT blink = GetCaretBlinkTime();
    if (blink != INFINITE) SetTimer(s->view, 1, std::max(100U, blink), nullptr);
    HIMC context = ImmGetContext(s->editor);
    if (context) {
        CANDIDATEFORM candidate{};
        candidate.dwStyle = CFS_EXCLUDE;
        candidate.ptCurrentPos = {x + pad + ImePrefixWidth(s, s->cursor) - s->offset, y + height};
        candidate.rcArea = {x, y, x + width, y + height};
        ImmSetCandidateWindow(context, &candidate);
        LOGFONTW logical{};
        if (font && GetObjectW(font, sizeof(logical), &logical)) ImmSetCompositionFontW(context, &logical);
        ImmReleaseContext(s->editor, context);
    }
}
static WCHAR* ImeReadString(HIMC context, DWORD kind) {
    LONG bytes = ImmGetCompositionStringW(context, kind, nullptr, 0);
    if (bytes < 0) return nullptr;
    WCHAR* text = AllocArray<WCHAR>(bytes / sizeof(WCHAR) + 1);
    if (bytes) ImmGetCompositionStringW(context, kind, text, bytes);
    text[bytes / sizeof(WCHAR)] = 0;
    return text;
}
static void ImeCommit(ImeEditorState* s, const WCHAR* text) {
    ImeEnd(s);
    free(s->result);
    s->result = str::Dup(text);
    s->resultCursor = 0;
    s->resultTime = GetTickCount64();
    SendMessageW(s->editor, EM_REPLACESEL, TRUE, (LPARAM)text);
}
static LRESULT CALLBACK ImeEditorProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto* s = (ImeEditorState*)data;
    KeepImeState keep(s);
    if (getenv("SUMATRA_TEST_IME_TRACE") &&
        (msg == WM_IME_STARTCOMPOSITION || msg == WM_IME_COMPOSITION || msg == WM_IME_ENDCOMPOSITION)) {
        printf("CustomIme message=%u flags=%llx\n", msg, (unsigned long long)lp);
        fflush(stdout);
    }
    if (msg == WM_NCDESTROY) {
        ImeEnd(s);
        if (s->view) DestroyWindow(s->view);
        RemoveWindowSubclass(hwnd, ImeEditorProc, id);
        RemovePropW(hwnd, kImeState);
        --s->refs;
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (msg == WM_IME_SETCONTEXT) return DefSubclassProc(hwnd, msg, wp, lp & ~ISC_SHOWUICOMPOSITIONWINDOW);
    if (msg == WM_IME_STARTCOMPOSITION) {
        ImeBegin(s);
        return 0;
    }
    if (msg == WM_IME_ENDCOMPOSITION) {
        ImeEnd(s);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (msg == WM_IME_COMPOSITION) {
        HIMC context = ImmGetContext(hwnd);
        if (!context) return DefSubclassProc(hwnd, msg, wp, lp);
        if (lp & GCS_RESULTSTR) {
            ScopedMem<WCHAR> text(ImeReadString(context, GCS_RESULTSTR));
            if (text) ImeCommit(s, text);
        }
        if (!IsWindow(hwnd) || GetPropW(hwnd, kImeState) != s) {
            ImmReleaseContext(hwnd, context);
            return 0;
        }
        if (lp & (GCS_COMPSTR | GCS_COMPATTR | GCS_CURSORPOS)) {
            ImeBegin(s);
            if ((lp & GCS_COMPSTR) || !s->text) {
                free(s->text);
                s->text = ImeReadString(context, GCS_COMPSTR);
            }
            if (lp & GCS_COMPATTR) {
                LONG count = ImmGetCompositionStringW(context, GCS_COMPATTR, nullptr, 0);
                free(s->attributes);
                s->attributes = nullptr;
                s->attributeCount = std::max(0L, count);
                if (count > 0) {
                    s->attributes = AllocArray<BYTE>(count);
                    ImmGetCompositionStringW(context, GCS_COMPATTR, s->attributes, count);
                }
            }
            s->cursor = std::max(0L, ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0));
            UpdatePreeditView(s);
            if (getenv("SUMATRA_TEST_IME_TRACE")) {
                printf("CustomIme own-view=%d active=%d chars=%zu\n", s->view != nullptr, s->active,
                       s->text ? wcslen(s->text) : 0);
                fflush(stdout);
            }
        } else if (lp & CS_INSERTCHAR) {
            ImeBegin(s);
            int length = s->text ? (int)wcslen(s->text) : 0;
            WCHAR* text = AllocArray<WCHAR>(length + 2);
            if (length) memcpy(text, s->text, length * sizeof(WCHAR));
            text[length] = (WCHAR)wp;
            free(s->text);
            s->text = text;
            if (!(lp & CS_NOMOVECARET)) s->cursor = length + 1;
            UpdatePreeditView(s);
        } else if (!(lp & GCS_RESULTSTR))
            ImeEnd(s);
        ImmReleaseContext(hwnd, context);
        return 0;
    }
    if (msg == WM_IME_CHAR && s->result && GetTickCount64() - s->resultTime < 1000 && s->result[s->resultCursor] &&
        s->result[s->resultCursor] == (WCHAR)wp) {
        ++s->resultCursor;
        return 0;
    }
    if (msg == WM_IME_REQUEST && s->active && wp == IMR_QUERYCHARPOSITION && lp) {
        auto* position = (IMECHARPOSITION*)lp;
        if (position->dwSize < sizeof(*position)) return FALSE;
        POINT point{};
        if (s->view) {
            RECT rc{};
            GetWindowRect(s->view, &rc);
            point = {rc.left +
                         ImePrefixWidth(s, std::min((int)position->dwCharPos, (int)wcslen(s->text ? s->text : L""))) -
                         s->offset,
                     rc.top};
        } else {
            point = s->anchor;
            ClientToScreen(hwnd, &point);
        }
        position->pt = point;
        position->cLineHeight = s->lineHeight;
        RECT document = ToRECT(ClientRect(hwnd));
        MapWindowPoints(hwnd, HWND_DESKTOP, (POINT*)&document, 2);
        position->rcDocument = document;
        return TRUE;
    }
    if (msg == WM_KILLFOCUS && s->active) {
        HIMC context = ImmGetContext(hwnd);
        if (context) {
            ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_COMPLETE, 0);
            ImmReleaseContext(hwnd, context);
        }
        ImeEnd(s);
    }
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == WM_SETFOCUS && getenv("SUMATRA_TEST_IME_WUBI")) {
        HIMC context = ImmGetContext(hwnd);
        if (context) {
            ImmSetOpenStatus(context, TRUE);
            DWORD conversion = 0, sentence = 0;
            ImmGetConversionStatus(context, &conversion, &sentence);
            ImmSetConversionStatus(context, conversion | IME_CMODE_NATIVE, sentence);
            ImmReleaseContext(hwnd, context);
        }
    }
    if (IsWindow(hwnd) && GetPropW(hwnd, kImeState) == s && s->active &&
        (msg == WM_SIZE || msg == WM_SETFONT || msg == WM_THEMECHANGED))
        UpdatePreeditView(s);
    return result;
}

void InstallCustomImeEditor(HWND editor) {
    if (!editor) return;
    if (auto* existing = (ImeEditorState*)GetPropW(editor, kImeState)) {
        if (existing->active) UpdatePreeditView(existing);
        return;
    }
    WCHAR cls[64]{};
    GetClassNameW(editor, cls, dimof(cls));
    if (!str::EqI(cls, L"Edit") && !str::StartsWithI(cls, L"RichEdit")) return;
    LONG_PTR style = GetWindowLongPtrW(editor, GWL_STYLE);
    if ((style & ES_MULTILINE) && !(style & ES_PASSWORD)) UpdateTextScrollbar(editor);
    if (style & (ES_READONLY | ES_PASSWORD)) return;
    auto* s = new ImeEditorState();
    s->editor = editor;
    SetPropW(editor, kImeState, s);
    SetWindowLongPtrW(editor, GWL_STYLE, style | WS_CLIPCHILDREN);
    SetWindowSubclass(editor, ImeEditorProc, kImeSubclass, (DWORD_PTR)s);
}
bool IsCustomImeComposing(HWND editor) {
    auto* s = (ImeEditorState*)GetPropW(editor, kImeState);
    return s && s->active;
}
static BOOL CALLBACK FindImeEditors(HWND hwnd, LPARAM) {
    InstallCustomImeEditor(hwnd);
    return TRUE;
}
static BOOL CALLBACK FindImeWindow(HWND hwnd, LPARAM) {
    InstallCustomImeEditor(hwnd);
    EnumChildWindows(hwnd, FindImeEditors, 0);
    return TRUE;
}
static LRESULT CALLBACK ImeCreationHook(int code, WPARAM wp, LPARAM lp) {
    if (code >= 0 && lp) {
        auto* message = (CWPRETSTRUCT*)lp;
        if (message->message == WM_CREATE) InstallCustomImeEditor(message->hwnd);
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}
void InitCustomImeRendering() {
    static HHOOK hook = nullptr;
    if (!hook) hook = SetWindowsHookExW(WH_CALLWNDPROCRET, ImeCreationHook, nullptr, GetCurrentThreadId());
    EnumThreadWindows(GetCurrentThreadId(), FindImeWindow, 0);
}

bool TestCustomImeComposition() {
    HWND parent = CreateWindowExW(0, L"STATIC", L"Preedit test", WS_OVERLAPPEDWINDOW, 0, 0, 400, 200, nullptr, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    HWND edit = CreateWindowExW(0, L"EDIT", L"abcXYZtail", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 300, 32,
                                parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(edit, WM_SETFONT, (WPARAM)GetDefaultGuiFont(), FALSE);
    InstallCustomImeEditor(edit);
    auto* s = (ImeEditorState*)GetPropW(edit, kImeState);
    bool ok = s != nullptr;
    SendMessageW(edit, EM_SETSEL, 3, 6);
    ImeBegin(s);
    s->text = str::Dup(L"中国khlg");
    s->cursor = 6;
    UpdatePreeditView(s);
    WCHAR cls[64]{};
    GetClassNameW(s->view, cls, dimof(cls));
    bool own = str::Eq(cls, kPreeditClass) && IsCustomImeComposing(edit);
    bool unchanged = str::Eq(HwndGetTextTemp(edit), "abcXYZtail");
    ImeEnd(s);
    DWORD begin = 0, end = 0;
    SendMessageW(edit, EM_GETSEL, (WPARAM)&begin, (LPARAM)&end);
    bool cancel = unchanged && begin == 3 && end == 6 && !IsCustomImeComposing(edit);
    ImeCommit(s, L"中国");
    bool commit = str::Eq(HwndGetTextTemp(edit), "abc中国tail");
    SendMessageW(edit, WM_IME_CHAR, L'中', 0);
    SendMessageW(edit, WM_IME_CHAR, L'国', 0);
    bool once = str::Eq(HwndGetTextTemp(edit), "abc中国tail");
    SendMessageW(edit, WM_UNDO, 0, 0);
    bool undo = str::Eq(HwndGetTextTemp(edit), "abcXYZtail");
    printf("Custom preedit: own=%d uncommitted=%d cancel=%d commit=%d once=%d undo=%d %s\n", own, unchanged, cancel,
           commit, once, undo, own && cancel && commit && once && undo ? "PASS" : "FAIL");
    ok = own && cancel && commit && once && undo && ok;
    DestroyWindow(parent);
    fflush(stdout);
    return ok;
}
