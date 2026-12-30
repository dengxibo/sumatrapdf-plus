/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/BitManip.h"
#include "utils/WinDynCalls.h"
#include "utils/Dpi.h"
#include "utils/FileUtil.h"
#include "utils/Timer.h"
#include "utils/UITask.h"
#include "utils/WinUtil.h"
#include "utils/ScopedWin.h"
#include "utils/ThreadUtil.h"
#include "utils/HttpUtil.h"
#include "utils/GdiPlusUtil.h"
#include "utils/GuessFileType.h"
#include <algorithm>
#include <shlobj.h>

#include "wingui/UIModels.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"
#include "wingui/ImeCustom.h"

#include "wingui/FrameRateWnd.h"

#include "Settings.h"
#include "AppSettings.h"
#include "DisplayMode.h"
#include "Annotation.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"

#include "DisplayModel.h"
#include "Theme.h"
#include "PdfDarkMode.h"
#include "GlobalPrefs.h"
#include "RenderCache.h"
#include "ProgressUpdateUI.h"
#include "TextSelection.h"
#include "TextSearch.h"
#include "SumatraConfig.h"
#include "WindowTab.h"
#include "SumatraPDF.h"
#include "WindowCompare.h"
#include "EditAnnotations.h"
#include "EbookAnnotations.h"
#include "EbookFontConfig.h"
#include "EditEbookAnnotations.h"
#include "Notifications.h"
#include "OverlayScrollbar.h"
#include "MainWindow.h"
#include "AppDialogTheme.h"
#include "HandwrittenSignature.h"
#include "resource.h"
#include "Commands.h"
#include "Canvas.h"
#include "Menu.h"
#include "uia/Provider.h"
#include "SearchAndDDE.h"
#include "FindBar.h"
#include "Selection.h"
#include "SelectionToolbar.h"
#include "ReadAloudHighlight.h"
#include "ReadAloudBar.h"
#include "TextToSpeech.h"
#include "SelectionToolbar.h"
#include "WordLookup.h"
#include "HomePage.h"
#include "Tabs.h"
#include "Toolbar.h"
#include "SvgIcons.h"
#include "Translations.h"
#include "OcrService.h"
#include "DisplayFilter.h"
#include "PrintedTocOverlay.h"
#include "MediaOverlayPlayer.h"
#include "PdfPageAudio.h"
#include "ImageSaveCropResize.h"
#include "InlineTranslate.h"
#include "FloatingPopupStyle.h"

#include "utils/Log.h"

void CanvasGetScrollInfo(const MainWindow* win, int bar, SCROLLINFO* info) {
    auto* sb = bar == SB_HORZ ? win->overlayScrollH : win->overlayScrollV;
    if (sb) {
        OverlayScrollbarGetInfo(sb, info);
        return;
    }
    if (info->fMask & SIF_RANGE) info->nMin = info->nMax = 0;
    if (info->fMask & SIF_PAGE) info->nPage = 1;
    if (info->fMask & SIF_POS) info->nPos = 0;
    if (info->fMask & SIF_TRACKPOS) info->nTrackPos = 0;
}

int CanvasGetScrollPos(const MainWindow* win, int bar) {
    SCROLLINFO info{sizeof(info), SIF_POS};
    CanvasGetScrollInfo(win, bar, &info);
    return info.nPos;
}

void CanvasSetScrollInfo(MainWindow* win, int bar, const SCROLLINFO* info, bool redraw) {
    auto*& sb = bar == SB_HORZ ? win->overlayScrollH : win->overlayScrollV;
    auto type = bar == SB_HORZ ? OverlayScrollbar::Type::Horz : OverlayScrollbar::Type::Vert;
    if (!sb)
        sb = OverlayScrollbarCreate(win->hwndCanvas, type, ScrollbarsOverlayMode());
    else
        OverlayScrollbarSetMode(sb, ScrollbarsOverlayMode());
    OverlayScrollbarSetInfo(sb, info, redraw && sb->state != OverlayScrollbar::State::Hidden);
}

// if set instead of trying to render pages we don't have, we simply do nothing
// this reduces the flickering when going quickly through pages but creates
// impression of lag
bool gNoFlickerRender = true;

Kind kNotifAnnotation = "notifAnnotation";

// Hover card for a note the page does not already print. Highlight, underline,
// square, text, and the rest share this card. The note is the body. Author
// and time sit on one quiet line.
constexpr UINT_PTR kAnnotHoverTimerID = 0x4843;
constexpr UINT kAnnotHoverDelayMs = 280;

static COLORREF MarkupNoteSurface();
static COLORREF MarkupNoteEdge();
static bool MarkupNoteEditorIsOpen();

struct AnnotHoverCard {
    HWND hwnd = nullptr;
    HFONT bodyFont = nullptr;
    HFONT metaFont = nullptr;
    char* note = nullptr;
    char* meta = nullptr;
    COLORREF accent = 0;
    void* key = nullptr;
    MainWindow* win = nullptr;
};

struct AnnotHoverPending {
    MainWindow* win = nullptr;
    void* key = nullptr;
    char* note = nullptr;
    char* meta = nullptr;
    COLORREF accent = 0;
    POINT cursor{};
};

static AnnotHoverCard* gAnnotHover = nullptr;
static AnnotHoverPending gAnnotHoverPending{};

static void CreateMessageAndCaptionFonts(HFONT* body, HFONT* caption) {
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    if (body) {
        *body = CreateFontIndirectW(&metrics.lfMessageFont);
    }
    if (!caption) {
        return;
    }
    LOGFONTW captionLf = metrics.lfMessageFont;
    if (captionLf.lfHeight < 0) {
        captionLf.lfHeight = (LONG)(captionLf.lfHeight * 0.86f);
    } else if (captionLf.lfHeight > 0) {
        captionLf.lfHeight = std::max(1L, (LONG)(captionLf.lfHeight * 0.86f));
    }
    *caption = CreateFontIndirectW(&captionLf);
}

static HFONT CreateEbookNoteFont(MainWindow* win, const char* filePath) {
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    float cssPx = GetEffectiveEbookFontSizePx(filePath);
    if (cssPx < 8.f) {
        cssPx = 16.f;
    }
    int dpi = win && win->frameDpi > 0 ? win->frameDpi : 96;
    // Same size as the reader font setting, like Readest. Window zoom can
    // shrink the page text; the note card keeps this size.
    int px = (int)(EbookCssPxToDevicePx(cssPx, dpi) + 0.5f);
    if (px < 8) {
        px = 8;
    }
    metrics.lfMessageFont.lfHeight = -px;
    metrics.lfMessageFont.lfWeight = FW_NORMAL;
    return CreateFontIndirectW(&metrics.lfMessageFont);
}

static char* AnnotHoverNoteDup(const char* note) {
    if (str::IsEmptyOrWhiteSpace(note)) {
        return nullptr;
    }
    char* s = str::Dup(note);
    bool any = false;
    for (char* p = s; p && *p; p++) {
        if (*p == '\r') {
            *p = '\n';
        } else if (*p == '\t') {
            *p = ' ';
        }
        if (*p != ' ' && *p != '\n') {
            any = true;
        }
    }
    if (!any) {
        str::Free(s);
        return nullptr;
    }
    return s;
}

static char* AnnotHoverMetaDup(const char* author, time_t date) {
    char when[64]{};
    if (date > 0) {
        struct tm tm{};
        gmtime_s(&tm, &date);
        strftime(when, sizeof(when), "%Y-%m-%d %H:%M", &tm);
    }
    bool hasAuthor = !str::IsEmptyOrWhiteSpace(author);
    bool hasWhen = when[0] != 0;
    if (hasAuthor && hasWhen) {
        return str::Format("%s · %s", author, when);
    }
    if (hasAuthor) {
        return str::Dup(author);
    }
    if (hasWhen) {
        return str::Dup(when);
    }
    return nullptr;
}

static void AnnotHoverClearPending() {
    MainWindow* win = gAnnotHoverPending.win;
    if (win && win->hwndCanvas) {
        KillTimer(win->hwndCanvas, kAnnotHoverTimerID);
    }
    str::Free(gAnnotHoverPending.note);
    str::Free(gAnnotHoverPending.meta);
    gAnnotHoverPending = {};
}

static void AnnotHoverFree(AnnotHoverCard* card) {
    if (!card) {
        return;
    }
    str::Free(card->note);
    str::Free(card->meta);
    if (card->bodyFont) {
        DeleteObject(card->bodyFont);
    }
    if (card->metaFont) {
        DeleteObject(card->metaFont);
    }
    delete card;
}

static void DestroyAnnotHoverWindow() {
    if (!gAnnotHover) {
        return;
    }
    HWND hwnd = gAnnotHover->hwnd;
    if (hwnd) {
        DestroyWindow(hwnd);
    } else {
        AnnotHoverFree(gAnnotHover);
        gAnnotHover = nullptr;
    }
}

void HideAnnotHoverCard() {
    AnnotHoverClearPending();
    DestroyAnnotHoverWindow();
}

void RefreshAnnotHoverTheme() {
    if (!gAnnotHover || !gAnnotHover->hwnd) {
        return;
    }
    RedrawWindow(gAnnotHover->hwnd, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW);
}

static void PlacePopupNearCursor(HWND canvas, int width, int height, POINT clientPt, int& left, int& top) {
    POINT origin = clientPt;
    ClientToScreen(canvas, &origin);
    RECT work{};
    HMONITOR monitor = MonitorFromPoint(origin, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{sizeof(info)};
    if (GetMonitorInfoW(monitor, &info)) {
        work = info.rcWork;
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    }
    int gap = DpiScale(canvas, 16);
    left = origin.x + gap;
    top = origin.y + gap;
    if (left + width > work.right) {
        left = origin.x - width - DpiScale(canvas, 8);
    }
    if (top + height > work.bottom) {
        top = origin.y - height - DpiScale(canvas, 8);
    }
    if (left < work.left) {
        left = work.left;
    }
    if (top < work.top) {
        top = work.top;
    }
}

static void PaintAccentPip(HDC hdc, const Rect& rc, COLORREF color) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::SolidBrush dot(Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color)));
    g.FillEllipse(&dot, rc.x, rc.y, rc.dx, rc.dy);
}

static void PaintAnnotHoverCard(HWND hwnd, AnnotHoverCard* card, HDC hdcWnd) {
    Rect bounds = ClientRect(hwnd);
    DoubleBuffer buffer(hwnd, bounds);
    HDC hdc = buffer.GetDC();
    int radius = DpiScale(hwnd, 12);
    COLORREF bg = MarkupNoteSurface();
    FillFloatingPopupRoundedRect(hdc, bounds, radius, bg);
    StrokeFloatingPopupRoundedRect(hdc, bounds, radius, MarkupNoteEdge());

    int pad = DpiScale(hwnd, 14);
    int headerH = DpiScale(hwnd, 32);
    int gap = DpiScale(hwnd, 8);
    int x = pad;
    if (card && card->accent) {
        int pip = DpiScale(hwnd, 6);
        PaintAccentPip(hdc, Rect(x, (headerH - pip) / 2, pip, pip), card->accent);
        x += pip + DpiScale(hwnd, 6);
    }
    SetBkMode(hdc, TRANSPARENT);
    HFONT old = nullptr;
    if (card && card->metaFont) {
        old = (HFONT)SelectObject(hdc, card->metaFont);
        RECT title{x, 0, bounds.dx - pad, headerH};
        SetTextColor(hdc, FloatingPopupMutedTextColor());
        DrawTextW(hdc, _TRW("Note"), -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    int textX = pad;
    int textW = std::max(1, bounds.dx - pad * 2);
    int y = headerH;
    if (card && card->note && card->bodyFont) {
        if (card->bodyFont) {
            SelectObject(hdc, card->bodyFont);
        }
        TEXTMETRICW tm{};
        GetTextMetricsW(hdc, &tm);
        int lineH = std::max(1, (int)tm.tmHeight);
        int noteH = lineH;
        RECT measured{0, 0, textW, 0};
        DrawTextW(hdc, ToWStrTemp(card->note), -1, &measured,
                  DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
        noteH = (int)measured.bottom;
        int cap = lineH * 4;
        if (noteH > cap) {
            noteH = cap;
        }
        RECT rc{textX, y, textX + textW, y + noteH};
        SetTextColor(hdc, FloatingPopupTextColor());
        DrawTextW(hdc, ToWStrTemp(card->note), -1, &rc,
                  DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS | DT_NOPREFIX);
        y += noteH;
    }
    if (card && card->meta && card->metaFont) {
        y += gap;
        SelectObject(hdc, card->metaFont);
        RECT rc{textX, y, textX + textW, bounds.dy - DpiScale(hwnd, 8)};
        SetTextColor(hdc, FloatingPopupMutedTextColor());
        DrawTextW(hdc, ToWStrTemp(card->meta), -1, &rc,
                  DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if (old) {
        SelectObject(hdc, old);
    }
    buffer.Flush(hdcWnd);
}

static LRESULT CALLBACK AnnotHoverProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* card = (AnnotHoverCard*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            auto created = (CREATESTRUCTW*)lp;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)created->lpCreateParams);
            return TRUE;
        }
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            PaintAnnotHoverCard(hwnd, card, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSELEAVE:
            HideAnnotHoverCard();
            return 0;
        case WM_DESTROY:
            if (card) {
                if (gAnnotHover == card) {
                    gAnnotHover = nullptr;
                }
                card->hwnd = nullptr;
                AnnotHoverFree(card);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void PresentAnnotHoverCard(MainWindow* win) {
    if (!win || gAnnotHoverPending.win != win || !gAnnotHoverPending.note || !win->hwndCanvas) {
        AnnotHoverClearPending();
        return;
    }
    if (MarkupNoteEditorIsOpen()) {
        AnnotHoverClearPending();
        return;
    }
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW cls{};
        cls.cbSize = sizeof(cls);
        cls.lpfnWndProc = AnnotHoverProc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = L"SumatraAnnotHover";
        registered = RegisterClassExW(&cls) != 0;
    }
    if (!registered) {
        AnnotHoverClearPending();
        return;
    }

    auto* card = new AnnotHoverCard();
    card->win = win;
    card->key = gAnnotHoverPending.key;
    card->note = gAnnotHoverPending.note;
    card->meta = gAnnotHoverPending.meta;
    card->accent = gAnnotHoverPending.accent;
    POINT cursor = gAnnotHoverPending.cursor;
    gAnnotHoverPending.note = nullptr;
    gAnnotHoverPending.meta = nullptr;
    AnnotHoverClearPending();
    CreateMessageAndCaptionFonts(&card->bodyFont, &card->metaFont);

    HDC dc = GetDC(win->hwndCanvas);
    HFONT old = (HFONT)SelectObject(dc, card->bodyFont);
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    int lineH = std::max(1, (int)tm.tmHeight);
    int pad = DpiScale(win->hwndCanvas, 14);
    int headerH = DpiScale(win->hwndCanvas, 32);
    int gap = DpiScale(win->hwndCanvas, 8);
    int maxW = DpiScale(win->hwndCanvas, 280);
    int textLimit = std::max(1, maxW - pad * 2);
    RECT noteRc{0, 0, textLimit, 0};
    DrawTextW(dc, ToWStrTemp(card->note), -1, &noteRc, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
    int noteH = (int)noteRc.bottom;
    int cap = lineH * 4;
    if (noteH > cap) {
        noteH = cap;
    }
    int noteW = std::min(textLimit, (int)noteRc.right);
    SelectObject(dc, card->metaFont);
    RECT captionRc{0, 0, textLimit, 0};
    DrawTextW(dc, _TRW("Note"), -1, &captionRc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    int captionW = (int)captionRc.right;
    if (card->accent) {
        captionW += DpiScale(win->hwndCanvas, 6) + DpiScale(win->hwndCanvas, 6);
    }
    int metaW = 0;
    int metaH = 0;
    if (card->meta) {
        RECT metaRc{0, 0, textLimit, 0};
        DrawTextW(dc, ToWStrTemp(card->meta), -1, &metaRc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        metaW = std::min(textLimit, (int)metaRc.right);
        metaH = std::max((int)captionRc.bottom, (int)metaRc.bottom);
    }
    SelectObject(dc, old);
    ReleaseDC(win->hwndCanvas, dc);

    int width = pad * 2 + std::max(noteW, std::max(metaW, captionW));
    width = std::max(width, DpiScale(win->hwndCanvas, 220));
    width = std::min(width, maxW);
    int height = headerH + noteH + (metaH > 0 ? gap + metaH : 0) + pad;
    int left = 0, top = 0;
    PlacePopupNearCursor(win->hwndCanvas, width, height, cursor, left, top);

    gAnnotHover = card;
    card->hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"SumatraAnnotHover", L"", WS_POPUP, left, top,
                                 width, height, win->hwndFrame, nullptr, GetModuleHandleW(nullptr), card);
    if (!card->hwnd) {
        if (gAnnotHover == card) {
            gAnnotHover = nullptr;
            AnnotHoverFree(card);
        }
        return;
    }
    UpdateFloatingPopupWindowRgn(card->hwnd, 12, false);
    ShowWindow(card->hwnd, SW_SHOWNA);
    TRACKMOUSEEVENT track{sizeof(track), TME_HOVER | TME_LEAVE, win->hwndCanvas, 85};
    TrackMouseEvent(&track);
}

static void ShowAnnotationHover(MainWindow* win, void* key, const char* note, const char* author, time_t date,
                                COLORREF accent) {
    if (!win) {
        return;
    }
    win->DeleteToolTip();
    char* body = AnnotHoverNoteDup(note);
    if (!body || MarkupNoteEditorIsOpen()) {
        str::Free(body);
        HideAnnotHoverCard();
        return;
    }
    if ((gAnnotHover && gAnnotHover->key == key && gAnnotHover->hwnd) ||
        (gAnnotHoverPending.key == key && gAnnotHoverPending.note)) {
        str::Free(body);
        return;
    }
    DestroyAnnotHoverWindow();
    AnnotHoverClearPending();
    gAnnotHoverPending.win = win;
    gAnnotHoverPending.key = key;
    gAnnotHoverPending.note = body;
    gAnnotHoverPending.meta = AnnotHoverMetaDup(author, date);
    gAnnotHoverPending.accent = accent;
    gAnnotHoverPending.cursor = {HwndGetCursorPos(win->hwndCanvas).x, HwndGetCursorPos(win->hwndCanvas).y};
    SetTimer(win->hwndCanvas, kAnnotHoverTimerID, kAnnotHoverDelayMs, nullptr);
    TRACKMOUSEEVENT track{sizeof(track), TME_HOVER | TME_LEAVE, win->hwndCanvas, 85};
    TrackMouseEvent(&track);
}

static void ShowPdfAnnotationHover(MainWindow* win, Annotation* annot) {
    // The words are already on the page. A card that repeats them is noise.
    if (!annot || annot->type == AnnotationType::FreeText) {
        HideAnnotHoverCard();
        return;
    }
    COLORREF accent = 0;
    if (annot->engine && annot->pdfannot) {
        accent = ColorRefFromPdfAnnotationColor(GetColor(annot));
    }
    ShowAnnotationHover(win, annot, Contents(annot), Author(annot), ModificationDate(annot), accent);
}

static void ShowEbookAnnotationHover(MainWindow* win, EbookAnnotation* annot) {
    if (!annot || EbookAnnotationGetType(annot) == AnnotationType::FreeText) {
        HideAnnotHoverCard();
        return;
    }
    time_t when = EbookAnnotationGetModified(annot);
    if (when <= 0) {
        when = EbookAnnotationGetCreated(annot);
    }
    ShowAnnotationHover(win, annot, EbookAnnotationGetNote(annot), EbookAnnotationGetAuthor(annot), when,
                        EbookAnnotationDisplayColor(EbookAnnotationGetColor(annot)));
}

// OLE drag-drop support for dragging selected text out of the window
class TextDropSource : public IDropSource {
    LONG refCount = 1;

  public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IDropSource) {
            *ppv = this;
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refCount); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&refCount);
        if (r == 0) {
            delete this;
        }
        return r;
    }
    STDMETHODIMP QueryContinueDrag(BOOL fEscapePressed, DWORD grfKeyState) override {
        if (fEscapePressed) {
            return DRAGDROP_S_CANCEL;
        }
        if (!(grfKeyState & MK_LBUTTON)) {
            return DRAGDROP_S_DROP;
        }
        return S_OK;
    }
    STDMETHODIMP GiveFeedback(__unused DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};

class TextDataObject : public IDataObject {
    LONG refCount = 1;
    HGLOBAL hText = nullptr;

  public:
    explicit TextDataObject(const WCHAR* text) {
        size_t cb = (str::Len(text) + 1) * sizeof(WCHAR);
        hText = GlobalAlloc(GMEM_MOVEABLE, cb);
        if (hText) {
            void* p = GlobalLock(hText);
            memcpy(p, text, cb);
            GlobalUnlock(hText);
        }
    }
    ~TextDataObject() {
        if (hText) {
            GlobalFree(hText);
        }
    }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IDataObject) {
            *ppv = this;
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refCount); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&refCount);
        if (r == 0) {
            delete this;
        }
        return r;
    }

    STDMETHODIMP GetData(FORMATETC* pFE, STGMEDIUM* pMedium) override {
        if (!hText) {
            return E_UNEXPECTED;
        }
        if (pFE->cfFormat != CF_UNICODETEXT || !(pFE->tymed & TYMED_HGLOBAL)) {
            return DV_E_FORMATETC;
        }
        size_t cb = GlobalSize(hText);
        HGLOBAL hCopy = GlobalAlloc(GMEM_MOVEABLE, cb);
        if (!hCopy) {
            return E_OUTOFMEMORY;
        }
        void* src = GlobalLock(hText);
        void* dst = GlobalLock(hCopy);
        memcpy(dst, src, cb);
        GlobalUnlock(hCopy);
        GlobalUnlock(hText);
        pMedium->tymed = TYMED_HGLOBAL;
        pMedium->hGlobal = hCopy;
        pMedium->pUnkForRelease = nullptr;
        return S_OK;
    }
    STDMETHODIMP GetDataHere(__unused FORMATETC*, __unused STGMEDIUM*) override { return E_NOTIMPL; }
    STDMETHODIMP QueryGetData(FORMATETC* pFE) override {
        if (pFE->cfFormat == CF_UNICODETEXT && (pFE->tymed & TYMED_HGLOBAL)) {
            return S_OK;
        }
        return DV_E_FORMATETC;
    }
    STDMETHODIMP GetCanonicalFormatEtc(__unused FORMATETC*, FORMATETC* pOut) override {
        pOut->ptd = nullptr;
        return E_NOTIMPL;
    }
    STDMETHODIMP SetData(__unused FORMATETC*, __unused STGMEDIUM*, __unused BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP EnumFormatEtc(__unused DWORD, __unused IEnumFORMATETC**) override { return E_NOTIMPL; }
    STDMETHODIMP DAdvise(__unused FORMATETC*, __unused DWORD, __unused IAdviseSink*, __unused DWORD*) override {
        return E_NOTIMPL;
    }
    STDMETHODIMP DUnadvise(__unused DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP EnumDAdvise(__unused IEnumSTATDATA**) override { return E_NOTIMPL; }
};

static bool IsPointInSelection(MainWindow* win, Point pt) {
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->selectionOnPage) {
        return false;
    }
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return false;
    }
    for (SelectionOnPage& sel : *tab->selectionOnPage) {
        Rect r = sel.GetRect(dm);
        if (r.Contains(pt)) {
            return true;
        }
    }
    return false;
}

static void StartTextDragDrop(MainWindow* win) {
    WindowTab* tab = win->CurrentTab();
    bool isTextOnly = false;
    TempStr text = GetSelectedTextTemp(tab, "\r\n", isTextOnly);
    if (str::IsEmpty(text)) {
        return;
    }
    WCHAR* wtext = ToWStrTemp(text);
    TextDataObject* dataObj = new TextDataObject(wtext);
    TextDropSource* dropSrc = new TextDropSource();
    DWORD dwEffect = 0;
    DoDragDrop(dataObj, dropSrc, DROPEFFECT_COPY, &dwEffect);
    dropSrc->Release();
    dataObj->Release();
}

// encode HBITMAP to PNG in memory using GDI+ IStream
static HGLOBAL EncodeBitmapToPngGlobal(HBITMAP hbmp) {
    Gdiplus::Bitmap gdipBmp(hbmp, nullptr);
    if (gdipBmp.GetLastStatus() != Gdiplus::Ok) {
        return nullptr;
    }
    CLSID pngClsid = GetGdiPlusEncoderClsid(L"image/png");
    IStream* stream = nullptr;
    HRESULT hr = CreateStreamOnHGlobal(nullptr, FALSE, &stream);
    if (FAILED(hr) || !stream) {
        return nullptr;
    }
    Gdiplus::Status status = gdipBmp.Save(stream, &pngClsid, nullptr);
    HGLOBAL hMem = nullptr;
    if (status == Gdiplus::Ok) {
        GetHGlobalFromStream(stream, &hMem);
    }
    stream->Release();
    if (status != Gdiplus::Ok) {
        return nullptr;
    }
    return hMem;
}

// IDataObject that provides an image as a virtual file (CFSTR_FILEDESCRIPTOR + CFSTR_FILECONTENTS)
// and CF_DIB, without creating any temporary files on disk.
// Browsers and web apps accept virtual file drops just like real file drops.
class ImageDataObject : public IDataObject {
    LONG refCount = 1;
    HGLOBAL hPngData = nullptr; // PNG-encoded image data
    size_t pngSize = 0;
    UINT cfFileDescriptor = 0;
    UINT cfFileContents = 0;

  public:
    explicit ImageDataObject(HGLOBAL hPng) {
        hPngData = hPng;
        pngSize = GlobalSize(hPng);
        cfFileDescriptor = RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
        cfFileContents = RegisterClipboardFormatW(CFSTR_FILECONTENTS);
    }
    ~ImageDataObject() {
        if (hPngData) {
            GlobalFree(hPngData);
        }
    }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IDataObject) {
            *ppv = this;
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refCount); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&refCount);
        if (r == 0) {
            delete this;
        }
        return r;
    }

    STDMETHODIMP GetData(FORMATETC* pFE, STGMEDIUM* pMedium) override {
        if (!hPngData) {
            return E_UNEXPECTED;
        }

        // CFSTR_FILEDESCRIPTORW: describe one virtual file "image.png"
        if (pFE->cfFormat == cfFileDescriptor && (pFE->tymed & TYMED_HGLOBAL)) {
            size_t cb = sizeof(FILEGROUPDESCRIPTORW);
            HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, cb);
            if (!h) {
                return E_OUTOFMEMORY;
            }
            auto* fgd = (FILEGROUPDESCRIPTORW*)GlobalLock(h);
            fgd->cItems = 1;
            fgd->fgd[0].dwFlags = FD_FILESIZE;
            fgd->fgd[0].nFileSizeLow = (DWORD)pngSize;
            fgd->fgd[0].nFileSizeHigh = 0;
            wcscpy_s(fgd->fgd[0].cFileName, MAX_PATH, L"image.png");
            GlobalUnlock(h);
            pMedium->tymed = TYMED_HGLOBAL;
            pMedium->hGlobal = h;
            pMedium->pUnkForRelease = nullptr;
            return S_OK;
        }

        // CFSTR_FILECONTENTS: provide the PNG data as an IStream
        if (pFE->cfFormat == cfFileContents && (pFE->tymed & TYMED_ISTREAM) && pFE->lindex == 0) {
            IStream* stream = nullptr;
            HRESULT hr = CreateStreamOnHGlobal(nullptr, TRUE, &stream);
            if (FAILED(hr) || !stream) {
                return E_OUTOFMEMORY;
            }
            void* src = GlobalLock(hPngData);
            ULONG written = 0;
            stream->Write(src, (ULONG)pngSize, &written);
            GlobalUnlock(hPngData);
            // reset stream position to beginning
            LARGE_INTEGER zero{};
            stream->Seek(zero, STREAM_SEEK_SET, nullptr);
            pMedium->tymed = TYMED_ISTREAM;
            pMedium->pstm = stream;
            pMedium->pUnkForRelease = nullptr;
            return S_OK;
        }

        return DV_E_FORMATETC;
    }
    STDMETHODIMP GetDataHere(__unused FORMATETC*, __unused STGMEDIUM*) override { return E_NOTIMPL; }
    STDMETHODIMP QueryGetData(FORMATETC* pFE) override {
        if (pFE->cfFormat == cfFileDescriptor && (pFE->tymed & TYMED_HGLOBAL)) {
            return S_OK;
        }
        if (pFE->cfFormat == cfFileContents && (pFE->tymed & TYMED_ISTREAM) && pFE->lindex == 0) {
            return S_OK;
        }
        return DV_E_FORMATETC;
    }
    STDMETHODIMP GetCanonicalFormatEtc(__unused FORMATETC*, FORMATETC* pOut) override {
        pOut->ptd = nullptr;
        return E_NOTIMPL;
    }
    STDMETHODIMP SetData(__unused FORMATETC*, __unused STGMEDIUM*, __unused BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP EnumFormatEtc(__unused DWORD, __unused IEnumFORMATETC**) override { return E_NOTIMPL; }
    STDMETHODIMP DAdvise(__unused FORMATETC*, __unused DWORD, __unused IAdviseSink*, __unused DWORD*) override {
        return E_NOTIMPL;
    }
    STDMETHODIMP DUnadvise(__unused DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP EnumDAdvise(__unused IEnumSTATDATA**) override { return E_NOTIMPL; }
};

static void StartImageDragDrop(MainWindow* win) {
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return;
    }
    IPageElement* el = win->imageDragElement;
    if (!el) {
        return;
    }
    RenderedBitmap* bmp = dm->GetEngine()->GetImageForPageElement(el);
    if (!bmp) {
        return;
    }
    HGLOBAL hPng = EncodeBitmapToPngGlobal(bmp->GetBitmap());
    delete bmp;
    if (!hPng) {
        return;
    }
    ImageDataObject* dataObj = new ImageDataObject(hPng);
    TextDropSource* dropSrc = new TextDropSource();
    DWORD dwEffect = 0;
    DoDragDrop(dataObj, dropSrc, DROPEFFECT_COPY, &dwEffect);
    dropSrc->Release();
    dataObj->Release();
}

// Resize handle positions that used in resizing annotations
enum class ResizeHandle {
    None = 0,
    TopLeft,
    Top,
    TopRight,
    Right,
    BottomRight,
    Bottom,
    BottomLeft,
    Left
};

// The dotted frame is drawn this far outside the annotation.
constexpr int kAnnotFrameOutset = 4;
// White resize squares. Hit testing uses this same rectangle, then pads it.
constexpr int kAnnotHandleSize = 6;
// Extra pixels around each square and along the frame line.
constexpr int kResizeFrameSlop = 6;

// Smooth scrolling factor. This is a value between 0 and 1.
// Each step, we scroll the needed delta times this factor.
// Therefore, a higher factor makes smooth scrolling faster.
static const double gSmoothScrollingFactor = 0.2;
// Read-aloud follow uses a slower factor so the view eases instead of snapping.
static const double kReadAloudSmoothScrollFactor = 0.2;

// these can be global, as the mouse wheel can't affect more than one window at once
static int gDeltaPerLine = 0;
// set when WM_MOUSEWHEEL has been passed on (to prevent recursion)
static bool gWheelMsgRedirect = false;

void UpdateDeltaPerLine() {
    ULONG ulScrollLines;
    BOOL ok = SystemParametersInfo(SPI_GETWHEELSCROLLLINES, 0, &ulScrollLines, 0);
    if (!ok) {
        return;
    }
    // ulScrollLines usually equals 3 or 0 (for no scrolling) or -1 (for page scrolling)
    // WHEEL_DELTA equals 120, so gDeltaPerLine will be 40
    gDeltaPerLine = 0;
    if (ulScrollLines == (ULONG)-1) {
        gDeltaPerLine = -1;
    } else if (ulScrollLines != 0) {
        gDeltaPerLine = std::max(1, (int)(WHEEL_DELTA / ulScrollLines));
    }
    // logf("SPI_GETWHEELSCROLLLINES: ulScrollLines=%d, gDeltaPerLine=%d\n", (int)ulScrollLines, gDeltaPerLine);
}

///// methods needed for FixedPageUI canvases with document loaded /////

const char* scrollMsgStr(USHORT msg) {
    switch (msg) {
        case SB_LINEDOWN:
            return "SB_LINEDOWN";
        case SB_LINEUP:
            return "SB_LINEUP";
        case SB_HALF_PAGEDOWN:
            return "SB_HALF_PAGEDOWN";
        case SB_HALF_PAGEUP:
            return "SB_HALF_PAGEUP";
        case SB_PAGEDOWN:
            return "SB_PAGEDOWN";
        case SB_PAGEUP:
            return "SB_PAGEUP";
    }
    return str::FormatTemp("%d", (int)msg);
}

// A scroll that cannot move (the page already fits, or the view is at the
// edge) still has to turn the page. The mouse wheel does this itself.
// Two-finger swipe and trackpoint-with-middle-button only scroll.
static void TurnPageAtScrollEdge(MainWindow* win, bool goPrev) {
    DWORD now = GetTickCount();
    if (now - win->edgePageTurnTick < 350) {
        return;
    }
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return;
    }
    bool turned = goPrev ? dm->GoToPrevPage(true) : dm->GoToNextPage();
    if (!turned) {
        return;
    }
    win->edgePageTurnTick = now;
    ReadAloudOnUserViewChanged(win);
}

static void OnVScroll(MainWindow* win, WPARAM wp) {
    ReportIf(!win->AsFixed());

    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_ALL;
    CanvasGetScrollInfo(win, SB_VERT, &si);

    USHORT msg = LOWORD(wp);
    auto* ctrl = win->ctrl;
    bool pageScrollbar =
        UsesPageScrollbar(ctrl->GetDisplayMode(), ctrl->GetZoomVirtual(), gGlobalPrefs->scrollbarInSinglePage);

    int lineHeight = DpiScale(win->hwndCanvas, 16);
    bool isFitPage = (kZoomFitPage == ctrl->GetZoomVirtual());
    if (!IsContinuous(ctrl->GetDisplayMode()) && isFitPage) {
        lineHeight = 1;
    }
    // logf("OnVscroll: msg=%s, min: %d, max: %d, nPage: %d, pos: %d, fit page: %d, lineHeight: %d,
    // singlePageWithScrollbar: %d\n", scrollMsgStr(msg), si.nMin,
    //      si.nMax, si.nPage, si.nPos, isFitPage ? 1 : 0, lineHeight, singlePageWithScrollbar);

    if (pageScrollbar) {
        // Fitted single-page / facing / book views navigate by page number.
        int targetPage = ctrl->CurrentPageNo();
        int step = IsSingle(ctrl->GetDisplayMode()) ? 1 : 2;

        switch (msg) {
            case SB_TOP:
                targetPage = 1;
                break;
            case SB_BOTTOM:
                targetPage = ctrl->PageCount();
                break;
            case SB_LINEUP:
                targetPage = std::max(1, targetPage - step);
                break;
            case SB_LINEDOWN:
                targetPage = std::min(ctrl->PageCount(), targetPage + step);
                break;
            case SB_HALF_PAGEUP:
                targetPage = std::max(1, targetPage - step);
                break;
            case SB_HALF_PAGEDOWN:
                targetPage = std::min(ctrl->PageCount(), targetPage + step);
                break;
            case SB_PAGEUP:
                targetPage = std::max(1, targetPage - step);
                break;
            case SB_PAGEDOWN:
                targetPage = std::min(ctrl->PageCount(), targetPage + step);
                break;
            case SB_THUMBTRACK:
            case SB_THUMBPOSITION:
                targetPage = si.nTrackPos + 1;
                break;
        }

        // Navigate to the target page
        if (targetPage != ctrl->CurrentPageNo()) {
            ctrl->GoToPage(targetPage, true);
        }
        if (DisplayModel* fixed = win->AsFixed()) {
            WindowCompareNoteUserScroll(fixed);
        }
        return;
    }

    // Original logic for other display modes

    int currPos = si.nPos;
    int halfPage = si.nPage / 2;
    switch (msg) {
        case SB_TOP:
            si.nPos = si.nMin;
            break;
        case SB_BOTTOM:
            si.nPos = si.nMax;

            break;
        case SB_LINEUP:
            si.nPos -= lineHeight;
            break;
        case SB_LINEDOWN:
            si.nPos += lineHeight;
            break;
        case SB_HALF_PAGEUP:
            si.nPos -= halfPage;
            break;
        case SB_HALF_PAGEDOWN:
            si.nPos += halfPage;
            break;
        case SB_PAGEUP:
            si.nPos -= si.nPage;
            break;
        case SB_PAGEDOWN:
            si.nPos += si.nPage;
            break;
        case SB_THUMBTRACK:
            si.nPos = si.nTrackPos;
            break;
    }
    // logf("OnVScroll: nPos: %d\n", si.nPos);

    // Clamp through the shared self-drawn scrollbar state.
    si.fMask = SIF_POS;
    CanvasSetScrollInfo(win, SB_VERT, &si, !ScrollbarsAreHidden());
    CanvasGetScrollInfo(win, SB_VERT, &si);

    // If the position has changed or we're dealing with a touchpad scroll event,
    // scroll the window and update it
    if (si.nPos != currPos || msg == SB_THUMBTRACK) {
        if (gGlobalPrefs->smoothScroll) {
            // this scroll belongs to the reader, even if a follow animation owned the timer
            win->readAloudScrollFromCode = false;
            win->scrollTargetY = si.nPos;
            SetTimer(win->hwndCanvas, kSmoothScrollTimerID, USER_TIMER_MINIMUM, nullptr);
        } else {
            win->AsFixed()->ScrollYTo(si.nPos);
            ReadAloudUserTookTheView(win);
            WindowCompareNoteUserScroll(win->AsFixed());
        }
    } else if (msg == SB_LINEUP || msg == SB_PAGEUP || msg == SB_HALF_PAGEUP || msg == SB_TOP) {
        TurnPageAtScrollEdge(win, true);
        WindowCompareNoteUserScroll(win->AsFixed());
    } else if (msg == SB_LINEDOWN || msg == SB_PAGEDOWN || msg == SB_HALF_PAGEDOWN || msg == SB_BOTTOM) {
        TurnPageAtScrollEdge(win, false);
        WindowCompareNoteUserScroll(win->AsFixed());
    }
}

static void OnHScroll(MainWindow* win, WPARAM wp) {
    ReportIf(!win->AsFixed());

    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_ALL;
    CanvasGetScrollInfo(win, SB_HORZ, &si);

    int currPos = si.nPos;
    USHORT msg = LOWORD(wp);
    switch (msg) {
        case SB_LEFT:
            si.nPos = si.nMin;
            break;
        case SB_RIGHT:
            si.nPos = si.nMax;
            break;
        case SB_LINELEFT:
            si.nPos -= DpiScale(win->hwndCanvas, 16);
            break;
        case SB_LINERIGHT:
            si.nPos += DpiScale(win->hwndCanvas, 16);
            break;
        case SB_PAGELEFT:
            si.nPos -= si.nPage;
            break;
        case SB_PAGERIGHT:
            si.nPos += si.nPage;
            break;
        case SB_THUMBTRACK:
            si.nPos = si.nTrackPos;
            break;
    }

    // Clamp through the shared self-drawn scrollbar state.
    si.fMask = SIF_POS;
    CanvasSetScrollInfo(win, SB_HORZ, &si, !ScrollbarsAreHidden());
    CanvasGetScrollInfo(win, SB_HORZ, &si);

    // If the position has changed or we're dealing with a touchpad scroll event,
    // scroll the window and update it
    if (si.nPos != currPos || msg == SB_THUMBTRACK) {
        win->AsFixed()->ScrollXTo(si.nPos);
        ReadAloudOnUserViewChanged(win);
    }
}

static void DrawMovePattern(MainWindow* win, Point pt, Size size) {
    HWND hwnd = win->hwndCanvas;
    HDC hdc = GetDC(hwnd);
    auto [x, y] = pt;
    auto [dx, dy] = size;
    x += win->annotationBeingMovedOffset.x;
    y += win->annotationBeingMovedOffset.y;
    SetBrushOrgEx(hdc, x, y, nullptr);
    HBRUSH hbrushOld = (HBRUSH)SelectObject(hdc, win->brMovePattern);
    PatBlt(hdc, x, y, dx, dy, PATINVERT);
    SelectObject(hdc, hbrushOld);
    ReleaseDC(hwnd, hdc);
}

static void BeginAnnotResizePreview(MainWindow* win, Annotation* annot);
static void ClearAnnotResizePreview(MainWindow* win);

// The black square is a PATINVERT on the window DC, so the next paint wipes
// it and it flickers. A captured bitmap follows the cursor instead. The
// square remains only when that capture fails.
static void DragAnnotationMove(MainWindow* win, int x, int y, Annotation* annot) {
    if (annot && !win->annotResizePreview && !win->annotMovePreviewFailed) {
        BeginAnnotResizePreview(win, annot);
        if (!win->annotResizePreview) {
            win->annotMovePreviewFailed = true;
        }
    }
    bool live = !annot || win->annotResizePreview;
    if (live) {
        win->annotMoveDest = Rect(x + win->annotationBeingMovedOffset.x, y + win->annotationBeingMovedOffset.y,
                                  win->annotationBeingMovedSize.dx, win->annotationBeingMovedSize.dy);
        win->annotMovePreview = true;
        SetCursorCached(IDC_SIZEALL);
        InvalidateRect(win->hwndCanvas, nullptr, FALSE);
        return;
    }
    Point cur{x, y};
    if (!win->annotMovePatternOn) {
        DrawMovePattern(win, cur, win->annotationBeingMovedSize);
        win->annotMovePatternOn = true;
        return;
    }
    DrawMovePattern(win, win->dragPrevPos, win->annotationBeingMovedSize);
    DrawMovePattern(win, cur, win->annotationBeingMovedSize);
}

static void StartMouseDrag(MainWindow* win, int x, int y, bool right = false) {
    SetCapture(win->hwndCanvas);
    win->mouseAction = MouseAction::Dragging;
    win->dragRightClick = right;
    win->dragPrevPos = Point(x, y);
    win->dragPanPageNo = 0;
    DisplayModel* dm = win->AsFixed();
    if (dm) {
        int pageNo = dm->GetPageNoByPoint(Point(x, y));
        if (!dm->ValidPageNo(pageNo)) {
            pageNo = dm->CurrentPageNo();
        }
        if (dm->ValidPageNo(pageNo)) {
            win->dragPanPageNo = pageNo;
        }
    }
    if (GetCursor()) {
        SetCursor(gCursorDrag);
    }
}

// Continuous view can scroll into the next page. A left or right drag stays
// on the page row where the drag started. Single-page view already stops at
// the page edge once MoveDocBy is told not to turn the page.
static void ClampDragPanDelta(MainWindow* win, int& dx, int& dy) {
    DisplayModel* dm = win->AsFixed();
    if (!dm || !dm->ValidPageNo(win->dragPanPageNo) || !IsContinuous(dm->GetDisplayMode())) {
        return;
    }
    PageInfo* start = dm->GetPageInfo(win->dragPanPageNo);
    if (!start || start->pos.dy <= 0) {
        return;
    }
    Rect row = start->pos;
    int rowTop = start->pos.y;
    int rowBot = start->pos.y + start->pos.dy;
    for (int i = 1; i <= dm->PageCount(); i++) {
        PageInfo* pi = dm->GetPageInfo(i);
        if (!pi || pi->pos.dy <= 0) {
            continue;
        }
        int top = pi->pos.y;
        int bot = pi->pos.y + pi->pos.dy;
        if (bot <= rowTop || top >= rowBot) {
            continue;
        }
        int x0 = std::min(row.x, pi->pos.x);
        int y0 = std::min(row.y, pi->pos.y);
        int x1 = std::max(row.x + row.dx, pi->pos.x + pi->pos.dx);
        int y1 = std::max(row.y + row.dy, pi->pos.y + pi->pos.dy);
        row = Rect(x0, y0, x1 - x0, y1 - y0);
    }

    Rect vp = dm->GetViewPort();
    auto clampAxis = [](int view, int viewSize, int rowStart, int rowSize, int delta) -> int {
        if (rowSize <= viewSize) {
            return 0;
        }
        int minOff = rowStart;
        int maxOff = rowStart + rowSize - viewSize;
        int next = limitValue(view + delta, minOff, maxOff);
        return next - view;
    };
    dx = clampAxis(vp.x, vp.dx, row.x, row.dx, dx);
    dy = clampAxis(vp.y, vp.dy, row.y, row.dy, dy);
}

static void PanDocumentByMouseDrag(MainWindow* win, int dx, int dy) {
    ClampDragPanDelta(win, dx, dy);
    if (dx == 0 && dy == 0) {
        return;
    }
    win->MoveDocBy(dx, dy, false);
}

// Dotted selection frame in canvas pixels. Empty if the page is not on screen.
static Rect AnnotationFrameOnScreen(MainWindow* win, Annotation* annot) {
    if (!win || !annot) {
        return Rect();
    }
    DisplayModel* dm = win->AsFixed();
    if (!dm || !dm->PageVisible(annot->pageNo)) {
        return Rect();
    }
    Rect rect = dm->CvtToScreen(annot->pageNo, GetRect(annot));
    if (win->annotMovePreview && win->annotResizePreviewAnnot == annot) {
        rect = win->annotMoveDest;
    }
    if (rect.IsEmpty()) {
        return Rect();
    }
    rect.Inflate(kAnnotFrameOutset, kAnnotFrameOutset);
    return rect;
}

static bool AnnotationFrameContains(MainWindow* win, Point pt, Annotation* annot) {
    Rect frame = AnnotationFrameOnScreen(win, annot);
    return !frame.IsEmpty() && frame.Contains(pt);
}

// Top-left of the white square drawn on this handle. `frame` is already inflated.
static Rect AnnotHandleRect(Rect frame, ResizeHandle handle) {
    int hs = kAnnotHandleSize;
    int hh = hs / 2;
    int x = frame.x - hh;
    int y = frame.y - hh;
    if (handle == ResizeHandle::Top || handle == ResizeHandle::Bottom) {
        x = frame.x + frame.dx / 2 - hh;
    }
    if (handle == ResizeHandle::TopRight || handle == ResizeHandle::Right || handle == ResizeHandle::BottomRight) {
        x = frame.x + frame.dx - hh;
    }
    if (handle == ResizeHandle::Left || handle == ResizeHandle::Right) {
        y = frame.y + frame.dy / 2 - hh;
    }
    if (handle == ResizeHandle::BottomLeft || handle == ResizeHandle::Bottom || handle == ResizeHandle::BottomRight) {
        y = frame.y + frame.dy - hh;
    }
    return Rect(x, y, hs, hs);
}

// Get the resize handle at the given point for the selected annotation
static ResizeHandle GetResizeHandleAt(MainWindow* win, Point pt, Annotation* annot) {
    Rect frame = AnnotationFrameOnScreen(win, annot);
    if (frame.IsEmpty()) {
        return ResizeHandle::None;
    }

    // The whole drawn square, plus a few pixels of padding. A hit band drawn
    // through the center leaves the corners of the square dead.
    ResizeHandle handles[] = {
        ResizeHandle::TopLeft, ResizeHandle::TopRight, ResizeHandle::BottomRight, ResizeHandle::BottomLeft,
        ResizeHandle::Top,     ResizeHandle::Right,    ResizeHandle::Bottom,      ResizeHandle::Left,
    };
    for (ResizeHandle handle : handles) {
        Rect hit = AnnotHandleRect(frame, handle);
        hit.Inflate(kResizeFrameSlop, kResizeFrameSlop);
        if (hit.Contains(pt)) {
            return handle;
        }
    }

    int frameLeft = frame.x;
    int frameRight = frame.x + frame.dx;
    int frameTop = frame.y;
    int frameBottom = frame.y + frame.dy;
    int slop = kResizeFrameSlop;

    bool nearLeft = pt.x >= frameLeft - slop && pt.x <= frameLeft + slop;
    bool nearRight = pt.x >= frameRight - slop && pt.x <= frameRight + slop;
    bool nearTop = pt.y >= frameTop - slop && pt.y <= frameTop + slop;
    bool nearBottom = pt.y >= frameBottom - slop && pt.y <= frameBottom + slop;
    bool betweenX = pt.x > frameLeft + slop && pt.x < frameRight - slop;
    bool betweenY = pt.y > frameTop + slop && pt.y < frameBottom - slop;

    // clang-format off
    // corners have priority over edges
    if (nearLeft  && nearTop)    return ResizeHandle::TopLeft;
    if (nearRight && nearTop)    return ResizeHandle::TopRight;
    if (nearRight && nearBottom) return ResizeHandle::BottomRight;
    if (nearLeft  && nearBottom) return ResizeHandle::BottomLeft;
    // edges
    if (betweenX  && nearTop)    return ResizeHandle::Top;
    if (nearRight && betweenY)   return ResizeHandle::Right;
    if (betweenX  && nearBottom) return ResizeHandle::Bottom;
    if (nearLeft  && betweenY)   return ResizeHandle::Left;
    // clang-format on

    return ResizeHandle::None;
}

static ResizeHandle GetEbookResizeHandleAt(MainWindow* win, Point pt, EbookAnnotation* annotation) {
    DisplayModel* dm = win->AsFixed();
    WindowTab* tab = win->CurrentTab();
    if (!dm || !tab || !annotation || !AnnotationCanBeResized(EbookAnnotationGetType(annotation))) {
        return ResizeHandle::None;
    }
    int pageNo = 0;
    RectF bounds;
    if (!EbookAnnotationGetPageBounds(tab, dm, annotation, &pageNo, &bounds)) {
        return ResizeHandle::None;
    }
    Rect rect = dm->CvtToScreen(pageNo, bounds);
    int hs = kResizeFrameSlop;
    bool nearLeft = pt.x >= rect.x - hs && pt.x <= rect.x + hs;
    bool nearRight = pt.x >= rect.BR().x - hs && pt.x <= rect.BR().x + hs;
    bool nearTop = pt.y >= rect.y - hs && pt.y <= rect.y + hs;
    bool nearBottom = pt.y >= rect.BR().y - hs && pt.y <= rect.BR().y + hs;
    bool betweenX = pt.x >= rect.x + hs && pt.x <= rect.BR().x - hs;
    bool betweenY = pt.y >= rect.y + hs && pt.y <= rect.BR().y - hs;
    if (nearLeft && nearTop) return ResizeHandle::TopLeft;
    if (nearRight && nearTop) return ResizeHandle::TopRight;
    if (nearRight && nearBottom) return ResizeHandle::BottomRight;
    if (nearLeft && nearBottom) return ResizeHandle::BottomLeft;
    if (betweenX && nearTop) return ResizeHandle::Top;
    if (nearRight && betweenY) return ResizeHandle::Right;
    if (betweenX && nearBottom) return ResizeHandle::Bottom;
    if (nearLeft && betweenY) return ResizeHandle::Left;
    return ResizeHandle::None;
}

// Get the appropriate cursor for a resize handle
static LPWSTR GetCursorForResizeHandle(ResizeHandle handle) {
    switch (handle) {
        case ResizeHandle::TopLeft:
        case ResizeHandle::BottomRight:
            return IDC_SIZENWSE;
        case ResizeHandle::TopRight:
        case ResizeHandle::BottomLeft:
            return IDC_SIZENESW;
        case ResizeHandle::Top:
        case ResizeHandle::Bottom:
            return IDC_SIZENS;
        case ResizeHandle::Left:
        case ResizeHandle::Right:
            return IDC_SIZEWE;
        default:
            return IDC_ARROW;
    }
}

// return true if this was annotation dragging
static bool StopDraggingAnnotation(MainWindow* win, int x, int y, bool aborted) {
    Annotation* annot = win->annotationBeingDragged;
    if (!annot) {
        return false;
    }
    bool live = win->annotResizePreview;
    if (win->annotMovePatternOn) {
        DrawMovePattern(win, win->dragPrevPos, win->annotationBeingMovedSize);
    }
    win->annotMovePatternOn = false;
    win->annotMovePreviewFailed = false;

    win->annotationBeingDragged = nullptr;
    if (aborted) {
        win->annotMovePreview = false;
        if (live) {
            ClearAnnotResizePreview(win);
            InvalidateRect(win->hwndCanvas, nullptr, FALSE);
        }
        return true;
    }

    DisplayModel* dm = win->AsFixed();
    x += win->annotationBeingMovedOffset.x;
    y += win->annotationBeingMovedOffset.y;
    if (live) {
        win->annotMoveDest = Rect(x, y, win->annotationBeingMovedSize.dx, win->annotationBeingMovedSize.dy);
    }
    Point pt{x, y};
    int pageNo = dm->GetPageNoByPoint(pt);
    // we can only move annotation within the same page
    if (pageNo == PageNo(annot)) {
        Rect rScreen{x, y, 1, 1};
        RectF r = dm->CvtFromScreen(rScreen, pageNo);
        RectF ar = GetRect(annot);
        r.dx = ar.dx;
        r.dy = ar.dy;
        // logf("prev rect: x=%.2f, y=%.2f, dx=%.2f, dy=%.2f\n", ar.x, ar.y, ar.dx, ar.dy);
        // logf(" new rect: x=%.2f, y=%.2f, dx=%.2f, dy=%.2f\n", r.x, r.y, r.dx, r.dy);
        SetRect(annot, r);
        if (live) {
            // Keep the captured shape until the moved page tile is on screen.
            win->annotResizeShapeRect = dm->CvtToScreen(pageNo, GetRect(annot));
            win->annotResizeFlight = true;
        }
        win->annotMovePreview = false;
        NotifyAnnotationsChanged(win->CurrentTab()->editAnnotsWindow);
        MainWindowRerenderAnnotationChange(win, annot->pageNo, IsPdfTextMarkupAnnotation(annot) ? annot : nullptr);
        ToolbarUpdateStateForWindow(win, true);
    } else {
        win->annotMovePreview = false;
        if (live) {
            ClearAnnotResizePreview(win);
            InvalidateRect(win->hwndCanvas, nullptr, FALSE);
        }
    }
    return true;
}

static bool StopDraggingEbookAnnotation(MainWindow* win, int x, int y, bool aborted) {
    EbookAnnotation* annotation = win->ebookAnnotationBeingDragged;
    if (!annotation || win->annotationBeingResized) {
        return false;
    }
    if (win->annotMovePatternOn) {
        DrawMovePattern(win, win->dragPrevPos, win->annotationBeingMovedSize);
    }
    win->annotMovePatternOn = false;
    win->annotMovePreviewFailed = false;
    win->annotMovePreview = false;
    win->ebookAnnotationBeingDragged = nullptr;
    if (aborted) {
        InvalidateRect(win->hwndCanvas, nullptr, FALSE);
        return true;
    }
    DisplayModel* dm = win->AsFixed();
    WindowTab* tab = win->CurrentTab();
    int pageNo = 0;
    RectF bounds;
    if (!EbookAnnotationGetPageBounds(tab, dm, annotation, &pageNo, &bounds)) {
        InvalidateRect(win->hwndCanvas, nullptr, FALSE);
        return true;
    }
    Point topLeft{x + win->annotationBeingMovedOffset.x, y + win->annotationBeingMovedOffset.y};
    if (dm->GetPageNoByPoint(topLeft) == pageNo) {
        // The preview is an integer shift of the original screen rect. Replacing
        // the origin with the absolute inverse of that pixel leaves the icon a
        // few pixels above the preview. Add the page delta of the same two
        // points, then correct any remaining pixel so the next paint matches.
        PointF from = dm->CvtFromScreen(win->annotMoveGrab, pageNo);
        PointF to = dm->CvtFromScreen(topLeft, pageNo);
        RectF moved = bounds;
        moved.x += to.x - from.x;
        moved.y += to.y - from.y;
        Rect landed = dm->CvtToScreen(pageNo, moved);
        if (landed.x != topLeft.x || landed.y != topLeft.y) {
            PointF landedPage = dm->CvtFromScreen(landed.TL(), pageNo);
            PointF wantPage = dm->CvtFromScreen(topLeft, pageNo);
            moved.x += wantPage.x - landedPage.x;
            moved.y += wantPage.y - landedPage.y;
        }
        EbookAnnotationSetPageBounds(tab, dm, annotation, pageNo, moved, true);
        RefreshAnnotationOverlay(win);
    } else {
        InvalidateRect(win->hwndCanvas, nullptr, FALSE);
    }
    return true;
}

static void StopMouseDrag(MainWindow* win, int x, int y, bool aborted) {
    if (GetCapture() != win->hwndCanvas) {
        return;
    }

    if (GetCursor()) {
        SetCursorCached(IDC_ARROW);
    }
    ReleaseCapture();
    // A right-button drag is only a document/context-menu gesture. It must
    // never leak into a subsequent EPUB annotation move, where it used to
    // make the next right click act as an unintended "drop".
    win->dragRightClick = false;

    if (StopDraggingEbookAnnotation(win, x, y, aborted) || StopDraggingAnnotation(win, x, y, aborted)) {
        win->dragPanPageNo = 0;
        return;
    }

    if (aborted) {
        win->dragPanPageNo = 0;
        return;
    }

    Size drag(x - win->dragPrevPos.x, y - win->dragPrevPos.y);
    PanDocumentByMouseDrag(win, drag.dx, -2 * drag.dy);
    win->dragPanPageNo = 0;
}

static bool StopEbookAnnotationResize(MainWindow* win, bool aborted);
static bool StopAnnotationResize(MainWindow* win, int x, int y, bool aborted);

void CancelDrag(MainWindow* win) {
    if (win->mouseAction == MouseAction::ImageRegion) {
        win->mouseAction = MouseAction::None;
        win->selectionRect = Rect();
        win->imageRegionPageNo = 0;
        win->imageRegionTab = nullptr;
        win->dragStartPending = false;
        ScheduleRepaint(win, 0);
    }
    if (win->mouseAction == MouseAction::CreatingAnnotation) {
        win->selectionRect = {};
        win->dragStartPending = false;
        // A polyline drag is only the next segment. Keep corners already placed.
        if (win->annotCreateToolCmd != CmdCreateAnnotPolyLine) {
            win->annotCreateInkPoints.Reset();
            win->annotCreatePolyPage = 0;
        }
        ScheduleRepaint(win, 0);
    }
    auto pt = win->dragPrevPos;
    auto [x, y] = pt;
    if (win->ebookAnnotationBeingDragged && win->annotationBeingResized) {
        StopEbookAnnotationResize(win, true);
    } else if (win->annotationBeingResized) {
        StopAnnotationResize(win, x, y, true);
    } else {
        StopMouseDrag(win, x, y, true);
    }
    win->mouseAction = MouseAction::None;
    win->dragPanPageNo = 0;
    win->linkOnLastButtonDown = nullptr;
    win->annotationBeingDragged = nullptr;
    win->ocrImageLinkSelection = false;
    win->ebookAnnotationDragPending = nullptr;
    win->annotationBeingResized = false;
    win->ocrRegionPending = false;
    win->imageRegionPending = false;
    win->imageRegionForAskAi = false;
    win->ocrRegionFromModifier = false;
    SetCursorCached(IDC_ARROW);
}

bool IsDragDistance(int x1, int x2, int y1, int y2) {
    int dx = abs(x1 - x2);
    int dragDx = GetSystemMetrics(SM_CXDRAG);
    if (dx > dragDx) {
        return true;
    }

    int dy = abs(y1 - y2);
    int dragDy = GetSystemMetrics(SM_CYDRAG);
    return dy > dragDy;
}

// Forward declaration
static RectF CalculateResizedRect(MainWindow* win, int x, int y);
static RectF CalculateResizedEbookRect(MainWindow* win, int x, int y);

static Point ConstrainAnnotationEnd(Point start, Point end, AnnotationType type) {
    if (!IsShiftPressed()) {
        return end;
    }
    int dx = end.x - start.x;
    int dy = end.y - start.y;
    if (type == AnnotationType::Line) {
        if (abs(dx) >= abs(dy)) {
            end.y = start.y;
        } else {
            end.x = start.x;
        }
    } else if (type == AnnotationType::Square || type == AnnotationType::Circle) {
        int side = std::max(abs(dx), abs(dy));
        end.x = start.x + (dx < 0 ? -side : side);
        end.y = start.y + (dy < 0 ? -side : side);
    }
    return end;
}

static RectF ConstrainAnnotationResize(RectF bounds, RectF orig, AnnotationType type, bool left, bool right, bool top,
                                       bool bottom) {
    if (!IsShiftPressed() || (type != AnnotationType::Square && type != AnnotationType::Circle)) {
        return bounds;
    }
    bool horizontal = left || right;
    bool vertical = top || bottom;
    float side = horizontal && vertical ? std::max(bounds.dx, bounds.dy) : horizontal ? bounds.dx : bounds.dy;
    bounds.x = left ? orig.x + orig.dx - side : right ? orig.x : orig.x + (orig.dx - side) / 2.f;
    bounds.y = top ? orig.y + orig.dy - side : bottom ? orig.y : orig.y + (orig.dy - side) / 2.f;
    bounds.dx = bounds.dy = side;
    return bounds;
}
static void StartEbookAnnotationDrag(MainWindow* win, EbookAnnotation* annotation, Point pt);

static void PumpAnnotationResizeRender(MainWindow* win);
static void ClearAnnotResizePreview(MainWindow* win);

static bool PolyLineToolActive(MainWindow* win) {
    return win && win->annotCreateToolCmd == CmdCreateAnnotPolyLine;
}

static void ClearPolyLineDraft(MainWindow* win) {
    if (!win) {
        return;
    }
    win->annotCreateInkPoints.Reset();
    win->annotCreatePolyPage = 0;
    win->annotCreatePolyIgnoreUp = false;
    win->annotCreatePolyRightClick = false;
}

static Point PolyLineAnchorScreen(MainWindow* win, DisplayModel* dm) {
    if (win->annotCreateInkPoints.len > 0 && dm && dm->ValidPageNo(win->annotCreatePolyPage)) {
        return dm->CvtToScreen(win->annotCreatePolyPage, win->annotCreateInkPoints.Last());
    }
    return win->annotCreateDragStart;
}

// Shift locks the new segment to the horizontal or vertical, same as a line.
static Point PolyLineEndScreen(MainWindow* win, DisplayModel* dm, Point cursor) {
    return ConstrainAnnotationEnd(PolyLineAnchorScreen(win, dm), cursor, AnnotationType::Line);
}

static bool PlaceIconTool(int cmdId);
EngineMupdf* AsEngineMupdf(EngineBase* engine);

static void OnMouseMove(MainWindow* win, int x, int y, WPARAM) {
    DisplayModel* dm = win->AsFixed();
    // ReportIf(!dm); // can happen if reload fails, we delete DisplayModel
    if (!dm) {
        return;
    }

    if (win->mouseAction != MouseAction::ImageRegion && HandwrittenSignatureOnMouseMove(win, x, y)) {
        return;
    }

    if (win->InPresentation()) {
        if (PM_BLACK_SCREEN == win->presentation || PM_WHITE_SCREEN == win->presentation) {
            // logf("OnMouseMove: hiding cursor because black screen or white screen\n");
            SetCursor((HCURSOR) nullptr);
            return;
        }

        bool showingCursor = (GetCursor() != nullptr);
        bool sameAsLastPos = win->dragPrevPos.Eq(x, y);
        // logf("OnMouseMove(): win->InPresentation() (%d, %d) showingCursor: %d, same as last pos: %d\n", x,
        // y,
        //     (int)showingCursor, (int)sameAsLastPos);
        if (!sameAsLastPos) {
            // shortly display the cursor if the mouse has moved and the cursor is hidden
            if (!showingCursor) {
                // logf("OnMouseMove: temporary showing cursor\n");
                if (win->mouseAction == MouseAction::None) {
                    SetCursorCached(IDC_ARROW);
                } else {
                    SendMessageW(win->hwndCanvas, WM_SETCURSOR, 0, 0);
                }
            }
            if (win->dragPrevPos.Eq(-2, -3)) {
                // hack: hide cursor immediately. see EnterFullScreen
                SetTimer(win->hwndCanvas, kHideCursorTimerID, 1, nullptr);
            } else {
                // logf("OnMouseMove: starting kHideCursorTimerID\n");
                SetTimer(win->hwndCanvas, kHideCursorTimerID, kHideCursorDelayInMs, nullptr);
            }
        }
    }

    Point pos{x, y};
    NotificationWnd* cursorPosNotif = GetNotificationForGroup(win->hwndCanvas, kNotifCursorPos);

    if (win->textDragPending) {
        if (!IsDragDistance(x, win->dragStart.x, y, win->dragStart.y)) {
            return;
        }
        // threshold met: initiate OLE drag-drop of selected text
        win->textDragPending = false;
        win->dragStartPending = false;
        if (GetCapture() == win->hwndCanvas) {
            ReleaseCapture();
        }
        StartTextDragDrop(win);
        return;
    }

    if (win->imageDragPending) {
        if (!IsDragDistance(x, win->dragStart.x, y, win->dragStart.y)) {
            return;
        }
        win->imageDragPending = false;
        win->dragStartPending = false;
        if (GetCapture() == win->hwndCanvas) {
            ReleaseCapture();
        }
        StartImageDragDrop(win);
        win->imageDragElement = nullptr;
        return;
    }

    if (win->ebookAnnotationDragPending) {
        if (!IsDragDistance(x, win->dragStart.x, y, win->dragStart.y)) {
            return;
        }
        // Ctrl+click only enters edit mode. A move before that must not drag.
        WindowTab* tab = win->CurrentTab();
        if (!tab || tab->selectedEbookAnnotation != win->ebookAnnotationDragPending) {
            return;
        }
        EbookAnnotation* annotation = win->ebookAnnotationDragPending;
        win->ebookAnnotationDragPending = nullptr;
        win->dragStartPending = false;
        StartEbookAnnotationDrag(win, annotation, win->dragStart);
        Point dragPoint{x, y};
        DragAnnotationMove(win, x, y, nullptr);
        win->mouseAction = MouseAction::Dragging;
        win->dragPrevPos = dragPoint;
        return;
    }

    if (win->dragStartPending) {
        if (!IsDragDistance(x, win->dragStart.x, y, win->dragStart.y)) {
            return;
        }
        win->dragStartPending = false;
        win->linkOnLastButtonDown = nullptr;
    }

    switch (win->mouseAction) {
        case MouseAction::None: {
            Annotation* annot = dm->GetAnnotationAtPos(pos, nullptr, false);
            Annotation* prev = win->annotationUnderCursor;
            if (annot != prev && !annot) {
                RemoveNotificationsForGroup(win->hwndCanvas, kNotifAnnotation);
            }
            win->annotationUnderCursor = annot;
            break;
        }

        case MouseAction::Scrolling: {
            win->annotationUnderCursor = nullptr;
            win->yScrollSpeed = (y - win->dragStart.y) / SMOOTHSCROLL_SLOW_DOWN_FACTOR;
            win->xScrollSpeed = (x - win->dragStart.x) / SMOOTHSCROLL_SLOW_DOWN_FACTOR;
            break;
        }
        case MouseAction::SelectingText:
            if (GetCursor()) {
                SetCursorCached(IDC_IBEAM);
            }
            [[fallthrough]];
        case MouseAction::Selecting: {
            win->annotationUnderCursor = nullptr;
            win->selectionRect.dx = x - win->selectionRect.x;
            win->selectionRect.dy = y - win->selectionRect.y;
            win->selectionMeasure = dm->CvtFromScreen(win->selectionRect).Size();
            OnSelectionEdgeAutoscroll(win, x, y);
            ScheduleRepaint(win, 0);
            break;
        }
        case MouseAction::CreatingAnnotation: {
            win->annotationUnderCursor = nullptr;
            if (win->annotCreateToolCmd == CmdCreateAnnotPolyLine) {
                Point end = PolyLineEndScreen(win, dm, {x, y});
                Point anchor = PolyLineAnchorScreen(win, dm);
                win->selectionRect = Rect(anchor.x, anchor.y, end.x - anchor.x, end.y - anchor.y);
                ScheduleRepaint(win, 0);
                break;
            }
            if (win->annotCreateToolCmd != CmdCreateAnnotInk) {
                Point end = ConstrainAnnotationEnd(win->annotCreateDragStart, {x, y},
                                                   CmdIdToAnnotationType(win->annotCreateToolCmd));
                win->selectionRect.dx = end.x - win->selectionRect.x;
                win->selectionRect.dy = end.y - win->selectionRect.y;
            }
            if (win->annotCreateToolCmd == CmdCreateAnnotInk) {
                int pageNo = dm->GetPageNoByPoint(win->annotCreateDragStart);
                if (dm->ValidPageNo(pageNo)) {
                    PointF pagePt = dm->CvtFromScreen({x, y}, pageNo);
                    if (win->annotCreateInkPoints.len == 0) {
                        PointF startPt = dm->CvtFromScreen(win->annotCreateDragStart, pageNo);
                        win->annotCreateInkPoints.Append(startPt);
                    }
                    win->annotCreateInkPoints.Append(pagePt);
                }
            }
            ScheduleRepaint(win, 0);
            break;
        }
        case MouseAction::ImageRegion:
            if (win->imageRegionTab != win->CurrentTab()) {
                CancelDrag(win);
                break;
            }
            [[fallthrough]];
        case MouseAction::OcrRegion: {
            win->annotationUnderCursor = nullptr;
            win->selectionRect.dx = x - win->selectionRect.x;
            win->selectionRect.dy = y - win->selectionRect.y;
            ScheduleRepaint(win, 0);
            break;
        }
        case MouseAction::Dragging: {
            EbookAnnotation* ebookAnnotation = win->ebookAnnotationBeingDragged;
            if (ebookAnnotation) {
                if (win->annotationBeingResized) {
                    win->dragPrevPos = pos;
                    SetCursorCached(GetCursorForResizeHandle((ResizeHandle)win->resizeHandle));
                    int pageNo = 0;
                    RectF ignored;
                    EbookAnnotationGetPageBounds(win->CurrentTab(), dm, ebookAnnotation, &pageNo, &ignored);
                    RectF bounds = CalculateResizedEbookRect(win, x, y);
                    EbookAnnotationSetPageBounds(win->CurrentTab(), dm, ebookAnnotation, pageNo, bounds, false);
                    // Do not RedrawAll: that erases every child, and a slow dark-mode
                    // page render leaves the blank frame on screen.
                    InvalidateRect(win->hwndCanvas, nullptr, FALSE);
                } else {
                    DragAnnotationMove(win, x, y, nullptr);
                }
                break;
            }
            Annotation* annot = win->annotationBeingDragged;
            if (annot) {
                if (win->annotationBeingResized) {
                    // During resize, calculate and apply new rectangle in real-time
                    win->dragPrevPos = pos;
                    // Keep the resize cursor active during resize
                    SetCursorCached(GetCursorForResizeHandle((ResizeHandle)win->resizeHandle));

                    // Calculate and apply the new rectangle based on current mouse position
                    RectF newRect = CalculateResizedRect(win, x, y);
                    if (win->annotResizePreview) {
                        // Resize the cached preview; update the PDF only on release.
                        annot->bounds = newRect;
                    } else {
                        SetRect(annot, newRect);
                    }
                    // Do not RedrawAll: that erases every child, and a slow dark-mode
                    // page render leaves the blank frame on screen.
                    InvalidateRect(win->hwndCanvas, nullptr, FALSE);
                    if (!win->annotResizePreview) {
                        win->annotResizeSerial++;
                        PumpAnnotationResizeRender(win);
                    }
                } else {
                    DragAnnotationMove(win, x, y, annot);
                }
            } else {
                PanDocumentByMouseDrag(win, win->dragPrevPos.x - x, win->dragPrevPos.y - y);
            }
            break;
        }
    }
    Point prevHover = win->dragPrevPos;
    win->dragPrevPos = pos;
    if (PlaceIconTool(win->annotCreateToolCmd) && win->mouseAction == MouseAction::None && prevHover != pos) {
        SetCursor((HCURSOR) nullptr);
        ScheduleRepaint(win, 0);
    }
    if (HandwrittenSignatureIsPlacing(win) && win->mouseAction == MouseAction::None) {
        SetCursor((HCURSOR) nullptr);
    }
    if (PolyLineToolActive(win) && win->annotCreateInkPoints.len > 0 &&
        win->mouseAction != MouseAction::CreatingAnnotation) {
        win->dragPrevPos = PolyLineEndScreen(win, dm, pos);
        ScheduleRepaint(win, 0);
    }

    // Remember a hover position only from cached glyphs. The explicit reading
    // command loads text later; its availability helper must not extract a
    // scanned page or an entire EPUB chapter on every mouse move.
    if (dm->IsOverText(pos)) {
        win->readAloudLastTextPt = pos;
        win->readAloudLastTextPtValid = true;
    }

    if (cursorPosNotif) {
        UpdateCursorPositionHelper(win, pos, cursorPosNotif);
    }
}

static void StartAnnotationDrag(MainWindow* win, Annotation* annot, Point& pt) {
    win->annotationBeingDragged = annot;
    DisplayModel* dm = win->AsFixed();
    CreateMovePatternLazy(win);
    RectF r = GetRect(annot);
    int pageNo = PageNo(annot);
    Rect rScreen = dm->CvtToScreen(pageNo, r);
    win->annotationBeingMovedSize = {rScreen.dx, rScreen.dy};
    int offsetX = rScreen.x - pt.x;
    int offsetY = rScreen.y - pt.y;
    win->annotationBeingMovedOffset = Point{offsetX, offsetY};
    win->annotMoveGrab = Point{rScreen.x, rScreen.y};
    win->annotMoveDest = rScreen;
    win->annotMovePreview = false;
    win->annotMovePatternOn = false;
    win->annotMovePreviewFailed = false;
}

static void StartEbookAnnotationDrag(MainWindow* win, EbookAnnotation* annotation, Point pt) {
    DisplayModel* dm = win->AsFixed();
    int pageNo = 0;
    RectF bounds;
    if (!EbookAnnotationGetPageBounds(win->CurrentTab(), dm, annotation, &pageNo, &bounds)) {
        return;
    }
    win->ebookAnnotationBeingDragged = annotation;
    // This path starts from the left button, but it bypasses StartMouseDrag().
    // Clear the flag left by a previous context-menu drag; otherwise the left
    // button-up is ignored and a following right click incorrectly drops it.
    win->dragRightClick = false;
    CreateMovePatternLazy(win);
    Rect screen = dm->CvtToScreen(pageNo, bounds);
    win->annotationBeingMovedSize = screen.Size();
    win->annotationBeingMovedOffset = {screen.x - pt.x, screen.y - pt.y};
    win->annotMoveGrab = Point{screen.x, screen.y};
    win->annotMoveDest = screen;
    win->annotMovePreview = false;
    win->annotMovePatternOn = false;
    win->annotMovePreviewFailed = false;
}

static RectF CalculateResizedEbookRect(MainWindow* win, int x, int y) {
    DisplayModel* dm = win->AsFixed();
    EbookAnnotation* annotation = win->ebookAnnotationBeingDragged;
    int pageNo = 0;
    RectF ignored;
    if (!EbookAnnotationGetPageBounds(win->CurrentTab(), dm, annotation, &pageNo, &ignored)) {
        return win->annotationOriginalRect;
    }
    RectF pagePt = dm->CvtFromScreen(Rect(x, y, 1, 1), pageNo);
    RectF startPage = dm->CvtFromScreen(Rect(win->dragStart.x, win->dragStart.y, 1, 1), pageNo);
    float deltaX = pagePt.x - startPage.x;
    float deltaY = pagePt.y - startPage.y;
    RectF orig = win->annotationOriginalRect;
    RectF bounds = orig;
    ResizeHandle handle = (ResizeHandle)win->resizeHandle;
    bool moveLeft =
        handle == ResizeHandle::TopLeft || handle == ResizeHandle::Left || handle == ResizeHandle::BottomLeft;
    bool moveRight =
        handle == ResizeHandle::TopRight || handle == ResizeHandle::Right || handle == ResizeHandle::BottomRight;
    bool moveTop = handle == ResizeHandle::TopLeft || handle == ResizeHandle::Top || handle == ResizeHandle::TopRight;
    bool moveBottom =
        handle == ResizeHandle::BottomLeft || handle == ResizeHandle::Bottom || handle == ResizeHandle::BottomRight;
    constexpr float minSize = 10.f;
    if (moveLeft) {
        bounds.x = orig.x + deltaX;
        bounds.dx = orig.dx - deltaX;
        if (bounds.dx < minSize) {
            bounds.x = orig.x + orig.dx - minSize;
            bounds.dx = minSize;
        }
    }
    if (moveRight) {
        bounds.dx = std::max(minSize, orig.dx + deltaX);
    }
    if (moveTop) {
        bounds.y = orig.y + deltaY;
        bounds.dy = orig.dy - deltaY;
        if (bounds.dy < minSize) {
            bounds.y = orig.y + orig.dy - minSize;
            bounds.dy = minSize;
        }
    }
    if (moveBottom) {
        bounds.dy = std::max(minSize, orig.dy + deltaY);
    }
    return ConstrainAnnotationResize(bounds, orig, EbookAnnotationGetType(annotation), moveLeft, moveRight, moveTop,
                                     moveBottom);
}

static void StartEbookAnnotationResize(MainWindow* win, EbookAnnotation* annotation, Point pt, ResizeHandle handle) {
    int pageNo = 0;
    RectF bounds;
    if (!EbookAnnotationGetPageBounds(win->CurrentTab(), win->AsFixed(), annotation, &pageNo, &bounds)) {
        return;
    }
    win->ebookAnnotationBeingDragged = annotation;
    win->dragRightClick = false;
    win->annotationBeingResized = true;
    win->resizeHandle = (int)handle;
    win->dragStart = pt;
    win->annotationOriginalRect = bounds;
    win->annotResizeSerial = 0;
    win->annotResizeSubmitted = 0;
    win->annotResizeFlight = false;
    SetCapture(win->hwndCanvas);
    win->mouseAction = MouseAction::Dragging;
    win->dragPrevPos = pt;
}

static bool StopEbookAnnotationResize(MainWindow* win, bool aborted) {
    EbookAnnotation* annotation = win->ebookAnnotationBeingDragged;
    if (!annotation || !win->annotationBeingResized) {
        return false;
    }
    int pageNo = 0;
    RectF bounds;
    EbookAnnotationGetPageBounds(win->CurrentTab(), win->AsFixed(), annotation, &pageNo, &bounds);
    win->annotationBeingResized = false;
    win->ebookAnnotationBeingDragged = nullptr;
    win->annotResizeFlight = false;
    win->annotResizeSubmitted = win->annotResizeSerial;
    if (GetCapture() == win->hwndCanvas) {
        ReleaseCapture();
    }
    if (aborted) {
        bounds = win->annotationOriginalRect;
    }
    EbookAnnotationSetPageBounds(win->CurrentTab(), win->AsFixed(), annotation, pageNo, bounds, !aborted);
    if (!aborted && EbookAnnotationGetType(annotation) == AnnotationType::FreeText) {
        RememberFreeTextPreset(nullptr, 0, bounds.dx, bounds.dy);
    }
    RefreshAnnotationOverlay(win);
    return true;
}

// Keep one page render in flight while a resize drag is moving. Aborting the
// render on every mouse move left the circle on the old tile until the button
// came up.
static void PumpAnnotationResizeRender(MainWindow* win) {
    if (!win->annotationBeingResized) {
        win->annotResizeFlight = false;
        return;
    }
    if (win->annotResizeFlight || win->annotResizeSubmitted == win->annotResizeSerial) {
        return;
    }
    int pageNo = 0;
    if (win->annotationBeingDragged) {
        pageNo = PageNo(win->annotationBeingDragged);
    } else if (win->ebookAnnotationBeingDragged) {
        RectF ignored;
        EbookAnnotationGetPageBounds(win->CurrentTab(), win->AsFixed(), win->ebookAnnotationBeingDragged, &pageNo,
                                     &ignored);
    }
    if (pageNo <= 0) {
        return;
    }
    win->annotResizeFlight = true;
    win->annotResizeSubmitted = win->annotResizeSerial;
    MainWindowRerenderAnnotationChange(win, pageNo, nullptr);
}

void ContinueAnnotationResizeRender(DisplayModel* dm, int pageNo) {
    if (!dm) {
        return;
    }
    for (MainWindow* win : gWindows) {
        WindowTab* tab = win->CurrentTab();
        if (!tab || tab->AsFixed() != dm || !win->annotResizeFlight) {
            continue;
        }
        if (win->annotResizePreview) {
            Annotation* annot = win->annotResizePreviewAnnot;
            if (annot && pageNo > 0 && PageNo(annot) != pageNo) {
                return;
            }
            win->annotResizeFlight = false;
            ClearAnnotResizePreview(win);
            return;
        }
        win->annotResizeFlight = false;
        PumpAnnotationResizeRender(win);
        return;
    }
}

// The edge follows the mouse delta. Snapping the line onto the cursor made a
// press on the corner of a handle jump, so only the center pixel felt usable.
static RectF CalculateResizedRect(MainWindow* win, int x, int y) {
    DisplayModel* dm = win->AsFixed();
    Annotation* annot = win->annotationBeingDragged;
    int pageNo = PageNo(annot);

    RectF orig = win->annotationOriginalRect;
    const float minSize = 10.0F;
    auto handle = (ResizeHandle)win->resizeHandle;

    bool moveLeft =
        handle == ResizeHandle::TopLeft || handle == ResizeHandle::Left || handle == ResizeHandle::BottomLeft;
    bool moveRight =
        handle == ResizeHandle::TopRight || handle == ResizeHandle::Right || handle == ResizeHandle::BottomRight;
    bool moveTop = handle == ResizeHandle::TopLeft || handle == ResizeHandle::Top || handle == ResizeHandle::TopRight;
    bool moveBottom =
        handle == ResizeHandle::BottomLeft || handle == ResizeHandle::Bottom || handle == ResizeHandle::BottomRight;

    Rect s = dm->CvtToScreen(pageNo, orig);
    int dx = x - win->dragStart.x;
    int dy = y - win->dragStart.y;
    int right = s.x + s.dx;
    int bottom = s.y + s.dy;
    const int minPx = 8;
    if (moveLeft) {
        int edge = s.x + dx;
        if (edge > right - minPx) {
            edge = right - minPx;
        }
        s.dx = right - edge;
        s.x = edge;
    }
    if (moveRight) {
        int edge = right + dx;
        if (edge < s.x + minPx) {
            edge = s.x + minPx;
        }
        s.dx = edge - s.x;
    }
    if (moveTop) {
        int edge = s.y + dy;
        if (edge > bottom - minPx) {
            edge = bottom - minPx;
        }
        s.dy = bottom - edge;
        s.y = edge;
    }
    if (moveBottom) {
        int edge = bottom + dy;
        if (edge < s.y + minPx) {
            edge = s.y + minPx;
        }
        s.dy = edge - s.y;
    }
    RectF r = dm->CvtFromScreen(s, pageNo);
    if (r.dx < minSize) {
        if (moveLeft) {
            r.x = orig.x + orig.dx - minSize;
        }
        r.dx = minSize;
    }
    if (r.dy < minSize) {
        if (moveTop) {
            r.y = orig.y + orig.dy - minSize;
        }
        r.dy = minSize;
    }

    r = ConstrainAnnotationResize(r, orig, annot->type, moveLeft, moveRight, moveTop, moveBottom);

    // A handwritten signature stays in proportion. Stretching one side alone
    // turns the writing into a smear, so the other side follows.
    if (AnnotationContentsEqual(annot, "Signature") && orig.dx > 1.f && orig.dy > 1.f && r.dx > 1.f && r.dy > 1.f) {
        float aspect = orig.dy / orig.dx;
        if (moveLeft || moveRight) {
            float newH = r.dx * aspect;
            if (newH < minSize) {
                newH = minSize;
                r.dx = newH / aspect;
            }
            if (moveTop) {
                r.y = orig.y + orig.dy - newH;
            } else {
                r.y = orig.y;
            }
            r.dy = newH;
        } else if (moveTop || moveBottom) {
            float newW = r.dy / aspect;
            if (newW < minSize) {
                newW = minSize;
                r.dy = newW * aspect;
            }
            if (moveLeft) {
                r.x = orig.x + orig.dx - newW;
            } else {
                r.x = orig.x;
            }
            r.dx = newW;
        }
    }

    return r;
}

static HBITMAP CreateTopDownDib(int w, int h, void** bitsOut) {
    if (bitsOut) {
        *bitsOut = nullptr;
    }
    if (w <= 0 || h <= 0) {
        return nullptr;
    }
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hb = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitsOut) {
        *bitsOut = bits;
    }
    if (!hb || !bits) {
        if (hb) {
            DeleteObject(hb);
        }
        return nullptr;
    }
    return hb;
}

static bool DibViewOf(HBITMAP hb, u8** bits, int* w, int* h, int* stride) {
    BITMAP bm{};
    if (!hb || !GetObject(hb, sizeof(bm), &bm) || !bm.bmBits || bm.bmBitsPixel != 32 || bm.bmWidth <= 0 ||
        bm.bmHeight == 0) {
        return false;
    }
    *bits = (u8*)bm.bmBits;
    *w = bm.bmWidth;
    *h = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight;
    *stride = bm.bmWidthBytes;
    return *h > 0 && *stride >= *w * 4;
}

// Pixels on the selection frame (and its handles) are not page content.
// The grab includes that frame; if they stay, the old box is stamped back
// on every drag paint.
static void MarkFrameBand(u8* mask, int sw, int sh, int x, int y, int dx, int dy, int pad) {
    int x0 = x - pad;
    int y0 = y - pad;
    int x1 = x + dx + pad;
    int y1 = y + dy + pad;
    for (int py = y0; py <= y1; py++) {
        if (py < 0 || py >= sh) {
            continue;
        }
        for (int px = x0; px <= x1; px++) {
            if (px < 0 || px >= sw) {
                continue;
            }
            bool nearV = (px >= x - pad && px <= x + pad) || (px >= x + dx - pad && px <= x + dx + pad);
            bool nearH = (py >= y - pad && py <= y + pad) || (py >= y + dy - pad && py <= y + dy + pad);
            bool inSpanX = px >= x - pad && px <= x + dx + pad;
            bool inSpanY = py >= y - pad && py <= y + dy + pad;
            if ((nearV && inSpanY) || (nearH && inSpanX)) {
                mask[(ptrdiff_t)py * sw + px] = 1;
            }
        }
    }
}

// grabInset is how far the bitmap extends past the annotation rect.
// Pixels the annotation or the selection frame cover are replaced with a
// render of the page without that annotation. Neighbor-fill smears the glyphs.
// coverAnnotRect also replaces the whole icon box. A stroked mark has no opaque
// plate, so a mask of only the stroke leaves the original mark in place.
static HBITMAP ComposeAnnotDragBackground(HBITMAP screen, HBITMAP annot, HBITMAP clean, int grabInset,
                                          bool coverAnnotRect) {
    u8* sb = nullptr;
    u8* ab = nullptr;
    u8* cb = nullptr;
    int sw = 0, sh = 0, ss = 0, aw = 0, ah = 0, as_ = 0, cw = 0, ch = 0, cs = 0;
    if (!DibViewOf(screen, &sb, &sw, &sh, &ss) || !DibViewOf(annot, &ab, &aw, &ah, &as_) ||
        !DibViewOf(clean, &cb, &cw, &ch, &cs)) {
        return nullptr;
    }
    void* bits = nullptr;
    HBITMAP out = CreateTopDownDib(sw, sh, &bits);
    if (!out || !bits) {
        return nullptr;
    }
    int ox = (sw - aw) / 2;
    int oy = (sh - ah) / 2;
    int n = sw * sh;
    u8* hit = AllocArray<u8>((size_t)n);
    u8* wide = AllocArray<u8>((size_t)n);
    if (!hit || !wide) {
        free(hit);
        free(wide);
        DeleteObject(out);
        return nullptr;
    }
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            int ax = x - ox;
            int ay = y - oy;
            int alpha = 0;
            if (ax >= 0 && ay >= 0 && ax < aw && ay < ah) {
                alpha = ab[(ptrdiff_t)ay * as_ + ax * 4 + 3];
            }
            if (alpha > 0) {
                hit[(ptrdiff_t)y * sw + x] = 1;
            }
        }
    }
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            if (!hit[(ptrdiff_t)y * sw + x]) {
                continue;
            }
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx;
                    int ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= sw || ny >= sh) {
                        continue;
                    }
                    wide[(ptrdiff_t)ny * sw + nx] = 1;
                }
            }
        }
    }
    if (grabInset > 0) {
        int frameX = grabInset - kAnnotFrameOutset;
        int frameY = grabInset - kAnnotFrameOutset;
        int frameW = sw - 2 * grabInset + 2 * kAnnotFrameOutset;
        int frameH = sh - 2 * grabInset + 2 * kAnnotFrameOutset;
        // Pen is 2px and handles are 6px, centered on the frame line.
        MarkFrameBand(wide, sw, sh, frameX, frameY, frameW, frameH, 4);
        if (coverAnnotRect) {
            int x0 = grabInset - 3;
            int y0 = grabInset - 3;
            int x1 = sw - grabInset + 3;
            int y1 = sh - grabInset + 3;
            if (x0 < 0) {
                x0 = 0;
            }
            if (y0 < 0) {
                y0 = 0;
            }
            if (x1 > sw) {
                x1 = sw;
            }
            if (y1 > sh) {
                y1 = sh;
            }
            for (int py = y0; py < y1; py++) {
                for (int px = x0; px < x1; px++) {
                    wide[(ptrdiff_t)py * sw + px] = 1;
                }
            }
        }
    }
    u8* dst = (u8*)bits;
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            int i = y * sw + x;
            u8* d = dst + (ptrdiff_t)i * 4;
            u8* s = sb + (ptrdiff_t)y * ss + x * 4;
            if (wide[i]) {
                int sx = cw == sw ? x : (x * cw) / sw;
                int sy = ch == sh ? y : (y * ch) / sh;
                if (sx >= cw) {
                    sx = cw - 1;
                }
                if (sy >= ch) {
                    sy = ch - 1;
                }
                s = cb + (ptrdiff_t)sy * cs + sx * 4;
            }
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
            d[3] = 255;
        }
    }
    free(hit);
    free(wide);
    return out;
}

static HBITMAP CaptureCanvasDib(HWND hwnd, Rect rc) {
    if (!hwnd || rc.dx <= 0 || rc.dy <= 0 || rc.dx > 8000 || rc.dy > 8000) {
        return nullptr;
    }
    void* bits = nullptr;
    HBITMAP hb = CreateTopDownDib(rc.dx, rc.dy, &bits);
    if (!hb) {
        return nullptr;
    }
    HDC wnd = GetDC(hwnd);
    HDC mem = wnd ? CreateCompatibleDC(wnd) : nullptr;
    if (!wnd || !mem) {
        if (wnd) {
            ReleaseDC(hwnd, wnd);
        }
        if (mem) {
            DeleteDC(mem);
        }
        DeleteObject(hb);
        return nullptr;
    }
    HGDIOBJ old = SelectObject(mem, hb);
    BitBlt(mem, 0, 0, rc.dx, rc.dy, wnd, rc.x, rc.y, SRCCOPY);
    SelectObject(mem, old);
    DeleteDC(mem);
    ReleaseDC(hwnd, wnd);
    return hb;
}

static void ClearAnnotResizePreview(MainWindow* win) {
    if (!win) {
        return;
    }
    if (win->annotResizeBg) {
        DeleteObject(win->annotResizeBg);
        win->annotResizeBg = nullptr;
    }
    if (win->annotResizeShape) {
        DeleteObject(win->annotResizeShape);
        win->annotResizeShape = nullptr;
    }
    win->annotResizeBgRect = Rect();
    win->annotResizeShapeRect = Rect();
    win->annotResizePreview = false;
    win->annotResizePreviewAnnot = nullptr;
    win->annotMovePreview = false;
}

void ClearPdfAnnotationInteraction(WindowTab* tab) {
    MainWindow* win = tab->win;
    if (win->CurrentTab() == tab) {
        if (win->mouseAction == MouseAction::CreatingAnnotation || win->annotationBeingDragged) {
            CancelDrag(win);
            win->dragStartPending = false;
            win->selectionRect = {};
            win->annotCreateInkPoints.Reset();
        }
        ClearAnnotResizePreview(win);
        win->annotResizeFlight = false;
        win->annotationUnderCursor = nullptr;
    }
    if (tab->selectedAnnotation) {
        SetSelectedAnnotation(tab, nullptr, false, EditAnnotFocus::Default, true);
    }
    if (win->CurrentTab() == tab) {
        ScheduleRepaint(win, 0);
    }
}

static void BeginAnnotResizePreview(MainWindow* win, Annotation* annot) {
    ClearAnnotResizePreview(win);
    DisplayModel* dm = win ? win->AsFixed() : nullptr;
    if (!dm || !annot) {
        return;
    }
    int pageNo = PageNo(annot);
    Rect screen = dm->CvtToScreen(pageNo, GetRect(annot));
    if (screen.IsEmpty()) {
        return;
    }
    Rect grab = screen;
    // Past the selection frame, so the page outside that frame is still in the grab.
    grab.Inflate(10, 10);
    HBITMAP shot = CaptureCanvasDib(win->hwndCanvas, grab);
    if (!shot) {
        return;
    }
    HBITMAP shape = RenderAnnotationPreviewBitmap(annot, dm->GetZoomSafe(pageNo), dm->GetRotation());
    if (!shape) {
        DeleteObject(shot);
        return;
    }
    if (gRenderCache) {
        gRenderCache->CancelRendering(dm);
    }
    RectF pageRect = dm->CvtFromScreen(grab, pageNo);
    HBITMAP clean = RenderPagePatchHidingAnnotation(annot, dm->GetZoomSafe(pageNo), dm->GetRotation(), pageRect);
    if (clean && win->ctrl) {
        DisplayFilterParams filter = GetDisplayFilterForController(win->ctrl);
        if (filter.IsActive()) {
            BITMAP bm{};
            if (GetObject(clean, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight != 0) {
                int fw = bm.bmWidth;
                int fh = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight;
                void* fbits = nullptr;
                HBITMAP filtered = CreateTopDownDib(fw, fh, &fbits);
                HDC srcDc = filtered ? CreateCompatibleDC(nullptr) : nullptr;
                HDC dstDc = filtered ? CreateCompatibleDC(nullptr) : nullptr;
                if (filtered && srcDc && dstDc) {
                    HGDIOBJ oldSrc = SelectObject(srcDc, clean);
                    HGDIOBJ oldDst = SelectObject(dstDc, filtered);
                    bool ok = BlitWithDisplayFilter(dstDc, 0, 0, fw, fh, srcDc, 0, 0, fw, fh, filter);
                    SelectObject(srcDc, oldSrc);
                    SelectObject(dstDc, oldDst);
                    if (ok) {
                        DeleteObject(clean);
                        clean = filtered;
                        filtered = nullptr;
                    }
                }
                if (filtered) {
                    DeleteObject(filtered);
                }
                if (srcDc) {
                    DeleteDC(srcDc);
                }
                if (dstDc) {
                    DeleteDC(dstDc);
                }
            }
        }
    }
    bool coverIcon = annot->type == AnnotationType::Text || annot->type == AnnotationType::Caret;
    HBITMAP bg = clean ? ComposeAnnotDragBackground(shot, shape, clean, 10, coverIcon) : nullptr;
    DeleteObject(shot);
    if (clean) {
        DeleteObject(clean);
    }
    if (!bg) {
        DeleteObject(shape);
        return;
    }
    win->annotResizeBg = bg;
    win->annotResizeBgRect = grab;
    win->annotResizeShape = shape;
    win->annotResizeShapeRect = screen;
    win->annotResizePreview = true;
    win->annotResizePreviewAnnot = annot;
    RemovePdfMarkupOverlayAnnot(win->CurrentTab(), annot);
    if (gRenderCache) {
        gRenderCache->CancelRendering(dm);
    }
}

static void PaintAnnotationResizePreview(MainWindow* win, HDC hdc, DisplayModel* dm) {
    if (!win || !win->annotResizePreview || !win->annotResizePreviewAnnot || !dm) {
        return;
    }
    Annotation* annot = win->annotResizePreviewAnnot;
    if (win->annotResizeBg && !win->annotResizeBgRect.IsEmpty()) {
        HDC mem = CreateCompatibleDC(hdc);
        if (mem) {
            HGDIOBJ old = SelectObject(mem, win->annotResizeBg);
            Rect r = win->annotResizeBgRect;
            BitBlt(hdc, r.x, r.y, r.dx, r.dy, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteDC(mem);
        }
    }
    int pageNo = PageNo(annot);
    if (!dm->PageVisible(pageNo)) {
        return;
    }
    Rect screen = win->annotMovePreview ? win->annotMoveDest : dm->CvtToScreen(pageNo, GetRect(annot));
    if (screen.IsEmpty()) {
        return;
    }
    // Reuse the mouse-down bitmap for shapes, including ink and stamps. Generating
    // a new appearance and rasterizing it in each paint blocks mouse processing.
    if (!win->annotMovePreview && annot->type == AnnotationType::FreeText && dm->GetRotation() == 0) {
        PaintPdfFreeTextResizePreview(hdc, dm, annot);
        return;
    }
    if (!win->annotResizeShape) {
        HBITMAP fresh = RenderAnnotationPreviewBitmap(annot, dm->GetZoomSafe(pageNo), dm->GetRotation());
        if (fresh) {
            if (win->annotResizeShape) {
                DeleteObject(win->annotResizeShape);
            }
            win->annotResizeShape = fresh;
            win->annotResizeShapeRect = screen;
        }
    }
    if (!win->annotResizeShape) {
        return;
    }
    BITMAP bm{};
    if (!GetObject(win->annotResizeShape, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) {
        return;
    }
    HDC mem = CreateCompatibleDC(hdc);
    if (!mem) {
        return;
    }
    HGDIOBJ old = SelectObject(mem, win->annotResizeShape);
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    int width = bm.bmWidth;
    int height = bm.bmHeight;
    if (!win->annotMovePreview && !win->annotResizeShapeRect.IsEmpty()) {
        width = std::max(1, MulDiv(width, screen.dx, win->annotResizeShapeRect.dx));
        height = std::max(1, MulDiv(height, screen.dy, win->annotResizeShapeRect.dy));
    }
    int x = screen.x + (screen.dx - width) / 2;
    int y = screen.y + (screen.dy - height) / 2;
    AlphaBlend(hdc, x, y, width, height, mem, 0, 0, bm.bmWidth, bm.bmHeight, bf);
    SelectObject(mem, old);
    DeleteDC(mem);
}

static void StartAnnotationResize(MainWindow* win, Annotation* annot, Point& pt, ResizeHandle handle) {
    win->annotationBeingDragged = annot;
    win->annotationBeingResized = true;
    win->resizeHandle = (int)handle;
    win->dragStart = pt;
    win->dragStartPending = false;
    RectF r = GetRect(annot);
    win->annotationOriginalRect = r;
    win->annotResizeSerial = 0;
    win->annotResizeSubmitted = 0;
    win->annotResizeFlight = false;
    BeginAnnotResizePreview(win, annot);
    SetCapture(win->hwndCanvas);
    win->mouseAction = MouseAction::Dragging;
    win->dragPrevPos = pt;
}

static bool StopAnnotationResize(MainWindow* win, int x, int y, bool aborted) {
    if (!win->annotationBeingResized) {
        return false;
    }

    Annotation* annot = win->annotationBeingDragged;
    bool preview = win->annotResizePreview;
    if (annot && preview && !aborted) {
        annot->bounds = CalculateResizedRect(win, x, y);
    }
    win->annotationBeingResized = false;
    win->annotationBeingDragged = nullptr;
    win->annotResizeFlight = false;
    win->annotResizeSubmitted = win->annotResizeSerial;

    // Release mouse capture and reset cursor
    if (GetCapture() == win->hwndCanvas) {
        ReleaseCapture();
    }
    SetCursorCached(IDC_ARROW);

    if (aborted || !annot) {
        if (annot && preview) {
            annot->bounds = win->annotationOriginalRect;
        }
        ClearAnnotResizePreview(win);
        if (annot && preview) {
            MainWindowRerenderAnnotationChange(win, annot->pageNo, nullptr);
        }
        return true;
    }

    // Line endpoints and ink points still refer to the original rectangle.
    // Restore it before SetRect maps them into the final preview rectangle.
    if (preview) {
        RectF finalRect = GetRect(annot);
        annot->bounds = win->annotationOriginalRect;
        SetRect(annot, finalRect);
    }
    if (annot->type == AnnotationType::FreeText) {
        RectF r = GetRect(annot);
        RememberFreeTextPreset(nullptr, 0, r.dx, r.dy);
    }
    NotifyAnnotationsChanged(win->CurrentTab()->editAnnotsWindow);
    if (preview) {
        win->annotResizeFlight = true;
    }
    MainWindowRerenderAnnotationChange(win, annot->pageNo, IsPdfTextMarkupAnnotation(annot) ? annot : nullptr);
    ToolbarUpdateStateForWindow(win, true);

    return true;
}

static Rect NormalizeScreenRect(Point a, Point b) {
    int x0 = std::min(a.x, b.x);
    int y0 = std::min(a.y, b.y);
    int x1 = std::max(a.x, b.x);
    int y1 = std::max(a.y, b.y);
    return Rect(x0, y0, x1 - x0, y1 - y0);
}

// The rubber-band is a fixed screen stroke. The saved annotation is in PDF
// points, so the same 1pt default becomes a thicker line once the page is
// zoomed. Store the width that lands at this screen thickness.
static float PreviewStrokePoints(DisplayModel* dm, int pageNo) {
    float zoom = dm ? dm->GetZoomReal(pageNo) : 1.f;
    return NewStrokeWidthPoints(zoom);
}

static float PreviewShapeStrokePx(MainWindow* win, DisplayModel* dm, bool ebook, AnnotationType type,
                                  AnnotationType styleType) {
    if (ebook) {
        int border = EbookAnnotationCreationBorderWidth(styleType);
        int pixels = DpiScale(win->hwndFrame, 2 * border);
        if (type == AnnotationType::Line || type == AnnotationType::Ink || type == AnnotationType::PolyLine) {
            pixels = std::max(1, pixels);
        }
        return (float)pixels;
    }
    int pageNo = dm ? dm->GetPageNoByPoint(win->annotCreateDragStart) : 0;
    float zoom = dm && dm->ValidPageNo(pageNo) ? dm->GetZoomReal(pageNo) : 1.f;
    if (zoom < 0.05f) {
        zoom = 1.f;
    }
    AnnotDrawStyle style;
    float points = FindAnnotDrawStyle(styleType, &style) && (style.flags & kDrawStyleBorder)
                       ? style.border
                       : NewStrokeWidthPoints(zoom);
    return points > 0 ? points * zoom : 1.f;
}

static bool PlaceIconTool(int cmdId) {
    return cmdId == CmdCreateAnnotText || cmdId == CmdCreateAnnotStamp;
}

static void PlaceIconName(int cmdId, char* out, int outLen) {
    AnnotationType type = CmdIdToAnnotationType(cmdId);
    AnnotDrawStyle style;
    if (FindAnnotDrawStyle(type, &style) && (style.flags & kDrawStyleIcon) && style.icon[0]) {
        str::BufSet(out, outLen, style.icon);
        return;
    }
    if (type == AnnotationType::Stamp) {
        str::BufSet(out, outLen, DefaultStampIconName());
        return;
    }
    char* name = str::DupTemp(gGlobalPrefs->annotations.textIconType);
    str::RemoveCharsInPlace(name, " ");
    int idx = seqstrings::StrToIdxIS(gAnnotationTextIcons, name);
    const char* icon = idx < 0 ? "Comment" : seqstrings::IdxToStr(gAnnotationTextIcons, idx);
    str::BufSet(out, outLen, icon);
}

static COLORREF PlaceIconColor(int cmdId) {
    AnnotationType type = CmdIdToAnnotationType(cmdId);
    if (type == AnnotationType::Text) {
        COLORREF plate = 0;
        if (!TextNotePlateColor(type, &plate)) {
            return kColorUnset;
        }
        return plate;
    }
    AnnotDrawStyle style;
    if (FindAnnotDrawStyle(type, &style) && (style.flags & kDrawStyleColor)) {
        return style.color;
    }
    return FactoryAnnotationColor(type);
}

static bool PlaceIconScreenRect(DisplayModel* dm, Point cursor, AnnotationType type, Rect& screen) {
    int pageNo = dm->GetPageNoByPoint(cursor);
    if (!dm->ValidPageNo(pageNo)) {
        return false;
    }
    SizeF page =
        type == AnnotationType::Stamp ? GetDefaultStampSize() : SizeF{kAnnotTextIconSidePt, kAnnotTextIconSidePt};
    PointF center = dm->CvtFromScreen(cursor, pageNo);
    Point sa = dm->CvtToScreen(pageNo, PointF{center.x - page.dx / 2.f, center.y - page.dy / 2.f});
    Point sb = dm->CvtToScreen(pageNo, PointF{center.x + page.dx / 2.f, center.y + page.dy / 2.f});
    screen = NormalizeScreenRect(sa, sb);
    return screen.dx >= 2 && screen.dy >= 2;
}

struct PlaceIconBmp {
    HBITMAP bmp = nullptr;
    int w = 0;
    int h = 0;
    int cmd = 0;
    int pageNo = 0;
    COLORREF color = 0;
    float zoom = 0;
    char icon[40] = {};
};

static PlaceIconBmp gPlaceIconBmp;

static void ClearPlaceIconBmp() {
    if (gPlaceIconBmp.bmp) {
        DeleteObject(gPlaceIconBmp.bmp);
    }
    gPlaceIconBmp = {};
}

// The mark itself follows the pointer. A click drops that same icon.
static void PaintPlaceIconHover(MainWindow* win, DisplayModel* dm, HDC hdc) {
    if (!win || !dm || !PlaceIconTool(win->annotCreateToolCmd) || win->mouseAction != MouseAction::None) {
        ClearPlaceIconBmp();
        return;
    }
    AnnotationType type = CmdIdToAnnotationType(win->annotCreateToolCmd);
    Rect screen;
    if (!PlaceIconScreenRect(dm, win->dragPrevPos, type, screen)) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    COLORREF color = PlaceIconColor(win->annotCreateToolCmd);
    char icon[40];
    PlaceIconName(win->annotCreateToolCmd, icon, dimof(icon));
    if (tab && EbookAnnotationsSupported(tab)) {
        PaintEbookPlaceIcon(tab, hdc, screen, type, color, icon);
        return;
    }
    EngineMupdf* engine = dm->GetEngine() ? AsEngineMupdf(dm->GetEngine()) : nullptr;
    int pageNo = dm->GetPageNoByPoint(win->dragPrevPos);
    float zoom = dm->ValidPageNo(pageNo) ? dm->GetZoomReal(pageNo) : 1.f;
    bool same = gPlaceIconBmp.bmp && gPlaceIconBmp.cmd == win->annotCreateToolCmd && gPlaceIconBmp.pageNo == pageNo &&
                gPlaceIconBmp.color == color && fabsf(gPlaceIconBmp.zoom - zoom) < 0.01f &&
                str::Eq(gPlaceIconBmp.icon, icon);
    if (!same) {
        ClearPlaceIconBmp();
        if (engine) {
            gPlaceIconBmp.bmp = RenderPlaceIconBitmap(engine, pageNo, type, icon, color, zoom);
        }
        if (!gPlaceIconBmp.bmp) {
            return;
        }
        BITMAP bm{};
        if (!GetObject(gPlaceIconBmp.bmp, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight == 0) {
            ClearPlaceIconBmp();
            return;
        }
        gPlaceIconBmp.w = bm.bmWidth;
        gPlaceIconBmp.h = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight;
        gPlaceIconBmp.cmd = win->annotCreateToolCmd;
        gPlaceIconBmp.pageNo = pageNo;
        gPlaceIconBmp.color = color;
        gPlaceIconBmp.zoom = zoom;
        str::BufSet(gPlaceIconBmp.icon, dimof(gPlaceIconBmp.icon), icon);
    }
    HDC mem = CreateCompatibleDC(hdc);
    if (!mem) {
        return;
    }
    HGDIOBJ old = SelectObject(mem, gPlaceIconBmp.bmp);
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    GdiAlphaBlend(hdc, screen.x, screen.y, screen.dx, screen.dy, mem, 0, 0, gPlaceIconBmp.w, gPlaceIconBmp.h, blend);
    SelectObject(mem, old);
    DeleteDC(mem);
}

static void PaintAnnotCreatePreview(MainWindow* win, DisplayModel* dm, HDC hdc) {
    bool ocrDrag = win->mouseAction == MouseAction::OcrRegion || win->mouseAction == MouseAction::ImageRegion;
    bool polyDraft = win->annotCreateToolCmd == CmdCreateAnnotPolyLine &&
                     (win->mouseAction == MouseAction::CreatingAnnotation || win->annotCreateInkPoints.len > 0);
    if (win->mouseAction != MouseAction::CreatingAnnotation && !ocrDrag && !polyDraft) {
        return;
    }
    int cmdId = win->annotCreateToolCmd;
    AnnotationType type = CmdIdToAnnotationType(cmdId);
    bool ebook = false;
    if (WindowTab* tab = win->CurrentTab()) {
        ebook = EbookAnnotationsSupported(tab);
    }
    AnnotationType styleType = cmdId == CmdCreateAnnotSquareOutline ? AnnotationType::SquareOutline : type;
    bool stroked = type == AnnotationType::Square || type == AnnotationType::Circle || type == AnnotationType::Line ||
                   type == AnnotationType::Ink || type == AnnotationType::PolyLine;
    COLORREF rgb = RGB(255, 140, 0);
    float strokePx = 2.f;
    if (ocrDrag) {
        rgb = RGB(40, 120, 220);
    } else if (stroked) {
        rgb = ebook ? GetDefaultEbookPointAnnotationColor(type) : FactoryAnnotationColor(type);
        strokePx = PreviewShapeStrokePx(win, dm, ebook, type, styleType);
        AnnotDrawStyle style;
        if ((!ebook || type == AnnotationType::Square) && FindAnnotDrawStyle(styleType, &style) &&
            (style.flags & kDrawStyleColor)) {
            rgb = style.color;
        }
    }
    u8 r, g, b;
    UnpackColor(rgb, r, g, b);
    Gdiplus::Graphics gs(hdc);
    gs.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    if (win->mouseAction == MouseAction::ImageRegion) {
        int pageNo = win->imageRegionPageNo;
        if (!dm->ValidPageNo(pageNo)) return;
        Rect rc = NormalizeScreenRect(win->annotCreateDragStart, Point{win->selectionRect.x + win->selectionRect.dx,
                                                                       win->selectionRect.y + win->selectionRect.dy});
        rc = rc.Intersect(dm->CvtToScreen(pageNo, dm->GetEngine()->PageMediabox(pageNo)));
        if (rc.IsEmpty()) return;
        float width = (float)DpiScale(win->hwndCanvas, 1);
        Gdiplus::Pen outline(Gdiplus::Color(255, 0, 0, 0), width * 3);
        Gdiplus::Pen border(Gdiplus::Color(255, 255, 255, 255), width);
        border.SetDashStyle(Gdiplus::DashStyleDash);
        gs.DrawRectangle(&outline, rc.x, rc.y, rc.dx, rc.dy);
        gs.DrawRectangle(&border, rc.x, rc.y, rc.dx, rc.dy);
        return;
    }
    int alpha = ocrDrag ? 200 : 255;
    if (!ebook && !ocrDrag &&
        (type == AnnotationType::Line || type == AnnotationType::Ink || type == AnnotationType::PolyLine)) {
        AnnotDrawStyle style;
        if (FindAnnotDrawStyle(type, &style) && (style.flags & kDrawStyleOpacity)) {
            alpha = (style.opacityPercent * 255 + 50) / 100;
        }
    }
    Gdiplus::Color col(alpha, r, g, b);
    Gdiplus::Pen pen(col, strokePx > 0.f ? strokePx : 1.f);
    if (type == AnnotationType::Ink) {
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
    }
    float shapeInset = strokePx / 2.f;
    if (stroked && strokePx <= 0.f && type != AnnotationType::Square) {
        return;
    }

    if (cmdId == CmdCreateAnnotText) {
        return;
    }
    if (cmdId == CmdCreateAnnotStamp) {
        Rect rc = win->selectionRect;
        if (rc.dx < 0) {
            rc.x += rc.dx;
            rc.dx = -rc.dx;
        }
        if (rc.dy < 0) {
            rc.y += rc.dy;
            rc.dy = -rc.dy;
        }
        if (rc.dx < 4 && rc.dy < 4) {
            return;
        }
        gs.DrawRectangle(&pen, rc.x, rc.y, rc.dx, rc.dy);
        return;
    }
    if (cmdId == CmdCreateAnnotFreeText) {
        Rect rc = win->selectionRect;
        if (rc.dx < 0) {
            rc.x += rc.dx;
            rc.dx = -rc.dx;
        }
        if (rc.dy < 0) {
            rc.y += rc.dy;
            rc.dy = -rc.dy;
        }
        if (rc.dx < 4 && rc.dy < 4) {
            return;
        }
        AnnotDrawStyle style;
        bool remembered = FindAnnotDrawStyle(AnnotationType::FreeText, &style);
        auto& prefs = gGlobalPrefs->annotations;
        COLORREF border = RGB(0, 0, 0);
        if (remembered && (style.flags & kDrawStyleBorderColor)) {
            border = style.borderColor;
        } else if (prefs.freeTextColorParsed.parsedOk) {
            border = prefs.freeTextColorParsed.col;
        }
        int opacity = remembered && (style.flags & kDrawStyleOpacity) ? style.opacityPercent : prefs.freeTextOpacity;
        opacity = std::clamp(opacity, 0, 100);
        u8 boxAlpha = (u8)(opacity * 255 / 100);
        bool fillBg = false;
        COLORREF bg = 0;
        if (remembered && (style.flags & kDrawStyleBackground) && !style.backgroundTransparent) {
            fillBg = true;
            bg = style.background;
        } else if (prefs.freeTextBackgroundColorParsed.parsedOk) {
            fillBg = true;
            bg = prefs.freeTextBackgroundColorParsed.col;
        }
        if (fillBg) {
            bg = EbookAnnotationDisplayColor(bg);
        }
        if (fillBg) {
            u8 br, bgc, bb;
            UnpackColor(bg, br, bgc, bb);
            Gdiplus::SolidBrush brush(Gdiplus::Color(boxAlpha, br, bgc, bb));
            gs.FillRectangle(&brush, rc.x, rc.y, rc.dx, rc.dy);
        }
        float points = remembered && (style.flags & kDrawStyleBorder) ? style.border : (float)prefs.freeTextBorderWidth;
        if (points < 0.f) {
            points = 0.f;
        }
        // A filled card is already visible. A hairline would not match the finished note.
        if (points <= 0.f && fillBg) {
            return;
        }
        int pageNo = dm ? dm->GetPageNoByPoint(win->annotCreateDragStart) : 0;
        float zoom = dm && dm->ValidPageNo(pageNo) ? dm->GetZoomReal(pageNo) : 1.f;
        if (zoom < 0.05f) {
            zoom = 1.f;
        }
        float stroke = ebook ? (float)DpiScale(win->hwndFrame, (int)points) : points * zoom;
        // A zero-width border would leave the drag invisible. Keep a hairline until release.
        if (stroke < 1.f) {
            stroke = 1.f;
        }
        float maxStroke = std::max(1.f, (float)std::min(rc.dx, rc.dy));
        if (stroke > maxStroke) {
            stroke = maxStroke;
        }
        border = EbookAnnotationDisplayColor(border);
        u8 fr, fg, fb;
        UnpackColor(border, fr, fg, fb);
        Gdiplus::Pen borderPen(Gdiplus::Color(boxAlpha, fr, fg, fb), stroke);
        float half = stroke / 2.f;
        gs.DrawRectangle(&borderPen, (float)rc.x + half, (float)rc.y + half, std::max(1.f, (float)rc.dx - stroke),
                         std::max(1.f, (float)rc.dy - stroke));
        return;
    }
    if (cmdId == CmdCreateAnnotInk) {
        if (win->annotCreateInkPoints.len < 2) {
            return;
        }
        int pageNo = dm->GetPageNoByPoint(win->annotCreateDragStart);
        if (!dm->ValidPageNo(pageNo)) {
            return;
        }
        if (!ebook) {
            Vec<Gdiplus::Point> points;
            for (PointF point : win->annotCreateInkPoints) {
                Point screen = dm->CvtToScreen(pageNo, point);
                points.Append(Gdiplus::Point(screen.x, screen.y));
            }
            gs.DrawLines(&pen, points.els, points.Size());
            return;
        }
        PointF prev = win->annotCreateInkPoints[0];
        Point prevScreen = dm->CvtToScreen(pageNo, prev);
        for (size_t i = 1; i < win->annotCreateInkPoints.len; i++) {
            PointF cur = win->annotCreateInkPoints[i];
            Point curScreen = dm->CvtToScreen(pageNo, cur);
            gs.DrawLine(&pen, prevScreen.x, prevScreen.y, curScreen.x, curScreen.y);
            prevScreen = curScreen;
        }
        return;
    }

    if (cmdId == CmdCreateAnnotLine) {
        Point start = win->annotCreateDragStart;
        Point end{win->selectionRect.x + win->selectionRect.dx, win->selectionRect.y + win->selectionRect.dy};
        gs.DrawLine(&pen, start.x, start.y, end.x, end.y);
        return;
    }

    if (cmdId == CmdCreateAnnotPolyLine) {
        Vec<Gdiplus::Point> screenPts;
        auto appendScreen = [&](Point pt) {
            if (screenPts.Size() > 0) {
                Gdiplus::Point prev = screenPts.Last();
                if (abs(prev.X - pt.x) < 2 && abs(prev.Y - pt.y) < 2) {
                    return;
                }
            }
            screenPts.Append(Gdiplus::Point(pt.x, pt.y));
        };
        int pageNo = win->annotCreatePolyPage;
        if (win->annotCreateInkPoints.len > 0 && dm && dm->ValidPageNo(pageNo)) {
            for (PointF point : win->annotCreateInkPoints) {
                appendScreen(dm->CvtToScreen(pageNo, point));
            }
        } else if (win->mouseAction == MouseAction::CreatingAnnotation) {
            appendScreen(win->annotCreateDragStart);
        }
        Point tip =
            win->mouseAction == MouseAction::CreatingAnnotation
                ? Point{win->selectionRect.x + win->selectionRect.dx, win->selectionRect.y + win->selectionRect.dy}
                : win->dragPrevPos;
        appendScreen(tip);
        if (screenPts.Size() >= 2) {
            gs.DrawLines(&pen, screenPts.els, screenPts.Size());
        }
        return;
    }

    Rect rc = win->selectionRect;
    if (rc.dx < 0) {
        rc.x += rc.dx;
        rc.dx = -rc.dx;
    }
    if (rc.dy < 0) {
        rc.y += rc.dy;
        rc.dy = -rc.dy;
    }
    if (rc.dx <= 0 && rc.dy <= 0) {
        return;
    }
    if (ocrDrag) {
        gs.DrawRectangle(&pen, rc.x, rc.y, rc.dx, rc.dy);
        return;
    }
    float x = (float)rc.x + shapeInset;
    float y = (float)rc.y + shapeInset;
    float w = std::max(1.f, (float)rc.dx - 2.f * shapeInset);
    float h = std::max(1.f, (float)rc.dy - 2.f * shapeInset);
    if (type == AnnotationType::Square || (!ebook && type == AnnotationType::Circle)) {
        // Composite fill and border as one transparency group, like the PDF
        // appearance. Drawing two translucent primitives darkens their overlap.
        Rect layerRect = rc.Intersect(win->canvasRc);
        if (layerRect.IsEmpty()) return;
        Gdiplus::Bitmap layer(layerRect.dx, layerRect.dy, PixelFormat32bppPARGB);
        if (layer.GetLastStatus() != Gdiplus::Ok) return;
        AnnotDrawStyle style;
        bool remembered = FindAnnotDrawStyle(styleType, &style);
        int opacity = remembered && (style.flags & kDrawStyleOpacity) ? style.opacityPercent : 100;
        {
            Gdiplus::Graphics paint(&layer);
            paint.Clear(Gdiplus::Color(0, 0, 0, 0));
            paint.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            paint.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            paint.TranslateTransform((float)-layerRect.x, (float)-layerRect.y);
            Gdiplus::SolidBrush fill(
                Gdiplus::Color(255, GetRValue(style.interior), GetGValue(style.interior), GetBValue(style.interior)));
            bool filled = styleType != AnnotationType::SquareOutline && remembered &&
                          (style.flags & kDrawStyleInterior) && !style.interiorTransparent;
            if (type == AnnotationType::Circle) {
                if (filled) paint.FillEllipse(&fill, x, y, w, h);
                paint.DrawEllipse(&pen, x, y, w, h);
            } else {
                int pageNo = dm->GetPageNoByPoint(win->annotCreateDragStart);
                float zoom = dm->ValidPageNo(pageNo) ? dm->GetZoomSafe(pageNo) : 1.f;
                float corner = ebook ? (float)DpiScale(win->hwndFrame, 6) : 6.f * zoom;
                float radius = std::min(corner, std::min(w, h) / 4.f);
                float diameter = radius * 2.f;
                Gdiplus::GraphicsPath path;
                path.AddArc(x, y, diameter, diameter, 180.f, 90.f);
                path.AddArc(x + w - diameter, y, diameter, diameter, 270.f, 90.f);
                path.AddArc(x + w - diameter, y + h - diameter, diameter, diameter, 0.f, 90.f);
                path.AddArc(x, y + h - diameter, diameter, diameter, 90.f, 90.f);
                path.CloseFigure();
                if (filled) paint.FillPath(&fill, &path);
                if (strokePx > 0.f) paint.DrawPath(&pen, &path);
            }
            paint.Flush();
        }
        Gdiplus::ColorMatrix matrix = {
            {{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, (float)opacity / 100.f, 0}, {0, 0, 0, 0, 1}}};
        Gdiplus::ImageAttributes attributes;
        attributes.SetColorMatrix(&matrix);
        gs.DrawImage(&layer, Gdiplus::Rect(layerRect.x, layerRect.y, layerRect.dx, layerRect.dy), 0, 0, layerRect.dx,
                     layerRect.dy, Gdiplus::UnitPixel, &attributes);
        return;
    }
    if (cmdId == CmdCreateAnnotCircle) {
        gs.DrawEllipse(&pen, x, y, w, h);
    }
}

static void ReleaseAnnotCreateToolIfUnlocked(MainWindow* win) {
    if (win && !win->annotCreateToolLocked) {
        SetAnnotCreateTool(win, 0);
    }
}

static void FinishEbookAnnotCreateDrag(MainWindow* win, WindowTab* tab, DisplayModel* dm, Point endCanvas) {
    int cmdId = win->annotCreateToolCmd;
    AnnotationType type = CmdIdToAnnotationType(cmdId);
    if (type == AnnotationType::Unknown) {
        return;
    }
    Point start = win->annotCreateDragStart;
    int pageNo = dm->GetPageNoByPoint(start);
    if (!dm->ValidPageNo(pageNo)) {
        return;
    }
    if (type == AnnotationType::Text) {
        EbookAnnotation* annotation =
            EbookAnnotationsCreateAt(tab, dm, start, type, GetDefaultEbookPointAnnotationColor(type));
        win->annotCreateInkPoints.Reset();
        if (!annotation) {
            return;
        }
        UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow, nullptr);
        RefreshAnnotationOverlay(win);
        ReleaseAnnotCreateToolIfUnlocked(win);
        return;
    }
    if (type == AnnotationType::Stamp || type == AnnotationType::FreeText) {
        Rect screenRect = NormalizeScreenRect(start, endCanvas);
        EbookAnnotation* annotation = nullptr;
        if (screenRect.dx < 4 && screenRect.dy < 4) {
            annotation = EbookAnnotationsCreateAt(tab, dm, start, type, GetDefaultEbookPointAnnotationColor(type));
        } else {
            annotation = EbookAnnotationsCreateDragShape(tab, dm, start, endCanvas, type);
        }
        win->annotCreateInkPoints.Reset();
        if (!annotation) {
            return;
        }
        UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow, nullptr);
        RefreshAnnotationOverlay(win);
        ReleaseAnnotCreateToolIfUnlocked(win);
        if (type == AnnotationType::FreeText) {
            SetFreeTextCreateHugs(screenRect.dx < 4 && screenRect.dy < 4);
            StartEbookFreeTextInPlaceEdit(win, annotation);
        }
        return;
    }
    if (type == AnnotationType::Ink) {
        if (win->annotCreateInkPoints.len < 2) {
            PointF a = dm->CvtFromScreen(start, pageNo);
            PointF b = dm->CvtFromScreen(endCanvas, pageNo);
            win->annotCreateInkPoints.Reset();
            win->annotCreateInkPoints.Append(a);
            win->annotCreateInkPoints.Append(b);
        }
        EbookAnnotation* annotation = EbookAnnotationsCreateInkStroke(tab, dm, pageNo, win->annotCreateInkPoints.els,
                                                                      (int)win->annotCreateInkPoints.len,
                                                                      GetDefaultEbookPointAnnotationColor(type));
        win->annotCreateInkPoints.Reset();
        if (!annotation) {
            return;
        }
        UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow, nullptr);
        RefreshAnnotationOverlay(win);
        ReleaseAnnotCreateToolIfUnlocked(win);
        return;
    }
    Rect screenRect = NormalizeScreenRect(start, endCanvas);
    if (screenRect.dx < 4 && screenRect.dy < 4) {
        return;
    }
    AnnotationType shapeType = cmdId == CmdCreateAnnotSquareOutline ? AnnotationType::SquareOutline : type;
    EbookAnnotation* annotation = EbookAnnotationsCreateDragShape(tab, dm, start, endCanvas, shapeType);
    if (!annotation) {
        return;
    }
    UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow, nullptr);
    RefreshAnnotationOverlay(win);
    ReleaseAnnotCreateToolIfUnlocked(win);
}

static bool PolyLinePointsFar(Point a, Point b) {
    return abs(a.x - b.x) >= 4 || abs(a.y - b.y) >= 4;
}

static void AddPolyLineScreenPoint(MainWindow* win, DisplayModel* dm, Point screen) {
    int pageNo = win->annotCreatePolyPage;
    if (!dm->ValidPageNo(pageNo)) {
        pageNo = dm->GetPageNoByPoint(screen);
        if (!dm->ValidPageNo(pageNo)) {
            return;
        }
        win->annotCreatePolyPage = pageNo;
    }
    win->annotCreateInkPoints.Append(dm->CvtFromScreen(screen, pageNo));
}

// The draft is the annotation. Committing does not select it, so no resize handles appear.
static void CommitPolyLine(MainWindow* win) {
    WindowTab* tab = win ? win->CurrentTab() : nullptr;
    DisplayModel* dm = win ? win->AsFixed() : nullptr;
    if (!tab || !dm || win->annotCreateInkPoints.len < 2 || !dm->ValidPageNo(win->annotCreatePolyPage)) {
        ClearPolyLineDraft(win);
        if (win) {
            ScheduleRepaint(win, 0);
        }
        return;
    }
    int pageNo = win->annotCreatePolyPage;
    Vec<PointF> points;
    for (PointF point : win->annotCreateInkPoints) {
        points.Append(point);
    }
    ClearPolyLineDraft(win);
    if (EbookAnnotationsSupported(tab)) {
        EbookAnnotation* annotation =
            EbookAnnotationsCreatePolyLine(tab, dm, pageNo, points.els, (int)points.len,
                                           GetDefaultEbookPointAnnotationColor(AnnotationType::PolyLine));
        if (!annotation) {
            ScheduleRepaint(win, 0);
            return;
        }
        EbookAnnotation* previous = tab->selectedEbookAnnotation;
        if (previous == annotation) {
            previous = nullptr;
        }
        UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow, previous);
        if (!previous && tab->selectedEbookAnnotation == annotation) {
            ClearSelectedEbookAnnotation(tab);
        }
        RefreshAnnotationOverlay(win);
        ReleaseAnnotCreateToolIfUnlocked(win);
        return;
    }
    EngineBase* engine = dm->GetEngine();
    if (!engine || !EngineSupportsAnnotations(engine)) {
        ScheduleRepaint(win, 0);
        return;
    }
    AnnotCreateArgs args{AnnotationType::PolyLine};
    Annotation* annot = EngineMupdfCreateAnnotationPolyLine(engine, pageNo, points.els, (int)points.len, &args);
    if (!annot) {
        ScheduleRepaint(win, 0);
        return;
    }
    AnnotDrawStyle remembered;
    if (!FindAnnotDrawStyle(AnnotationType::PolyLine, &remembered) || (remembered.flags & kDrawStyleBorder) == 0) {
        SetBorderWidthFloat(annot, PreviewStrokePoints(dm, pageNo));
    }
    ApplyRememberedPdfDrawStyle(annot);
    RememberPdfDrawStyle(annot);
    MainWindowRerenderAnnotationChange(win, pageNo, annot);
    UpdateAnnotationsList(tab->editAnnotsWindow);
    SetSelectedAnnotation(tab, nullptr, false, EditAnnotFocus::Default, true);
    ToolbarUpdateStateForWindow(win, true);
    ReleaseAnnotCreateToolIfUnlocked(win);
}

static void FinishAnnotCreateDrag(MainWindow* win, Point endCanvas) {
    WindowTab* tab = win->CurrentTab();
    DisplayModel* dm = win->AsFixed();
    if (!tab || !dm) {
        return;
    }
    endCanvas =
        ConstrainAnnotationEnd(win->annotCreateDragStart, endCanvas, CmdIdToAnnotationType(win->annotCreateToolCmd));
    if (EbookAnnotationsSupported(tab)) {
        FinishEbookAnnotCreateDrag(win, tab, dm, endCanvas);
        return;
    }
    EngineBase* engine = dm->GetEngine();
    if (!engine || !EngineSupportsAnnotations(engine)) {
        return;
    }
    int cmdId = win->annotCreateToolCmd;
    AnnotationType type = CmdIdToAnnotationType(cmdId);
    if (type == AnnotationType::Unknown) {
        return;
    }
    Point start = win->annotCreateDragStart;
    Rect screenRect = NormalizeScreenRect(start, endCanvas);
    if (cmdId != CmdCreateAnnotInk && cmdId != CmdCreateAnnotText && cmdId != CmdCreateAnnotFreeText &&
        cmdId != CmdCreateAnnotStamp && (screenRect.dx < 4 && screenRect.dy < 4)) {
        return;
    }
    int pageNo = dm->GetPageNoByPoint(start);
    if (!dm->ValidPageNo(pageNo)) {
        return;
    }
    AnnotationType styleType = cmdId == CmdCreateAnnotSquareOutline ? AnnotationType::SquareOutline : type;
    AnnotCreateArgs args{styleType};
    Annotation* annot = nullptr;
    if (type == AnnotationType::Text) {
        PointF ptOnPage = dm->CvtFromScreen(start, pageNo);
        annot = EngineMupdfCreateAnnotation(engine, pageNo, ptOnPage, &args);
    } else if (type == AnnotationType::Ink) {
        if (win->annotCreateInkPoints.len < 2) {
            PointF a = dm->CvtFromScreen(start, pageNo);
            PointF b = dm->CvtFromScreen(endCanvas, pageNo);
            win->annotCreateInkPoints.Reset();
            win->annotCreateInkPoints.Append(a);
            win->annotCreateInkPoints.Append(b);
        }
        annot = EngineMupdfCreateAnnotationInkStroke(engine, pageNo, win->annotCreateInkPoints.els,
                                                     (int)win->annotCreateInkPoints.len, &args);
    } else if (type == AnnotationType::Line) {
        PointF a = dm->CvtFromScreen(start, pageNo);
        PointF b = dm->CvtFromScreen(endCanvas, pageNo);
        annot = EngineMupdfCreateAnnotation(engine, pageNo, a, &args);
        if (annot) {
            SetLine(annot, a, b);
        }
    } else if (type == AnnotationType::Stamp || type == AnnotationType::FreeText) {
        if (screenRect.dx < 4 && screenRect.dy < 4) {
            PointF ptOnPage = dm->CvtFromScreen(start, pageNo);
            annot = EngineMupdfCreateAnnotation(engine, pageNo, ptOnPage, &args);
        } else {
            PointF tl = dm->CvtFromScreen({screenRect.x, screenRect.y}, pageNo);
            PointF br = dm->CvtFromScreen({screenRect.x + screenRect.dx, screenRect.y + screenRect.dy}, pageNo);
            RectF pageRect = RectF::FromXY(tl, br);
            annot = EngineMupdfCreateAnnotationInRect(engine, pageNo, pageRect, &args);
        }
    } else {
        // Use the same pixel boundaries for the drag outline and the PDF appearance.
        Rect page = dm->GetPageInfo(pageNo)->pageOnScreen;
        float zoom = dm->GetZoomSafe(pageNo);
        int rotation = dm->GetRotation();
        PointF tl{float(screenRect.x - page.x), float(screenRect.y - page.y)};
        PointF br{tl.x + screenRect.dx, tl.y + screenRect.dy};
        tl = engine->Transform(tl, pageNo, zoom, rotation, true);
        br = engine->Transform(br, pageNo, zoom, rotation, true);
        RectF pageRect = RectF::FromXY(tl, br);
        annot = EngineMupdfCreateAnnotationInRect(engine, pageNo, pageRect, &args);
    }
    win->annotCreateInkPoints.Reset();
    if (!annot) {
        return;
    }
    if (type == AnnotationType::Ink || type == AnnotationType::Line || type == AnnotationType::Square ||
        type == AnnotationType::Circle) {
        AnnotDrawStyle remembered;
        if (!FindAnnotDrawStyle(styleType, &remembered) || (remembered.flags & kDrawStyleBorder) == 0) {
            SetBorderWidthFloat(annot, PreviewStrokePoints(dm, pageNo));
        }
    }
    ApplyRememberedPdfDrawStyle(annot);
    if (type == AnnotationType::Square || type == AnnotationType::Circle) {
        // The initial appearance used the default border. Recompute its inset
        // from the final width instead of retaining that temporary /RD.
        SetRect(annot, GetRect(annot), true);
    }
    RememberPdfDrawStyle(annot);
    // Commit the mark without the resize frame. A later click selects it.
    MainWindowRerenderAnnotationChange(win, pageNo, annot);
    UpdateAnnotationsList(tab->editAnnotsWindow);
    SetSelectedAnnotation(tab, nullptr, false, EditAnnotFocus::Default, true);
    ToolbarUpdateStateForWindow(win, true);
    ReleaseAnnotCreateToolIfUnlocked(win);
    if (type == AnnotationType::FreeText) {
        SetFreeTextCreateHugs(screenRect.dx < 4 && screenRect.dy < 4);
        StartFreeTextInPlaceEdit(win, annot);
    }
}

static bool OcrTextOverridesImageLink(MainWindow* win, Point pt, IPageElement* link) {
    DisplayModel* dm = win->AsFixed();
    if (!dm || !link || !link->Is(kindPageElementDest) || !HasPermission(Perm::CopySelection)) {
        return false;
    }
    int pageNo = dm->GetPageNoByPoint(pt);
    EngineBase* engine = dm->GetEngine();
    // Use recognized text already cached for this page. Never start OCR or
    // extract text just to decide the hover cursor.
    if (!dm->ValidPageNo(pageNo) || !engine->HasCachedOcrText(pageNo) || !dm->IsOverText(pt)) {
        return false;
    }
    PointF pos = dm->CvtFromScreen(pt, pageNo);
    RectF linkRect = link->GetRect();
    Vec<IPageElement*> elements = engine->GetElements(pageNo);
    for (IPageElement* element : elements) {
        if (!element->Is(kindPageElementImage)) {
            continue;
        }
        RectF image = element->GetRect();
        if (image.IsEmpty() || !image.Contains(pos)) {
            continue;
        }
        // Only an image-sized link yields to OCR. A normal text link has a
        // smaller rectangle and remains clickable, even on the same page.
        // Allow subpixel rounding between the image and link rectangles.
        constexpr float epsilon = 0.5f;
        if (linkRect.x <= image.x + epsilon && linkRect.y <= image.y + epsilon &&
            linkRect.x + linkRect.dx >= image.x + image.dx - epsilon &&
            linkRect.y + linkRect.dy >= image.y + image.dy - epsilon) {
            return true;
        }
    }
    return false;
}

struct EbookNotePopup {
    HWND hwnd = nullptr;
    MainWindow* win = nullptr;
    WindowTab* tab = nullptr;
    EngineBase* engine = nullptr;
    int mobiPos = -1;
    char* uri = nullptr;
    char* note = nullptr;
    HFONT font = nullptr;
    Rect anchor; // screen rect of the note link, so hover can reach the card
    DWORD hoverOutsideTick = 0;
    int shadow = 0;
    int cardW = 0;
    int cardH = 0;
    int pad = 0;
    int textW = 0;
    int textH = 0;
    int contentH = 0;
    int lineH = 0;
    int scrollY = 0;
    bool scrolls = false;
    bool pinned = false;
    bool hover = false;
    bool menuOpen = false;
    bool canJump = false;
    int markerPage = -1;
    RectF markerRect;
};

static EbookNotePopup* gEbookNote = nullptr;
static void EbookNoteScheduleHoverClose(EbookNotePopup* note);
static void EbookNoteCancelHoverClose(EbookNotePopup* note);
static void EbookNotePin(EbookNotePopup* note);
static void EbookNoteRedraw(EbookNotePopup* note);
static void EbookNoteClampScroll(EbookNotePopup* note);
static void EbookNoteRefreshLayout(EbookNotePopup* note);
static bool EbookNoteCursorOverCard(EbookNotePopup* note);
static bool EbookNoteCursorOverAnchor(EbookNotePopup* note);

static void EbookNoteFree(EbookNotePopup* note) {
    if (!note) return;
    str::Free(note->uri);
    str::Free(note->note);
    if (note->font) DeleteObject(note->font);
    delete note;
}

void CloseEbookNotePopup() {
    if (!gEbookNote) return;
    HWND hwnd = gEbookNote->hwnd;
    if (hwnd)
        DestroyWindow(hwnd);
    else {
        EbookNoteFree(gEbookNote);
        gEbookNote = nullptr;
    }
}

static void EbookNoteColors(COLORREF& bg, COLORREF& edge, COLORREF& text, COLORREF& thumb) {
    // Same surface, edge, and text as the note editor and the other floating cards.
    bg = FloatingPopupBg();
    edge = FloatingPopupBorderColor();
    text = FloatingPopupTextColor();
    thumb = BlendFloatingPopupColors(bg, text, 0.36f);
}

void RefreshEbookNoteTheme() {
    if (!gEbookNote || !gEbookNote->hwnd) {
        return;
    }
    EbookNoteRedraw(gEbookNote);
}

static Gdiplus::Color EbookNoteGdip(COLORREF col, BYTE alpha = 255) {
    return Gdiplus::Color(alpha, GetRValue(col), GetGValue(col), GetBValue(col));
}

static void EbookNoteAddRoundRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rc, float radius) {
    float d = radius * 2.f;
    if (d > rc.Width) {
        d = rc.Width;
    }
    if (d > rc.Height) {
        d = rc.Height;
    }
    path.AddArc(rc.X, rc.Y, d, d, 180, 90);
    path.AddArc(rc.X + rc.Width - d, rc.Y, d, d, 270, 90);
    path.AddArc(rc.X + rc.Width - d, rc.Y + rc.Height - d, d, d, 0, 90);
    path.AddArc(rc.X, rc.Y + rc.Height - d, d, d, 90, 90);
    path.CloseFigure();
}

static void EbookNoteBoxBlurPass(const BYTE* src, BYTE* dst, int w, int h, int radius, bool horizontal) {
    int span = radius * 2 + 1;
    if (horizontal) {
        for (int y = 0; y < h; y++) {
            const BYTE* row = src + (size_t)y * (size_t)w;
            BYTE* out = dst + (size_t)y * (size_t)w;
            int sum = 0;
            for (int x = -radius; x <= radius; x++) {
                int xx = x < 0 ? 0 : (x >= w ? w - 1 : x);
                sum += row[xx];
            }
            for (int x = 0; x < w; x++) {
                out[x] = (BYTE)((sum + span / 2) / span);
                int leave = x - radius;
                int enter = x + radius + 1;
                int xl = leave < 0 ? 0 : (leave >= w ? w - 1 : leave);
                int xe = enter < 0 ? 0 : (enter >= w ? w - 1 : enter);
                sum += row[xe] - row[xl];
            }
        }
        return;
    }
    for (int x = 0; x < w; x++) {
        int sum = 0;
        for (int y = -radius; y <= radius; y++) {
            int yy = y < 0 ? 0 : (y >= h ? h - 1 : y);
            sum += src[(size_t)yy * (size_t)w + (size_t)x];
        }
        for (int y = 0; y < h; y++) {
            dst[(size_t)y * (size_t)w + (size_t)x] = (BYTE)((sum + span / 2) / span);
            int leave = y - radius;
            int enter = y + radius + 1;
            int yl = leave < 0 ? 0 : (leave >= h ? h - 1 : leave);
            int ye = enter < 0 ? 0 : (enter >= h ? h - 1 : enter);
            sum += src[(size_t)ye * (size_t)w + (size_t)x] - src[(size_t)yl * (size_t)w + (size_t)x];
        }
    }
}

static void EbookNotePaintShadow(Gdiplus::Bitmap& bmp, const Gdiplus::RectF& card, float radius, int shadow,
                                 bool dark) {
    int w = bmp.GetWidth();
    int h = bmp.GetHeight();
    if (w <= 0 || h <= 0 || shadow <= 0) {
        return;
    }
    int drop = std::max(2, shadow / 5);
    int blur = std::max(3, (shadow * 2) / 5);
    Gdiplus::Bitmap mask(w, h, PixelFormat32bppARGB);
    if (mask.GetLastStatus() != Gdiplus::Ok) {
        return;
    }
    {
        Gdiplus::Graphics g(&mask);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        Gdiplus::RectF shape(card.X, card.Y + (float)drop, card.Width, card.Height);
        Gdiplus::GraphicsPath path;
        EbookNoteAddRoundRect(path, shape, radius);
        Gdiplus::SolidBrush br(Gdiplus::Color(255, 0, 0, 0));
        g.FillPath(&br, &path);
    }

    size_t n = (size_t)w * (size_t)h;
    BYTE* alpha = AllocArray<BYTE>(n);
    BYTE* tmp = AllocArray<BYTE>(n);
    if (!alpha || !tmp) {
        free(alpha);
        free(tmp);
        return;
    }
    Gdiplus::Rect lockRc(0, 0, w, h);
    Gdiplus::BitmapData maskData{};
    if (mask.LockBits(&lockRc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &maskData) != Gdiplus::Ok) {
        free(alpha);
        free(tmp);
        return;
    }
    for (int y = 0; y < h; y++) {
        BYTE* row = (BYTE*)maskData.Scan0 + (size_t)y * (size_t)maskData.Stride;
        for (int x = 0; x < w; x++) {
            alpha[(size_t)y * (size_t)w + (size_t)x] = row[x * 4 + 3];
        }
    }
    mask.UnlockBits(&maskData);
    for (int pass = 0; pass < 3; pass++) {
        EbookNoteBoxBlurPass(alpha, tmp, w, h, blur, true);
        EbookNoteBoxBlurPass(tmp, alpha, w, h, blur, false);
    }

    Gdiplus::BitmapData data{};
    if (bmp.LockBits(&lockRc, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB, &data) != Gdiplus::Ok) {
        free(alpha);
        free(tmp);
        return;
    }
    COLORREF page = 0;
    ThemePageRenderColors(page, true);
    COLORREF shade = dark ? RGB(0, 0, 0) : AdjustLightness2(page, -90);
    BYTE peak = dark ? 72 : 40;
    BYTE sr = GetRValue(shade);
    BYTE sg = GetGValue(shade);
    BYTE sb = GetBValue(shade);
    for (int y = 0; y < h; y++) {
        BYTE* row = (BYTE*)data.Scan0 + (size_t)y * (size_t)data.Stride;
        for (int x = 0; x < w; x++) {
            BYTE cover = alpha[(size_t)y * (size_t)w + (size_t)x];
            BYTE a = (BYTE)(((int)cover * (int)peak + 127) / 255);
            if (a < 2) {
                continue;
            }
            BYTE* px = row + x * 4;
            px[0] = (BYTE)(((int)sb * (int)a + 127) / 255);
            px[1] = (BYTE)(((int)sg * (int)a + 127) / 255);
            px[2] = (BYTE)(((int)sr * (int)a + 127) / 255);
            px[3] = a;
        }
    }
    bmp.UnlockBits(&data);
    free(alpha);
    free(tmp);
}

static void EbookNoteKeepCardOpaque(Gdiplus::Bitmap& bmp, int shadow, int cardW, int cardH, int radius) {
    int w = bmp.GetWidth();
    int h = bmp.GetHeight();
    int left = shadow + radius;
    int top = shadow + radius;
    int right = shadow + cardW - radius;
    int bottom = shadow + cardH - radius;
    if (left >= right || top >= bottom) {
        return;
    }
    Gdiplus::Rect lockRc(0, 0, w, h);
    Gdiplus::BitmapData data{};
    if (bmp.LockBits(&lockRc, Gdiplus::ImageLockModeRead | Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB, &data) !=
        Gdiplus::Ok) {
        return;
    }
    for (int y = top; y < bottom && y < h; y++) {
        if (y < 0) {
            continue;
        }
        BYTE* row = (BYTE*)data.Scan0 + (size_t)y * (size_t)data.Stride;
        for (int x = left; x < right && x < w; x++) {
            if (x < 0) {
                continue;
            }
            BYTE* px = row + x * 4;
            BYTE a = px[3];
            if (a == 255) {
                continue;
            }
            if (a == 0) {
                px[0] = 0;
                px[1] = 0;
                px[2] = 0;
                px[3] = 255;
                continue;
            }
            px[0] = (BYTE)std::min(255, ((int)px[0] * 255 + a / 2) / a);
            px[1] = (BYTE)std::min(255, ((int)px[1] * 255 + a / 2) / a);
            px[2] = (BYTE)std::min(255, ((int)px[2] * 255 + a / 2) / a);
            px[3] = 255;
        }
    }
    bmp.UnlockBits(&data);
}

static bool EbookNoteMakeGdipFont(HFONT font, HDC hdc, Gdiplus::Font** out) {
    LOGFONTW lf{};
    if (!font || !hdc || !out || GetObjectW(font, sizeof(lf), &lf) == 0) {
        return false;
    }
    auto* face = new Gdiplus::Font(hdc, &lf);
    if (!face || face->GetLastStatus() != Gdiplus::Ok) {
        delete face;
        return false;
    }
    *out = face;
    return true;
}

static int EbookNoteMeasureText(HFONT font, const WCHAR* text, int textW, int* lineHOut, int* textWOut) {
    HDC hdc = GetDC(nullptr);
    Gdiplus::Font* face = nullptr;
    if (!EbookNoteMakeGdipFont(font, hdc, &face)) {
        ReleaseDC(nullptr, hdc);
        return 0;
    }
    Gdiplus::Graphics g(hdc);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentNear);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentNear);
    Gdiplus::RectF layout(0, 0, (float)std::max(1, textW), 4000.f);
    Gdiplus::RectF bounds;
    g.MeasureString(text, -1, face, layout, &fmt, &bounds);
    int lineH = std::max(1, (int)(face->GetHeight(&g) + 0.5f));
    if (lineHOut) {
        *lineHOut = lineH;
    }
    if (textWOut) {
        *textWOut = std::max(1, (int)(bounds.Width + 1.5f));
    }
    int height = std::max(lineH, (int)(bounds.Height + 1.5f));
    delete face;
    ReleaseDC(nullptr, hdc);
    return height;
}

static void EbookNoteRedraw(EbookNotePopup* note) {
    if (!note || !note->hwnd || note->cardW <= 0 || note->cardH <= 0) {
        return;
    }
    int w = note->cardW + note->shadow * 2;
    int h = note->cardH + note->shadow * 2;
    Gdiplus::Bitmap bmp(w, h, PixelFormat32bppPARGB);
    if (bmp.GetLastStatus() != Gdiplus::Ok) {
        return;
    }

    COLORREF bg = 0, edge = 0, textCol = 0, thumb = 0;
    EbookNoteColors(bg, edge, textCol, thumb);
    bool dark = ThemePageUsesDarkPaper() || ThemeUsesDarkChrome();
    int radius = DpiScale(note->hwnd, 10);
    HDC screenDc = GetDC(nullptr);
    Gdiplus::Font* face = nullptr;
    EbookNoteMakeGdipFont(note->font, screenDc, &face);
    Gdiplus::RectF card((float)note->shadow, (float)note->shadow, (float)note->cardW, (float)note->cardH);
    {
        Gdiplus::Graphics g(&bmp);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
    }
    EbookNotePaintShadow(bmp, card, (float)radius, note->shadow, dark);
    {
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        Gdiplus::GraphicsPath path;
        EbookNoteAddRoundRect(path, card, (float)radius);
        Gdiplus::SolidBrush fill(EbookNoteGdip(bg));
        g.FillPath(&fill, &path);
        Gdiplus::Pen pen(EbookNoteGdip(edge), 1.f);
        g.DrawPath(&pen, &path);

        if (face && note->note) {
            Gdiplus::RectF clip((float)(note->shadow + note->pad), (float)(note->shadow + note->pad),
                                (float)note->textW, (float)note->textH);
            g.SetClip(clip);
            Gdiplus::StringFormat fmt;
            fmt.SetAlignment(Gdiplus::StringAlignmentNear);
            fmt.SetLineAlignment(Gdiplus::StringAlignmentNear);
            Gdiplus::SolidBrush textBrush(EbookNoteGdip(textCol));
            Gdiplus::RectF textRc(clip.X, clip.Y - (float)note->scrollY, clip.Width,
                                  (float)std::max(note->contentH, note->textH));
            g.DrawString(ToWStrTemp(note->note), -1, face, textRc, &fmt, &textBrush);
            g.ResetClip();
        }
    }
    delete face;
    ReleaseDC(nullptr, screenDc);

    if (note->scrolls && note->contentH > note->textH) {
        int trackX = note->shadow + note->cardW - DpiScale(note->hwnd, 8);
        int trackY = note->shadow + note->pad;
        int trackH = note->textH;
        int thumbH = std::max(DpiScale(note->hwnd, 18), MulDiv(trackH, note->textH, note->contentH));
        int maxScroll = note->contentH - note->textH;
        int thumbY = trackY;
        if (maxScroll > 0) {
            thumbY += MulDiv(trackH - thumbH, note->scrollY, maxScroll);
        }
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::SolidBrush br(EbookNoteGdip(thumb, 180));
        float tw = (float)DpiScale(note->hwnd, 3);
        g.FillRectangle(&br, (float)trackX, (float)thumbY, tw, (float)thumbH);
    }
    EbookNoteKeepCardOpaque(bmp, note->shadow, note->cardW, note->cardH, radius);

    Gdiplus::Rect lockRc(0, 0, w, h);
    Gdiplus::BitmapData data{};
    if (bmp.LockBits(&lockRc, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB, &data) != Gdiplus::Ok) {
        return;
    }

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib && bits) {
        int dstStride = w * 4;
        for (int row = 0; row < h; row++) {
            memcpy((BYTE*)bits + (size_t)row * (size_t)dstStride, (BYTE*)data.Scan0 + (size_t)row * (size_t)data.Stride,
                   (size_t)dstStride);
        }
        HGDIOBJ old = SelectObject(mem, dib);
        POINT src{0, 0};
        SIZE sz{w, h};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(note->hwnd, nullptr, nullptr, &sz, mem, &src, 0, &blend, ULW_ALPHA);
        SelectObject(mem, old);
    }
    bmp.UnlockBits(&data);
    if (dib) {
        DeleteObject(dib);
    }
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

static Rect EbookNoteCardScreenRect(EbookNotePopup* note) {
    RECT wr{};
    if (!note || !note->hwnd || !GetWindowRect(note->hwnd, &wr)) {
        return {};
    }
    return Rect(wr.left + note->shadow, wr.top + note->shadow, note->cardW, note->cardH);
}

static bool EbookNotePointInCard(EbookNotePopup* note, POINT screenPt) {
    Rect card = EbookNoteCardScreenRect(note);
    return card.Contains(Point{screenPt.x, screenPt.y});
}

static void EbookNoteRefreshLayout(EbookNotePopup* note) {
    if (!note || !note->hwnd || !note->win || !note->note) {
        return;
    }
    HFONT font = CreateEbookNoteFont(note->win, note->tab ? note->tab->filePath : nullptr);
    LOGFONTW oldLf{};
    LOGFONTW newLf{};
    if (note->font) {
        GetObjectW(note->font, sizeof(oldLf), &oldLf);
    }
    GetObjectW(font, sizeof(newLf), &newLf);
    if (note->font && oldLf.lfHeight == newLf.lfHeight) {
        DeleteObject(font);
        return;
    }
    if (note->font) {
        DeleteObject(note->font);
    }
    note->font = font;

    HWND canvas = note->win->hwndCanvas;
    int maxW = DpiScale(canvas, 420);
    int textLimit = std::max(1, maxW - note->pad * 2);
    int lineH = 0;
    int measuredW = 0;
    int naturalH = EbookNoteMeasureText(note->font, ToWStrTemp(note->note), textLimit, &lineH, &measuredW);
    note->lineH = lineH;
    int cap = lineH * 9;
    note->contentH = naturalH;
    note->scrolls = note->contentH > cap;
    note->textH = note->scrolls ? cap : note->contentH;
    note->textW = std::min(textLimit, std::max(DpiScale(canvas, 96), measuredW));
    if (note->scrolls || measuredW >= textLimit) {
        note->textW = textLimit;
    }
    note->contentH = EbookNoteMeasureText(note->font, ToWStrTemp(note->note), note->textW, &lineH, nullptr);
    note->lineH = lineH;
    note->scrolls = note->contentH > cap;
    note->textH = note->scrolls ? cap : note->contentH;
    note->cardW = note->pad * 2 + note->textW;
    note->cardH = note->pad * 2 + note->textH;
    EbookNoteClampScroll(note);

    RECT wr{};
    GetWindowRect(note->hwnd, &wr);
    int width = note->cardW + note->shadow * 2;
    int height = note->cardH + note->shadow * 2;
    int left = wr.left;
    int top = wr.top;
    RECT work{};
    HMONITOR monitor = MonitorFromWindow(note->hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(monitor, &mi)) {
        work = mi.rcWork;
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    }
    if (left + width > work.right) {
        left = std::max((int)work.left, (int)work.right - width);
    }
    if (top + height > work.bottom) {
        top = std::max((int)work.top, (int)work.bottom - height);
    }
    if (left < work.left) {
        left = work.left;
    }
    if (top < work.top) {
        top = work.top;
    }
    SetWindowPos(note->hwnd, nullptr, left, top, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    EbookNoteRedraw(note);
}

static void EbookNoteClampScroll(EbookNotePopup* note) {
    if (!note) {
        return;
    }
    int maxScroll = std::max(0, note->contentH - note->textH);
    if (note->scrollY < 0) {
        note->scrollY = 0;
    }
    if (note->scrollY > maxScroll) {
        note->scrollY = maxScroll;
    }
    note->scrolls = maxScroll > 0;
}

static void EbookNoteScrollBy(EbookNotePopup* note, int delta) {
    if (!note || !note->scrolls) {
        return;
    }
    note->scrollY += delta;
    EbookNoteClampScroll(note);
    EbookNoteRedraw(note);
}

static void EbookNoteCopy(EbookNotePopup* note) {
    if (note && note->note) {
        CopyTextToClipboard(note->note);
    }
}

static const char* EbookNoteUriFragment(const char* uri) {
    if (!uri) {
        return nullptr;
    }
    const char* hash = str::FindChar(uri, '#');
    if (!hash || !hash[1]) {
        return nullptr;
    }
    return hash + 1;
}

static bool EbookNoteFragmentIsSelfMarker(const char* fragment) {
    return fragment && str::StartsWithI(fragment, "wrfn-");
}

static bool EbookNoteDestOverlapsMarker(EngineBase* engine, const char* uri, int markerPage, RectF markerRect) {
    const char* fragment = EbookNoteUriFragment(uri);
    if (!engine || !fragment || markerPage < 1 || markerRect.IsEmpty()) {
        return false;
    }
    const char* hash = str::FindChar(uri, '#');
    if (!hash || hash == uri) {
        return false;
    }
    TempStr path = str::DupTemp(uri, (size_t)(hash - uri));
    while (*path == '/') {
        path++;
    }
    if (!*path) {
        return false;
    }
    Vec<int> pages;
    Vec<RectF> rects;
    if (!EngineMupdfEpubFragmentRects(engine, path, fragment, pages, rects, nullptr)) {
        return false;
    }
    RectF marker = markerRect;
    marker.Inflate(2.f, 2.f);
    for (int i = 0; i < pages.Size() && i < rects.Size(); i++) {
        if (pages[i] == markerPage && !rects[i].Intersect(marker).IsEmpty()) {
            return true;
        }
    }
    return false;
}

static bool EbookNoteCanJump(EngineBase* engine, IPageDestination* dest, int mobiPos, const char* uri, int markerPage,
                             RectF markerRect) {
    if (!engine) {
        return false;
    }
    if (engine->kind == kindEngineMobi) {
        return mobiPos >= 0 && EngineEbookPageNoForTocFilePos(engine, mobiPos) > 0;
    }
    if (engine->kind != kindEngineMupdf || !dest) {
        return false;
    }
    const char* fragment = EbookNoteUriFragment(uri);
    if (!fragment || EbookNoteFragmentIsSelfMarker(fragment)) {
        return false;
    }
    if (EngineMupdfResolveLinkPageNo(engine, dest) <= 0) {
        return false;
    }
    return !EbookNoteDestOverlapsMarker(engine, uri, markerPage, markerRect);
}

static void EbookNoteJump(EbookNotePopup* note) {
    if (!note || !note->canJump || !note->win || !note->win->ctrl || !note->engine) {
        return;
    }
    MainWindow* win = note->win;
    EngineBase* engine = note->engine;
    AutoFreeStr uri(note->uri ? str::Dup(note->uri) : nullptr);
    int mobiPos = note->mobiPos;
    CloseEbookNotePopup();
    if (engine->kind == kindEngineMupdf && uri.Get()) {
        EngineMupdfNavigateUri(engine, uri.Get(), -1, DEST_USE_DEFAULT, DEST_USE_DEFAULT, win->linkHandler);
        return;
    }
    if (mobiPos >= 0) {
        TempStr name = str::FormatTemp("%d", mobiPos);
        IPageDestination* dest = engine->GetNamedDest(name);
        if (dest) {
            win->ctrl->HandleLink(dest, win->linkHandler);
            delete dest;
        }
    }
}

static void EbookNoteShowMenu(EbookNotePopup* note, POINT screenPt) {
    if (!note || !note->hwnd || !note->win) {
        return;
    }
    EbookNotePin(note);
    note->menuOpen = true;
    HMENU menu = CreatePopupMenu();
    UINT jumpFlags = MF_STRING | (note->canJump ? 0 : MF_GRAYED);
    AppendMenuW(menu, jumpFlags, 1, ToWStrTemp(_TRA("Go to note")));
    AppendMenuW(menu, MF_STRING, 2, ToWStrTemp(_TRA("Copy")));
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, note->hwnd, nullptr);
    DestroyMenu(menu);
    if (!gEbookNote || gEbookNote != note) {
        return;
    }
    note->menuOpen = false;
    if (cmd == 1 && note->canJump) {
        EbookNoteJump(note);
        return;
    }
    if (cmd == 2) {
        EbookNoteCopy(note);
    }
    if (note->hover && !EbookNoteCursorOverCard(note) && !EbookNoteCursorOverAnchor(note)) {
        EbookNoteScheduleHoverClose(note);
    }
}

static constexpr UINT kEbookNoteHoverTimer = 1;

static bool EbookNoteCursorOverCard(EbookNotePopup* note) {
    if (!note || !note->hwnd) {
        return false;
    }
    POINT pt{};
    if (!GetCursorPos(&pt)) {
        return false;
    }
    return EbookNotePointInCard(note, pt);
}

static bool EbookNoteCursorOverAnchor(EbookNotePopup* note) {
    if (!note || note->anchor.IsEmpty()) {
        return false;
    }
    POINT pt{};
    if (!GetCursorPos(&pt)) {
        return false;
    }
    Rect hit = note->anchor;
    hit.Inflate(DpiScale(note->hwnd, 6), DpiScale(note->hwnd, 6));
    return hit.Contains(Point{pt.x, pt.y});
}

static void EbookNoteScheduleHoverClose(EbookNotePopup* note) {
    if (!note || note->pinned || !note->hwnd) {
        return;
    }
    if (!note->hoverOutsideTick) {
        note->hoverOutsideTick = GetTickCount();
    }
    SetTimer(note->hwnd, kEbookNoteHoverTimer, 100, nullptr);
}

static void EbookNoteCancelHoverClose(EbookNotePopup* note) {
    if (note) {
        note->hoverOutsideTick = 0;
    }
}

static void EbookNotePin(EbookNotePopup* note) {
    if (!note || !note->hwnd) {
        return;
    }
    note->pinned = true;
    note->hover = false;
    EbookNoteCancelHoverClose(note);
    KillTimer(note->hwnd, kEbookNoteHoverTimer);
    LONG_PTR ex = GetWindowLongPtrW(note->hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_NOACTIVATE) {
        SetWindowLongPtrW(note->hwnd, GWL_EXSTYLE, ex & ~WS_EX_NOACTIVATE);
    }
    SetFocus(note->hwnd);
}

static LRESULT CALLBACK EbookNoteProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto note = (EbookNotePopup*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            auto created = (CREATESTRUCTW*)lp;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)created->lpCreateParams);
            return TRUE;
        }
        case WM_MOUSEACTIVATE:
            return note && note->hover && !note->pinned ? MA_NOACTIVATE : MA_ACTIVATE;
        case WM_NCHITTEST: {
            if (!note) {
                return HTCLIENT;
            }
            POINT pt{(int)(short)LOWORD(lp), (int)(short)HIWORD(lp)};
            // Shadow is transparent. Clicks there belong to the page underneath.
            if (!EbookNotePointInCard(note, pt)) {
                return HTTRANSPARENT;
            }
            return HTCLIENT;
        }
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        case WM_TIMER:
            if (wp == kEbookNoteHoverTimer) {
                if (!note || note->pinned) {
                    KillTimer(hwnd, kEbookNoteHoverTimer);
                    return 0;
                }
                if (EbookNoteCursorOverCard(note) || EbookNoteCursorOverAnchor(note)) {
                    note->hoverOutsideTick = 0;
                    return 0;
                }
                if (!note->hoverOutsideTick) {
                    note->hoverOutsideTick = GetTickCount();
                } else if (GetTickCount() - note->hoverOutsideTick >= 280) {
                    DestroyWindow(hwnd);
                }
                return 0;
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            EbookNoteRedraw(note);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (note) {
                EbookNoteCancelHoverClose(note);
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
            }
            return 0;
        case WM_MOUSELEAVE:
            EbookNoteScheduleHoverClose(note);
            return 0;
        case WM_LBUTTONDOWN:
            EbookNotePin(note);
            return 0;
        case WM_CONTEXTMENU: {
            if (!note) {
                return 0;
            }
            POINT pt{};
            if (msg == WM_CONTEXTMENU && lp != (LPARAM)-1) {
                pt.x = GET_X_LPARAM(lp);
                pt.y = GET_Y_LPARAM(lp);
            } else {
                GetCursorPos(&pt);
            }
            EbookNoteShowMenu(note, pt);
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_MOUSEWHEEL: {
            if (!note) {
                return 0;
            }
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (note->scrolls) {
                int step = std::max(1, note->lineH) * 3;
                EbookNoteScrollBy(note, delta > 0 ? -step : step);
            } else if (note->win) {
                SendMessageW(note->win->hwndCanvas, msg, wp, lp);
            }
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE && note && note->hwnd == hwnd && !note->menuOpen) {
                HWND other = (HWND)lp;
                if (!other || (other != hwnd && !IsChild(hwnd, other))) {
                    DestroyWindow(hwnd);
                }
            }
            return 0;
        case WM_DESTROY:
            if (note) {
                if (gEbookNote == note) gEbookNote = nullptr;
                note->hwnd = nullptr;
                EbookNoteFree(note);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static bool EbookNoteShowing(WindowTab* tab, const char* uri, int mobiPos) {
    if (!gEbookNote || gEbookNote->tab != tab) {
        return false;
    }
    if (uri && gEbookNote->uri) {
        return str::Eq(gEbookNote->uri, uri);
    }
    return mobiPos >= 0 && gEbookNote->mobiPos == mobiPos;
}

static void ShowEbookNotePopup(MainWindow* win, WindowTab* tab, EngineBase* engine, int mobiPos, const char* uri,
                               const char* text, int x, int y, bool hover, Rect anchor, int markerPage,
                               RectF markerRect, IPageDestination* dest) {
    if (hover && EbookNoteShowing(tab, uri, mobiPos)) {
        EbookNoteCancelHoverClose(gEbookNote);
        gEbookNote->anchor = anchor;
        return;
    }
    if (hover && gEbookNote && gEbookNote->pinned) {
        return;
    }
    CloseEbookNotePopup();
    HideAnnotHoverCard();
    if (!win || !text || !*text) return;
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW cls{};
        cls.cbSize = sizeof(cls);
        cls.lpfnWndProc = EbookNoteProc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.style = CS_DBLCLKS;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = L"SumatraEbookNote";
        registered = RegisterClassExW(&cls) != 0;
    }
    if (!registered) return;

    auto note = new EbookNotePopup();
    note->win = win;
    note->tab = tab;
    note->engine = engine;
    note->mobiPos = mobiPos;
    note->uri = uri ? str::Dup(uri) : nullptr;
    note->note = str::Dup(text);
    note->hover = hover;
    note->pinned = !hover;
    note->anchor = anchor;
    note->markerPage = markerPage;
    note->markerRect = markerRect;
    note->canJump = EbookNoteCanJump(engine, dest, mobiPos, uri, markerPage, markerRect);
    note->font = CreateEbookNoteFont(win, tab ? tab->filePath : nullptr);

    HWND canvas = win->hwndCanvas;
    note->shadow = DpiScale(canvas, 18);
    note->pad = DpiScale(canvas, 15);
    int maxW = DpiScale(canvas, 420);
    int textLimit = std::max(1, maxW - note->pad * 2);
    int lineH = 0;
    int measuredW = 0;
    int naturalH = EbookNoteMeasureText(note->font, ToWStrTemp(text), textLimit, &lineH, &measuredW);

    note->lineH = lineH;
    int cap = lineH * 9;
    note->contentH = naturalH;
    note->scrolls = note->contentH > cap;
    note->textH = note->scrolls ? cap : note->contentH;
    note->textW = std::min(textLimit, std::max(DpiScale(canvas, 96), measuredW));
    if (note->scrolls || measuredW >= textLimit) {
        note->textW = textLimit;
    }
    note->contentH = EbookNoteMeasureText(note->font, ToWStrTemp(text), note->textW, &lineH, nullptr);
    note->lineH = lineH;
    note->scrolls = note->contentH > cap;
    note->textH = note->scrolls ? cap : note->contentH;
    note->cardW = note->pad * 2 + note->textW;
    note->cardH = note->pad * 2 + note->textH;
    int width = note->cardW + note->shadow * 2;
    int height = note->cardH + note->shadow * 2;
    int left = 0, top = 0;
    PlacePopupNearCursor(canvas, note->cardW, note->cardH, POINT{x, y}, left, top);
    left -= note->shadow;
    top -= note->shadow;
    RECT work{};
    HMONITOR monitor = MonitorFromWindow(canvas, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(monitor, &mi)) {
        work = mi.rcWork;
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    }
    RECT frameRc{};
    if (GetWindowRect(win->hwndFrame, &frameRc)) {
        work.left = std::max(work.left, frameRc.left);
        work.top = std::max(work.top, frameRc.top);
        work.right = std::min(work.right, frameRc.right);
        work.bottom = std::min(work.bottom, frameRc.bottom);
    }
    if (left < work.left) {
        left = work.left;
    }
    if (top < work.top) {
        top = work.top;
    }
    if (left + width > work.right) {
        left = std::max((int)work.left, (int)work.right - width);
    }
    if (top + height > work.bottom) {
        top = std::max((int)work.top, (int)work.bottom - height);
    }

    gEbookNote = note;
    DWORD ex = WS_EX_LAYERED | WS_EX_TOOLWINDOW | (hover ? WS_EX_NOACTIVATE : 0);
    note->hwnd = CreateWindowExW(ex, L"SumatraEbookNote", _TRW("Note"), WS_POPUP, left, top, width, height,
                                 win->hwndFrame, nullptr, GetModuleHandleW(nullptr), note);
    if (!note->hwnd) {
        gEbookNote = nullptr;
        EbookNoteFree(note);
        return;
    }
    EbookNoteRedraw(note);
    ShowWindow(note->hwnd, SW_SHOWNA);
    if (hover) {
        SetTimer(note->hwnd, kEbookNoteHoverTimer, 100, nullptr);
    }
    if (!hover) {
        SetFocus(note->hwnd);
    }
}

// Image files and comics still drag the page image out. A PDF scan or a large
// stitched tile pans instead, so left-drag does not decode the whole bitmap.
static bool LeftDragOnImagePansPage(DisplayModel* dm, IPageElement* el, int pageNo) {
    if (!dm || !el || !el->Is(kindPageElementImage) || !dm->ValidPageNo(pageNo)) {
        return false;
    }
    EngineBase* engine = dm->GetEngine();
    if (!engine) {
        return false;
    }
    Kind k = engine->kind;
    if (k == kindEngineImage || k == kindEngineImageDir || k == kindEngineComicBooks) {
        return false;
    }
    if (k == kindEngineMupdf) {
        return EngineMupdfLeftDragOnImagePans(engine, pageNo, el);
    }
    RectF pageRc = engine->PageMediabox(pageNo);
    float pageArea = pageRc.dx * pageRc.dy;
    if (pageArea <= 0) {
        return false;
    }
    RectF imgRc = el->GetRect();
    return imgRc.dx * imgRc.dy >= 0.8f * pageArea;
}

static void OnMouseLeftButtonDown(MainWindow* win, int x, int y, WPARAM key) {
    // lf("Left button clicked on %d %d", x, y);
    if (IsRightDragging(win)) {
        return;
    }

    if (MouseAction::Scrolling == win->mouseAction) {
        win->mouseAction = MouseAction::None;
        return;
    }

    if (win->mouseAction != MouseAction::None) {
        // this can be MouseAction::SelectingText (4)
        // can't reproduce it so far
        logf("OnMouseLeftButtonDown: win->mouseAction=%d\n", (int)win->mouseAction);
        // ReportIf(win->mouseAction != MouseAction::Idle);
        win->mouseAction = MouseAction::None;
        return;
    }

    Point pt{x, y};

    HwndSetFocus(win->hwndFrame);
    win->ocrImageLinkSelection = false;
    DisplayModel* dm = win->AsFixed();
    ReportIf(!dm);
    if (win->imageRegionPending || (IsAltPressed() && IsShiftPressed() && !IsCtrlPressed())) {
        // This gesture takes precedence over OCR, pan and annotation tools.
        int pageNo = dm->GetPageNoByPoint(pt);
        if (IsAltPressed()) gSupressNextAltMenuTrigger = true;
        if (HasPermission(Perm::CopySelection) && dm->ValidPageNo(pageNo)) {
            win->imageRegionPending = false;
            win->imageRegionPageNo = pageNo;
            win->imageRegionTab = win->CurrentTab();
            win->annotCreateDragStart = pt;
            win->dragStart = pt;
            win->selectionRect = Rect(x, y, 0, 0);
            win->mouseAction = MouseAction::ImageRegion;
            win->dragStartPending = true;
            SetCursorCached(IDC_CROSS);
            SetCapture(win->hwndCanvas);
        }
        return;
    }
    if (HandwrittenSignatureOnMouseDown(win, x, y)) {
        return;
    }

    if (win->ocrRegionPending) {
        win->ocrRegionFromModifier = false;
        win->annotCreateDragStart = pt;
        win->dragStart = pt;
        win->selectionRect = Rect(pt.x, pt.y, 0, 0);
        win->mouseAction = MouseAction::OcrRegion;
        win->dragStartPending = true;
        SetCapture(win->hwndCanvas);
        return;
    }

    // Alt+LMB drag = temporary OCR region (Shift+drag already forces document pan).
    // Modifier is only required at mouse-down; releasing Alt mid-drag does not cancel.
    if (IsAltPressed() && !IsCtrlPressed()) {
        EngineBase* engine = dm->GetEngine();
        if (engine && OcrEngineKindSupported(engine) && OcrSidecarLooksPresent()) {
            SetAnnotCreateTool(win, 0);
            win->ocrRegionFromModifier = true;
            win->annotCreateDragStart = pt;
            win->dragStart = pt;
            win->selectionRect = Rect(pt.x, pt.y, 0, 0);
            win->mouseAction = MouseAction::OcrRegion;
            win->dragStartPending = true;
            gSupressNextAltMenuTrigger = true;
            SetCursorCached(IDC_CROSS);
            SetCapture(win->hwndCanvas);
            return;
        }
    }

    if (PlaceIconTool(win->annotCreateToolCmd)) {
        WindowTab* tab = win->CurrentTab();
        bool canPlace = EngineSupportsAnnotations(dm->GetEngine());
        if (!canPlace && tab && EbookAnnotationsSupported(tab)) {
            canPlace = true;
        }
        if (!canPlace) {
            SetAnnotCreateTool(win, 0);
            return;
        }
        if (tab) {
            tab->selectedEbookAnnotation = nullptr;
        }
        win->annotCreateDragStart = pt;
        win->dragPrevPos = pt;
        FinishAnnotCreateDrag(win, pt);
        ScheduleRepaint(win, 0);
        return;
    }

    if (win->annotCreateToolCmd == CmdCreateAnnotPolyLine) {
        WindowTab* tab = win->CurrentTab();
        bool canDragCreate = EngineSupportsAnnotations(dm->GetEngine());
        if (!canDragCreate && tab && EbookAnnotationsSupported(tab)) {
            canDragCreate = true;
        }
        if (canDragCreate) {
            if (tab) {
                tab->selectedEbookAnnotation = nullptr;
            }
            win->annotCreateDragStart = pt;
            win->dragStart = pt;
            win->selectionRect = Rect(pt.x, pt.y, 0, 0);
            win->mouseAction = MouseAction::CreatingAnnotation;
            win->dragStartPending = true;
            win->annotCreatePolyIgnoreUp = false;
            SetCapture(win->hwndCanvas);
            return;
        }
        SetAnnotCreateTool(win, 0);
        return;
    }

    if (win->annotCreateToolCmd != 0) {
        WindowTab* tab = win->CurrentTab();
        bool canDragCreate = EngineSupportsAnnotations(dm->GetEngine());
        if (!canDragCreate && tab && EbookAnnotationsSupported(tab)) {
            canDragCreate = true;
        }
        if (canDragCreate) {
            if (WindowTab* createTab = win->CurrentTab()) {
                createTab->selectedEbookAnnotation = nullptr;
            }
            win->annotCreateDragStart = pt;
            win->dragStart = pt;
            win->selectionRect = Rect(pt.x, pt.y, 0, 0);
            win->mouseAction = MouseAction::CreatingAnnotation;
            win->dragStartPending = true;
            win->annotCreateInkPoints.Reset();
            SetCapture(win->hwndCanvas);
            return;
        }
        SetAnnotCreateTool(win, 0);
    }

    if (ReadAloudCanReadFromCursor(dm, pt)) {
        win->readAloudLastClickTextPt = pt;
        win->readAloudLastClickTextPtValid = true;
        win->readAloudLastTextPt = pt;
        win->readAloudLastTextPtValid = true;
    }

    WindowTab* tab = win->CurrentTab();
    EbookAnnotation* ebookAnnotation = EbookAnnotationsGetAt(tab, dm, pt);
    ResizeHandle ebookResizeHandle = GetEbookResizeHandleAt(win, pt, tab->selectedEbookAnnotation);
    if (ebookResizeHandle != ResizeHandle::None) {
        StartEbookAnnotationResize(win, tab->selectedEbookAnnotation, pt, ebookResizeHandle);
        // A handle press is only a resize. Falling through starts a page drag
        // and replaces the double-arrow with the pan cursor.
        if (win->annotationBeingResized) {
            return;
        }
    } else if (ebookAnnotation && AnnotationCanBeMoved(EbookAnnotationGetType(ebookAnnotation))) {
        // Drag only the mark already in edit. The sidebar staying open is not
        // edit mode. Ctrl+click enters edit on mouse-up.
        bool editing = tab->selectedEbookAnnotation == ebookAnnotation;
        if (editing) {
            tab->selectedEbookAnnotation = ebookAnnotation;
            win->ebookAnnotationDragPending = ebookAnnotation;
            win->dragStartPending = true;
            win->dragStart = pt;
            SetCapture(win->hwndCanvas);
            return;
        }
        if (!IsCtrlPressed() && AnnotationCanBeResized(EbookAnnotationGetType(ebookAnnotation))) {
            tab->selectedEbookAnnotation = ebookAnnotation;
            RefreshAnnotationOverlay(win);
            return;
        }
        if (IsCtrlPressed()) {
            win->ebookAnnotationDragPending = ebookAnnotation;
            win->dragStartPending = true;
            win->dragStart = pt;
            SetCapture(win->hwndCanvas);
            return;
        }
    }
    if (tab->selectedEbookAnnotation && ebookResizeHandle == ResizeHandle::None &&
        ebookAnnotation != tab->selectedEbookAnnotation && !IsCtrlPressed()) {
        ClearSelectedEbookAnnotation(tab);
    }
    Annotation* annot = dm->GetAnnotationAtPos(pt, tab->selectedAnnotation);
    bool isMoveableAnnot = annot && AnnotationCanBeMoved(annot->type);
    if (isMoveableAnnot) {
        if (annot == tab->selectedAnnotation) {
            // dragging the selected annotation. do nothing here, just start dragging in mouse move
        } else if (tab->selectedAnnotation) {
            // Another mark is already in edit. Switch to this one and drag it.
            SetSelectedAnnotation(tab, annot);
        } else if (!IsCtrlPressed() && AnnotationCanBeResized(annot->type)) {
            // The first click only selects. The next press can move or resize.
            SetSelectedAnnotation(tab, annot);
            return;
        } else {
            isMoveableAnnot = false;
        }
    }

    // Check if we're clicking on a resize handle of the selected annotation
    // must check selectedAnnotation directly (not annot) because resize handles
    // extend beyond annotation bounds and GetAnnotationAtPos() won't find them
    ResizeHandle resizeHandle = ResizeHandle::None;
    if (tab->selectedAnnotation && AnnotationCanBeResized(tab->selectedAnnotation->type)) {
        resizeHandle = GetResizeHandleAt(win, pt, tab->selectedAnnotation);
    }

    if (resizeHandle != ResizeHandle::None) {
        StartAnnotationResize(win, tab->selectedAnnotation, pt, resizeHandle);
        return;
    }
    // Move the selected box from anywhere inside the dotted frame, then stop.
    // A transparent free text sits on page text. Falling through starts a text
    // selection, and Ctrl was the only way past that into a real move.
    bool inSelectedFrame = tab->selectedAnnotation && AnnotationCanBeMoved(tab->selectedAnnotation->type) &&
                           AnnotationFrameContains(win, pt, tab->selectedAnnotation);
    if (inSelectedFrame || isMoveableAnnot) {
        Annotation* moving = inSelectedFrame ? tab->selectedAnnotation : annot;
        StartAnnotationDrag(win, moving, pt);
        win->dragStartPending = true;
        win->dragStart = pt;
        win->textDragPending = false;
        win->linkOnLastButtonDown = nullptr;
        StartMouseDrag(win, x, y);
        return;
    } else {
        // A click that misses the selected annotation and its handles leaves
        // size-edit. Upstream does this on mouse-down so a small page pan
        // cannot keep the handles up (issue #5933).
        if (tab->selectedAnnotation) {
            SetSelectedAnnotation(tab, nullptr);
            if (!(annot && IsCtrlPressed()) && !dm->IsOverText(pt)) {
                return;
            }
        }
        ReportIf(win->linkOnLastButtonDown);
        IPageElement* pageEl = dm->GetElementAtPos(pt, nullptr, true);
        if (pageEl) {
            if (pageEl->Is(kindPageElementDest) && IsPageElementLinkReachable(win->ctrl, pageEl)) {
                win->ocrImageLinkSelection = OcrTextOverridesImageLink(win, pt, pageEl);
                if (!win->ocrImageLinkSelection) {
                    win->linkOnLastButtonDown = pageEl;
                }
            }
        }
    }

    win->dragStartPending = true;
    win->dragStart = pt;
    win->textDragPending = false;

    if (win->linkOnLastButtonDown) {
        StartMouseDrag(win, x, y);
        return;
    }

    if (win->ebookAnnotationBeingDragged) {
        SetCapture(win->hwndCanvas);
        win->mouseAction = MouseAction::Dragging;
        win->dragPrevPos = pt;
        return;
    }

    // - without modifiers, clicking on text starts a text selection
    //   and clicking somewhere else starts a drag
    // - pressing Shift forces dragging
    // - pressing Ctrl forces a rectangular selection
    // - pressing Ctrl+Shift forces text selection
    // - pressing Alt starts temporary OCR region drag (handled above)
    // - not having CopySelection permission forces dragging
    bool isShift = IsShiftPressed();
    bool isCtrl = IsCtrlPressed();
    bool canCopy = HasPermission(Perm::CopySelection);
    // A click may load text on demand so an EPUB page that has only been
    // rendered (not yet searched/selected) can still start a text selection.
    // Hover hit-testing remains cache-only to avoid blocking mouse movement.
    bool isOverText = win->AsFixed()->IsOverText(pt, true);

    bool inSel = win->showSelection && IsPointInSelection(win, pt);
    int hitPageNo = -1;
    IPageElement* hitEl = dm->GetElementAtPos(pt, &hitPageNo, true);
    bool hitImage = hitEl && hitEl->Is(kindPageElementImage);

    // Clicking the current selection (glyphs or the highlight over a page image)
    // prepares drag-out; a click without drag clears the selection.
    if (canCopy && !isShift && !isCtrl && inSel) {
        win->textDragPending = true;
        win->linkOnLastButtonDown = nullptr;
        SetCapture(win->hwndCanvas);
        return;
    }

    // if clicking on an image, prepare for image drag-out (but not over a media annotation)
    if (canCopy && !isShift && !isCtrl && !isOverText) {
        Annotation* mediaAnnot = dm->GetAnnotationAtPos(pt, tab->selectedAnnotation);
        if (!(mediaAnnot && AnnotationSupportsMediaPlayback(mediaAnnot->type))) {
            if (hitImage && !LeftDragOnImagePansPage(dm, hitEl, hitPageNo)) {
                win->imageDragPending = true;
                win->imageDragElement = hitEl;
                win->linkOnLastButtonDown = nullptr;
                SetCapture(win->hwndCanvas);
                return;
            }
        }
    }

    const char* path = "selStart";
    if (resizeHandle != ResizeHandle::None || isMoveableAnnot || !canCopy || (isShift || !isOverText) && !isCtrl) {
        StartMouseDrag(win, x, y);
        path = "startDrag";
    } else {
        OnSelectionStart(win, x, y, key);
    }
}

static void OnMouseLeftButtonUp(MainWindow* win, int x, int y, WPARAM key) {
    DisplayModel* dm = win->AsFixed();
    ReportIf(!dm);
    bool ocrImageLinkSelection = win->ocrImageLinkSelection;
    win->ocrImageLinkSelection = false;

    if (win->mouseAction != MouseAction::ImageRegion && HandwrittenSignatureOnMouseUp(win, x, y)) {
        return;
    }

    if (win->ebookAnnotationDragPending) {
        EbookAnnotation* annotation = win->ebookAnnotationDragPending;
        bool alreadyEditing = win->CurrentTab() && win->CurrentTab()->selectedEbookAnnotation == annotation;
        win->ebookAnnotationDragPending = nullptr;
        win->dragStartPending = false;
        if (GetCapture() == win->hwndCanvas) {
            ReleaseCapture();
        }
        WindowTab* tab = win->CurrentTab();
        if (!alreadyEditing) {
            tab->selectedEbookAnnotation = annotation;
            ShowEditEbookAnnotationsWindow(tab, annotation);
            return;
        }
        tab->selectedEbookAnnotation = annotation;
        /* Already editing: Ctrl+click opens the editor. A plain click stays selected. */
        if (IsCtrlPressed()) {
            ShowEditEbookAnnotationsWindow(tab, annotation);
        } else {
            ScheduleRepaint(win, 0);
        }
        return;
    }

    // click on selected text without dragging: clear selection
    if (win->textDragPending) {
        win->textDragPending = false;
        win->dragStartPending = false;
        if (GetCapture() == win->hwndCanvas) {
            ReleaseCapture();
        }
        DeleteOldSelectionInfo(win, true);
        ScheduleRepaint(win, 0);
        return;
    }

    // click on image without dragging: play media annotation if one is on top, else cancel
    if (win->imageDragPending) {
        win->imageDragPending = false;
        win->imageDragElement = nullptr;
        win->dragStartPending = false;
        if (GetCapture() == win->hwndCanvas) {
            ReleaseCapture();
        }
        Point pt(x, y);
        WindowTab* tab = win->CurrentTab();
        Annotation* annotAtClick = dm->GetAnnotationAtPos(pt, tab->selectedAnnotation);
        if (annotAtClick && AnnotationSupportsMediaPlayback(annotAtClick->type)) {
            PlaySoundAnnotation(annotAtClick);
            return;
        }
        if (win->showSelection) {
            DeleteOldSelectionInfo(win, true);
            ScheduleRepaint(win, 0);
        }
        return;
    }

    auto ma = win->mouseAction;
    if (ma == MouseAction::ImageRegion) {
        bool attachToChat = win->imageRegionForAskAi;
        int pageNo = win->imageRegionPageNo;
        WindowTab* sourceTab = win->imageRegionTab;
        Point start = win->annotCreateDragStart;
        Rect region = NormalizeScreenRect(start, Point{x, y});
        CancelDrag(win);
        int dragThreshold = DpiScale(win->hwndCanvas, 4);
        if (sourceTab != win->CurrentTab() || !dm->ValidPageNo(pageNo) ||
            (abs(x - start.x) <= dragThreshold && abs(y - start.y) <= dragThreshold)) {
            return;
        }
        RectF clip = dm->CvtFromScreen(region, pageNo);
        if (clip.dx < 0) {
            clip.x += clip.dx;
            clip.dx = -clip.dx;
        }
        if (clip.dy < 0) {
            clip.y += clip.dy;
            clip.dy = -clip.dy;
        }
        clip = clip.Intersect(dm->GetEngine()->PageMediabox(pageNo));
        if (clip.IsEmpty()) return;
        float zoom = dm->GetZoomReal(pageNo);
        if (attachToChat) {
            zoom = std::min(zoom, 1600.f / std::max(clip.dx, clip.dy));
        }
        RenderPageArgs args(pageNo, zoom, dm->GetRotation(), &clip, RenderTarget::Export);
        RenderedBitmap* bmp = dm->GetEngine()->RenderPage(args);
        if (attachToChat && bmp) {
            AddAskAiRegionImage(win, sourceTab, bmp);
            return;
        }
        if (bmp) {
            TempStr dir = path::GetDirTemp(sourceTab->filePath);
            TempStr base = path::GetBaseNameTemp(sourceTab->filePath);
            TempStr name = path::GetPathNoExtTemp(base);
            TempStr dest = path::JoinTemp(dir, str::FormatTemp("%s_page_%d.png", name, pageNo));
            ShowImageEditWindow(win, ImageEditMode::Save, dest, bmp);
            delete bmp;
        } else {
            ShowWarningNotification(win->hwndCanvas, _TRA("Failed to create image"), kNotif5SecsTimeOut);
        }
        return;
    }
    if (ma == MouseAction::OcrRegion) {
        Point endCanvas{x, y};
        bool fromModifier = win->ocrRegionFromModifier;
        win->ocrRegionFromModifier = false;
        win->mouseAction = MouseAction::None;
        win->dragStartPending = false;
        Rect screenRect = NormalizeScreenRect(win->annotCreateDragStart, endCanvas);
        win->selectionRect = Rect();
        if (GetCapture() == win->hwndCanvas) {
            ReleaseCapture();
        }
        // Alt-click / no real drag: ignore silently (do not OCR, no "too small" toast).
        bool didDrag =
            IsDragDistance(endCanvas.x, win->annotCreateDragStart.x, endCanvas.y, win->annotCreateDragStart.y);
        if (fromModifier && !didDrag) {
            ScheduleRepaint(win, 0);
            return;
        }
        OcrFinishRegionSelect(win, screenRect);
        ScheduleRepaint(win, 0);
        return;
    }
    if (ma == MouseAction::CreatingAnnotation && PolyLineToolActive(win)) {
        Point endCanvas{x, y};
        win->mouseAction = MouseAction::None;
        win->dragStartPending = false;
        win->selectionRect = Rect();
        if (GetCapture() == win->hwndCanvas) {
            ReleaseCapture();
        }
        if (win->annotCreatePolyIgnoreUp) {
            win->annotCreatePolyIgnoreUp = false;
            ScheduleRepaint(win, 0);
            return;
        }
        Point end = PolyLineEndScreen(win, dm, endCanvas);
        if (win->annotCreateInkPoints.len == 0) {
            int pageNo = dm->GetPageNoByPoint(win->annotCreateDragStart);
            if (dm->ValidPageNo(pageNo)) {
                win->annotCreatePolyPage = pageNo;
                AddPolyLineScreenPoint(win, dm, win->annotCreateDragStart);
                if (PolyLinePointsFar(win->annotCreateDragStart, end)) {
                    AddPolyLineScreenPoint(win, dm, end);
                }
            }
        } else {
            Point anchor = PolyLineAnchorScreen(win, dm);
            if (PolyLinePointsFar(anchor, end)) {
                AddPolyLineScreenPoint(win, dm, end);
            }
        }
        win->dragPrevPos = end;
        ScheduleRepaint(win, 0);
        return;
    }
    if (ma == MouseAction::CreatingAnnotation) {
        Point endCanvas{x, y};
        win->mouseAction = MouseAction::None;
        win->dragStartPending = false;
        win->selectionRect = Rect();
        if (GetCapture() == win->hwndCanvas) {
            ReleaseCapture();
        }
        FinishAnnotCreateDrag(win, endCanvas);
        ScheduleRepaint(win, 0);
        return;
    }
    if (MouseAction::None == ma || IsRightDragging(win)) {
        return;
    }

    if (MouseAction::Scrolling == ma) {
        win->mouseAction = MouseAction::None;
        // TODO: I'm seeing this in crash reports. Can we get button up without button down?
        // maybe when down happens on a different hwnd? How can I add more logging.
        // logfa("OnMouseLeftButtonUp: unexpected MouseAction::Scrolling (%d)\n", ma);
        // ReportIf(true);
        return;
    }

    // TODO: should IsDrag() ever be true here? We should get mouse move first
    bool didDragMouse = !win->dragStartPending || IsDragDistance(x, win->dragStart.x, y, win->dragStart.y);
    if (MouseAction::Dragging == ma) {
        if (win->ebookAnnotationBeingDragged && win->annotationBeingResized) {
            StopEbookAnnotationResize(win, !didDragMouse);
            SendMessageW(win->hwndCanvas, WM_SETCURSOR, 0, 0);
        } else if (win->annotationBeingResized) {
            StopAnnotationResize(win, x, y, !didDragMouse);
            // Trigger cursor update after resize
            SendMessageW(win->hwndCanvas, WM_SETCURSOR, 0, 0);
        } else {
            StopMouseDrag(win, x, y, !didDragMouse);
        }
    } else {
        OnSelectionStop(win, x, y, !didDragMouse);
        if (MouseAction::Selecting == ma && win->showSelection) {
            win->selectionMeasure = dm->CvtFromScreen(win->selectionRect).Size();
        }
    }

    win->mouseAction = MouseAction::None;
    win->dragPanPageNo = 0;

    if (didDragMouse && win->showSelection && (ma == MouseAction::SelectingText || ma == MouseAction::Selecting)) {
        ShowSelectionToolbar(win);
    }

    Point pt(x, y);
    int pageNo = dm->GetPageNoByPoint(pt);
    PointF ptPage = dm->CvtFromScreen(pt, pageNo);

    // Re-hit-test at click time; linkOnLastButtonDown can dangle when progressive
    // MOBI/EPUB formatting rebuilds page elements between mouse down and up.
    win->linkOnLastButtonDown = nullptr;

    WindowTab* tab = win->CurrentTab();
    if (didDragMouse || ocrImageLinkSelection) {
        // no-op
        return;
    }

    IPageElement* link = nullptr;
    IPageElement* pageEl = dm->GetElementAtPos(pt, nullptr, true);
    if (pageEl && pageEl->Is(kindPageElementDest) && IsPageElementLinkReachable(win->ctrl, pageEl) &&
        pageEl->GetRect().Contains(ptPage)) {
        link = pageEl;
    }

    if (PM_BLACK_SCREEN == win->presentation || PM_WHITE_SCREEN == win->presentation) {
        /* return from white/black screens in presentation mode */
        win->ChangePresentationMode(PM_ENABLED);
        return;
    }

    if (EbookAnnotationsSupported(tab)) {
        EbookAnnotation* annotation = EbookAnnotationsGetAt(tab, dm, pt);
        if (annotation && IsCtrlPressed()) {
            ShowEditEbookAnnotationsWindow(tab, annotation);
            return;
        }
    }

    // Fresh hit-test at click time; annotationUnderCursor can be stale while the
    // page is re-rendering after creating or editing an annotation.
    Annotation* annotAtClick = dm->GetAnnotationAtPos(pt, tab->selectedAnnotation);
    if (annotAtClick) {
        if (AnnotationSupportsMediaPlayback(annotAtClick->type)) {
            PlaySoundAnnotation(annotAtClick);
            return;
        }
        // Ctrl+click enters edit and shows only the annotations page.
        // A plain click only switches while a mark is already selected.
        // The sidebar page stays open and is not edit mode.
        if (IsCtrlPressed()) {
            if (tab->selectedEbookAnnotation) {
                ClearSelectedEbookAnnotation(tab);
            }
            ShowEditAnnotationsWindow(tab, annotAtClick);
            // The inspector may focus its contents edit while opening.
            HwndSetFocus(win->hwndFrame);
            return;
        }
        if (tab->selectedAnnotation) {
            SetSelectedAnnotation(tab, annotAtClick);
            return;
        }
    }

    if (link && link->GetRect().Contains(ptPage)) {
        /* follow an active link */
        IPageDestination* dest = link->AsLink();
        if (dest && !IsInternalPageLinkReachable(win->ctrl, dest)) {
            return;
        }
        // highlight the clicked link (as a reminder of the last action once the user returns)
        Kind kind = nullptr;
        if (dest) {
            kind = dest->GetKind();
        }
        if ((kindDestinationLaunchURL == kind || kindDestinationLaunchFile == kind)) {
            DeleteOldSelectionInfo(win, true);
            tab->selectionOnPage = SelectionOnPage::FromRectangle(dm, dm->CvtToScreen(pageNo, link->GetRect()));
            win->showSelection = tab->selectionOnPage != nullptr;
            ScheduleRepaint(win, 0);
        }
        SetCursorCached(IDC_ARROW);

        // Ctrl+click on internal link: open in new tab and navigate there
        bool isInternal = (kindDestinationLaunchURL != kind && kindDestinationLaunchFile != kind);
        if (IsCtrlPressed() && dest && isInternal && tab->filePath) {
            LoadArgs args(tab->filePath, win);
            args.showWin = true;
            args.noPlaceWindow = true;
            args.forceReuse = false;
            args.activateExisting = false;
            args.syncLoad = true;
            MainWindow* newWin = LoadDocument(&args);
            if (newWin && newWin->IsDocLoaded()) {
                newWin->linkHandler->ScrollTo(dest);
            }
            return;
        }

        // The modal message loop can invalidate cached page elements. Keep the
        // source offset or URI, and resolve a fresh destination afterwards.
        auto engine = dm->GetEngine();
        const char* preview = nullptr;
        if (engine->kind == kindEngineMobi) {
            preview = EngineMobiNotePreview(engine, dest);
        } else if (engine->kind == kindEngineMupdf) {
            preview = EngineMupdfNotePreview(engine, dest);
        }
        if (preview) {
            int pos = engine->kind == kindEngineMobi ? EngineEbookParseTocLinkFilePos(engine, dest) : -1;
            AutoFreeStr uri(engine->kind == kindEngineMupdf ? EngineMupdfCopyDestUri(dest) : nullptr);
            win->DeleteToolTip();
            if (EbookNoteShowing(tab, uri.Get(), pos)) {
                EbookNotePin(gEbookNote);
                return;
            }
            ShowEbookNotePopup(win, tab, engine, pos, uri.Get(), preview, x, y, false, Rect{}, pageNo, link->GetRect(),
                               dest);
            return;
        }
        win->ctrl->HandleLink(dest, win->linkHandler);
        return;
    }

    if (win->showSelection) {
        DeleteOldSelectionInfo(win, true);
        ScheduleRepaint(win, 0);
        return;
    }

    if (win->fwdSearchMark.show && gGlobalPrefs->forwardSearch.highlightPermanent) {
        /* if there's a permanent forward search mark, hide it */
        win->fwdSearchMark.show = false;
        ScheduleRepaint(win, 0);
        return;
    }

    if (PM_ENABLED == win->presentation) {
        /* in presentation mode, change pages on left/right-clicks */
        if ((key & MK_SHIFT)) {
            tab->ctrl->GoToPrevPage();
            ReadAloudOnUserViewChanged(win);
        } else {
            tab->ctrl->GoToNextPage();
            ReadAloudOnUserViewChanged(win);
        }
        return;
    }
}

bool gDisableInteractiveInverseSearch = false;

struct MarkupNotePopup {
    MainWindow* win = nullptr;
    WindowTab* tab = nullptr;
    Annotation* annot = nullptr;
    EbookAnnotation* ebook = nullptr;
    HWND hwnd = nullptr;
    HWND edit = nullptr;
    HFONT font = nullptr;
    HFONT captionFont = nullptr;
    HBRUSH editBrush = nullptr;
    COLORREF accent = 0;
    bool canColor = false;
    bool colorsOpen = false;
    bool pipHover = false;
    bool pipPressed = false;
    Rect pipHit;
    Rect closeRc;
    bool closeHover = false;
    COLORREF swatch[6]{};
    Rect swatchRc[6]{};
    int nSwatches = 0;
    int hotSwatch = -1;
    int pressedSwatch = -1;
    bool dragArm = false;
    bool dragging = false;
    bool movedWhileOpen = false;
    int dragDx = 0;
    int dragDy = 0;
    int closedTop = -1;
    WNDPROC editProc = nullptr;
    char* text = nullptr;
    bool accept = false;
    bool closing = false;
};

static MarkupNotePopup* gMarkupNote = nullptr;

static bool MarkupNoteEditorIsOpen() {
    return gMarkupNote != nullptr;
}

static void MarkupNoteApply(MarkupNotePopup* note) {
    if (!note || !note->accept) {
        return;
    }
    const char* text = note->text ? note->text : "";
    if (note->ebook && note->tab) {
        EbookAnnotationSetNote(note->tab, note->ebook, text);
        if (note->tab->editEbookAnnotsWindow) {
            UpdateEbookAnnotationsList(note->tab->editEbookAnnotsWindow, note->ebook);
        }
        if (note->win && IsWindow(note->win->hwndCanvas)) {
            InvalidateRect(note->win->hwndCanvas, nullptr, FALSE);
        }
        return;
    }
    Annotation* annot = note->annot;
    if (!annot || !annot->pdfannot || !note->tab) {
        return;
    }
    int pageNo = PageNo(annot);
    bool changed = SetContents(annot, text);
    NotifyAnnotationsChanged(note->tab->editAnnotsWindow);
    RefreshAnnotationContentsIfSelected(note->tab, annot);
    bool winOk = note->win && IsWindow(note->win->hwndCanvas) && note->win->CurrentTab() == note->tab;
    if (changed && winOk) {
        MainWindowRerenderAnnotationChange(note->win, pageNo, annot);
        ToolbarUpdateStateForWindow(note->win, false);
    } else if (winOk) {
        InvalidateRect(note->win->hwndCanvas, nullptr, FALSE);
    }
}

static void MarkupNoteFree(MarkupNotePopup* note) {
    if (!note) {
        return;
    }
    str::Free(note->text);
    if (note->font) {
        DeleteObject(note->font);
    }
    if (note->captionFont) {
        DeleteObject(note->captionFont);
    }
    if (note->editBrush) {
        DeleteObject(note->editBrush);
    }
    delete note;
}

void CloseMarkupNotePopup(bool accept) {
    HideAnnotHoverCard();
    MarkupNotePopup* note = gMarkupNote;
    if (!note || note->closing || !note->hwnd) {
        return;
    }
    note->closing = true;
    note->accept = accept;
    if (accept && note->edit && IsWindow(note->edit)) {
        TempStr raw = str::DupTemp(HwndGetTextTemp(note->edit));
        raw = str::ReplaceTemp(raw, "\r\n", "\n");
        raw = str::ReplaceTemp(raw, "\r", "\n");
        note->text = str::Dup(raw ? raw : "");
    }
    DestroyWindow(note->hwnd);
}

// Enter confirms an IME composition. That key must not also close the note.
static bool MarkupNoteImeComposing(HWND hwnd) {
    if (IsCustomImeComposing(hwnd)) {
        return true;
    }
    using GetCtxFn = void*(WINAPI*)(HWND);
    using ReleaseFn = BOOL(WINAPI*)(HWND, void*);
    using GetStrFn = LONG(WINAPI*)(void*, DWORD, LPVOID, DWORD);
    static GetCtxFn getCtx = nullptr;
    static ReleaseFn releaseCtx = nullptr;
    static GetStrFn getStr = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE imm = LoadLibraryW(L"imm32.dll");
        if (imm) {
            getCtx = (GetCtxFn)GetProcAddress(imm, "ImmGetContext");
            releaseCtx = (ReleaseFn)GetProcAddress(imm, "ImmReleaseContext");
            getStr = (GetStrFn)GetProcAddress(imm, "ImmGetCompositionStringW");
        }
    }
    if (!getCtx || !releaseCtx || !getStr) {
        return false;
    }
    void* himc = getCtx(hwnd);
    if (!himc) {
        return false;
    }
    // GCS_COMPSTR
    LONG n = getStr(himc, 0x0008, nullptr, 0);
    releaseCtx(hwnd, himc);
    return n > 0;
}

static LRESULT CALLBACK MarkupNoteEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MarkupNotePopup* note = gMarkupNote;
    if (note && note->edit == hwnd && !note->closing && !MarkupNoteImeComposing(hwnd)) {
        if (msg == WM_KEYDOWN) {
            if (wp == VK_ESCAPE) {
                CloseMarkupNotePopup(false);
                return 0;
            }
            // Hold Enter here. The character message below saves, so the edit
            // never turns that key into a new line. Shift+Enter falls through.
            if (wp == VK_RETURN && !IsShiftPressed()) {
                return 0;
            }
        } else if (msg == WM_CHAR && !IsShiftPressed()) {
            if (wp == VK_ESCAPE) {
                return 0;
            }
            // Enter and Ctrl+Enter save and close. Shift+Enter is a line break.
            if (wp == '\r' || wp == '\n') {
                CloseMarkupNotePopup(true);
                return 0;
            }
        }
    }
    WNDPROC next = note && note->edit == hwnd ? note->editProc : nullptr;
    if (!next) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return CallWindowProcW(next, hwnd, msg, wp, lp);
}

struct MarkupNoteLayout {
    int headerH = 0;
    int trayH = 0;
    Rect closeRc;
    Rect editRc;
    Rect pipRc;
    Rect pipHit;
    Rect trayRc;
    Rect swatchRc[6];
    RECT titleRc{};
    RECT hintRc{};
};

// Same paper and edge as the selection toolbar, dictionary, and translate popup.
// Each theme keeps the old note-editor surface for that theme.
static COLORREF MarkupNoteSurface() {
    return FloatingPopupBg();
}

static COLORREF MarkupNoteEdge() {
    return FloatingPopupBorderColor();
}

void RefreshMarkupNoteTheme() {
    MarkupNotePopup* note = gMarkupNote;
    if (!note || !note->hwnd) {
        return;
    }
    if (note->editBrush) {
        DeleteObject(note->editBrush);
    }
    note->editBrush = CreateSolidBrush(MarkupNoteSurface());
    uint flags = RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN;
    RedrawWindow(note->hwnd, nullptr, nullptr, flags);
    if (note->edit) {
        InvalidateRect(note->edit, nullptr, TRUE);
    }
}

static COLORREF MarkupNoteOpaque(COLORREF color) {
    return color & 0x00FFFFFF;
}

static AnnotationType MarkupNoteType(MarkupNotePopup* note) {
    if (!note) {
        return AnnotationType::Unknown;
    }
    if (note->annot) {
        return note->annot->type;
    }
    if (note->ebook) {
        return EbookAnnotationGetType(note->ebook);
    }
    return AnnotationType::Unknown;
}

static COLORREF MarkupNotePipColor(MarkupNotePopup* note) {
    if (!note) {
        return 0;
    }
    if (note->ebook) {
        return EbookAnnotationDisplayColor(note->accent);
    }
    return note->accent;
}

static void MarkupNoteAddSwatch(MarkupNotePopup* note, COLORREF color) {
    color = MarkupNoteOpaque(color);
    for (int i = 0; i < note->nSwatches; i++) {
        if (note->swatch[i] == color) {
            return;
        }
    }
    if (note->nSwatches >= dimof(note->swatch)) {
        return;
    }
    note->swatch[note->nSwatches++] = color;
}

// The same four pigments as the selection bar, then this mark's own color
// when it is not already one of them.
static void MarkupNoteBuildSwatches(MarkupNotePopup* note) {
    if (!note) {
        return;
    }
    note->nSwatches = 0;
    if (!note->canColor) {
        return;
    }
    MarkupNoteAddSwatch(note, RGB(255, 255, 0));
    MarkupNoteAddSwatch(note, RGB(0, 255, 0));
    MarkupNoteAddSwatch(note, RGB(0, 0, 255));
    MarkupNoteAddSwatch(note, RGB(255, 0, 0));
    if (note->accent != kColorUnset) {
        MarkupNoteAddSwatch(note, note->accent);
    }
    AnnotationType type = MarkupNoteType(note);
    if (type != AnnotationType::Unknown) {
        MarkupNoteAddSwatch(note, MarkupColorOrDefault(type));
    }
}

static MarkupNoteLayout LayoutMarkupNote(HWND hwnd, MarkupNotePopup* note) {
    Rect rc = ClientRect(hwnd);
    MarkupNoteLayout lay;
    int pad = DpiScale(hwnd, 12);
    lay.headerH = DpiScale(hwnd, 30);
    int close = DpiScale(hwnd, 16);
    lay.closeRc = Rect(rc.dx - pad - close, (lay.headerH - close) / 2, close, close);
    int x = pad;
    if (note && note->canColor) {
        int disc = DpiScale(hwnd, 14);
        int hit = DpiScale(hwnd, 24);
        lay.pipRc = Rect(x, (lay.headerH - disc) / 2, disc, disc);
        lay.pipHit = Rect(lay.pipRc.x + (disc - hit) / 2, (lay.headerH - hit) / 2, hit, hit);
        x = lay.pipRc.x + disc + DpiScale(hwnd, 8);
    }
    lay.titleRc = {x, 0, lay.closeRc.x - DpiScale(hwnd, 4), lay.headerH};
    int hintH = DpiScale(hwnd, 16);
    int bottom = DpiScale(hwnd, 6);
    lay.hintRc = {pad, rc.dy - bottom - hintH, rc.dx - pad, rc.dy - bottom};
    lay.trayH = note && note->colorsOpen ? DpiScale(hwnd, 46) : 0;
    if (lay.trayH > 0 && note) {
        lay.trayRc = Rect(pad, lay.headerH, std::max(0, rc.dx - pad * 2), lay.trayH);
        int n = std::min(note->nSwatches, (int)dimof(lay.swatchRc));
        int slot = DpiScale(hwnd, 36);
        int side = DpiScale(hwnd, 28);
        int rowW = n * slot;
        int x0 = lay.trayRc.x + std::max(0, (lay.trayRc.dx - rowW) / 2);
        int y0 = lay.trayRc.y + (lay.trayRc.dy - side) / 2;
        for (int i = 0; i < n; i++) {
            lay.swatchRc[i] = Rect(x0 + i * slot + (slot - side) / 2, y0, side, side);
        }
    }
    int editY = lay.headerH + lay.trayH + DpiScale(hwnd, 2);
    int editH = lay.hintRc.top - editY;
    if (editH < DpiScale(hwnd, 36)) {
        editH = DpiScale(hwnd, 36);
    }
    lay.editRc = Rect(pad, editY, std::max(0, rc.dx - pad * 2), editH);
    return lay;
}

static void MarkupNoteRememberHits(MarkupNotePopup* note, const MarkupNoteLayout& lay) {
    if (!note) {
        return;
    }
    note->closeRc = lay.closeRc;
    note->pipHit = lay.pipHit;
    for (int i = 0; i < dimof(note->swatchRc); i++) {
        note->swatchRc[i] = i < note->nSwatches ? lay.swatchRc[i] : Rect();
    }
}

// Same disc as the selection-toolbar wells: pigment stays one size, the current
// color wears a ring with a band of the card between them, and a hairline follows
// the pigment so yellow still has an edge on cream paper.
static void DrawMarkupNotePigment(Gdiplus::Graphics& g, const Rect& cell, float pigment, COLORREF fill, bool selected,
                                  bool hot, bool pressed, COLORREF surface) {
    float cx = cell.x + cell.dx * 0.5f;
    float cy = cell.y + cell.dy * 0.5f;
    float d = pigment;
    if (pressed) {
        d *= 0.94f;
    } else if (hot && !selected) {
        d *= 1.06f;
    }
    auto disc = [&](float diameter, COLORREF color) {
        Gdiplus::SolidBrush brush(Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color)));
        g.FillEllipse(&brush, cx - diameter * 0.5f, cy - diameter * 0.5f, diameter, diameter);
    };
    if (!selected && (hot || pressed)) {
        float halo = d * (pressed ? 1.28f : 1.36f);
        float tone = pressed ? 0.22f : 0.13f;
        disc(halo, BlendFloatingPopupColors(surface, FloatingPopupTextColor(), tone));
    }
    if (selected) {
        float gap = d * 0.12f;
        float ringW = d * 0.08f;
        COLORREF ring = BlendFloatingPopupColors(surface, FloatingPopupTextColor(), 0.55f);
        disc(d + (gap + ringW) * 2.f, ring);
        disc(d + gap * 2.f, surface);
    }
    disc(d, fill);
    int luma = (GetRValue(fill) * 54 + GetGValue(fill) * 183 + GetBValue(fill) * 19) >> 8;
    Gdiplus::Color hair = luma >= 168 ? Gdiplus::Color(46, 0, 0, 0) : Gdiplus::Color(42, 255, 255, 255);
    Gdiplus::Pen edge(hair, 1.f);
    g.DrawEllipse(&edge, cx - d * 0.5f, cy - d * 0.5f, d, d);
}

static int MarkupNoteWindowHeight(HWND hwnd, bool colorsOpen) {
    int height = DpiScale(hwnd, 144);
    if (colorsOpen) {
        height += DpiScale(hwnd, 46);
    }
    return height;
}

static RECT MarkupNoteWorkArea(HWND hwnd) {
    RECT work{};
    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{sizeof(info)};
    if (GetMonitorInfoW(monitor, &info)) {
        return info.rcWork;
    }
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    return work;
}

static void MarkupNotePlaceEdit(MarkupNotePopup* note, const MarkupNoteLayout& lay) {
    if (!note || !note->edit || !IsWindow(note->edit)) {
        return;
    }
    SetWindowPos(note->edit, nullptr, lay.editRc.x, lay.editRc.y, lay.editRc.dx, lay.editRc.dy,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    RECT inner{DpiScale(note->hwnd, 8), DpiScale(note->hwnd, 6), lay.editRc.dx - DpiScale(note->hwnd, 4),
               lay.editRc.dy - DpiScale(note->hwnd, 4)};
    SendMessageW(note->edit, EM_SETRECT, 0, (LPARAM)&inner);
}

static void MarkupNoteReflow(MarkupNotePopup* note, bool keepOnScreen) {
    if (!note || !note->hwnd) {
        return;
    }
    RECT wr{};
    GetWindowRect(note->hwnd, &wr);
    int width = wr.right - wr.left;
    int height = MarkupNoteWindowHeight(note->hwnd, note->colorsOpen);
    int left = wr.left;
    int top = wr.top;
    if (keepOnScreen) {
        RECT work = MarkupNoteWorkArea(note->hwnd);
        if (top + height > work.bottom) {
            top = work.bottom - height;
        }
        if (top < work.top) {
            top = work.top;
        }
        if (left + width > work.right) {
            left = work.right - width;
        }
        if (left < work.left) {
            left = work.left;
        }
    }
    // Size first, then move the editor, then paint once. A paint in between
    // would show the text field sitting on the color row.
    SetWindowPos(note->hwnd, nullptr, left, top, width, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
    UpdateFloatingPopupWindowRgn(note->hwnd, 12, false);
    MarkupNoteLayout lay = LayoutMarkupNote(note->hwnd, note);
    MarkupNoteRememberHits(note, lay);
    MarkupNotePlaceEdit(note, lay);
    InvalidateRect(note->hwnd, nullptr, FALSE);
}

static void MarkupNoteApplyColor(MarkupNotePopup* note, COLORREF color) {
    if (!note || !note->canColor || note->closing) {
        return;
    }
    color = MarkupNoteOpaque(color);
    if (MarkupNoteOpaque(note->accent) == color) {
        return;
    }
    AnnotationType type = MarkupNoteType(note);
    if (note->ebook && note->tab) {
        if (!EbookAnnotationSetColor(note->tab, note->ebook, color)) {
            return;
        }
        RememberEbookDrawStyle(note->ebook);
        RefreshEbookAnnotationColorIfSelected(note->tab, note->ebook);
        if (note->win && IsWindow(note->win->hwndCanvas)) {
            InvalidateRect(note->win->hwndCanvas, nullptr, FALSE);
        }
    } else if (note->annot && note->annot->pdfannot && note->tab) {
        if (!SetColor(note->annot, PdfAnnotationColorFromColorRef(color))) {
            return;
        }
        RememberPdfDrawStyle(note->annot);
        NotifyAnnotationsChanged(note->tab->editAnnotsWindow);
        RefreshAnnotationColorIfSelected(note->tab, note->annot);
        bool winOk = note->win && IsWindow(note->win->hwndCanvas) && note->win->CurrentTab() == note->tab;
        if (winOk) {
            MainWindowRerenderAnnotationChange(note->win, PageNo(note->annot),
                                               IsPdfTextMarkupAnnotation(note->annot) ? note->annot : nullptr);
            ToolbarUpdateStateForWindow(note->win, false);
        }
    } else {
        return;
    }
    note->accent = color;
    MarkupNoteBuildSwatches(note);
    if (note->hwnd) {
        InvalidateRect(note->hwnd, nullptr, FALSE);
    }
}

static void MarkupNoteToggleColors(MarkupNotePopup* note) {
    if (!note || !note->canColor || !note->hwnd || note->closing) {
        return;
    }
    if (!note->colorsOpen) {
        RECT wr{};
        GetWindowRect(note->hwnd, &wr);
        note->closedTop = wr.top;
        note->movedWhileOpen = false;
        note->colorsOpen = true;
        MarkupNoteReflow(note, true);
        return;
    }
    note->colorsOpen = false;
    note->hotSwatch = -1;
    note->pressedSwatch = -1;
    int restoreTop = !note->movedWhileOpen ? note->closedTop : -1;
    MarkupNoteReflow(note, false);
    if (restoreTop >= 0) {
        RECT wr{};
        GetWindowRect(note->hwnd, &wr);
        SetWindowPos(note->hwnd, nullptr, wr.left, restoreTop, wr.right - wr.left, wr.bottom - wr.top,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
        InvalidateRect(note->hwnd, nullptr, FALSE);
    }
}

static void PaintMarkupNoteCard(HWND hwnd, MarkupNotePopup* note, HDC hdcWnd) {
    Rect card = ClientRect(hwnd);
    DoubleBuffer buffer(hwnd, card);
    HDC hdc = buffer.GetDC();
    COLORREF bg = MarkupNoteSurface();
    int radius = DpiScale(hwnd, 12);
    FillFloatingPopupRoundedRect(hdc, card, radius, bg);
    StrokeFloatingPopupRoundedRect(hdc, card, radius, MarkupNoteEdge());

    MarkupNoteLayout lay = LayoutMarkupNote(hwnd, note);
    MarkupNoteRememberHits(note, lay);

    if (note && note->colorsOpen && lay.trayH > 0) {
        RECT line{lay.trayRc.x, lay.headerH, lay.trayRc.x + lay.trayRc.dx, lay.headerH + 1};
        ScopedGdiObj<HBRUSH> hair(CreateSolidBrush(FloatingPopupSeparatorColor()));
        FillRect(hdc, &line, hair);
    }

    if (note && (note->canColor || note->colorsOpen)) {
        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        if (note->canColor) {
            bool open = note->colorsOpen;
            DrawMarkupNotePigment(g, lay.pipRc, (float)lay.pipRc.dx, MarkupNotePipColor(note), open, note->pipHover,
                                  note->pipPressed, bg);
        }
        if (note->colorsOpen) {
            float pigment = (float)DpiScale(hwnd, 16);
            for (int i = 0; i < note->nSwatches; i++) {
                bool marked = MarkupNoteOpaque(note->swatch[i]) == MarkupNoteOpaque(note->accent);
                DrawMarkupNotePigment(g, lay.swatchRc[i], pigment, note->swatch[i], marked, i == note->hotSwatch,
                                      i == note->pressedSwatch, bg);
            }
        }
    }

    SetBkMode(hdc, TRANSPARENT);
    HFONT caption = note && note->captionFont ? note->captionFont : (note ? note->font : nullptr);
    HFONT old = caption ? (HFONT)SelectObject(hdc, caption) : nullptr;
    SetTextColor(hdc, FloatingPopupMutedTextColor());
    DrawTextW(hdc, _TRW("Note"), -1, &lay.titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    DrawTextW(hdc, _TRW("Enter closes, Shift+Enter for a new line"), -1, &lay.hintRc,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    if (old) {
        SelectObject(hdc, old);
    }

    if (note) {
        COLORREF ink = FloatingPopupTextColor();
        if (!note->closeHover) {
            ink = ThemeUsesDarkChrome() ? FloatingPopupMutedTextColor() : AccentColor(ink, -16);
        }
        if (note->closeHover) {
            int hover = DpiScale(hwnd, 16);
            Rect disc(lay.closeRc.x + (lay.closeRc.dx - hover) / 2, lay.closeRc.y + (lay.closeRc.dy - hover) / 2, hover,
                      hover);
            FillFloatingPopupRoundedRect(hdc, disc, hover, FloatingPopupCloseHoverBg(bg));
        }
        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::Color xc;
        xc.SetFromCOLORREF(ink);
        Gdiplus::Pen pen(xc, 1.f);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        float inset = (float)lay.closeRc.dx * 0.28f;
        float x0 = (float)lay.closeRc.x + inset;
        float y0 = (float)lay.closeRc.y + inset;
        float x1 = (float)lay.closeRc.x + (float)lay.closeRc.dx - inset;
        float y1 = (float)lay.closeRc.y + (float)lay.closeRc.dy - inset;
        g.DrawLine(&pen, x0, y0, x1, y1);
        g.DrawLine(&pen, x1, y0, x0, y1);
    }
    buffer.Flush(hdcWnd);
}

static LRESULT CALLBACK MarkupNoteProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* note = (MarkupNotePopup*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            auto created = (CREATESTRUCTW*)lp;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)created->lpCreateParams);
            return TRUE;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            PaintMarkupNoteCard(hwnd, note, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)wp;
            SetTextColor(dc, FloatingPopupTextColor());
            SetBkColor(dc, MarkupNoteSurface());
            return (LRESULT)(note && note->editBrush ? note->editBrush : GetStockObject(WHITE_BRUSH));
        }
        case WM_MOUSEMOVE:
            if (note && !note->closing) {
                Point pt{(int)(short)LOWORD(lp), (int)(short)HIWORD(lp)};
                if (note->dragArm) {
                    POINT cursor{};
                    GetCursorPos(&cursor);
                    RECT wr{};
                    GetWindowRect(hwnd, &wr);
                    int left = cursor.x - note->dragDx;
                    int top = cursor.y - note->dragDy;
                    int slack = DpiScale(hwnd, 4);
                    if (!note->dragging && (std::abs(left - wr.left) >= slack || std::abs(top - wr.top) >= slack)) {
                        note->dragging = true;
                        if (note->colorsOpen) {
                            note->movedWhileOpen = true;
                        }
                    }
                    if (note->dragging) {
                        SetWindowPos(hwnd, nullptr, left, top, wr.right - wr.left, wr.bottom - wr.top,
                                     SWP_NOZORDER | SWP_NOACTIVATE);
                    }
                    return 0;
                }
                MarkupNoteLayout lay = LayoutMarkupNote(hwnd, note);
                MarkupNoteRememberHits(note, lay);
                bool closeHot = note->closeRc.Contains(pt);
                bool pipHot = note->canColor && note->pipHit.Contains(pt);
                int hotSwatch = -1;
                if (note->colorsOpen) {
                    for (int i = 0; i < note->nSwatches; i++) {
                        if (note->swatchRc[i].Contains(pt)) {
                            hotSwatch = i;
                            break;
                        }
                    }
                }
                if (closeHot != note->closeHover || pipHot != note->pipHover || hotSwatch != note->hotSwatch) {
                    note->closeHover = closeHot;
                    note->pipHover = pipHot;
                    note->hotSwatch = hotSwatch;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    if (closeHot || pipHot || hotSwatch >= 0) {
                        TRACKMOUSEEVENT tme{};
                        tme.cbSize = sizeof(tme);
                        tme.dwFlags = TME_LEAVE;
                        tme.hwndTrack = hwnd;
                        TrackMouseEvent(&tme);
                    }
                }
            }
            return 0;
        case WM_MOUSELEAVE:
            if (note && !note->dragging && (note->closeHover || note->pipHover || note->hotSwatch >= 0)) {
                note->closeHover = false;
                note->pipHover = false;
                note->hotSwatch = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSEACTIVATE:
            // Clicking the title, the color disc, or a swatch must not take the
            // caret out of the note.
            if (note && note->edit && GetFocus() == note->edit) {
                return MA_NOACTIVATE;
            }
            return MA_ACTIVATE;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            if (note && !note->closing) {
                if (note->edit && IsWindow(note->edit) && GetFocus() != note->edit) {
                    SetFocus(note->edit);
                }
                Point pt{(int)(short)LOWORD(lp), (int)(short)HIWORD(lp)};
                MarkupNoteLayout lay = LayoutMarkupNote(hwnd, note);
                MarkupNoteRememberHits(note, lay);
                if (note->canColor && note->pipHit.Contains(pt)) {
                    note->pipPressed = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    SetCapture(hwnd);
                    return 0;
                }
                if (note->colorsOpen) {
                    for (int i = 0; i < note->nSwatches; i++) {
                        if (note->swatchRc[i].Contains(pt)) {
                            note->pressedSwatch = i;
                            InvalidateRect(hwnd, nullptr, FALSE);
                            SetCapture(hwnd);
                            return 0;
                        }
                    }
                }
                if (!note->closeRc.Contains(pt) && pt.y >= 0 && pt.y < lay.headerH) {
                    RECT wr{};
                    GetWindowRect(hwnd, &wr);
                    POINT cursor{};
                    GetCursorPos(&cursor);
                    note->dragArm = true;
                    note->dragging = false;
                    note->dragDx = cursor.x - wr.left;
                    note->dragDy = cursor.y - wr.top;
                    SetCapture(hwnd);
                }
            }
            return 0;
        case WM_LBUTTONUP:
            if (note && !note->closing) {
                Point pt{(int)(short)LOWORD(lp), (int)(short)HIWORD(lp)};
                bool pressedPip = note->pipPressed;
                int pressedSwatch = note->pressedSwatch;
                bool wasDrag = note->dragging;
                note->pipPressed = false;
                note->pressedSwatch = -1;
                note->dragArm = false;
                note->dragging = false;
                if (GetCapture() == hwnd) {
                    ReleaseCapture();
                }
                MarkupNoteLayout lay = LayoutMarkupNote(hwnd, note);
                MarkupNoteRememberHits(note, lay);
                if (wasDrag) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (pressedPip && note->pipHit.Contains(pt)) {
                    MarkupNoteToggleColors(note);
                    return 0;
                }
                if (pressedSwatch >= 0 && pressedSwatch < note->nSwatches &&
                    note->swatchRc[pressedSwatch].Contains(pt)) {
                    MarkupNoteApplyColor(note, note->swatch[pressedSwatch]);
                    return 0;
                }
                if (note->closeRc.Contains(pt)) {
                    CloseMarkupNotePopup(true);
                } else {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (note && (HWND)lp != hwnd) {
                note->dragArm = false;
                note->dragging = false;
                note->pipPressed = false;
                note->pressedSwatch = -1;
            }
            return 0;
        case WM_ACTIVATE:
            if (note && !note->closing && LOWORD(wp) == WA_INACTIVE) {
                HWND other = (HWND)lp;
                if (!other || (other != hwnd && !IsChild(hwnd, other))) {
                    CloseMarkupNotePopup(true);
                }
            }
            return 0;
        case WM_DESTROY:
            if (note) {
                MarkupNoteApply(note);
                if (gMarkupNote == note) {
                    gMarkupNote = nullptr;
                }
                note->hwnd = nullptr;
                MarkupNoteFree(note);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void ShowMarkupNotePopup(MainWindow* win, WindowTab* tab, Annotation* annot, EbookAnnotation* ebook, Point pt) {
    CloseMarkupNotePopup(true);
    if (!win || !tab || (!annot && !ebook)) {
        return;
    }
    HideSelectionToolbar(win);
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW cls{};
        cls.cbSize = sizeof(cls);
        cls.lpfnWndProc = MarkupNoteProc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = L"SumatraMarkupNote";
        registered = RegisterClassExW(&cls) != 0;
    }
    if (!registered) {
        return;
    }

    AnnotationType noteType = annot ? annot->type : EbookAnnotationGetType(ebook);
    COLORREF accent = 0;
    const char* raw = "";
    if (annot) {
        accent = ColorRefFromPdfAnnotationColor(GetColor(annot));
        TempStr contents = Contents(annot);
        raw = contents ? contents : "";
    } else {
        accent = EbookAnnotationGetColor(ebook);
        if (accent == kColorUnset) {
            accent = MarkupColorOrDefault(noteType);
        }
        const char* note = EbookAnnotationGetNote(ebook);
        raw = note ? note : "";
    }
    TempStr shown = str::ReplaceTemp(raw, "\n", "\r\n");

    auto* popup = new MarkupNotePopup();
    popup->win = win;
    popup->tab = tab;
    popup->annot = annot;
    popup->ebook = ebook;
    popup->canColor = AnnotationSupportsColor(noteType);
    popup->accent = accent;
    MarkupNoteBuildSwatches(popup);
    popup->editBrush = CreateSolidBrush(MarkupNoteSurface());
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    popup->font = CreateFontIndirectW(&metrics.lfMessageFont);
    LOGFONTW caption = metrics.lfMessageFont;
    if (caption.lfHeight < 0) {
        caption.lfHeight = (LONG)(caption.lfHeight * 0.86f);
    } else if (caption.lfHeight > 0) {
        caption.lfHeight = std::max(1L, (LONG)(caption.lfHeight * 0.86f));
    }
    popup->captionFont = CreateFontIndirectW(&caption);

    POINT origin{pt.x, pt.y};
    ClientToScreen(win->hwndCanvas, &origin);
    int width = DpiScale(win->hwndCanvas, 268);
    int height = DpiScale(win->hwndCanvas, 144);
    RECT work{};
    HMONITOR monitor = MonitorFromPoint(origin, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{sizeof(info)};
    if (GetMonitorInfoW(monitor, &info)) {
        work = info.rcWork;
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    }
    int left = origin.x;
    int top = origin.y + DpiScale(win->hwndCanvas, 18);
    if (left + width > work.right) {
        left = work.right - width;
    }
    if (top + height > work.bottom) {
        top = origin.y - height - DpiScale(win->hwndCanvas, 8);
    }
    if (left < work.left) {
        left = work.left;
    }
    if (top < work.top) {
        top = work.top;
    }

    gMarkupNote = popup;
    popup->hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"SumatraMarkupNote", _TRW("Note"), WS_POPUP | WS_CLIPCHILDREN,
                                  left, top, width, height, win->hwndFrame, nullptr, GetModuleHandleW(nullptr), popup);
    if (!popup->hwnd) {
        gMarkupNote = nullptr;
        MarkupNoteFree(popup);
        return;
    }
    UpdateFloatingPopupWindowRgn(popup->hwnd, 12, false);
    MarkupNoteLayout lay = LayoutMarkupNote(popup->hwnd, popup);
    MarkupNoteRememberHits(popup, lay);
    popup->edit = CreateWindowExW(0, L"EDIT", ToWStrTemp(shown),
                                  WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, lay.editRc.x,
                                  lay.editRc.y, lay.editRc.dx, lay.editRc.dy, popup->hwnd, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    if (popup->edit) {
        SetWindowTheme(popup->edit, L"", L"");
        SendMessageW(popup->edit, WM_SETFONT, (WPARAM)popup->font, FALSE);
        RECT inner{DpiScale(popup->hwnd, 8), DpiScale(popup->hwnd, 6), lay.editRc.dx - DpiScale(popup->hwnd, 4),
                   lay.editRc.dy - DpiScale(popup->hwnd, 4)};
        SendMessageW(popup->edit, EM_SETRECT, 0, (LPARAM)&inner);
        popup->editProc = (WNDPROC)SetWindowLongPtrW(popup->edit, GWLP_WNDPROC, (LONG_PTR)MarkupNoteEditProc);
        int len = GetWindowTextLengthW(popup->edit);
        SendMessageW(popup->edit, EM_SETSEL, len, len);
    }
    ShowWindow(popup->hwnd, SW_SHOW);
    if (popup->edit) {
        SetFocus(popup->edit);
    }
}

static void StopMarkupDoubleClickGesture(MainWindow* win) {
    win->mouseAction = MouseAction::None;
    win->dragStartPending = false;
    win->textDragPending = false;
    win->annotationBeingDragged = nullptr;
    if (GetCapture() == win->hwndCanvas) {
        ReleaseCapture();
    }
    DeleteOldSelectionInfo(win, true);
}

// Double-click writes a note. Text markup, shapes, ink, stamps, and comment
// pins share one card. Free text keeps the in-place editor, which runs first.
// A plain click still selects the words underneath a highlight.
static bool OpenTextMarkupNoteOnDoubleClick(MainWindow* win, Point pt) {
    DisplayModel* dm = win ? win->AsFixed() : nullptr;
    WindowTab* tab = win ? win->CurrentTab() : nullptr;
    if (!dm || !tab) {
        return false;
    }
    if (EbookAnnotationsSupported(tab)) {
        EbookAnnotation* ebook = EbookAnnotationsGetAt(tab, dm, pt);
        AnnotationType ebookType = ebook ? EbookAnnotationGetType(ebook) : AnnotationType::Unknown;
        if (ebook && ebookType != AnnotationType::FreeText && AnnotationTypeOpensNoteOnDoubleClick(ebookType)) {
            StopMarkupDoubleClickGesture(win);
            ShowMarkupNotePopup(win, tab, nullptr, ebook, pt);
            return true;
        }
    }
    Annotation* annot = PdfMarkupNoteBadgeAt(tab, dm, pt);
    if (!annot) {
        annot = dm->GetAnnotationAtPos(pt, nullptr);
    }
    if (!annot || annot->type == AnnotationType::FreeText || !AnnotationTypeOpensNoteOnDoubleClick(annot->type)) {
        return false;
    }
    StopMarkupDoubleClickGesture(win);
    ShowMarkupNotePopup(win, tab, annot, nullptr, pt);
    return true;
}

static void OnMouseLeftButtonDblClk(MainWindow* win, int x, int y, WPARAM key) {
    if (PolyLineToolActive(win)) {
        win->mouseAction = MouseAction::None;
        win->dragStartPending = false;
        if (GetCapture() == win->hwndCanvas) {
            ReleaseCapture();
        }
        win->annotCreatePolyIgnoreUp = true;
        if (win->annotCreateInkPoints.len >= 2) {
            CommitPolyLine(win);
        } else {
            ScheduleRepaint(win, 0);
        }
        return;
    }
    if (StartFreeTextInPlaceEditAt(win, Point{x, y})) {
        win->mouseAction = MouseAction::None;
        win->dragStartPending = false;
        win->annotationBeingDragged = nullptr;
        if (GetCapture() == win->hwndCanvas) {
            ReleaseCapture();
        }
        return;
    }
    if (OpenTextMarkupNoteOnDoubleClick(win, Point{x, y})) {
        return;
    }
    // lf("Left button clicked on %d %d", x, y);
    auto isLeft = bit::IsMaskSet(key, (WPARAM)MK_LBUTTON);
    if (gGlobalPrefs->enableTeXEnhancements && !gDisableInteractiveInverseSearch && isLeft) {
        bool dontSelect = OnInverseSearch(win, x, y);
        if (dontSelect) {
            return;
        }
    }

    DisplayModel* dm = win->AsFixed();
    // note: before 3.5 double-click used to turn 2 pages
    // OnMouseLeftButtonDown(win, x, y, key);
    Point mousePos = Point(x, y);
    // Double-click may load text on demand (same as single-click selection).
    bool isOverText = dm->IsOverText(mousePos, true);

    int elementPageNo = -1;
    IPageElement* pageEl = dm->GetElementAtPos(mousePos, &elementPageNo, true);
    if (isOverText && gGlobalPrefs->enableDoubleClickWordLookup) {
        SuspendFindEngineAccess(win);
        int pageNo = dm->GetPageNoByPoint(mousePos);
        if (win->ctrl->ValidPageNo(pageNo)) {
            PointF pt = dm->CvtFromScreen(mousePos, pageNo);
            if (EngineIsFixedLayoutEbook(dm->GetEngine()) && ShowEbookWordLookupAt(win, dm, pageNo, pt, mousePos)) {
                UpdateTextSelection(win, false);
                ScheduleRepaint(win, 0);
                return;
            }
            if (ShowChineseWordLookupAt(win, dm->textSelection, dm->GetEngine(), pageNo, pt, mousePos)) {
                UpdateTextSelection(win, false);
                ScheduleRepaint(win, 0);
                return;
            }
            dm->textSelection->SelectWordAt(pageNo, pt.x, pt.y);
            UpdateTextSelection(win, false);
            ScheduleRepaint(win, 0);
            bool isTextOnly = false;
            TempStr selWord = GetSelectedTextTemp(win->CurrentTab(), "\r\n", isTextOnly);
            if (isTextOnly && selWord) {
                ShowWordLookup(win, selWord, mousePos);
            }
        }
        return;
    }

    if (!pageEl) {
        if (isLeft && !isOverText && !win->presentation) {
            ReadAloudHandleCanvasDoubleClick(win);
        }
        return;
    }
    if (pageEl->Is(kindPageElementDest)) {
        if (!IsPageElementLinkReachable(win->ctrl, pageEl)) {
            return;
        }
        // speed up navigation in a file where navigation links are in a fixed position
        OnMouseLeftButtonDown(win, x, y, key);
    } else if (pageEl->Is(kindPageElementImage)) {
        // select an image that could be copied to the clipboard
        Rect rc = dm->CvtToScreen(elementPageNo, pageEl->GetRect());

        // an image covering (almost) the whole page is likely a scanned page or
        // a background; treat it like empty area i.e. toggle read-aloud
        Rect rcPage = dm->CvtToScreen(elementPageNo, dm->GetEngine()->PageMediabox(elementPageNo));
        i64 imgArea = (i64)rc.dx * (i64)rc.dy;
        i64 pageArea = (i64)rcPage.dx * (i64)rcPage.dy;
        // full-bleed image: same as empty canvas for read-aloud pause/continue
        if (pageArea > 0 && imgArea * 100 >= pageArea * 85) {
            if (isLeft && !isOverText && !win->presentation) {
                ReadAloudHandleCanvasDoubleClick(win);
            }
            return;
        }

        if (isLeft && !isOverText && !win->presentation && !IsCtrlPressed() && !IsShiftPressed() && !IsAltPressed() &&
            ShowPageImagePreview(win, pageEl, elementPageNo)) {
            return;
        }
        DeleteOldSelectionInfo(win, true);
        win->CurrentTab()->selectionOnPage = SelectionOnPage::FromRectangle(dm, rc);
        win->showSelection = win->CurrentTab()->selectionOnPage != nullptr;
        ScheduleRepaint(win, 0);
    }
}

static void OnMouseMiddleButtonDown(MainWindow* win, int x, int y, WPARAM) {
    // Handle message by recording placement then moving document as mouse moves.

    switch (win->mouseAction) {
        case MouseAction::None:
            win->mouseAction = MouseAction::Scrolling;

            win->dragStartPending = true;
            // record current mouse position, the farther the mouse is moved
            // from this position, the faster we scroll the document
            win->dragStart = Point(x, y);
            SetCursorCached(IDC_SIZEALL);
            break;

        case MouseAction::Scrolling:
            win->mouseAction = MouseAction::None;
            break;
    }
}

static void OnMouseMiddleButtonUp(MainWindow* win, int x, int y, WPARAM) {
    switch (win->mouseAction) {
        case MouseAction::Scrolling:
            if (!win->dragStartPending) {
                win->mouseAction = MouseAction::None;
                SetCursorCached(IDC_ARROW);
                break;
            }
    }
}

static void OnMouseRightButtonDown(MainWindow* win, int x, int y) {
    // lf("Right button clicked on %d %d", x, y);
    if (PolyLineToolActive(win) && win->annotCreateInkPoints.len > 0) {
        win->dragStart = Point(x, y);
        win->dragStartPending = true;
        win->annotCreatePolyRightClick = true;
        return;
    }
    if (MouseAction::Scrolling == win->mouseAction) {
        win->mouseAction = MouseAction::None;
    } else if (win->mouseAction != MouseAction::None) {
        return;
    }
    ReportIf(!win->AsFixed());

    HwndSetFocus(win->hwndFrame);

    win->dragStartPending = true;
    win->dragStart = Point(x, y);

    StartMouseDrag(win, x, y, true);
}

static void OnMouseRightButtonUp(MainWindow* win, int x, int y, WPARAM key) {
    ReportIf(!win->AsFixed());
    if (win->annotCreatePolyRightClick) {
        win->annotCreatePolyRightClick = false;
        bool didDrag = !win->dragStartPending || IsDragDistance(x, win->dragStart.x, y, win->dragStart.y);
        win->dragStartPending = false;
        if (!didDrag) {
            if (win->annotCreateInkPoints.len >= 2) {
                CommitPolyLine(win);
            } else {
                ClearPolyLineDraft(win);
                ScheduleRepaint(win, 0);
            }
        }
        return;
    }
    if (!IsRightDragging(win)) {
        return;
    }

    int isDragXOrY = IsDragDistance(x, win->dragStart.x, y, win->dragStart.y);
    bool didDragMouse = !win->dragStartPending || isDragXOrY;
    StopMouseDrag(win, x, y, !didDragMouse);

    win->mouseAction = MouseAction::None;
    win->dragPanPageNo = 0;

    if (didDragMouse) {
        /* pass */;
    } else if (PM_ENABLED == win->presentation) {
        if ((key & MK_CONTROL)) {
            OnWindowContextMenu(win, x, y);
        } else if ((key & MK_SHIFT)) {
            win->ctrl->GoToNextPage();
            ReadAloudOnUserViewChanged(win);
        } else {
            win->ctrl->GoToPrevPage();
            ReadAloudOnUserViewChanged(win);
        }
    }
    /* return from white/black screens in presentation mode */
    else if (PM_BLACK_SCREEN == win->presentation || PM_WHITE_SCREEN == win->presentation) {
        win->ChangePresentationMode(PM_ENABLED);
    } else {
        OnWindowContextMenu(win, x, y);
    }
}

static void OnMouseRightButtonDblClick(MainWindow* win, int x, int y, WPARAM key) {
    if (win->presentation && !(key & ~MK_RBUTTON)) {
        // in presentation mode, right clicks turn the page,
        // make two quick right clicks (AKA one double-click) turn two pages
        OnMouseRightButtonDown(win, x, y);
        return;
    }
}

#ifdef DRAW_PAGE_SHADOWS
#define BORDER_SIZE 1
#define SHADOW_OFFSET 4
static void PaintPageFrameAndShadow(HDC hdc, Rect& bounds, Rect& pageRect, bool presentation, COLORREF colDocBg) {
    // Frame info
    Rect frame = bounds;
    frame.Inflate(BORDER_SIZE, BORDER_SIZE);

    // Shadow info
    Rect shadow = frame;
    shadow.Offset(SHADOW_OFFSET, SHADOW_OFFSET);
    if (frame.x < 0) {
        // the left of the page isn't visible, so start the shadow at the left
        int diff = std::min(-pageRect.x, SHADOW_OFFSET);
        shadow.x -= diff;
        shadow.dx += diff;
    }
    if (frame.y < 0) {
        // the top of the page isn't visible, so start the shadow at the top
        int diff = std::min(-pageRect.y, SHADOW_OFFSET);
        shadow.y -= diff;
        shadow.dy += diff;
    }

    // Draw shadow
    if (!presentation) {
        AutoDeleteBrush brush = CreateSolidBrush(COL_PAGE_SHADOW);
        FillRect(hdc, &shadow.ToRECT(), brush);
    }

    // Draw frame
    ScopedGdiObj<HPEN> pe(CreatePen(PS_SOLID, 1, presentation ? TRANSPARENT : COL_PAGE_FRAME));
    AutoDeleteBrush brush = CreateSolidBrush(ThemeCanvasBackgroundColor());
    SelectObject(hdc, pe);
    SelectObject(hdc, brush);
    Rectangle(hdc, frame.x, frame.y, frame.x + frame.dx, frame.y + frame.dy);
}
#else
static void PaintPageFrameAndShadow(HDC hdc, Rect& bounds, Rect&, bool, COLORREF colDocBg) {
    AutoDeletePen pen(CreatePen(PS_NULL, 0, 0));
    AutoDeleteBrush brush(CreateSolidBrush(colDocBg));
    ScopedSelectPen restorePen(hdc, pen);
    ScopedSelectObject restoreBrush(hdc, brush);
    Rectangle(hdc, bounds.x, bounds.y, bounds.x + bounds.dx + 1, bounds.y + bounds.dy + 1);
}
#endif

/* debug code to visualize links (can block while rendering) */
static void PaintUnreachablePageLinks(MainWindow* win, HDC hdc, DisplayModel* dm) {
    if (!win || !win->ctrl || !dm) {
        return;
    }
    EngineBase* engine = dm->GetEngine();
    if (!engine || !EngineIsProgressiveEbookLoading(engine)) {
        return;
    }

    Rect viewPortRect(Point(), dm->GetViewPort().Size());
    COLORREF disabledCol = ThemeReadingTextDisabledColor();
    Gdiplus::Graphics gs(hdc);
    Gdiplus::SolidBrush brush(
        Gdiplus::Color(160, GetRValue(disabledCol), GetGValue(disabledCol), GetBValue(disabledCol)));

    for (int pageNo = 1; pageNo <= dm->PageCount(); pageNo++) {
        PageInfo* pi = dm->GetPageInfo(pageNo);
        if (!pi || !pi->isShown || pi->visibleRatio == 0.0) {
            continue;
        }
        Vec<IPageElement*> els = engine->GetElements(pageNo);
        for (IPageElement* el : els) {
            if (!el || !el->Is(kindPageElementDest)) {
                continue;
            }
            if (IsPageElementLinkReachable(win->ctrl, el)) {
                continue;
            }
            Rect rect = dm->CvtToScreen(pageNo, el->GetRect());
            Rect isect = viewPortRect.Intersect(rect);
            if (isect.IsEmpty()) {
                continue;
            }
            gs.FillRectangle(&brush, (Gdiplus::REAL)isect.x, (Gdiplus::REAL)isect.y, (Gdiplus::REAL)isect.dx,
                             (Gdiplus::REAL)isect.dy);
        }
    }
}

static void DebugShowLinks(DisplayModel* dm, HDC hdc) {
    if (!gGlobalPrefs->showLinks) {
        return;
    }

    Rect viewPortRect(Point(), dm->GetViewPort().Size());

    ScopedSelectObject autoPen(hdc, CreatePen(PS_SOLID, 1, RGB(0x00, 0x00, 0xff)), true);

    for (int pageNo = dm->PageCount(); pageNo >= 1; --pageNo) {
        PageInfo* pi = dm->GetPageInfo(pageNo);
        if (!pi || !pi->isShown || 0.0 == pi->visibleRatio) {
            continue;
        }

        Vec<IPageElement*> els = dm->GetEngine()->GetElements(pageNo);

        for (auto& el : els) {
            if (el->Is(kindPageElementImage)) {
                continue;
            }
            Rect rect = dm->CvtToScreen(pageNo, el->GetRect());
            Rect isect = viewPortRect.Intersect(rect);
            if (!isect.IsEmpty()) {
                isect.Inflate(2, 2);
                DrawRect(hdc, isect);
            }
        }
    }

    if (false && dm->GetZoomVirtual() == kZoomFitContent) {
        // also display the content box when fitting content
        for (int pageNo = dm->PageCount(); pageNo >= 1; --pageNo) {
            PageInfo* pi = dm->GetPageInfo(pageNo);
            if (!pi->isShown || 0.0 == pi->visibleRatio) {
                continue;
            }

            auto cbbox = dm->GetEngine()->PageContentBox(pageNo);
            Rect rect = dm->CvtToScreen(pageNo, cbbox);
            DrawRect(hdc, rect);
        }
    }
}

// cf. https://web.archive.org/web/20140201011540/http://forums.fofou.org/sumatrapdf/topic?id=3183580&comments=15
static void GetGradientColor(COLORREF a, COLORREF b, float perc, TRIVERTEX* tv) {
    u8 ar, ag, ab;
    u8 br, bg, bb;
    UnpackColor(a, ar, ag, ab);
    UnpackColor(b, br, bg, bb);

    tv->Red = (COLOR16)((ar + perc * (br - ar)) * 256);
    tv->Green = (COLOR16)((ag + perc * (bg - ag)) * 256);
    tv->Blue = (COLOR16)((ab + perc * (bb - ab)) * 256);
}

// Draw a border around selected annotation
static bool gDrawOldStyleAnnotationRect = false;

NO_INLINE static void PaintCurrentEditAnnotationMark(WindowTab* tab, HDC hdc, DisplayModel* dm) {
    if (!tab) {
        return;
    }
    Annotation* annot = tab->selectedAnnotation;
    if (!annot) {
        return;
    }
    // The in-place editor draws the free-text box. The transform frame waits
    // until editing has ended and the mark is clicked again.
    if (FreeTextInPlaceEditMatches(annot, nullptr)) {
        return;
    }
    int pageNo = annot->pageNo;
    if (!dm->PageVisible(pageNo)) {
        // CvtToScreen() might not work if page is not visible because
        // it might not have zoom etc. calculated yet
        return;
    }
    bool canResize = AnnotationCanBeResized(annot->type);

    Rect rect = dm->CvtToScreen(pageNo, GetRect(annot));
    if (tab->editAnnotsWindow && !tab->didScrollToSelectedAnnotation) {
        dm->ScrollScreenToRect(pageNo, rect);
        tab->didScrollToSelectedAnnotation = true;
    }
    Rect frame = AnnotationFrameOnScreen(tab->win, annot);
    if (frame.IsEmpty()) {
        return;
    }

    Gdiplus::Graphics gs(hdc);
    // UnitDisplay follows the monitor DPI and draws the squares away from the
    // pixel hit test. Mouse coordinates are canvas pixels.
    gs.SetPageUnit(Gdiplus::UnitPixel);

    if (gDrawOldStyleAnnotationRect) {
        Gdiplus::Color col = GdiRgbFromCOLORREF(0xff3333); // blue
        Gdiplus::Color colHatch2((Gdiplus::ARGB)Gdiplus::Color::Yellow);
        Gdiplus::HatchBrush br(Gdiplus::HatchStyleCross, colHatch2, col);
        Gdiplus::Pen pen(&br, 4);
        gs.DrawRectangle(&pen, frame.x, frame.y, frame.dx, frame.dy);
    } else {
        Gdiplus::Color blue(255, 0, 80, 200);
        Gdiplus::Pen pen(blue, 2);
        pen.SetDashStyle(Gdiplus::DashStyleDot);
        gs.DrawRectangle(&pen, frame.x, frame.y, frame.dx, frame.dy);
    }

    if (!canResize) {
        return;
    }

    // Draw resize handles. Same rectangles GetResizeHandleAt() tests.
    Gdiplus::SolidBrush handleBrush(Gdiplus::Color(255, 255, 255, 255)); // White
    Gdiplus::Pen handlePen(Gdiplus::Color(255, 0, 0, 0), 1);             // Black
    ResizeHandle handles[] = {
        ResizeHandle::TopLeft,     ResizeHandle::Top,    ResizeHandle::TopRight,   ResizeHandle::Right,
        ResizeHandle::BottomRight, ResizeHandle::Bottom, ResizeHandle::BottomLeft, ResizeHandle::Left,
    };
    for (ResizeHandle handle : handles) {
        Rect hr = AnnotHandleRect(frame, handle);
        gs.FillRectangle(&handleBrush, hr.x, hr.y, hr.dx, hr.dy);
        gs.DrawRectangle(&handlePen, hr.x, hr.y, hr.dx, hr.dy);
    }
}

static bool DrawDocument(MainWindow* win, HDC hdc, RECT* rcArea, bool* viewportRendered, bool* viewportFailed) {
    ReportIf(!win->AsFixed());
    if (!win->AsFixed()) {
        return false;
    }
    DisplayModel* dm = win->AsFixed();
    // logf("DrawDocument RenderCache:\n");

    auto* engine = dm->GetEngine();
    bool isImage = engine->IsImageCollection();
    // Images and comic books sit on the canvas without a page frame or shadow.
    // Presentation still uses black; otherwise the canvas follows the theme
    // unless ComicBookUI/ImageUI WindowBgCol names a color.
    bool paintOnBlackWithoutShadow = win->presentation || isImage;
    bool isEbook = engine->kind == kindEngineMupdf && !EngineMupdfIsFixedPageDocument(engine);
    bool isReflowableEbook = isEbook || engine->kind == kindEngineMobi || engine->kind == kindEngineEpub ||
                             engine->kind == kindEngineFb2 || engine->kind == kindEnginePdb ||
                             engine->kind == kindEngineHtml || engine->kind == kindEngineTxt;
    bool isPdf = EngineMupdfIsFixedPageDocument(engine) || engine->kind == kindEngineDjVu;
    COLORREF colDocBg;
    COLORREF colDocTxt = ThemeDocumentColors(colDocBg);
    if (isImage) {
        if (win->presentation) {
            colDocBg = 0x0;
            colDocTxt = 0xffffff;
        } else {
            colDocBg = ThemeCanvasBackgroundColor();
            colDocTxt = ThemeWindowTextColor();
        }
        ParsedColor* bgOverride = nullptr;
        if (engine->kind == kindEngineComicBooks) {
            bgOverride = GetPrefsColor(gGlobalPrefs->comicBookUI.windowBgCol);
        } else {
            bgOverride = GetPrefsColor(gGlobalPrefs->imageUI.windowBgCol);
        }
        if (bgOverride->parsedOk) {
            colDocBg = bgOverride->col;
        }
    } else if (isReflowableEbook) {
        if (engine->kind == kindEngineMobi) {
            // Match EngineEbook::RenderPage so canvas margins do not contrast with tiles.
            PdfDocumentColorMode docMode = GetPdfDocumentColorMode();
            if (docMode == PdfDocumentColorMode::Light) {
                colDocBg = RgbToCOLORREF(0xFFFFFF);
            } else if (ThemePageUsesDarkPaper() || ThemeUsesEyeCareChrome() || ThemeUsesCustomLightPaper()) {
                ThemePageRenderColors(colDocBg, true);
            } else {
                colDocBg = RgbToCOLORREF(0xFFFFFF);
            }
        } else {
            PdfDocumentColorMode docMode = GetPdfDocumentColorMode();
            ParsedColor* bgOverride = GetPrefsColor(gGlobalPrefs->eBookUI.windowBgCol);
            if (bgOverride->parsedOk) {
                colDocBg = bgOverride->col;
            } else if (docMode == PdfDocumentColorMode::Light) {
                colDocBg = RgbToCOLORREF(0xFFFFFF);
            } else if (ThemePageUsesDarkPaper()) {
                ThemePageRenderColors(colDocBg, true);
            } else if (!ThemeUsesOriginalPageColors()) {
                colDocBg = ThemeCanvasBackgroundColor();
            } else {
                colDocBg = RgbToCOLORREF(0xFFFFFF);
            }
        }
    } else if (isPdf) {
        ParsedColor* bgOverride = GetPrefsColor(gGlobalPrefs->fixedPageUI.windowBgCol);
        if (bgOverride->parsedOk) {
            colDocBg = bgOverride->col;
        }
    }

    // per-document background color from FileState overrides everything
    WindowTab* curTab = win->CurrentTab();
    if (curTab && curTab->bgColorCheckered) {
        colDocBg = kColorUnset;
    } else if (curTab && curTab->bgColor != kColorUnset) {
        colDocBg = curTab->bgColor;
    }

    bool shouldPaint = false;
    auto* gcols = gGlobalPrefs->fixedPageUI.gradientColors;
    auto nGCols = gcols->size();
    auto paintBgOrCheckerboard = [&](COLORREF col, RECT* rc) {
        if (col == kColorUnset) {
            PaintCheckerboard(hdc, rc->left, rc->top, rc->right - rc->left, rc->bottom - rc->top);
        } else {
            AutoDeleteBrush brush = CreateSolidBrush(col);
            FillRect(hdc, rc, brush);
        }
    };

    // Always clear the full back-buffer first. The buffer is shared across tabs
    // and Flush() only blits ps.rcPaint to the screen; partial DrawDocument
    // updates used to leave a previous PDF page-frame row at a different Y than
    // the current EPUB layout when Flush copied the whole buffer.
    Rect canvas = win->canvasRc;
    if (!canvas.IsEmpty()) {
        RECT fullRc = ToRECT(canvas);
        paintBgOrCheckerboard(colDocBg, &fullRc);
    } else {
        paintBgOrCheckerboard(colDocBg, rcArea);
    }
    shouldPaint = true;

    // FindPositionGutterWidth is zero: hit marks are inside the scrollbar.
    // The clip still keeps page paint inside the canvas.
    int savedDC = SaveDC(hdc);
    IntersectClipRect(hdc, canvas.x, canvas.y, canvas.x + std::max(0, canvas.dx - FindPositionGutterWidth(win)),
                      canvas.y + canvas.dy);

    if (!paintOnBlackWithoutShadow && colDocBg != kColorUnset && nGCols > 0) {
        COLORREF colors[3];
        colors[0] = ParseColor(gcols->at(0), WIN_COL_WHITE);
        if (nGCols == 1) {
            colors[1] = colors[2] = colors[0];
        } else if (nGCols == 2) {
            colors[2] = ParseColor(gcols->at(1), WIN_COL_WHITE);
            colors[1] =
                RGB((GetRed(colors[0]) + GetRed(colors[2])) / 2, (GetGreen(colors[0]) + GetGreen(colors[2])) / 2,
                    (GetBlue(colors[0]) + GetBlue(colors[2])) / 2);
        } else {
            colors[1] = ParseColor(gcols->at(1), WIN_COL_WHITE);
            colors[2] = ParseColor(gcols->at(2), WIN_COL_WHITE);
        }
        Size size = dm->GetCanvasSize();
        float percTop = 1.0F * dm->GetViewPort().y / size.dy;
        float percBot = 1.0F * dm->GetViewPort().BR().y / size.dy;
        if (!IsContinuous(dm->GetDisplayMode())) {
            percTop += dm->CurrentPageNo() - 1;
            percTop /= dm->PageCount();
            percBot += dm->CurrentPageNo() - 1;
            percBot /= dm->PageCount();
        }
        Size vp = dm->GetViewPort().Size();
        TRIVERTEX tv[4] = {{0, 0}, {vp.dx, vp.dy / 2}, {0, vp.dy / 2}, {vp.dx, vp.dy}};
        GRADIENT_RECT gr[2] = {{0, 1}, {2, 3}};

        COLORREF col0 = colors[0];
        COLORREF col1 = colors[1];
        COLORREF col2 = colors[2];
        if (percTop < 0.5F) {
            GetGradientColor(col0, col1, 2 * percTop, &tv[0]);
        } else {
            GetGradientColor(col1, col2, 2 * (percTop - 0.5F), &tv[0]);
        }

        if (percBot < 0.5f) {
            GetGradientColor(col0, col1, 2 * percBot, &tv[3]);
        } else {
            GetGradientColor(col1, col2, 2 * (percBot - 0.5F), &tv[3]);
        }

        bool needCenter = percTop < 0.5F && percBot > 0.5F;
        if (needCenter) {
            GetGradientColor(col1, col1, 0, &tv[1]);
            GetGradientColor(col1, col1, 0, &tv[2]);
            tv[1].y = tv[2].y = (LONG)((0.5F - percTop) / (percBot - percTop) * vp.dy);
        } else {
            gr[0].LowerRight = 3;
        }
        // TODO: disable for less than about two screen heights?
        ULONG nMesh = 1;
        if (needCenter) {
            nMesh = 2;
        }
        GradientFill(hdc, tv, dimof(tv), gr, nMesh, GRADIENT_FILL_RECT_V);
    }

    bool rendering = false;
    bool complete = true;
    Rect screen(Point(), dm->GetViewPort().Size());
    int firstFrameY = -1;
    int visiblePageCount = 0;

    bool isRtl = IsUIRtl();
    int paintFrom = 1;
    int paintTo = dm->PageCount();
    if (dm->visibleScanTo >= dm->visibleScanFrom && dm->visibleScanFrom >= 1) {
        paintFrom = dm->visibleScanFrom;
        paintTo = dm->visibleScanTo;
    }
    for (int pageNo = paintFrom; pageNo <= paintTo; ++pageNo) {
        PageInfo* pi = dm->GetPageInfo(pageNo);
        if (!pi || 0.0F == pi->visibleRatio) {
            continue;
        }
        visiblePageCount++;
        if (firstFrameY < 0) {
            firstFrameY = pi->pageOnScreen.y;
        }
        ReportIf(!pi->isShown);
        if (!pi->isShown) {
            complete = false;
            continue;
        }

        Rect bounds = pi->pageOnScreen.Intersect(screen);
        // don't paint the frame background for images
        // Reflowable ebooks paint edge-to-edge; a PDF-style page frame leaves a bright
        // row when theme/tiles disagree (e.g. MOBI dark tiles under light margins).
        if (!isReflowableEbook) {
            Rect r = pi->pageOnScreen;
            auto presMode = win->presentation;
            PaintPageFrameAndShadow(hdc, bounds, r, presMode, colDocBg);
        }

        // check if this page is known to have failed rendering
        if (pi->failedToRender) {
            *viewportFailed = true;
            shouldPaint = true;
            HFONT fontRightTxt = CreateSimpleFont(hdc, "MS Shell Dlg", 14);
            HGDIOBJ hPrevFont = SelectObject(hdc, fontRightTxt);
            auto prevCol = SetTextColor(hdc, colDocTxt);
            DrawCenteredText(hdc, bounds, _TRA("Couldn't render the page"), isRtl);
            SetTextColor(hdc, prevCol);
            SelectObject(hdc, hPrevFont);
            continue;
        }

        bool renderOutOfDateCue = false;
        int renderDelay = gRenderCache->Paint(hdc, bounds, dm, pageNo, pi, &renderOutOfDateCue);
        if (renderOutOfDateCue) {
            complete = false;
        }
        if (renderDelay == 0) {
            shouldPaint = true;
        }
        if (renderDelay != 0) {
            HFONT fontRightTxt = CreateSimpleFont(hdc, "MS Shell Dlg", 14);
            HGDIOBJ hPrevFont = SelectObject(hdc, fontRightTxt);
            if (renderDelay != RENDER_DELAY_FAILED) {
                if (renderDelay < REPAINT_MESSAGE_DELAY_IN_MS) {
                    ScheduleRepaint(win, REPAINT_MESSAGE_DELAY_IN_MS / 4);
                } else {
                    SetTextColor(hdc, colDocTxt);
                    DrawCenteredText(hdc, bounds, _TRA("Please wait - rendering..."), isRtl);
                }
                rendering = true;
            } else {
                *viewportFailed = true;
                shouldPaint = true;
                auto prevCol = SetTextColor(hdc, colDocTxt);
                DrawCenteredText(hdc, bounds, _TRA("Couldn't render the page"), isRtl);
                SetTextColor(hdc, prevCol);
            }
            SelectObject(hdc, hPrevFont);
            continue;
        }

        EbookAnnotationsPaintPage(win->CurrentTab(), hdc, dm, pageNo);
        // Drop the stand-in once the fresh tile already contains the change.
        // Painting a new stroke on that same frame draws it twice. A deleted
        // mark stays in the old bitmap, so its cover stays until that tile is gone.
        WindowTab* overlayTab = win->CurrentTab();
        bool pageStale = false;
        bool haveStandIn =
            overlayTab && (!overlayTab->pdfMarkupOverlays.empty() || !overlayTab->pdfDeletedAnnotCovers.empty());
        if (haveStandIn) {
            pageStale = gRenderCache->PageNeedsMarkupOverlay(dm, pageNo);
            for (auto& entry : overlayTab->pdfMarkupOverlays) {
                if (entry.pageNo == pageNo && entry.trackingMarkupHeight) pageStale = true;
            }
            if (!pageStale) {
                ClearPdfMarkupOverlayForPage(overlayTab, pageNo);
                ClearPdfDeletedAnnotCoversForPage(overlayTab, pageNo);
            }
        }
        if (pageStale && overlayTab && !overlayTab->pdfMarkupOverlays.empty()) {
            PaintPdfMarkupOverlayPage(overlayTab, hdc, dm, pageNo);
        }
        if (pageStale) {
            PaintPdfDeletedAnnotCoversPage(overlayTab, hdc, dm, pageNo);
        }
        PaintPdfMarkupNoteBadgesPage(win->CurrentTab(), hdc, dm, pageNo);
        PaintPrintedTocOverlay(hdc, dm, pageNo);
    }

    WindowTab* tab = win->CurrentTab();
    PaintAnnotationResizePreview(win, hdc, dm);
    PaintCurrentEditAnnotationMark(tab, hdc, dm);

    // draw highlight rectangle around element under cursor during context menu
    if (win->contextMenuHighlightPageNo > 0 && dm->PageVisible(win->contextMenuHighlightPageNo)) {
        Rect rc = dm->CvtToScreen(win->contextMenuHighlightPageNo, win->contextMenuHighlightRect);
        Gdiplus::Graphics gs(hdc);
        Gdiplus::Color col(128, 0, 100, 255);
        Gdiplus::Pen pen(col, 2);
        gs.DrawRectangle(&pen, rc.x, rc.y, rc.dx, rc.dy);
    }

    PaintAnnotCreatePreview(win, dm, hdc);
    PaintPlaceIconHover(win, dm, hdc);
    HandwrittenSignaturePaintPreview(hdc, win);

    PaintAllFindMatches(win, hdc);
    // Search matches and the user's text selection are independent layers.
    // The latter must still be painted when all find matches are visible.
    if (win->showSelection) {
        PaintSelection(win, hdc);
    }
    // keep the floating selection toolbar aligned with the selection while
    // scrolling/zooming; hides itself when the selection is gone or off-screen
    UpdateSelectionToolbarPosition(win);

    PaintReadAloudHighlight(win, hdc);
    MediaOverlayOnCanvasPaint(win, hdc);
    PdfPageAudioOnCanvasPaint(win, hdc);

    if (win->fwdSearchMark.show) {
        PaintForwardSearchMark(win, hdc);
    }

    if (!rendering) {
        PaintUnreachablePageLinks(win, hdc, dm);
        DebugShowLinks(dm, hdc);
    }
    RestoreDC(hdc, savedDC);
    // Hit marks live in the scrollbar window, which is clipped out of this paint.
    if (IsFindUIVisible(win)) {
        OverlayScrollbarRedraw(win->overlayScrollV);
    }
    *viewportRendered = complete && !rendering && !*viewportFailed && visiblePageCount > 0;
    return shouldPaint;
}

static void SubtractWindowFromRegion(HRGN rgn, HWND hwnd, HWND canvas) {
    if (!hwnd || hwnd == canvas || !IsWindowVisible(hwnd)) {
        return;
    }
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr)) {
        return;
    }
    MapWindowPoints(HWND_DESKTOP, canvas, (POINT*)&wr, 2);
    HRGN hole = CreateRectRgnIndirect(&wr);
    if (!hole) {
        return;
    }
    CombineRgn(rgn, rgn, hole, RGN_DIFF);
    DeleteObject(hole);
}

// A fullscreen canvas is the monitor. The paint region omits the taskbar
// strip, a toolbar overlay, and child scrollbars. The new font is on screen
// once that visible page has been presented.
static bool PaintCoversVisibleViewport(MainWindow* win, const RECT& rcPaint, Rect viewport) {
    HWND canvas = win->hwndCanvas;
    Rect required = viewport.Intersect(ClientRect(canvas));
    if (required.IsEmpty()) {
        return true;
    }

    RECT screen = ToRECT(required);
    MapWindowPoints(canvas, HWND_DESKTOP, (POINT*)&screen, 2);
    Rect work = GetWorkAreaRect(WindowRect(win->hwndFrame), win->hwndFrame);
    RECT onScreen{};
    RECT workRc = ToRECT(work);
    if (!IntersectRect(&onScreen, &screen, &workRc)) {
        return true;
    }
    MapWindowPoints(HWND_DESKTOP, canvas, (POINT*)&onScreen, 2);
    required = ToRect(onScreen);
    if (required.IsEmpty()) {
        return true;
    }

    HRGN visible = CreateRectRgn(required.x, required.y, required.Right(), required.Bottom());
    if (!visible) {
        return rcPaint.left <= required.x && rcPaint.top <= required.y && rcPaint.right >= required.Right() &&
               rcPaint.bottom >= required.Bottom();
    }
    for (HWND child = GetWindow(canvas, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        SubtractWindowFromRegion(visible, child, canvas);
    }
    for (HWND sib = GetWindow(canvas, GW_HWNDPREV); sib; sib = GetWindow(sib, GW_HWNDPREV)) {
        SubtractWindowFromRegion(visible, sib, canvas);
    }

    RECT box{};
    int kind = GetRgnBox(visible, &box);
    DeleteObject(visible);
    if (kind == NULLREGION || kind == ERROR) {
        return true;
    }
    // One pixel of rounding between the overlay and the update region must not
    // leave the bar short of the end.
    return rcPaint.left <= box.left + 1 && rcPaint.top <= box.top + 1 && rcPaint.right + 1 >= box.right &&
           rcPaint.bottom + 1 >= box.bottom;
}

static void OnPaintDocument(MainWindow* win) {
    RepositionFreeTextInPlaceEdit(win);
    auto t = TimeGet();
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(win->hwndCanvas, &ps);
    if (win->pdfSplitDividerDragging) {
        PaintSplitDragPreview(hdc, win->pdfSplitDragFrame, ClientRect(win->hwndCanvas).Size());
        EndPaint(win->hwndCanvas, &ps);
        return;
    }
    bool viewportRendered = false;
    bool viewportFailed = false;

    WindowTab* paintTab = win->CurrentTab();
    if (paintTab && paintTab->holdPaintForFontReload) {
        // Font reflow republishes the book at page 1 before the reading position
        // is known. Keep the frame the reader already has until that line is placed.
        if (win->buffer && win->buffer->HasBitmap()) {
            win->buffer->Flush(hdc, &ps.rcPaint);
        } else {
            AutoDeleteBrush bg = CreateSolidBrush(ThemeCanvasBackgroundColor());
            FillRect(hdc, &ps.rcPaint, bg);
        }
        EndPaint(win->hwndCanvas, &ps);
        return;
    }

    HDC buffer = win->buffer->GetDC();
    bool shouldPaint = true;
    if (win->presentation == PM_BLACK_SCREEN || win->presentation == PM_WHITE_SCREEN) {
        int brush = win->presentation == PM_BLACK_SCREEN ? BLACK_BRUSH : WHITE_BRUSH;
        FillRect(buffer, &ps.rcPaint, GetStockBrush(brush));
    } else {
        shouldPaint = DrawDocument(win, buffer, &ps.rcPaint, &viewportRendered, &viewportFailed);
    }
    bool holdSplitPreview = win->pdfSplitSettlePaint && !viewportRendered && !viewportFailed && win->pdfSplitDragFrame;
    if (holdSplitPreview) {
        // The sharp page is not ready. Keep the drag frame on the whole pane so a
        // page-sized blit cannot leave it sitting beside the new layout.
        Rect pane = ClientRect(win->hwndCanvas);
        HDC raw = GetDC(win->hwndCanvas);
        if (raw) {
            PaintSplitDragPreview(raw, win->pdfSplitDragFrame, pane.Size());
            ReleaseDC(win->hwndCanvas, raw);
        }
    } else if (!gNoFlickerRender || shouldPaint || win->pdfSplitSettlePaint) {
        // Present the page and read-aloud highlight together.
        if (win->pdfSplitSettlePaint) {
            HDC raw = GetDC(win->hwndCanvas);
            if (raw) {
                win->buffer->Flush(raw, nullptr);
                ReleaseDC(win->hwndCanvas, raw);
            } else {
                win->buffer->Flush(hdc, nullptr);
            }
            win->pdfSplitSettlePaint = false;
            delete win->pdfSplitDragFrame;
            win->pdfSplitDragFrame = nullptr;
        } else {
            win->buffer->Flush(hdc, &ps.rcPaint);
        }
    }

    EndPaint(win->hwndCanvas, &ps);
    // Finish once the visible page is on screen. Fullscreen omits the taskbar
    // strip and the toolbar overlay from this paint; those pixels are not the page.
    Rect viewport = win->AsFixed() ? Rect(Point(), win->AsFixed()->GetViewPort().Size()) : ClientRect(win->hwndCanvas);
    bool fullPaint =
        !paintTab || !paintTab->fontReloadProgressPending || PaintCoversVisibleViewport(win, ps.rcPaint, viewport);
    NotifyEbookFontViewportPainted(win, viewportRendered && fullPaint, viewportFailed);
    if (paintTab && paintTab->fontReloadProgressPending && viewportRendered && !fullPaint) {
        ScheduleRepaint(win, 0);
    }
    if (gShowFrameRate) {
        win->frameRateWnd->ShowFrameRateDur(TimeSinceInMs(t));
    }
}

static void SetTextOrArrorCursor(DisplayModel* dm, Point pt) {
    if (dm->IsOverText(pt)) {
        SetCursorCached(IDC_IBEAM);
    } else {
        SetCursorCached(IDC_ARROW);
    }
}

// TODO: this gets called way too often
static LRESULT OnSetCursorMouseNone(MainWindow* win, HWND hwnd) {
    DisplayModel* dm = win->AsFixed();
    Point pt = HwndGetCursorPos(hwnd);
    if (!dm || !GetCursor() || pt.IsEmpty()) {
        win->DeleteToolTip();
        HideAnnotHoverCard();
        return FALSE;
    }
    if (PlaceIconTool(win->annotCreateToolCmd) || HandwrittenSignatureIsPlacing(win)) {
        // The painted stamp is the cursor. Hide the crosshair.
        HideAnnotHoverCard();
        SetCursor((HCURSOR) nullptr);
        return TRUE;
    }
    if (win->annotCreateToolCmd != 0 || win->ocrRegionPending || win->imageRegionPending) {
        HideAnnotHoverCard();
        SetCursorCached(IDC_CROSS);
        return TRUE;
    }
    if (GetNotificationForGroup(win->hwndCanvas, kNotifCursorPos)) {
        HideAnnotHoverCard();
        SetCursorCached(IDC_CROSS);
        return TRUE;
    }

    WindowTab* tab = win->CurrentTab();
    Annotation* selected = tab->selectedAnnotation;

    ResizeHandle ebookHandle = GetEbookResizeHandleAt(win, pt, tab->selectedEbookAnnotation);
    if (ebookHandle != ResizeHandle::None) {
        win->DeleteToolTip();
        HideAnnotHoverCard();
        SetCursorCached(GetCursorForResizeHandle(ebookHandle));
        return TRUE;
    }

    EbookAnnotation* ebookAnnot = EbookAnnotationsSupported(tab) ? EbookAnnotationsGetAt(tab, dm, pt) : nullptr;
    if (ebookAnnot) {
        ShowEbookAnnotationHover(win, ebookAnnot);
        if (IsCtrlPressed() || tab->editEbookAnnotsWindow || tab->selectedEbookAnnotation) {
            SetCursorCached(IDC_HAND);
            return TRUE;
        }
        SetTextOrArrorCursor(dm, pt);
        return TRUE;
    }

    // Check if hovering over resize handle of selected annotation
    if (selected && AnnotationCanBeResized(selected->type)) {
        ResizeHandle handle = GetResizeHandleAt(win, pt, selected);
        if (handle != ResizeHandle::None) {
            win->DeleteToolTip();
            HideAnnotHoverCard();
            SetCursorCached(GetCursorForResizeHandle(handle));
            return TRUE;
        }
    }
    if (selected && AnnotationCanBeMoved(selected->type) && AnnotationFrameContains(win, pt, selected)) {
        ShowPdfAnnotationHover(win, selected);
        SetCursorCached(IDC_HAND);
        return TRUE;
    }

    Annotation* annot = dm->GetAnnotationAtPos(pt, selected, false);
    if (!annot) {
        annot = PdfMarkupNoteBadgeAt(tab, dm, pt);
    }
    if (annot) {
        ShowPdfAnnotationHover(win, annot);
        /* Media: click plays without Ctrl. Markup: hand only with Ctrl (or while editing). */
        if (AnnotationSupportsMediaPlayback(annot->type) || IsCtrlPressed() || selected || tab->editAnnotsWindow) {
            SetCursorCached(IDC_HAND);
            return TRUE;
        }
        SetTextOrArrorCursor(dm, pt);
        return TRUE;
    }

    int pageNo = 0;
    // PDF rendering prepares links in the background. Hover must only read
    // cached elements: eager image extraction also builds structured text and
    // can block scrolling for hundreds of milliseconds on scanned pages.
    // Click/context-menu hit tests still load the complete elements on demand.
    EngineBase* engine = dm->GetEngine();
    bool isPdf = EngineMupdfIsFixedPageDocument(engine);
    IPageElement* pageEl = dm->GetElementAtPos(pt, &pageNo, !isPdf);
    if (OcrTextOverridesImageLink(win, pt, pageEl)) {
        SetCursorCached(IDC_IBEAM);
        win->DeleteToolTip();
        HideAnnotHoverCard();
        EbookNoteScheduleHoverClose(gEbookNote);
        return TRUE;
    }
    if (!pageEl) {
        SetTextOrArrorCursor(dm, pt);
        win->DeleteToolTip();
        HideAnnotHoverCard();
        EbookNoteScheduleHoverClose(gEbookNote);
        return TRUE;
    }
    char* text = pageEl->GetValue();
    if (!dm->ValidPageNo(pageNo)) {
        const char* kind = pageEl->GetKind();
        logf("OnSetCursorMouseIdle: page element '%s' of kind '%s' on invalid page %d\n", text, kind, pageNo);
        ReportIf(true);
        return TRUE;
    }
    auto r = pageEl->GetRect();
    Rect rc = dm->CvtToScreen(pageNo, r);
    const char* note = nullptr;
    if (pageEl->Is(kindPageElementDest)) {
        auto dest = pageEl->AsLink();
        note =
            engine->kind == kindEngineMobi ? EngineMobiNotePreview(engine, dest) : EngineMupdfNotePreview(engine, dest);
    }
    HideAnnotHoverCard();
    if (note) {
        win->DeleteToolTip();
        auto dest = pageEl->AsLink();
        int pos = engine->kind == kindEngineMobi ? EngineEbookParseTocLinkFilePos(engine, dest) : -1;
        AutoFreeStr uri(engine->kind == kindEngineMupdf ? EngineMupdfCopyDestUri(dest) : nullptr);
        Rect anchor = rc;
        POINT origin{anchor.x, anchor.y};
        ClientToScreen(win->hwndCanvas, &origin);
        anchor.x = origin.x;
        anchor.y = origin.y;
        ShowEbookNotePopup(win, tab, engine, pos, uri.Get(), note, pt.x, pt.y, true, anchor, pageNo, r, dest);
    } else {
        EbookNoteScheduleHoverClose(gEbookNote);
        win->ShowToolTip(text, rc, true);
    }

    bool isLink = pageEl->Is(kindPageElementDest);
    bool linkReachable = !isLink || IsPageElementLinkReachable(win->ctrl, pageEl);

    if (isLink && linkReachable) {
        SetCursorCached(IDC_HAND);
    } else {
        SetTextOrArrorCursor(dm, pt);
    }
    return TRUE;
}

static LRESULT OnSetCursor(MainWindow* win, HWND hwnd) {
    ReportIf(win->hwndCanvas != hwnd);
    if (win->mouseAction != MouseAction::None) {
        win->DeleteToolTip();
        HideAnnotHoverCard();
    }

    switch (win->mouseAction) {
        case MouseAction::Dragging:
            if (win->annotationBeingResized) {
                SetCursorCached(GetCursorForResizeHandle((ResizeHandle)win->resizeHandle));
            } else {
                SetCursor(gCursorDrag);
            }
            return TRUE;
        case MouseAction::Scrolling:
            SetCursorCached(IDC_SIZEALL);
            return TRUE;
        case MouseAction::SelectingText:
            SetCursorCached(IDC_IBEAM);
            return TRUE;
        case MouseAction::Selecting:
            break;
        case MouseAction::CreatingAnnotation:
            if (PlaceIconTool(win->annotCreateToolCmd)) {
                SetCursor((HCURSOR) nullptr);
                return TRUE;
            }
            SetCursorCached(IDC_CROSS);
            return TRUE;
        case MouseAction::OcrRegion:
        case MouseAction::ImageRegion:
            SetCursorCached(IDC_CROSS);
            return TRUE;
        case MouseAction::None:
            return OnSetCursorMouseNone(win, hwnd);
    }
    return win->presentation ? TRUE : FALSE;
}

float ScaleZoomBy(MainWindow* win, float factor) {
    auto zoomVirt = win->ctrl->GetZoomVirtual(true);
    return factor * zoomVirt;
}

constexpr float kWheelZoomMaxNotchesPerMsg = 2.f;
constexpr float kWheelZoomVelocityMs = 300.f;
constexpr UINT kWheelZoomDebounceMs = 32;

// Relative Ctrl+wheel: ZoomIncrement percent per notch (Advanced Options).
static float WheelZoomFactorFromDelta(short delta, DWORD msgTime, DWORD* lastMsgTime) {
    float incr = gGlobalPrefs ? gGlobalPrefs->zoomIncrement : 10.f;
    if (incr <= 0.f) {
        incr = 10.f;
    }
    float perNotch = 1.f + (incr / 100.f);
    float notches = (float)delta / (float)WHEEL_DELTA;
    notches = limitValue(notches, -kWheelZoomMaxNotchesPerMsg, kWheelZoomMaxNotchesPerMsg);
    float factor = powf(perNotch, notches);

    double elapsedMs = 100.0;
    if (*lastMsgTime != 0) {
        DWORD dt = msgTime - *lastMsgTime;
        if (dt < 500) {
            elapsedMs = (double)dt;
        }
    }
    *lastMsgTime = msgTime;

    float maxFactor = powf(2.f, (float)elapsedMs / kWheelZoomVelocityMs);
    maxFactor = limitValue(maxFactor, 1.04f, 2.f);
    if (factor > maxFactor) {
        factor = maxFactor;
    } else if (factor < 1.f / maxFactor) {
        factor = 1.f / maxFactor;
    }
    return factor;
}

static void AccumulateWheelZoom(MainWindow* win, WPARAM wp, Point pt, DWORD msgTime) {
    if (!win->ctrl) {
        return;
    }
    short delta = GET_WHEEL_DELTA_WPARAM(wp);
    float factor = WheelZoomFactorFromDelta(delta, msgTime, &win->wheelZoomLastMsgTime);
    float currZoom = win->ctrl->GetZoomVirtual(true);
    float base = win->wheelZoomPending ? win->wheelZoomTarget : currZoom;
    float newZoom = limitValue(base * factor, kZoomMin, kZoomMax);
    win->wheelZoomTarget = newZoom;
    win->wheelZoomPt = pt;
    win->wheelZoomPending = true;
    win->wheelZoomCoalesced++;
    ShowZoomNotification(win, newZoom);
}

static int DrainQueuedWheelZoom(MainWindow* win) {
    int n = 0;
    MSG msg;
    while (PeekMessage(&msg, nullptr, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_NOREMOVE)) {
        if (msg.hwnd && msg.hwnd != win->hwndCanvas && msg.hwnd != win->hwndFrame) {
            break;
        }
        bool isZoom = (LOWORD(msg.wParam) & MK_CONTROL) || (LOWORD(msg.wParam) & MK_RBUTTON);
        if (!isZoom) {
            break;
        }
        PeekMessage(&msg, nullptr, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_REMOVE);
        Point pt{GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam)};
        HwndScreenToClient(win->hwndCanvas, pt);
        AccumulateWheelZoom(win, msg.wParam, pt, msg.time);
        n++;
    }
    return n;
}

void CancelPendingWheelZoom(MainWindow* win) {
    if (!win || win->wheelZoomApplying) {
        return;
    }
    win->wheelZoomPending = false;
    win->wheelZoomCoalesced = 0;
    if (win->hwndCanvas) {
        KillTimer(win->hwndCanvas, kWheelZoomTimerID);
    }
}

static void ApplyPendingWheelZoom(MainWindow* win) {
    if (!win || !IsMainWindowValid(win) || win->isBeingClosed || !win->IsDocLoaded()) {
        CancelPendingWheelZoom(win);
        return;
    }
    for (int pass = 0; pass < 2; pass++) {
        DrainQueuedWheelZoom(win);
        if (!win->wheelZoomPending) {
            KillTimer(win->hwndCanvas, kWheelZoomTimerID);
            return;
        }
        float newZoom = win->wheelZoomTarget;
        Point pt = win->wheelZoomPt;
        win->wheelZoomPending = false;
        win->wheelZoomCoalesced = 0;
        KillTimer(win->hwndCanvas, kWheelZoomTimerID);

        win->wheelZoomApplying = true;
        SmartZoom(win, newZoom, &pt, false);
        win->wheelZoomApplying = false;
    }
    DrainQueuedWheelZoom(win);
    if (win->wheelZoomPending) {
        SetTimer(win->hwndCanvas, kWheelZoomTimerID, kWheelZoomDebounceMs, nullptr);
    }
}

// Ctrl+wheel / right-button+wheel zoom.
// ZoomIncrement <= 0: one notch walks ZoomLevels (or the built-in ladder).
// ZoomIncrement > 0: relative percent steps, coalesced / rate-limited so a flick
// does not jump to 6400% or 20%.
static void ZoomByMouseWheel(MainWindow* win, WPARAM wp) {
    // don't show the context menu when zooming with the right mouse-button down
    win->dragStartPending = false;
    // Kill the smooth scroll timer when zooming
    // We don't want to move to the new updated y offset after zooming
    KillTimer(win->hwndCanvas, kSmoothScrollTimerID);

    short delta = GET_WHEEL_DELTA_WPARAM(wp);
    Point pt = HwndGetCursorPos(win->hwndCanvas);
    if (!win->ctrl) {
        return;
    }
    if (!gGlobalPrefs || gGlobalPrefs->zoomIncrement <= 0) {
        DWORD msgTime = GetMessageTime();
        if (msgTime - win->wheelZoomLastMsgTime >= 500) {
            win->wheelZoomRemainder = 0;
        }
        win->wheelZoomLastMsgTime = msgTime;
        int steps = WheelZoomSteps(delta, win->wheelZoomRemainder);
        while (steps != 0) {
            float newZoom = win->ctrl->GetNextZoomStep(steps < 0 ? kZoomMin : kZoomMax);
            SmartZoom(win, newZoom, &pt, false);
            steps += steps < 0 ? 1 : -1;
        }
        return;
    }

    win->wheelZoomRemainder = 0;
    AccumulateWheelZoom(win, wp, pt, GetMessageTime());
    DrainQueuedWheelZoom(win);
    SetTimer(win->hwndCanvas, kWheelZoomTimerID, kWheelZoomDebounceMs, nullptr);
}

// True when the current page already fits in the window. A few pixels of
// rounding still count: continuous fit-page leaves the page that tall.
static bool WheelPageFitsView(DisplayModel* dm) {
    if (!dm) {
        return false;
    }
    int pageNo = dm->CurrentPageNo();
    if (!dm->ValidPageNo(pageNo)) {
        return false;
    }
    PageInfo* pi = dm->GetPageInfo(pageNo);
    int viewDy = dm->GetViewPort().dy;
    if (!pi || viewDy <= 0) {
        return false;
    }
    return pi->pos.dy <= viewDy + 8;
}

static void WheelFlipPage(MainWindow* win, short delta) {
    win->wheelAccumDelta += delta;
    if (win->wheelAccumDelta >= WHEEL_DELTA) {
        win->ctrl->GoToPrevPage(true);
        win->wheelAccumDelta -= WHEEL_DELTA;
    } else if (win->wheelAccumDelta <= -WHEEL_DELTA) {
        win->ctrl->GoToNextPage();
        win->wheelAccumDelta += WHEEL_DELTA;
    }
}

// The old native bar sat outside the canvas. The self-drawn bar is its own
// window over the page, so a cursor on it is not past canvasRc.
static bool CursorOverVerticalScrollbar(MainWindow* win) {
    if (!win || !gGlobalPrefs->fastScrollOverScrollbar) {
        return false;
    }
    POINT screen{};
    if (!GetCursorPos(&screen)) {
        return false;
    }
    OverlayScrollbar* bar = win->overlayScrollV;
    if (bar && bar->hwnd && IsWindowVisible(bar->hwnd) && IsOverlayScrollbarActive(bar)) {
        RECT rc{};
        if (GetWindowRect(bar->hwnd, &rc) && PtInRect(&rc, screen)) {
            return true;
        }
    }
    if (IsCursorOverWindow(win->hwndCanvas)) {
        Point pt = HwndGetCursorPos(win->hwndCanvas);
        if (pt.x > win->canvasRc.dx) {
            return true;
        }
    }
    return false;
}

static LRESULT CanvasOnMouseWheel(MainWindow* win, UINT msg, WPARAM wp, LPARAM lp) {
    int wheelLines = ValidWheelScrollLines(gGlobalPrefs->wheelScrollLines);
    if (win->wheelScrollLinesSetting != wheelLines) {
        win->wheelScrollLinesSetting = wheelLines;
        win->wheelAccumDelta = win->wheelPixelRemainder = 0;
    }
    // Scroll the ToC sidebar, if it's visible and the cursor is in it
    if (win->tocVisible && IsCursorOverWindow(win->tocTreeView->hwnd) && !gWheelMsgRedirect) {
        // Note: hwndTocTree's window procedure doesn't always handle
        //       WM_MOUSEWHEEL and when it's bubbling up, we'd return
        //       here recursively - prevent that
        gWheelMsgRedirect = true;
        LRESULT res = SendMessageW(win->tocTreeView->hwnd, msg, wp, lp);
        gWheelMsgRedirect = false;
        return res;
    }

    DisplayModel* dm = win->AsFixed();

    // Note: not all mouse drivers correctly report the Ctrl key's state
    // isCtrl is also set if this is pinch gestore from touchpad (on thinkpad x1 at least).
    bool isCtrl = (LOWORD(wp) & MK_CONTROL) || IsCtrlPressed();
    bool isAlt = (LOWORD(wp) & MK_ALT) || IsAltPressed();
    bool isRightButton = (LOWORD(wp) & MK_RBUTTON);
    bool isZooming = isCtrl || isRightButton;
    if (isZooming) {
        ZoomByMouseWheel(win, wp);
        return 0;
    }
    win->wheelZoomRemainder = 0;

    bool hScroll = (LOWORD(wp) & MK_SHIFT) || IsShiftPressed();
    bool vScroll = !hScroll;
    // Zoom returned above. Vertical wheel movement, including the later page flips,
    // notes the position after this function returns.
    struct NoteCompareWheel {
        DisplayModel* dm = nullptr;
        bool vertical = false;
        ~NoteCompareWheel() {
            if (vertical && dm) {
                WindowCompareNoteUserScroll(dm);
            }
        }
    } noteCompare;
    noteCompare.dm = dm;
    noteCompare.vertical = vScroll && dm;
    int deltaPerLine = vScroll && wheelLines ? WHEEL_DELTA : gDeltaPerLine;
    int lineMultiplier = vScroll && wheelLines ? wheelLines : 1;
    bool isCont = IsContinuous(win->ctrl->GetDisplayMode());

    // logf("delta: %d, accumDelta: %d, hscroll: %d, continuous: %d, gDeltaPerLine: %d\n", (int)delta,
    // win->wheelAccumDelta,
    //      (int)hScroll, (int)isCont, gDeltaPerLine);

    // Alt speeds up scrolling but also triggers showing menu
    // this will suppress next menu trigger to avoid accidental triggering of menu
    if (isAlt) {
        gSupressNextAltMenuTrigger = true;
    }

    short delta = GET_WHEEL_DELTA_WPARAM(wp);

    // Half a page per notch while the cursor is on the vertical bar. A page
    // that already fits still turns with the normal wheel path below.
    if (vScroll && dm && dm->NeedVScroll() && CursorOverVerticalScrollbar(win)) {
        WPARAM code = (delta > 0) ? SB_HALF_PAGEUP : SB_HALF_PAGEDOWN;
        SendMessageW(win->hwndCanvas, WM_VSCROLL, code, 0);
        return 0;
    }

    // fit content: always flip page on wheel, regardless of scrollbar state
    if (vScroll && dm && dm->GetZoomVirtual() == kZoomFitContent && IsSingle(dm->GetDisplayMode())) {
        WheelFlipPage(win, delta);
        return 0;
    }

    // In non-continuous mode a fully visible page needs page navigation.
    // Continuous layouts must keep scrolling by distance even when the current
    // page is short (for example a landscape attachment after portrait pages).
    if (vScroll && !isCont && WheelPageFitsView(dm)) {
        WheelFlipPage(win, delta);
        return 0;
    }

    // Handle page-by-page navigation for non-continuous modes and SinglePage mode
    bool isSinglePageMode =
        gGlobalPrefs->scrollbarInSinglePage && (win->ctrl->GetDisplayMode() == DisplayMode::SinglePage);

    // For SinglePage mode with content requiring scrolling, use continuous scrolling behavior
    if (isSinglePageMode && vScroll) {
        if (dm && dm->NeedVScroll()) {
            // Content is larger than viewport, use continuous scrolling
            // Fall through to the default scrolling behavior below
        } else {
            // Content fits in viewport, use page-by-page navigation
            int pageFlipDelta = WHEEL_DELTA; // One wheel click = one page
            win->wheelAccumDelta += delta;
            if (win->wheelAccumDelta >= pageFlipDelta) {
                win->ctrl->GoToPrevPage();
                win->wheelAccumDelta -= pageFlipDelta;
                return 0;
            }
            if (win->wheelAccumDelta <= -pageFlipDelta) {
                win->ctrl->GoToNextPage();
                win->wheelAccumDelta += pageFlipDelta;
                return 0;
            }
            return 0;
        }
    }

    // Handle page-by-page navigation for other non-continuous modes (but not SinglePage mode)
    if (vScroll && !isCont && !isSinglePageMode) {
        float zoomVirt = win->ctrl->GetZoomVirtual();
        // in fit content we might show vert scrollbar but we want to flip the whole page on mouse wheel
        bool flipPage = zoomVirt == kZoomFitContent;
        if (dm && !dm->NeedVScroll()) {
            // if page/pages fully fit in window, flip the whole page
            // logf("  flipping page because !dm->NeedVScroll()\n");
            flipPage = true;
        }
        // fit content/page: one wheel click = one page; otherwise 3 clicks
        int pageFlipDelta = flipPage ? WHEEL_DELTA : WHEEL_DELTA * 3;

        // int scrolLPos = CanvasGetScrollPos(win, SB_VERT);
        //  Note: pre 3.6 didn't care about horizontallScroll and kZoomFitPage was handled below
        if (flipPage) {
            win->wheelAccumDelta += delta;
            if (win->wheelAccumDelta >= pageFlipDelta) {
                win->ctrl->GoToPrevPage();
                win->wheelAccumDelta -= pageFlipDelta;
                return 0;
            }
            if (win->wheelAccumDelta <= -pageFlipDelta) {
                win->ctrl->GoToNextPage();
                win->wheelAccumDelta += pageFlipDelta;
                return 0;
            }
            return 0;
        }
    }

    if (deltaPerLine == 0) {
        return 0;
    }

    // For SinglePage mode with zoomed content, use continuous scrolling with page transitions
    if (!isCont && IsSingle(win->ctrl->GetDisplayMode()) && vScroll && dm) {
        if (dm->NeedVScroll()) {
            // Use continuous scrolling that handles page transitions at boundaries
            // The page scrollbar stores nPage as 1 (one page), not pixels.
            // MulDiv against that rounds every notch to 0, so the wheel did nothing.
            int scrollBy = deltaPerLine < 0 ? -MulDiv(std::max(1, dm->GetViewPort().dy), delta, WHEEL_DELTA)
                                            : WheelScrollPixels(delta, DpiScale(win->hwndCanvas, 16), deltaPerLine,
                                                                win->wheelPixelRemainder, lineMultiplier);
            // on sensitive touchpads delta can be very small
            if (scrollBy == 0) return 0;
            if (hScroll) {
                dm->ScrollXBy(scrollBy);
            } else {
                dm->ScrollYBy(scrollBy, true);
                ReadAloudUserTookTheView(win);
            }
            return 0;
        }
    }

    if (deltaPerLine < 0 && dm) {
        // scroll by (fraction of a) page
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_PAGE;
        CanvasGetScrollInfo(win, hScroll ? SB_HORZ : SB_VERT, &si);
        int scrollBy = -MulDiv(si.nPage, delta, WHEEL_DELTA);
        // on sensitive touchpads delta can be very small
        if (scrollBy == 0) return 0;
        if (hScroll) {
            dm->ScrollXBy(scrollBy);
        } else {
            dm->ScrollYBy(scrollBy, true);
        }
        return 0;
    }

    // alt while scrolling will scroll by half a page per tick
    // usefull for browsing long files
    if (isAlt) {
        wp = (delta > 0) ? SB_HALF_PAGEUP : SB_HALF_PAGEDOWN;
        SendMessageW(win->hwndCanvas, WM_VSCROLL, wp, 0);
        return 0;
    }

    if (dm && vScroll && isCont && (!gGlobalPrefs->smoothScroll || (delta % WHEEL_DELTA) != 0)) {
        // Continuous scrolling moves the model directly, for mouse notches as
        // well as precision deltas. Do not route each notch through scrollbar
        // line/page navigation or its rounded position and edge-turn state.
        int combinedDelta = delta;
        MSG queued;
        for (int n = 0; n < 64 && PeekMessage(&queued, nullptr, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_NOREMOVE); n++) {
            if (queued.hwnd != win->hwndCanvas || LOWORD(queued.wParam) != LOWORD(wp) ||
                ((GET_WHEEL_DELTA_WPARAM(queued.wParam) < 0) != (delta < 0))) {
                break;
            }
            PeekMessage(&queued, nullptr, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_REMOVE);
            combinedDelta += GET_WHEEL_DELTA_WPARAM(queued.wParam);
        }
        int pixels = WheelScrollPixels(combinedDelta, DpiScale(win->hwndCanvas, 16), deltaPerLine,
                                       win->wheelPixelRemainder, lineMultiplier);
        KillTimer(win->hwndCanvas, kSmoothScrollTimerID);
        win->readAloudScrollFromCode = false;
        if (pixels != 0) {
            dm->ScrollYBy(pixels, false);
            ReadAloudUserTookTheView(win);
        }
        return 0;
    }

    win->wheelAccumDelta += delta * lineMultiplier;
    int prevScrollPos = CanvasGetScrollPos(win, SB_VERT);

    UINT scrollMsg = hScroll ? WM_HSCROLL : WM_VSCROLL;
    bool didScrollByLine = false;
    if (win->wheelAccumDelta < 0) {
        WPARAM scrollWp = hScroll ? SB_LINERIGHT : SB_LINEDOWN;
        while (win->wheelAccumDelta <= -deltaPerLine) {
            SendMessageW(win->hwndCanvas, scrollMsg, scrollWp, 0);
            win->wheelAccumDelta += deltaPerLine;
            // logf("  line down\n");
            didScrollByLine = true;
        }
    } else {
        WPARAM scrollWp = hScroll ? SB_LINELEFT : SB_LINEUP;
        while (win->wheelAccumDelta >= deltaPerLine) {
            SendMessageW(win->hwndCanvas, scrollMsg, scrollWp, 0);
            win->wheelAccumDelta -= deltaPerLine;
            // logf("  line up\n");
            didScrollByLine = true;
        }
    }
    // in non-continuous mode flip page if necessary
    if (!vScroll || isCont) {
        return 0;
    }
    if (!didScrollByLine) {
        // we haven't reached accumulated delta to scroll by line
        return 0;
    }

    int currScrollPos = CanvasGetScrollPos(win, SB_VERT);
    bool didScroll = (currScrollPos != prevScrollPos);
    if (didScroll) {
        // we don't flip a page if we did scroll by line
        return 0;
    }
    // logf("  flip page: delta: %d, accumDelta: %d\n", (int)delta, (int)win->wheelAccumDelta);
    if (delta > 0) {
        win->ctrl->GoToPrevPage(true);
        ReadAloudOnUserViewChanged(win);
    } else {
        win->ctrl->GoToNextPage();
    }

    return 0;
}

static LRESULT CanvasOnMouseHWheel(MainWindow* win, UINT msg, WPARAM wp, LPARAM lp) {
    // Scroll the ToC sidebar, if it's visible and the cursor is in it
    if (win->tocVisible && IsCursorOverWindow(win->tocTreeView->hwnd) && !gWheelMsgRedirect) {
        // Note: hwndTocTree's window procedure doesn't always handle
        //       WM_MOUSEHWHEEL and when it's bubbling up, we'd return
        //       here recursively - prevent that
        gWheelMsgRedirect = true;
        LRESULT res = SendMessageW(win->tocTreeView->hwnd, msg, wp, lp);
        gWheelMsgRedirect = false;
        return res;
    }

    short delta = GET_WHEEL_DELTA_WPARAM(wp);

    if (gDeltaPerLine == 0) {
        return 0;
    }
    if (gDeltaPerLine < 0) {
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_PAGE;
        CanvasGetScrollInfo(win, SB_HORZ, &si);
        int scrollBy = MulDiv(si.nPage, delta, WHEEL_DELTA);
        if (scrollBy != 0) {
            DisplayModel* dm = win->AsFixed();
            if (dm) {
                dm->ScrollXBy(scrollBy);
            }
        }
        return 0;
    }

    win->wheelAccumDelta += delta;

    while (win->wheelAccumDelta >= gDeltaPerLine) {
        SendMessageW(win->hwndCanvas, WM_HSCROLL, SB_LINERIGHT, 0);
        win->wheelAccumDelta -= gDeltaPerLine;
    }
    while (win->wheelAccumDelta <= -gDeltaPerLine) {
        SendMessageW(win->hwndCanvas, WM_HSCROLL, SB_LINELEFT, 0);
        win->wheelAccumDelta += gDeltaPerLine;
    }

    return TRUE;
}

static u32 LowerU64(ULONGLONG v) {
    u32 res = (u32)v;
    return res;
}

const char* GiFlagsToStr(DWORD flags) {
    switch (flags) {
        case 0:
            return "";
        case GF_BEGIN:
            return "GF_BEGIN";
        case GF_INERTIA:
            return "GF_INERTIA";
        case GF_END:
            return "GF_END";
        case GF_INERTIA | GF_END:
            return "GF_INERTIA  | GF_END";
    }
    return "unknown";
}

static LRESULT OnGesture(MainWindow* win, UINT msg, WPARAM wp, LPARAM lp) {
    DisplayModel* dm = win->AsFixed();
    if (!dm || !touch::SupportsGestures()) {
        return DefWindowProc(win->hwndFrame, msg, wp, lp);
    }

    HGESTUREINFO hgi = (HGESTUREINFO)lp;
    GESTUREINFO gi{};
    gi.cbSize = sizeof(GESTUREINFO);
    TouchState& touchState = win->touchState;

    BOOL ok = touch::GetGestureInfo(hgi, &gi);
    if (!ok) {
        touch::CloseGestureInfoHandle(hgi);
        return 0;
    }

    switch (gi.dwID) {
        case GID_ZOOM: {
            auto curr = (float)LowerU64(gi.ullArguments);
            bool isBegin = gi.dwFlags & GF_BEGIN;
            if (!isBegin) {
                auto prev = (float)touchState.zoomIntermediate;
                float factor = curr / prev;
                Point pt{gi.ptsLocation.x, gi.ptsLocation.y};
                HwndScreenToClient(win->hwndCanvas, pt);
                float newZoom = ScaleZoomBy(win, factor);
                SmartZoom(win, newZoom, &pt, false);
            }
            touchState.zoomIntermediate = curr;
            break;
        }

        case GID_PAN:
            // Flicking left or right changes the page,
            // panning moves the document in the scroll window
            if (gi.dwFlags == GF_BEGIN) {
                touchState.panStarted = true;
                touchState.panPos = gi.ptsLocation;
                touchState.panScrollOrigX = CanvasGetScrollPos(win, SB_HORZ);
                // logf("OnGesture: GID_PAN, GF_BEGIN, scrollX: %d\n", touchState.panScrollOrigX);
            } else if (touchState.panStarted) {
                int deltaX = touchState.panPos.x - gi.ptsLocation.x;
                int deltaY = touchState.panPos.y - gi.ptsLocation.y;
                touchState.panPos = gi.ptsLocation;

                // on left / right flick, go to next / prev page
                // unless we can pan/scroll the document
                bool isFlickX = (gi.dwFlags & GF_INERTIA) && (abs(deltaX) > abs(deltaY)) && (abs(deltaX) > 26);
                // logf("OnGesture: GID_PAN, flags: %d (%s), dx: %d, dy: %d, isFlick: %d\n", gi.dwFlags,
                // GiFlagsToStr(gi.dwFlags), deltaX, deltaY, (int)isFlickX);
                bool flipPage = false;
                if (!dm->NeedHScroll()) {
                    // if the page is fully visible
                    flipPage = true;
                    // logf("flipPage becaues !dm->NeedHScroll()");
                }
                if (deltaX > 0 && !dm->CanScrollRight()) {
                    flipPage = true;
                    // logf("flipPage becaues deltaX > 0 && !dm->CanScrollRight()");
                }
                if (deltaX < 0 && !dm->CanScrollLeft()) {
                    flipPage = true;
                    // logf("flipPage becaues deltaX < 0 && !dm->CanScrollLeft()");
                }

                if (isFlickX && flipPage) {
                    if (deltaX < 0) {
                        win->ctrl->GoToPrevPage();
                        // TODO: scroll to show the right-hand part
                        int x = dm->canvasSize.dx - dm->viewPort.dx;
                        // logf("x: %d\n");
                        dm->ScrollXTo(x);
                        ReadAloudOnUserViewChanged(win);
                    } else if (deltaX > 0) {
                        win->ctrl->GoToNextPage();
                        dm->ScrollXTo(0);
                        ReadAloudOnUserViewChanged(win);
                    }
                    // When we switch pages prevent further pan movement
                    // caused by the inertia
                    touchState.panStarted = false;
                } else {
                    // pan / scroll
                    bool canScrollRightBefore = dm->CanScrollRight();
                    bool canScrollLeftBefore = dm->CanScrollLeft();
                    DWORD tickBefore = win->edgePageTurnTick;
                    win->MoveDocBy(deltaX, deltaY);
                    // MoveDocBy turns the page when a vertical pan cannot
                    // scroll. Stop inertia so the new page is not dragged too.
                    if (deltaY != 0 && win->edgePageTurnTick != tickBefore) {
                        touchState.panStarted = false;
                    }

                    // if pan to the rigth edge, we want to "sticK" to it
                    // and only flip page on the next flick motion
                    bool stopPanning = false;
                    if (canScrollRightBefore != dm->CanScrollRight()) {
                        stopPanning = true;
                        // logf("stopPanning because canScrollRightBefore != dm->CanScrollRight()\n");
                    }
                    if (canScrollLeftBefore != dm->CanScrollLeft()) {
                        stopPanning = true;
                        // logf("stopPanning because canScrollLeftBefore != dm->CanScrollLeft()\n");
                    }
                    if (stopPanning) {
                        touchState.panStarted = false;
                    }
                }
            }
            break;

        case GID_ROTATE:
            // Rotate the PDF 90 degrees in one direction
            if (gi.dwFlags == GF_END && dm) {
                // This is in radians
                double rads = GID_ROTATE_ANGLE_FROM_ARGUMENT(LowerU64(gi.ullArguments));
                // The angle from the rotate is the opposite of the Sumatra rotate, thus the negative
                double degrees = -rads * 180 / M_PI;

                // Playing with the app, I found that I often didn't go quit a full 90 or 180
                // degrees. Allowing rotate without a full finger rotate seemed more natural.
                if (degrees < -120 || degrees > 120) {
                    dm->RotateBy(180);
                } else if (degrees < -45) {
                    dm->RotateBy(-90);
                } else if (degrees > 45) {
                    dm->RotateBy(90);
                }
            }
            break;

        case GID_TWOFINGERTAP:
            // Two-finger tap toggles fullscreen mode
            ToggleFullScreen(win);
            break;

        case GID_PRESSANDTAP:
            // Toggle between Fit Page, Fit Width and Fit Content (same as 'z')
            if (gi.dwFlags == GF_BEGIN) {
                win->ToggleZoom();
            }
            break;

        default:
            // A gesture was not recognized
            break;
    }

    touch::CloseGestureInfoHandle(hgi);
    return 0;
}

// WM_POINTER message support for pen/stylus input
#ifndef WM_POINTERDOWN
#define WM_POINTERDOWN 0x0246
#define WM_POINTERUP 0x0247
#define WM_POINTERUPDATE 0x0245
#endif

// POINTER_INPUT_TYPE values
#define SUMATRA_PT_PEN 3

// pointer message flags (in HIWORD of wParam)
#define SUMATRA_POINTER_MESSAGE_FLAG_INCONTACT 0x0004
#define SUMATRA_POINTER_MESSAGE_FLAG_FIRSTBUTTON 0x0010

// dynamically loaded pointer API (Windows 8+)
typedef BOOL(WINAPI* Sig_GetPointerType)(UINT32 pointerId, DWORD* pointerType);
static Sig_GetPointerType DynGetPointerType = nullptr;
static bool triedLoadPointerApi = false;

static void EnsurePointerApiLoaded() {
    if (triedLoadPointerApi) {
        return;
    }
    triedLoadPointerApi = true;
    HMODULE h = GetModuleHandleW(L"user32.dll");
    if (h) {
        DynGetPointerType = (Sig_GetPointerType)GetProcAddress(h, "GetPointerType");
    }
}

// handle WM_POINTER* messages for pen input by translating to mouse handlers
// pen input on Windows 8+ generates WM_POINTER* instead of WM_LBUTTON*
// and gesture configuration can prevent automatic promotion to mouse messages
static bool OnPointerMessage(MainWindow* win, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    EnsurePointerApiLoaded();
    if (!DynGetPointerType) {
        return false;
    }

    UINT32 pointerId = LOWORD(wp);
    DWORD pointerType = 0;
    if (!DynGetPointerType(pointerId, &pointerType)) {
        return false;
    }
    // only handle pen input; let mouse and touch go through normal paths
    if (pointerType != SUMATRA_PT_PEN) {
        return false;
    }

    // WM_POINTER* lp contains screen coordinates
    POINT pt;
    pt.x = GET_X_LPARAM(lp);
    pt.y = GET_Y_LPARAM(lp);
    ScreenToClient(hwnd, &pt);
    int x = pt.x;
    int y = pt.y;

    // pointer message flags are in HIWORD(wParam)
    WORD flags = HIWORD(wp);
    WPARAM mouseWp = 0;

    if (msg == WM_POINTERDOWN) {
        mouseWp = MK_LBUTTON;
        OnMouseLeftButtonDown(win, x, y, mouseWp);
        return true;
    }
    if (msg == WM_POINTERUPDATE) {
        bool inContact = (flags & SUMATRA_POINTER_MESSAGE_FLAG_INCONTACT) != 0;
        if (inContact) {
            mouseWp = MK_LBUTTON;
        }
        OnMouseMove(win, x, y, mouseWp);
        return true;
    }
    if (msg == WM_POINTERUP) {
        OnMouseLeftButtonUp(win, x, y, mouseWp);
        return true;
    }
    return false;
}

static LRESULT WndProcCanvasFixedPageUI(MainWindow* win, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    // DbgLogMsg("canvas:", hwnd, msg, wp, lp);

    if (!IsMainWindowValid(win)) {
        bool hwndValid = IsWindow(hwnd);
        logf("WndProcCanvasFixedPageUI: MainWindow win: 0x%p is no longer valid, msg: %d, hwnd valid: %d\n", win,
             (int)msg, (int)hwndValid);
        ReportIfFast(true);
        return 0;
    }

    int x = GET_X_LPARAM(lp);
    int y = GET_Y_LPARAM(lp);
    switch (msg) {
        case WM_CTLCOLOREDIT: {
            HBRUSH brush = FreeTextInPlaceEditCtlColor((HWND)lp, (HDC)wp);
            if (brush) {
                return (LRESULT)brush;
            }
            break;
        }
        case WM_PAINT:
            if (gRedrawLog) {
                RECT urc;
                GetUpdateRect(hwnd, &urc, FALSE);
                logf("redraw: WM_PAINT hwnd=0x%p (canvas-fixed) rc=(%d,%d,%d,%d)\n", hwnd, urc.left, urc.top, urc.right,
                     urc.bottom);
            }
            OnPaintDocument(win);
            return 0;

        case WM_MOUSELEAVE:
            SetHoveredCover(win->CurrentTab(), nullptr);
            if (gAnnotHover && gAnnotHover->hwnd) {
                POINT screen;
                if (GetCursorPos(&screen) && WindowFromPoint(screen) == gAnnotHover->hwnd) {
                    return 0;
                }
            }
            HideAnnotHoverCard();
            if (!EbookNoteCursorOverCard(gEbookNote)) {
                EbookNoteScheduleHoverClose(gEbookNote);
            }
            return 0;

        case WM_MOUSEHOVER:
            if (!wp) {
                WindowTab* tab = win->CurrentTab();
                SetHoveredCover(tab, CoverAnnotationsHoverAt(tab, {x, y}));
            }
            return 0;

        case WM_MOUSEMOVE:
            FullscreenToolbarOnMouse(hwnd);
            if (WindowTab* tab = win->CurrentTab(); tab && tab->ebookAnnotations) {
                EbookAnnotation* cover = wp ? nullptr : CoverAnnotationsHoverAt(tab, {x, y});
                if (cover != tab->hoveredCover) {
                    SetHoveredCover(tab, nullptr);
                    if (cover) {
                        TRACKMOUSEEVENT track{sizeof(track), TME_HOVER | TME_LEAVE, hwnd, 85};
                        TrackMouseEvent(&track);
                    }
                }
            }
            OnMouseMove(win, x, y, wp);
            return 0;

        case WM_LBUTTONDOWN:
            CloseWordLookup(true);
            ActivatePrimaryPdfPane(win);
            OnMouseLeftButtonDown(win, x, y, wp);
            return 0;

        case WM_LBUTTONUP:
            OnMouseLeftButtonUp(win, x, y, wp);
            return 0;

        case WM_LBUTTONDBLCLK:
            ActivatePrimaryPdfPane(win);
            OnMouseLeftButtonDblClk(win, x, y, wp);
            return 0;

        case WM_MBUTTONDOWN:
            HandwrittenSignatureCancelPlace(win);
            SetTimer(hwnd, SMOOTHSCROLL_TIMER_ID, SMOOTHSCROLL_DELAY_IN_MS, nullptr);
            // TODO: Create window that shows location of initial click for reference
            OnMouseMiddleButtonDown(win, x, y, wp);
            return 0;

        case WM_MBUTTONUP:
            OnMouseMiddleButtonUp(win, x, y, wp);
            return 0;

        case WM_RBUTTONDOWN:
            HandwrittenSignatureCancelPlace(win);
            CloseWordLookup();
            OnMouseRightButtonDown(win, x, y);
            return 0;

        case WM_RBUTTONUP:
            OnMouseRightButtonUp(win, x, y, wp);
            return 0;

        case WM_RBUTTONDBLCLK:
            OnMouseRightButtonDblClick(win, x, y, wp);
            return 0;

        case WM_VSCROLL:
            CloseWordLookup(true);
            OnVScroll(win, wp);
            return 0;

        case WM_HSCROLL:
            CloseWordLookup(true);
            OnHScroll(win, wp);
            return 0;

        case WM_MOUSEWHEEL:
            SetHoveredCover(win->CurrentTab(), nullptr);
            CloseWordLookup(true);
            if (MenuWheelScrollHandleWheel(wp)) {
                return 0;
            }
            return CanvasOnMouseWheel(win, msg, wp, lp);

        case WM_MOUSEHWHEEL:
            SetHoveredCover(win->CurrentTab(), nullptr);
            CloseWordLookup(true);
            return CanvasOnMouseHWheel(win, msg, wp, lp);

        case WM_CANCELMODE:
        case WM_CAPTURECHANGED:
            if (win->mouseAction == MouseAction::ImageRegion) {
                CancelDrag(win);
                return 0;
            }
            return DefWindowProc(hwnd, msg, wp, lp);

        case WM_KEYDOWN:
            if (PolyLineToolActive(win) && win->annotCreateInkPoints.len > 0) {
                if (wp == VK_ESCAPE) {
                    if (win->mouseAction == MouseAction::CreatingAnnotation) {
                        CancelDrag(win);
                    }
                    ClearPolyLineDraft(win);
                    ScheduleRepaint(win, 0);
                    return 0;
                }
                if (wp == VK_RETURN) {
                    CommitPolyLine(win);
                    return 0;
                }
                if (wp == VK_BACK) {
                    win->annotCreateInkPoints.RemoveLast();
                    if (win->annotCreateInkPoints.len == 0) {
                        win->annotCreatePolyPage = 0;
                    }
                    ScheduleRepaint(win, 0);
                    return 0;
                }
            }
            if (wp == VK_ESCAPE && win->mouseAction == MouseAction::ImageRegion) {
                CancelDrag(win);
                return 0;
            }
            if (wp == VK_ESCAPE && HandwrittenSignatureIsPlacing(win)) {
                HandwrittenSignatureCancelPlace(win);
                return 0;
            }
            if (wp == VK_ESCAPE) {
                if (gEbookNote) {
                    CloseEbookNotePopup();
                    return 0;
                }
                WindowTab* keyTab = win->CurrentTab();
                if (keyTab && keyTab->selectedAnnotation) {
                    SetSelectedAnnotation(keyTab, nullptr);
                    return 0;
                }
                if (keyTab && keyTab->selectedEbookAnnotation) {
                    ClearSelectedEbookAnnotation(keyTab);
                    return 0;
                }
            }
            return DefWindowProc(hwnd, msg, wp, lp);

        case WM_SETCURSOR:
            if (OnSetCursor(win, hwnd)) {
                return TRUE;
            }
            return DefWindowProc(hwnd, msg, wp, lp);

        case WM_CONTEXTMENU:
            if (x == -1 || y == -1) {
                // if invoked with a keyboard (shift-F10) use current mouse position
                Point pt = HwndGetCursorPos(hwnd);
                x = pt.x;
                y = pt.y;
            }
            // super defensive
            if (x < 0) {
                x = 0;
            }
            if (y < 0) {
                y = 0;
            }
            OnWindowContextMenu(win, x, y);
            return 0;

        case WM_GESTURE:
            return OnGesture(win, msg, wp, lp);

        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
            if (OnPointerMessage(win, hwnd, msg, wp, lp)) {
                return 0;
            }
            return DefWindowProc(hwnd, msg, wp, lp);
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

///// methods needed for ChmUI canvases (should be subclassed by HtmlHwnd) /////

static LRESULT WndProcCanvasChmUI(MainWindow* win, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_SETCURSOR:
            // TODO: make (re)loading a document always clear the infotip
            win->DeleteToolTip();
            return DefWindowProc(hwnd, msg, wp, lp);

        default:
            return DefWindowProc(hwnd, msg, wp, lp);
    }
}

///// methods needed for FixedPageUI canvases with loading error /////

static void OnPaintError(MainWindow* win) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(win->hwndCanvas, &ps);

    auto bgCol = ThemeCanvasBackgroundColor();
    AutoDeleteBrush bgBrush = CreateSolidBrush(bgCol);
    FillRect(hdc, &ps.rcPaint, bgBrush);
    // Loading / error status is shown by the top-left notification banner.
    // Do not DrawCenteredText "Loading …" — same font on the full canvas looks
    // much larger than the banner (especially the last file of a multi-file open).

    EndPaint(win->hwndCanvas, &ps);
}

static LRESULT WndProcCanvasLoadError(MainWindow* win, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT:
            if (gRedrawLog) {
                logf("redraw: WM_PAINT hwnd=0x%p (canvas-error)\n", hwnd);
            }
            OnPaintError(win);
            return 0;

        case WM_SETCURSOR:
            // TODO: make (re)loading a document always clear the infotip
            win->DeleteToolTip();
            return DefWindowProc(hwnd, msg, wp, lp);

        default:
            return DefWindowProc(hwnd, msg, wp, lp);
    }
}

///// methods needed for all types of canvas /////

struct RepaintTaskData {
    MainWindow* win = nullptr;
    int delayInMs = 0;
};

static void RepaintTask(RepaintTaskData* d) {
    AutoDelete delData(d);

    auto win = d->win;
    if (!IsMainWindowValid(win)) {
        return;
    }
    if (!d->delayInMs) {
        WndProcCanvas(win->hwndCanvas, WM_TIMER, REPAINT_TIMER_ID, 0);
    } else if (!win->delayedRepaintTimer) {
        win->delayedRepaintTimer = SetTimer(win->hwndCanvas, REPAINT_TIMER_ID, (uint)d->delayInMs, nullptr);
    }
}

void ScheduleRepaint(MainWindow* win, int delayInMs) {
    if (gRedrawLog) {
        logf("redraw: ScheduleRepaint delayMs=%d canvas=0x%p\n", delayInMs, win->hwndCanvas);
    }
    auto data = new RepaintTaskData;
    data->win = win;
    data->delayInMs = delayInMs;
    auto fn = MkFunc0<RepaintTaskData>(RepaintTask, data);
    // even though RepaintAsync is mostly called from the UI thread,
    // we depend on the repaint message to happen asynchronously
    uitask::Post(fn, nullptr);
}

static void OnTimer(MainWindow* win, HWND hwnd, WPARAM timerId) {
    Point pt;

    if (!win || !IsMainWindowValid(win) || win->isBeingClosed) {
        return;
    }

    switch (timerId) {
        case kAnnotHoverTimerID:
            KillTimer(hwnd, kAnnotHoverTimerID);
            PresentAnnotHoverCard(win);
            return;

        case kCoverAnimationTimer: {
            WindowTab* tab = win->CurrentTab();
            if (!tab || GetTickCount64() >= tab->coverAnimationEnd) KillTimer(hwnd, kCoverAnimationTimer);
            InvalidateRect(hwnd, nullptr, FALSE);
            if (win->hwndPdfSplit && IsWindowVisible(win->hwndPdfSplit)) {
                InvalidateRect(win->hwndPdfSplit, nullptr, FALSE);
            }
            return;
        }
        case REPAINT_TIMER_ID:
            win->delayedRepaintTimer = 0;
            KillTimer(hwnd, REPAINT_TIMER_ID);
            win->RedrawAllIncludingNonClient();
            break;

        case SMOOTHSCROLL_TIMER_ID:
            if (MouseAction::Scrolling == win->mouseAction) {
                win->MoveDocBy(win->xScrollSpeed, win->yScrollSpeed);
            } else if (MouseAction::Selecting == win->mouseAction || MouseAction::SelectingText == win->mouseAction) {
                pt = HwndGetCursorPos(win->hwndCanvas);
                if (NeedsSelectionEdgeAutoscroll(win, pt.x, pt.y)) {
                    OnMouseMove(win, pt.x, pt.y, MK_CONTROL);
                }
            } else {
                KillTimer(hwnd, SMOOTHSCROLL_TIMER_ID);
                win->yScrollSpeed = 0;
                win->xScrollSpeed = 0;
            }
            break;

        case HOME_SCROLL_TIMER_ID:
            if (win->IsCurrentTabAbout()) {
                HomePageOnScrollTimer(win);
            } else {
                KillTimer(hwnd, HOME_SCROLL_TIMER_ID);
                win->homePageScrollTimer = 0;
            }
            break;

        case kHideCursorTimerID:
            // logf("got kHideCursorTimerID\n");
            KillTimer(hwnd, kHideCursorTimerID);
            if (win->InPresentation()) {
                // logf("hiding cursor because win->presentations\n");
                SetCursor((HCURSOR) nullptr);
            }
            break;

        case HIDE_FWDSRCHMARK_TIMER_ID:
            win->fwdSearchMark.hideStep++;
            if (1 == win->fwdSearchMark.hideStep) {
                SetTimer(hwnd, HIDE_FWDSRCHMARK_TIMER_ID, HIDE_FWDSRCHMARK_DECAYINTERVAL_IN_MS, nullptr);
            } else if (win->fwdSearchMark.hideStep >= HIDE_FWDSRCHMARK_STEPS) {
                KillTimer(hwnd, HIDE_FWDSRCHMARK_TIMER_ID);
                win->fwdSearchMark.show = false;
                ScheduleRepaint(win, 0);
            } else {
                ScheduleRepaint(win, 0);
            }
            break;

        case AUTO_RELOAD_TIMER_ID: {
            KillTimer(hwnd, AUTO_RELOAD_TIMER_ID);
            auto tab = win->CurrentTab();
            if (tab && tab->reloadOnFocus) {
                if (tab->ignoreNextAutoReload) {
                    tab->ignoreNextAutoReload = false;
                } else {
                    ApplyTabReloadOnFocus(win, tab, true);
                }
            }
            break;
        }

        case REFLOW_THEME_RETRY_TIMER_ID: {
            KillTimer(hwnd, REFLOW_THEME_RETRY_TIMER_ID);
            WindowTab* tab = win->CurrentTab();
            if (tab && tab->reloadOnFocus) {
                ApplyTabReloadOnFocus(win, tab, false);
            }
            break;
        }

        case READ_ALOUD_HIGHLIGHT_TIMER_ID: {
            WindowTab* raTab = GetReadAloudSourceTab();
            if (raTab && raTab->win == win && win->CurrentTab() == raTab) {
                TtsProcessEvents();
                ReadAloudUpdateAutoScroll(win);
                if (!TtsIsSpeaking() && raTab->readAloudChunkEnd >= str::Leni(raTab->readAloudText)) {
                    ReadAloudResumeIfIdle(raTab);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            } else {
                ReadAloudHighlightTimerStop(win);
            }
            break;
        }

        case kWheelZoomTimerID: {
            KillTimer(hwnd, kWheelZoomTimerID);
            ApplyPendingWheelZoom(win);
            break;
        }

        case kSmoothScrollTimerID: {
            DisplayModel* dm = win->AsFixed();
            // window might have been closed while the timer was running
            if (!dm) {
                return;
            }

            int current = dm->yOffset();
            int target = win->scrollTargetY;
            int delta = target - current;
            bool readAloudScroll = win->readAloudScrollFromCode;

            if (delta == 0) {
                KillTimer(hwnd, kSmoothScrollTimerID);
                if (readAloudScroll) {
                    win->readAloudScrollFromCode = false;
                    ReadAloudBarUpdate(win);
                } else {
                    WindowCompareNoteUserScroll(dm);
                }
            } else {
                // logf("Smooth scrolling from %d to %d (delta %d)\n", current, target, delta);

                double factor = readAloudScroll ? kReadAloudSmoothScrollFactor : gSmoothScrollingFactor;
                double step = delta * factor;

                // Round away from zero
                int dy = step < 0 ? (int)floor(step) : (int)ceil(step);
                dm->ScrollYTo(current + dy);
                if (dm->yOffset() == current) {
                    // target is out of reach (clamped scroll range, relayout); stop instead of spinning
                    KillTimer(hwnd, kSmoothScrollTimerID);
                    win->readAloudScrollFromCode = false;
                    if (readAloudScroll) {
                        ReadAloudBarUpdate(win);
                    } else {
                        WindowCompareNoteUserScroll(dm);
                    }
                    break;
                }
                if (!readAloudScroll) {
                    ReadAloudOnUserViewChanged(win);
                    WindowCompareNoteUserScroll(dm);
                }
            }
            break;
        }
    }
}

static void GetDropFilesResolved(HDROP hDrop, bool dragFinish, StrVec& files) {
    int nFiles = DragQueryFile(hDrop, DRAGQUERY_NUMFILES, nullptr, 0);
    char* path = nullptr;
    for (int i = 0; i < nFiles; i++) {
        // A MAX_PATH buffer drops the tail of a longer path. This file is 263
        // characters, so ".pdf" was cut off and the drop reported file-not-found.
        UINT cch = DragQueryFile(hDrop, i, nullptr, 0);
        if (cch == 0) {
            continue;
        }
        WCHAR* pathW = AllocArrayTemp<WCHAR>((size_t)cch + 1);
        if (DragQueryFile(hDrop, i, pathW, cch + 1) == 0) {
            continue;
        }
        path = ToUtf8Temp(pathW);
        if (str::EndsWithI(path, ".lnk")) {
            char* resolved = ResolveLnkTemp(path);
            if (resolved) {
                path = resolved;
            }
        }
        files.Append(path);
    }
    if (dragFinish) {
        DragFinish(hDrop);
    }
}

static void OnDropFiles(MainWindow* win, HDROP hDrop, bool dragFinish) {
    StrVec files;
    bool isShift = IsShiftPressed();

    GetDropFilesResolved(hDrop, dragFinish, files);
    for (char* path : files) {
        // The first dropped document may override the current window
        LoadArgs args(path, win);
        SetUserOpenActivateExisting(args);
        if (isShift && !win) {
            win = CreateAndShowMainWindow(nullptr);
            args.win = win;
        }
        StartLoadDocument(&args);
    }
}

// returns true if url looks like it could be an image URL
static bool IsImageUrl(const char* url) {
    // strip query string / fragment for extension check
    const char* q = str::FindChar(url, '?');
    const char* h = str::FindChar(url, '#');
    int len = str::Leni(url);
    if (q && (int)(q - url) < len) {
        len = (int)(q - url);
    }
    if (h && (int)(h - url) < len) {
        len = (int)(h - url);
    }
    // check for common image extensions
    const char* exts[] = {".png",  ".jpg",  ".jpeg", ".gif", ".bmp", ".tiff", ".tif",
                          ".webp", ".avif", ".heic", ".jxr", ".jp2", ".tga"};
    for (auto ext : exts) {
        int extLen = str::Leni(ext);
        if (len >= extLen) {
            TempStr ending = str::DupTemp(url + len - extLen, extLen);
            if (str::EqI(ending, ext)) {
                return true;
            }
        }
    }
    return false;
}

// Get the user's Downloads folder path
static TempStr GetDownloadsDirTemp() {
    WCHAR* pathW = nullptr;
    HRESULT hr = SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &pathW);
    if (FAILED(hr) || !pathW) {
        CoTaskMemFree(pathW);
        return nullptr;
    }
    TempStr res = ToUtf8Temp(pathW);
    CoTaskMemFree(pathW);
    return res;
}

// Extract a file name from a URL (last path component, without query/fragment)
static TempStr FileNameFromUrlTemp(const char* url) {
    // skip past scheme
    const char* s = str::FindChar(url, '/');
    if (s && s[1] == '/') {
        s += 2; // skip "//"
    }
    // find last '/' before any '?' or '#'
    const char* lastSlash = nullptr;
    const char* p = s ? s : url;
    while (*p && *p != '?' && *p != '#') {
        if (*p == '/') {
            lastSlash = p;
        }
        p++;
    }
    if (!lastSlash) {
        return nullptr;
    }
    int nameLen = (int)(p - lastSlash - 1);
    if (nameLen <= 0) {
        return nullptr;
    }
    return str::DupTemp(lastSlash + 1, nameLen);
}

struct DownloadAndOpenUrlData {
    char* url;
    HWND hwndCanvas;
};

static void DownloadAndOpenUrl(DownloadAndOpenUrlData* data) {
    TempStr url = data->url;
    HWND hwndCanvas = data->hwndCanvas;

    TempStr downloadsDir = GetDownloadsDirTemp();
    if (!downloadsDir) {
        logf("DownloadAndOpenUrl: failed to get Downloads folder\n");
        free(data->url);
        delete data;
        return;
    }

    TempStr fileName = FileNameFromUrlTemp(url);
    if (!fileName) {
        // generate a fallback name
        fileName = str::DupTemp("dropped_image.png");
    }

    TempStr destPath = path::JoinTemp(downloadsDir, fileName);

    // avoid overwriting: if file exists, add a numeric suffix
    if (file::Exists(destPath)) {
        TempStr ext = path::GetExtTemp(destPath);
        TempStr base = str::DupTemp(fileName, str::Leni(fileName) - str::Leni(ext));
        for (int i = 1; i < 1000; i++) {
            TempStr newName = str::FormatTemp("%s_%d%s", base, i, ext);
            destPath = path::JoinTemp(downloadsDir, newName);
            if (!file::Exists(destPath)) {
                break;
            }
        }
    }

    logf("DownloadAndOpenUrl: downloading '%s' to '%s'\n", url, destPath);

    Func1<HttpProgress*> emptyProgress;
    bool ok = HttpGetToFile(url, destPath, emptyProgress);
    if (!ok) {
        logf("DownloadAndOpenUrl: download failed for '%s'\n", url);
        free(data->url);
        delete data;
        return;
    }

    // verify the downloaded file is a supported image type
    Kind kind = GuessFileTypeFromContent(destPath);
    if (!IsEngineImageSupportedFileType(kind)) {
        logf("DownloadAndOpenUrl: downloaded file is not a supported image type: '%s'\n", destPath);
        file::Delete(destPath);
        free(data->url);
        delete data;
        return;
    }

    // ensure it has a good extension, some urls are like:
    // https://pbs.twimg.com/media/HEwit7bbQAAWiIO?format=jpg&name=large
    const char* ext = GetExtForKind(kind);
    if (!str::EndsWithI(destPath, ext)) {
        TempStr newDest = str::JoinTemp(destPath, ext);
        ok = file::Rename(newDest, destPath);
        if (ok) {
            destPath = newDest;
        }
    }

    // open the file on the UI thread
    char* pathDup = str::Dup(destPath);
    auto fn = MkFunc0<char>(
        [](char* path) {
            MainWindow* win = FindMainWindowByHwnd(GetForegroundWindow());
            if (!win && !gWindows.IsEmpty()) {
                win = gWindows.at(0);
            }
            if (win) {
                LoadArgs args(path, win);
                SetUserOpenActivateExisting(args);
                StartLoadDocument(&args);
            }
            free(path);
        },
        pathDup);
    uitask::Post(fn, "DownloadAndOpenUrl");

    free(data->url);
    delete data;
}

// Extract text from IDataObject (tries CF_UNICODETEXT, then CF_TEXT)
static TempStr GetTextFromDataObject(IDataObject* dataObj) {
    FORMATETC fmtUnicode = {CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    FORMATETC fmtAnsi = {CF_TEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    HRESULT hr = dataObj->GetData(&fmtUnicode, &medium);
    TempStr res;
    if (SUCCEEDED(hr) && medium.hGlobal) {
        WCHAR* w = (WCHAR*)GlobalLock(medium.hGlobal);
        res = w ? ToUtf8Temp(w) : nullptr;
        goto Cleanup;
    }
    hr = dataObj->GetData(&fmtAnsi, &medium);
    if (SUCCEEDED(hr) && medium.hGlobal) {
        char* s = (char*)GlobalLock(medium.hGlobal);
        res = s ? str::DupTemp(s) : nullptr;
        goto Cleanup;
    }
    return nullptr;
Cleanup:
    GlobalUnlock(medium.hGlobal);
    ReleaseStgMedium(&medium);
    return res;
}

// Check if IDataObject contains a URL (registered format "UniformResourceLocatorW" or "UniformResourceLocator")
static TempStr GetUrlFromDataObject(IDataObject* dataObj) {
    // try wide URL format first
    static CLIPFORMAT cfUrlW = (CLIPFORMAT)RegisterClipboardFormatW(L"UniformResourceLocatorW");
    if (cfUrlW) {
        FORMATETC fmt = {cfUrlW, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM medium{};
        HRESULT hr = dataObj->GetData(&fmt, &medium);
        if (SUCCEEDED(hr) && medium.hGlobal) {
            WCHAR* w = (WCHAR*)GlobalLock(medium.hGlobal);
            TempStr res = w ? ToUtf8Temp(w) : nullptr;
            GlobalUnlock(medium.hGlobal);
            ReleaseStgMedium(&medium);
            if (res && (str::StartsWithI(res, "http://") || str::StartsWithI(res, "https://"))) {
                return res;
            }
        }
    }
    // try ANSI URL format
    static CLIPFORMAT cfUrl = (CLIPFORMAT)RegisterClipboardFormatW(L"UniformResourceLocator");
    if (cfUrl) {
        FORMATETC fmt = {cfUrl, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM medium{};
        HRESULT hr = dataObj->GetData(&fmt, &medium);
        if (SUCCEEDED(hr) && medium.hGlobal) {
            char* s = (char*)GlobalLock(medium.hGlobal);
            TempStr res = s ? str::DupTemp(s) : nullptr;
            GlobalUnlock(medium.hGlobal);
            ReleaseStgMedium(&medium);
            if (res && (str::StartsWithI(res, "http://") || str::StartsWithI(res, "https://"))) {
                return res;
            }
        }
    }
    return nullptr;
}

static bool DataObjectHasFiles(IDataObject* dataObj) {
    FORMATETC fmt = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    return dataObj->QueryGetData(&fmt) == S_OK;
}

static bool DataObjectHasUrl(IDataObject* dataObj) {
    TempStr url = GetUrlFromDataObject(dataObj);
    if (url && IsImageUrl(url)) {
        return true;
    }
    // also check plain text that looks like an image URL
    TempStr text = GetTextFromDataObject(dataObj);
    if (text && (str::StartsWithI(text, "http://") || str::StartsWithI(text, "https://")) && IsImageUrl(text)) {
        return true;
    }
    return false;
}

class CanvasDropTarget : public IDropTarget {
    LONG refCount = 1;
    HWND hwnd = nullptr;

  public:
    explicit CanvasDropTarget(HWND h) : hwnd(h) {}

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IDropTarget) {
            *ppv = this;
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refCount); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&refCount);
        if (r == 0) {
            delete this;
        }
        return r;
    }

    STDMETHODIMP DragEnter(IDataObject* dataObj, __unused DWORD grfKeyState, __unused POINTL pt,
                           DWORD* pdwEffect) override {
        if (DataObjectHasFiles(dataObj) || DataObjectHasUrl(dataObj)) {
            *pdwEffect = DROPEFFECT_COPY;
        } else {
            *pdwEffect = DROPEFFECT_NONE;
        }
        return S_OK;
    }

    STDMETHODIMP DragOver(__unused DWORD grfKeyState, __unused POINTL pt, DWORD* pdwEffect) override {
        *pdwEffect = DROPEFFECT_COPY;
        return S_OK;
    }

    STDMETHODIMP DragLeave() override { return S_OK; }

    STDMETHODIMP Drop(IDataObject* dataObj, DWORD grfKeyState, __unused POINTL pt, DWORD* pdwEffect) override {
        *pdwEffect = DROPEFFECT_COPY;

        // first try file drops (CF_HDROP)
        FORMATETC fmtHDrop = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM medium{};
        HRESULT hr = dataObj->GetData(&fmtHDrop, &medium);
        if (SUCCEEDED(hr) && medium.hGlobal) {
            HDROP hDrop = (HDROP)medium.hGlobal;
            MainWindow* win = FindMainWindowByHwnd(hwnd);
            if (win) {
                OnDropFiles(win, hDrop, false);
            }
            ReleaseStgMedium(&medium);
            return S_OK;
        }

        // try URL drop
        TempStr url = GetUrlFromDataObject(dataObj);
        if (!url) {
            // fall back to plain text
            TempStr text = GetTextFromDataObject(dataObj);
            if (text && (str::StartsWithI(text, "http://") || str::StartsWithI(text, "https://"))) {
                url = text;
            }
        }

        if (url) {
            auto data = new DownloadAndOpenUrlData();
            data->url = str::Dup(url);
            data->hwndCanvas = hwnd;
            auto fn = MkFunc0<DownloadAndOpenUrlData>([](DownloadAndOpenUrlData* d) { DownloadAndOpenUrl(d); }, data);
            RunAsync(fn, "DownloadAndOpenUrl");
        }

        return S_OK;
    }
};

void RegisterCanvasDropTarget(HWND hwndCanvas) {
    auto* dt = new CanvasDropTarget(hwndCanvas);
    RegisterDragDrop(hwndCanvas, dt);
    dt->Release(); // RegisterDragDrop AddRef'd it
}

void RevokeCanvasDropTarget(HWND hwndCanvas) {
    RevokeDragDrop(hwndCanvas);
}

LRESULT CALLBACK WndProcCanvas(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    // messages that don't require win

    MainWindow* win = FindMainWindowByHwnd(hwnd);
    switch (msg) {
        case WM_DROPFILES:
            ReportIf(lp != 0 && lp != 1);
            OnDropFiles(win, (HDROP)wp, !lp);
            return 0;

            // https://docs.microsoft.com/en-us/windows/win32/winmsg/wm-erasebkgnd
        case WM_ERASEBKGND: {
            if (gRedrawLog) {
                RECT rc;
                GetClientRect(hwnd, &rc);
                logf("redraw: WM_ERASEBKGND hwnd=0x%p (canvas) rc=(%d,%d,%d,%d)\n", hwnd, rc.left, rc.top, rc.right,
                     rc.bottom);
            }
            // don't paint here; old content stays until WM_PAINT covers it
            // (CS_HREDRAW|CS_VREDRAW removed so no transparent flash)
            return 1;
        }

        case WM_NCHITTEST: {
            // return HTTRANSPARENT near frame edges so the parent frame
            // can handle resize hit-testing beyond kFrameBorderSize
            if (win && win->tabsInTitlebar && !IsZoomed(GetParent(hwnd))) {
                // Never steal scrollbar hits for frame resize — the vscroll
                // sits on the right edge where the resize strip would match.
                LRESULT ht = DefWindowProc(hwnd, msg, wp, lp);
                if (ht == HTVSCROLL || ht == HTHSCROLL || ht == HTGROWBOX) {
                    return ht;
                }
                int x = GET_X_LPARAM(lp);
                int y = GET_Y_LPARAM(lp);
                RECT wrc;
                GetWindowRect(GetParent(hwnd), &wrc);
                int b = kFrameResizeHitTest;
                int corner = FrameResizeCornerHitTest(GetParent(hwnd));
                bool onCorner = ((x - wrc.left) < corner || (wrc.right - x) <= corner) &&
                                ((y - wrc.top) < corner || (wrc.bottom - y) <= corner);
                if (onCorner || (x - wrc.left) < b || (wrc.right - x) <= b || (y - wrc.top) < b ||
                    (wrc.bottom - y) <= b) {
                    return HTTRANSPARENT;
                }
                return ht;
            }
            break;
        }
    }

    if (!win) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    if ((msg == WM_LBUTTONDOWN || msg == WM_NCLBUTTONDOWN || msg == WM_MOUSEMOVE || msg == WM_NCMOUSEMOVE ||
         msg == WM_SETCURSOR) &&
        HandleSidebarSplitterHit(win, hwnd, msg, lp)) {
        return msg == WM_SETCURSOR ? TRUE : 0;
    }

    // messages that require win
    switch (msg) {
        case WM_NCLBUTTONDOWN: {
            // Native track/arrow hold-to-repeat uses WM_TIMER. TOC paint storms used to
            // starve those timers; heights are recalculated outside paint now.
            LRESULT r = DefWindowProc(hwnd, msg, wp, lp);
            return r;
        }

        case WM_TIMER:
            OnTimer(win, hwnd, wp);
            return 0;

        case WM_SIZE:
            ResizePageImagePreview(hwnd);
            if (!IsIconic(win->hwndFrame)) {
                CloseWordLookup();
                if (gRedrawLog) {
                    RECT rc;
                    GetClientRect(hwnd, &rc);
                    logf("redraw: WM_SIZE hwnd=0x%p (canvas) size=(%d,%d)\n", hwnd, rc.right, rc.bottom);
                }

                win->UpdateCanvasSize();
                EbookNoteRefreshLayout(gEbookNote);
                // The read-aloud bar is a canvas child anchored to the old
                // bottom. A shrink (exit fullscreen onto the work area, minus
                // the toolbar) leaves it past the new client and clipped.
                ReadAloudBarUpdate(win);
                if (win->pdfSplitDividerDragging) {
                    // The bar is a child. Keep it on the pane edge before the
                    // scaled frame is painted, or it stays at the old width.
                    OverlayScrollbarUpdatePos(win->overlayScrollV);
                    OverlayScrollbarUpdatePos(win->overlayScrollH);
                    // Paint now. Invalidating leaves the resized window blank
                    // until the next message, which flashes the page.
                    PaintSplitDragPreviewNow(hwnd, win->pdfSplitDragFrame);
                    return 0;
                }
                // fully invalidate since layout depends on size
                // (replaces CS_HREDRAW | CS_VREDRAW which caused transparent flash)
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;

        case WM_GETOBJECT:
            // TODO: should we check for UiaRootObjectId, as in
            // http://msdn.microsoft.com/en-us/library/windows/desktop/ff625912.aspx ???
            // On the other hand
            // http://code.msdn.microsoft.com/windowsdesktop/UI-Automation-Clean-94993ac6/sourcecode?fileId=42883&pathId=2071281652
            // says that UiaReturnRawElementProvider() should be called regardless of lParam
            // Don't expose UIA automation in plugin mode yet. UIA is still too experimental
            if (gPluginMode) {
                return DefWindowProc(hwnd, msg, wp, lp);
            }
            // disable UIAutomation in release builds until concurrency issues and
            // memory leaks have been figured out and fixed
            if (!gIsDebugBuild) {
                return DefWindowProc(hwnd, msg, wp, lp);
            }
            if (!win->CreateUIAProvider()) {
                return DefWindowProc(hwnd, msg, wp, lp);
            }
            // TODO: should win->uiaProvider->Release() as in
            // http://msdn.microsoft.com/en-us/library/windows/desktop/gg712214.aspx
            // and http://www.code-magazine.com/articleprint.aspx?quickid=0810112&printmode=true ?
            // Maybe instead of having a single provider per win, we should always create a new one
            // like in this sample:
            // http://code.msdn.microsoft.com/windowsdesktop/UI-Automation-Clean-94993ac6/sourcecode?fileId=42883&pathId=2071281652
            // currently win->uiaProvider refCount is really out of wack in MainWindow::~MainWindow
            // from logging it seems that UiaReturnRawElementProvider() increases refCount by 1
            // and since WM_GETOBJECT is called many times, it accumulates
            return UiaReturnRawElementProvider(hwnd, wp, lp, win->uiaProvider);

        default:
            // TODO: achieve this split through subclassing or different window classes
            if (win->IsDocLoaded() && win->AsFixed()) {
                HomePageDestroySearch(win);
                return WndProcCanvasFixedPageUI(win, hwnd, msg, wp, lp);
            }

            if (win->AsChm()) {
                HomePageDestroySearch(win);
                return WndProcCanvasChmUI(win, hwnd, msg, wp, lp);
            }

            if (win->IsCurrentTabAbout()) {
                return WndProcCanvasAbout(win, hwnd, msg, wp, lp);
            }

            HomePageDestroySearch(win);
            return WndProcCanvasLoadError(win, hwnd, msg, wp, lp);
    }
}
