/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include <UIAutomationCore.h>
#include <UIAutomationCoreApi.h>
#include "utils/ScopedWin.h"
#include "utils/FileUtil.h"
#include "utils/WinUtil.h"
#include "utils/Dpi.h"
#include "utils/GuessFileType.h"
#include "utils/UITask.h"

#include "wingui/UIModels.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"

#include "wingui/LabelWithCloseWnd.h"
#include "wingui/FrameRateWnd.h"

#include "Settings.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "GlobalPrefs.h"
#include "ChmModel.h"
#include "DisplayModel.h"
#include "ProgressUpdateUI.h"
#include "Notifications.h"
#include "TextSelection.h"
#include "TextSearch.h"
#include "Annotation.h"
#include "OverlayScrollbar.h"
#include "SumatraPDF.h"
#include "MainWindow.h"
#include "FindBar.h"
#include "HomePage.h"
#include "FindWindow.h"
#include "SearchAndDDE.h"
#include "WindowTab.h"
#include "TableOfContents.h"
#include "TocCalib.h"
#include "resource.h"
#include "Commands.h"
#include "Selection.h"
#include "SelectionToolbar.h"
#include "DisplayFilter.h"
#include "Toolbar.h"
#include "HandwrittenSignature.h"
#include "Flags.h"
#include "StressTesting.h"
#include "Translations.h"
#include "uia/Provider.h"

#include "utils/Log.h"

static void SafeDeleteTabsCtrl(TabsCtrl* tabsCtrl) {
    logf("SafeDeleteTabsCtrl: 0x%p\n", tabsCtrl);
    delete tabsCtrl;
}
#include "Theme.h"
#include "DarkModeSubclass.h"
#include "utils/WinDynCalls.h"
#include "Canvas.h"

#include "utils/Log.h"

struct LinkHandler : ILinkHandler {
    MainWindow* win = nullptr;

    explicit LinkHandler(MainWindow* w) {
        ReportIf(!w);
        win = w;
    }
    ~LinkHandler() override;

    DocController* GetDocController() override { return win->ctrl; }
    void GotoLink(IPageDestination*) override;
    void GotoNamedDest(const char*) override;
    void ScrollTo(IPageDestination*) override;
    void LaunchURL(const char*) override;
    void LaunchFile(const char* path, IPageDestination*) override;
    IPageDestination* FindTocItem(TocItem* item, const char* name, bool partially) override;
};

LinkHandler::~LinkHandler() {
    // do nothing
}

Vec<MainWindow*> gWindows;

StaticLink::StaticLink(Rect rect, const char* target, const char* infotip) {
    this->rect = rect;
    this->target = str::Dup(target);
    this->tooltip = str::Dup(infotip);
}

StaticLink::~StaticLink() {
    str::Free(target);
    str::Free(tooltip);
}

MainWindow::MainWindow(HWND hwnd) {
    hwndFrame = hwnd;
    frameDpi = DpiGetForHwnd(hwnd);
    linkHandler = new LinkHandler(this);
    cbHandler = CreateControllerCallbackHandler(this);
}

static WORD dotPatternBmp[8] = {0x00aa, 0x0055, 0x00aa, 0x0055, 0x00aa, 0x0055, 0x00aa, 0x0055};

void CreateMovePatternLazy(MainWindow* win) {
    if (win->bmpMovePattern) {
        return;
    }
    win->bmpMovePattern = CreateBitmap(8, 8, 1, 1, dotPatternBmp);
    ReportIf(!win->bmpMovePattern);
    win->brMovePattern = CreatePatternBrush(win->bmpMovePattern);
    ReportIf(!win->brMovePattern);
}

MainWindow::~MainWindow() {
    CloseEbookNotePopup();
    CloseMarkupNotePopup(true);
    KillTimer(hwndCanvas, kSmoothScrollTimerID);
    KillTimer(hwndCanvas, kWheelZoomTimerID);
    FinishStressTest(this);

    ReportIf(TabCount() > 0);
    // ReportIf(ctrl); // TODO: seen in crash report
    ReportIf(linkOnLastButtonDown);

    UnsubclassToc(this);

    OverlayScrollbarDestroy(overlayScrollV);
    OverlayScrollbarDestroy(overlayScrollH);

    DeleteObject(brMovePattern);
    DeleteObject(bmpMovePattern);
    DeleteObject(annotResizeBg);
    DeleteObject(annotResizeShape);
    DeleteObject(brControlBgColor);

    // release our copy of UIA provider
    // the UI automation still might have a copy somewhere
    if (uiaProvider) {
        if (AsFixed()) {
            uiaProvider->OnDocumentUnload();
        }
        uiaProvider->Release();
    }

    DeleteFindBar(this);
    DeleteFindWindow(this);
    DeleteFindWindow(this);
    DeleteTocCalibUi(this);

    // stop the find-bar match-count background thread before we're freed
    // (it reads our fields; a pending CountEndTask closes the handle later)
    if (findCountThread) {
        InterlockedIncrement(&findCountEpoch);
        WaitForSingleObject(findCountThread, INFINITE);
        findCountThread = nullptr;
    }
    str::FreePtr(&findCountText);
    str::FreePtr(&findCountPendingText);
    ClearFindMatches(this);

    delete linkHandler;
    delete pdfSplitDragFrame;
    delete buffer;
    delete tabSelectionHistory;
    DeleteVecMembers(staticLinks);
    HomePageClearSelection(this);
    auto tabs = Tabs();
    DeleteVecMembers(tabs);
    {
        TabsCtrl* tabsCtrlToDelete = tabsCtrl;
        logf("~MainWindow: destroy tabsCtrl: 0x%p, HWND: 0x%p\n", tabsCtrlToDelete, tabsCtrlToDelete->hwnd);
        // Tab close can re-enter comctl32 subclass dispatch while unwinding
        // the current message. Destroy the HWND now, but defer deleting the
        // C++ object until the UI task queue runs after message dispatch.
        tabsCtrlToDelete->Destroy();
        auto fn = MkFunc0(SafeDeleteTabsCtrl, tabsCtrlToDelete);
        uitask::Post(fn, "SafeDeleteTabsCtrl");
        tabsCtrl = nullptr;
    }

    // cbHandler is passed into DocController and must be deleted afterwards
    // (all controllers should have been deleted prior to MainWindow, though)
    delete cbHandler;

    DeleteSelectionToolbar(this);
    DeleteDisplayFilterPanel(this);

    delete frameRateWnd;
    delete windowBtnTip;
    delete infotip;
    delete tocTreeView;
    delete tocFilterEdit;
    delete tocFilteredTree;
    if (favTreeView) {
        delete favTreeView->treeModel;
        delete favTreeView;
    }

    delete sidebarSplitter;
    delete favSplitter;
    delete tocLabelWithClose;
    delete favLabelWithClose;
}

void ClearMouseState(MainWindow* win) {
    win->dragStartPending = false;
    win->textDragPending = false;
    win->imageDragPending = false;
    win->imageDragElement = nullptr;
    win->ebookAnnotationDragPending = nullptr;
    win->linkOnLastButtonDown = nullptr;
    win->annotationUnderCursor = nullptr;
    if (win->annotCreateToolCmd != 0) {
        win->annotCreateToolCmd = 0;
        win->annotCreateToolLocked = false;
        win->annotCreateInkPoints.Reset();
        win->annotCreatePolyPage = 0;
        win->annotCreatePolyIgnoreUp = false;
        win->annotCreatePolyRightClick = false;
        UpdateAnnotToolToolbarButtons(win);
    }
    win->ocrRegionPending = false;
}

void SetAnnotCreateTool(MainWindow* win, int cmdId) {
    if (!win) {
        return;
    }
    int prevTool = win->annotCreateToolCmd;
    if (cmdId != 0) {
        if (WindowTab* tab = win->CurrentTab()) {
            ClearPdfAnnotationInteraction(tab);
        }
    }
    HandwrittenSignatureCancelPlace(win);
    win->imageRegionPending = false;
    win->imageRegionForAskAi = false;
    // The toolbar delivers a double-click as two presses of the same command.
    // The second press locks the tool instead of turning it off.
    DWORD now = GetTickCount();
    bool doubleClick = cmdId != 0 && cmdId == win->annotCreateToolClickCmd &&
                       (now - win->annotCreateToolClickTick) <= (DWORD)GetDoubleClickTime();
    win->annotCreateToolClickCmd = cmdId;
    win->annotCreateToolClickTick = now;
    if (cmdId == 0 || (win->annotCreateToolCmd == cmdId && !doubleClick)) {
        win->annotCreateToolCmd = 0;
        win->annotCreateToolLocked = false;
    } else {
        win->annotCreateToolCmd = cmdId;
        win->annotCreateToolLocked = IsCtrlPressed() || doubleClick;
    }
    win->annotCreateInkPoints.Reset();
    win->annotCreatePolyPage = 0;
    win->annotCreatePolyIgnoreUp = false;
    win->annotCreatePolyRightClick = false;
    if (win->mouseAction == MouseAction::CreatingAnnotation) {
        win->mouseAction = MouseAction::None;
        if (GetCapture() == win->hwndCanvas) {
            ReleaseCapture();
        }
    }
    UpdateAnnotToolToolbarButtons(win);
    bool placeNow = win->annotCreateToolCmd == CmdCreateAnnotText || win->annotCreateToolCmd == CmdCreateAnnotStamp;
    bool placeWas = prevTool == CmdCreateAnnotText || prevTool == CmdCreateAnnotStamp;
    if (placeNow && win->hwndCanvas) {
        win->dragPrevPos = HwndGetCursorPos(win->hwndCanvas);
        ScheduleRepaint(win, 0);
        SendMessageW(win->hwndCanvas, WM_SETCURSOR, (WPARAM)win->hwndCanvas, MAKELPARAM(HTCLIENT, 0));
    } else if (placeWas) {
        ScheduleRepaint(win, 0);
    }
}

bool MainWindow::HasDocsLoaded() const {
    int nTabs = TabCount();
    if (nTabs == 0) {
        // logf("HasDocsLoaded: false because nTabs == 0\n");
        return true;
    }
    for (int i = 0; i < nTabs; i++) {
        auto tab = GetTab(i);
        if (!tab->IsAboutTab()) {
            // logf("HasDocsLoaded: true because GetTab(i) !IsAboutTab()\n");
            return true;
        }
    }
    // logf("HasDocsLoaded: false because all %d tabs are IsAboutTab()\n", nTabs);
    return false;
}

bool MainWindow::IsCurrentTabAbout() const {
    WindowTab* tab = CurrentTab();
    if (!tab) {
        return true;
    }
    return tab->IsAboutTab();
}

static bool CtrlMatchesCurrentTab(const MainWindow* win) {
    if (!win || !win->ctrl) {
        return false;
    }
    WindowTab* tab = win->CurrentTab();
    return tab && tab->ctrl == win->ctrl;
}

bool MainWindow::IsDocLoaded() const {
    return CtrlMatchesCurrentTab(this);
}

WindowTab* MainWindow::CurrentTab() const {
    WindowTab* curr = currentTabTemp;
    if (curr != nullptr) {
        return curr;
    }
    if (!tabsCtrl) {
        return nullptr;
    }
    int i = tabsCtrl->GetSelected();
    if (i >= 0) {
        curr = GetTab(i);
        return curr;
    }
#if 0
    int nTabs = TabCount();
    ReportIf(nTabs > 0);
    if (nTabs > 0) {
        curr = GetTab(0);
        return curr;
    }
#endif
    return nullptr;
}

int MainWindow::TabCount() const {
    return tabsCtrl->TabCount();
}

WindowTab* MainWindow::GetTab(int idx) const {
    WindowTab* tab = GetTabsUserData<WindowTab*>(tabsCtrl, idx);
    return tab;
}

int MainWindow::GetTabIdx(WindowTab* tab) const {
    int nTabs = tabsCtrl->TabCount();
    for (int i = 0; i < nTabs; i++) {
        WindowTab* t = GetTabsUserData<WindowTab*>(tabsCtrl, i);
        if (t == tab) {
            return i;
        }
    }
    return -1;
}

Vec<WindowTab*> MainWindow::Tabs() const {
    Vec<WindowTab*> res;
    if (!tabsCtrl) { // null seen in crash report
        return res;
    }
    int nTabs = tabsCtrl->TabCount();
    for (int i = 0; i < nTabs; i++) {
        WindowTab* tab = GetTabsUserData<WindowTab*>(tabsCtrl, i);
        res.Append(tab);
    }
    return res;
}

DisplayModel* MainWindow::AsFixed() const {
    if (!ctrl || !CtrlMatchesCurrentTab(this)) {
        return nullptr;
    }
    return ctrl->AsFixed();
}

ChmModel* MainWindow::AsChm() const {
    if (!CtrlMatchesCurrentTab(this)) {
        return nullptr;
    }
    return ctrl->AsChm();
}

DoubleBuffer* ClonePaintFrame(HWND hwnd, DoubleBuffer* src) {
    if (!hwnd || !src || !src->HasBitmap() || src->rect.IsEmpty()) {
        return nullptr;
    }
    auto* copy = new DoubleBuffer(hwnd, Rect(0, 0, src->rect.dx, src->rect.dy));
    if (!copy->HasBitmap()) {
        delete copy;
        return nullptr;
    }
    BitBlt(copy->GetDC(), 0, 0, src->rect.dx, src->rect.dy, src->GetDC(), 0, 0, SRCCOPY);
    return copy;
}

void PaintSplitDragPreview(HDC hdc, DoubleBuffer* frame, Size dest) {
    if (!hdc || dest.dx <= 0 || dest.dy <= 0) {
        return;
    }
    // Fill and scale off screen, then copy once. Doing those steps on the
    // window DC shows a blank frame between them.
    HDC mem = CreateCompatibleDC(hdc);
    if (!mem) {
        return;
    }
    HBITMAP bmp = CreateCompatibleBitmap(hdc, dest.dx, dest.dy);
    if (!bmp) {
        DeleteDC(mem);
        return;
    }
    HGDIOBJ old = SelectObject(mem, bmp);
    RECT client{0, 0, dest.dx, dest.dy};
    ScopedGdiObj<HBRUSH> bg(CreateSolidBrush(ThemeCanvasBackgroundColor()));
    FillRect(mem, &client, bg);
    if (frame && frame->HasBitmap() && frame->rect.dx > 0 && frame->rect.dy > 0) {
        // Fit-width zoom follows the pane width. Scale both axes by that ratio so
        // the page grows and shrinks instead of being pulled sideways.
        int dw = dest.dx;
        int dh = MulDiv(frame->rect.dy, dest.dx, frame->rect.dx);
        SetStretchBltMode(mem, COLORONCOLOR);
        StretchBlt(mem, 0, 0, dw, dh, frame->GetDC(), 0, 0, frame->rect.dx, frame->rect.dy, SRCCOPY);
    }
    BitBlt(hdc, 0, 0, dest.dx, dest.dy, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void PaintSplitDragPreviewNow(HWND hwnd, DoubleBuffer* frame) {
    if (!hwnd) {
        return;
    }
    Rect rc = ClientRect(hwnd);
    if (rc.IsEmpty()) {
        return;
    }
    HDC hdc = GetDC(hwnd);
    if (hdc) {
        PaintSplitDragPreview(hdc, frame, rc.Size());
        ReleaseDC(hwnd, hdc);
    }
    ValidateRect(hwnd, nullptr);
}

// Notify both display model and double-buffer (if they exist)
// about a potential change of available canvas size
void MainWindow::UpdateCanvasSize() {
    // Divider drag paints a scaled copy of the current frame. Relayout here
    // would restart fit-width on every pixel and fight that preview.
    if (pdfSplitDividerDragging) {
        return;
    }
    Rect rc = ClientRect(hwndCanvas);
    if (buffer && canvasRc == rc) {
        // The find gutter changes the page width without resizing the canvas window.
        DisplayModel* dm = AsFixed();
        if (dm) {
            Size view = GetViewPortSize();
            // Compare the supplied canvas size, not the inner viewport which
            // excludes scrollbars. Otherwise a theme-only update relayouts the
            // entire book even though the canvas has not changed.
            if (dm->totalViewPortSize != view) {
                dm->SetViewPortSize(view);
                OnFindViewLayoutChanged(this);
                ScheduleRepaint(this, 0);
                PresentEbookFontReloadAfterLayout(this);
                ApplyReadestEbookPage(this);
                if (ClientRect(hwndCanvas) != rc) {
                    UpdateCanvasSize();
                }
            }
        }
        return;
    }
    canvasRc = rc;

    // create a new output buffer and notify the model
    // about the change of the canvas size
    // Carry the previous frame into the new buffer, anchored to the edge that
    // does not move (same rule as the live-drag presentation in Canvas.cpp),
    // so a resize never flashes an empty canvas even when the document
    // repaint is deferred or its renders are still pending.
    DoubleBuffer* oldBuffer = buffer;
    buffer = new DoubleBuffer(hwndCanvas, canvasRc);
    // ShowScrollBar during a paint can recreate this buffer; fill so the next
    // blit is not uninitialized black.
    if (buffer && !canvasRc.IsEmpty()) {
        HDC bufDC = buffer->GetDC();
        if (bufDC) {
            FillRect(bufDC, canvasRc, ThemeCanvasBackgroundColor());
            if (oldBuffer && oldBuffer->HasBitmap() && !oldBuffer->rect.IsEmpty()) {
                int dx = canvasRc.dx - oldBuffer->rect.dx;
                // Sidebar drag: the canvas's right edge stays put.
                int dstX = dx > 0 ? dx : 0;
                int srcX = dx < 0 ? -dx : 0;
                int w = std::min(canvasRc.dx - dstX, oldBuffer->rect.dx - srcX);
                int h = std::min(canvasRc.dy, oldBuffer->rect.dy);
                if (w > 0 && h > 0) {
                    BitBlt(bufDC, dstX, 0, w, h, oldBuffer->GetDC(), srcX, 0, SRCCOPY);
                }
            }
        }
    }
    delete oldBuffer;
    HomePageInvalidateScrollCache(this);

    if (IsDocLoaded()) {
        // the display model needs to know the full size (including scroll bars)
        ctrl->SetViewPortSize(GetViewPortSize());
        OnFindViewLayoutChanged(this);
    }
    if (CurrentTab()) {
        CurrentTab()->canvasRc = canvasRc;
    }

    RelayoutNotifications(hwndCanvas);
    // A font-size reload can finish pagination and still be showing the old
    // frame. The new viewport is the layout that placement was waiting for.
    PresentEbookFontReloadAfterLayout(this);
    ApplyReadestEbookPage(this);
}

Size MainWindow::GetViewPortSize() const {
    Size size = canvasRc.Size();
    // Search hit marks are drawn inside the scrollbar, not in a page gutter.
    size.dx = std::max(0, size.dx - FindPositionGutterWidth(this));
    // can be empty transiently during RelayoutFrame / EndDeferWindowPos

    // Standard self-drawn gutters are deducted by DisplayModel, just as the
    // old native gutters were. The canvas itself has no non-client scrollbar.
    return size;
}

static BOOL CALLBACK RedrawHwndCallback(HWND hwnd, LPARAM lp) {
    bool update = (bool)lp;
    InvalidateRect(hwnd, nullptr, true);
    if (update) {
        UpdateWindow(hwnd);
    }
    return TRUE;
}

void MainWindow::RedrawAll(bool update) const {
    if (gRedrawLog) {
        logf("redraw: RedrawAll update=%d frame=0x%p\n", (int)update, this->hwndFrame);
    }
    EnumChildWindows(this->hwndFrame, RedrawHwndCallback, (LPARAM)update);
    RedrawHwndCallback(this->hwndFrame, (LPARAM)update);
}

void MainWindow::RedrawAllIncludingNonClient() const {
    if (gRedrawLog) {
        logf("redraw: RedrawAllIncludingNonClient canvas=0x%p\n", this->hwndCanvas);
    }
    InvalidateRect(this->hwndCanvas, nullptr, false);
    RedrawWindow(this->hwndCanvas, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
}

void MainWindow::ChangePresentationMode(PresentationMode mode) {
    presentation = mode;
    if (PM_BLACK_SCREEN == mode || PM_WHITE_SCREEN == mode) {
        DeleteToolTip();
    }
    RedrawAll();
}

bool MainWindow::InPresentation() const {
    return presentation != PM_DISABLED;
}

static HWND FindModalOwnedBy(HWND hwndParent) {
    HWND hwnd = nullptr;
    while (true) {
        hwnd = FindWindowExW(HWND_DESKTOP, hwnd, nullptr, nullptr);
        if (hwnd == nullptr) {
            break;
        }
        bool isDlg = (GetWindowStyle(hwnd) & WS_DLGFRAME) != 0;
        if (!isDlg) {
            continue;
        }
        if (GetWindow(hwnd, GW_OWNER) != hwndParent) {
            continue;
        }
        return hwnd;
    }
    return nullptr;
}

void MainWindow::Focus() const {
    // Do not SetForegroundWindow when embedded in a host (TC lister / -plugin): that
    // steals keyboard focus from Total Commander (upstream #3798 / #4917) and can make
    // a half-reparented frame flash as a top-level window.
    if (!NeedsWindowEmbeddingHacks()) {
        HwndToForeground(hwndFrame);
    }
    // set focus to an owned modal dialog if there is one
    HWND hwnd = FindModalOwnedBy(hwndFrame);
    if (hwnd != nullptr) {
        HwndSetFocus(hwnd);
        return;
    }
    HwndSetFocus(hwndFrame);
}

void MainWindow::ToggleZoom() const {
    if (CurrentTab()) {
        CurrentTab()->ToggleZoom();
    }
}

void MainWindow::MoveDocBy(int dx, int dy, bool turnPageAtEdge) const {
    ReportIf(!CurrentTab());
    CurrentTab()->MoveDocBy(dx, dy, turnPageAtEdge);
}

void MainWindow::ShowToolTip(const char* text, Rect& rc, bool multiline) const {
    if (str::IsEmpty(text)) {
        DeleteToolTip();
        return;
    }
    infotip->SetSingle(text, rc, multiline);
}

void MainWindow::DeleteToolTip() const {
    infotip->Delete();
}

bool MainWindow::CreateUIAProvider() {
    if (uiaProvider) {
        return true;
    }
    uiaProvider = new SumatraUIAutomationProvider(this->hwndCanvas);
    if (!uiaProvider) {
        return false;
    }
    // load data to provider
    if (AsFixed()) {
        uiaProvider->OnDocumentLoad(AsFixed());
    }
    return true;
}

void LinkHandler::GotoLink(IPageDestination* dest) {
    ReportIf(!win || win->linkHandler != this);
    if (!dest || !win || !win->IsDocLoaded()) {
        return;
    }

    Kind kind = dest->GetKind();

    if (kindDestinationScrollTo == kind) {
        // TODO: respect link->ld.gotor.new_window for PDF documents ?
        ScrollTo(dest);
        return;
    }
    if (kindDestinationLaunchURL == kind) {
        auto d = (PageDestinationURL*)dest;
        LaunchURL(d->url);
        return;
    }
    if (kindDestinationLaunchFile == kind) {
        PageDestinationFile* fileDest = (PageDestinationFile*)dest;
        this->LaunchFile(fileDest->path, dest);
        return;
    }
    if (kindDestinationLaunchEmbedded == kind) {
        PageDestination* pd = (PageDestination*)dest;
        if (pd->embedObjNum > 0) {
            EngineBase* engine = win->CurrentTab()->AsFixed()->GetEngine();
            ByteSlice data = EngineMupdfLoadAnnotAttachment(engine, pd->embedObjNum);
            if (!data.empty()) {
                const char* fileName = pd->GetValue2();
                logf("GotoLink: opening file attachment annotation '%s', objNum: %d, size: %d\n", fileName,
                     pd->embedObjNum, (int)data.sz);
                TempStr tmpDir = GetTempDirTemp();
                if (tmpDir) {
                    TempStr tmpPath = path::JoinTemp(tmpDir, path::GetBaseNameTemp(fileName));
                    if (file::WriteFile(tmpPath, data)) {
                        SumatraLaunchBrowser(tmpPath);
                    }
                }
                str::Free(data.data());
            }
        }
        return;
    }

    if (kindDestinationAttachment == kind) {
        // Not handled here. Must use context menu to trigger launching
        // embedded files
        return;
    }

    // EPUB/DjVu links normally go through DocController::HandleLink; CHM and legacy
    // paths may call GotoLink directly with these kinds.
    if (kindDestinationMupdf == kind || kindDestinationDjVu == kind) {
        DocController* ctrl = win->ctrl;
        DisplayModel* dm = ctrl ? ctrl->AsFixed() : nullptr;
        EngineBase* engine = dm ? dm->GetEngine() : nullptr;
        if (engine && (engine->kind == kindEngineMupdf || engine->kind == kindEngineDjVu)) {
            ctrl->HandleLink(dest, this);
            return;
        }
    }

    logf("LinkHandler::GotoLink: unhandled destination kind '%s'\n", kind);
}

void LinkHandler::ScrollTo(IPageDestination* dest) {
    ReportIf(!win || !win->ctrl || win->linkHandler != this);
    if (!dest || !win || !win->ctrl || !win->IsDocLoaded()) {
        return;
    }
    // TODO: this seems like a hack, there should be a better way
    // https://github.com/sumatrapdfreader/sumatrapdf/issues/3499
    ChmModel* chm = win->ctrl->AsChm();
    if (chm) {
        chm->HandleLink(dest, nullptr);
        return;
    }
    int pageNo = PageDestGetPageNo(dest);
    if (!win->ctrl->ValidPageNo(pageNo)) {
        return;
    }
    RectF rect = PageDestGetRect(dest);
    float zoom = PageDestGetZoom(dest);
    win->ctrl->ScrollTo(pageNo, rect, zoom);
}

void LinkHandler::LaunchURL(const char* uri) {
    if (!uri) {
        /* ignore missing URLs */;
        return;
    }

    char* path = str::DupTemp(uri);
    char* colon = str::FindChar(path, ':');
    char* hash = str::FindChar(path, '#');
    if (!colon || (hash && colon > hash)) {
        // treat relative URIs as file paths (without fragment identifier)
        if (hash) {
            *hash = '\0';
        }
        str::TransCharsInPlace(path, "/", "\\");
        url::DecodeInPlace(path);
        // LaunchFile will reject unsupported file types
        this->LaunchFile(path, nullptr);
    } else {
        // LaunchBrowser will reject unsupported URI schemes
        // TODO: support file URIs?
        SumatraLaunchBrowser(path);
    }
}

// return true if we can load the file based on sniffing file type from content
static bool IsFileSupportedByContent(const char* filePath) {
    Kind kindSniffed = GuessFileType(filePath, true);
    return IsSupportedFileType(kindSniffed, true);
}

// for safety, only handle relative paths and only open them in SumatraPDF
// (unless they're of an allowed perceived type) and never launch any external
// file in plugin mode (where documents are supposed to be self-contained)
void LinkHandler::LaunchFile(const char* pathOrig, IPageDestination* remoteLink) {
    if (gPluginMode || !CanAccessDisk()) {
        return;
    }

    TempStr path = str::ReplaceTemp(pathOrig, "/", "\\");
    if (str::StartsWith(path, ".\\")) {
        path = path + 2;
    }

    TempStr fullPath = path;
    bool isAbsPath = str::StartsWith(path, "\\");
    if (str::Len(path) >= 2 && path[1] == ':') {
        /* technically c: is not abs, only c:\\ */
        isAbsPath = true;
    }
#if 0
    // we used to not allow absolute links due to security, but if we can open
    // the doc we should assume we can handle it securely
    if (isAbsPath) {
        return;
    }
#endif
    if (!isAbsPath) {
        auto dir = path::GetDirTemp(win->ctrl->GetFilePath());
        fullPath = path::JoinTemp(dir, path);
        fullPath = path::NormalizeTemp(fullPath);
    }
    path::Type pathType = path::GetType(fullPath);
    if (pathType == path::Type::None) {
        auto win = gWindows[0];
        ShowErrorLoadingNotification(win, fullPath, true);
        return;
    }
    if (pathType == path::Type::Dir) {
        SumatraOpenPathInDefaultFileManager(fullPath);
        return;
    }

    bool canWeOpenIt = IsFileSupportedByContent(fullPath);
    if (!canWeOpenIt) {
        SumatraOpenPathInDefaultFileManager(fullPath);
        return;
    }

    // TODO: respect link->ld.gotor.new_window for PDF documents ?
    MainWindow* newWin = FindMainWindowByFile(fullPath, true);
    // TODO: don't show window until it's certain that there was no error
    if (!newWin) {
        LoadArgs args(fullPath, win);
        args.syncLoad = true;
        newWin = LoadDocument(&args);
        if (!newWin) {
            return;
        }
    }

    if (!newWin->IsDocLoaded()) {
        bool quitIfLast = false;
        CloseCurrentTab(newWin, quitIfLast);
        // OpenFileExternally rejects files we'd otherwise
        // have to show a notification to be sure (which we
        // consider bad UI and thus simply don't)
        bool ok = OpenFileExternally(fullPath);
        if (!ok) {
            ShowErrorLoadingNotification(newWin, fullPath, true);
        }
        return;
    }

    newWin->Focus();
    if (!remoteLink) {
        return;
    }

    char* destName = PageDestGetName(remoteLink);
    if (destName) {
        IPageDestination* dest = newWin->ctrl->GetNamedDest(destName);
        if (dest) {
            newWin->linkHandler->ScrollTo(dest);
            delete dest;
        }
    } else {
        newWin->linkHandler->ScrollTo(remoteLink);
    }
}

// normalizes case and whitespace in the string
static TempStr NormalizeFuzzyTemp(const char* str) {
    TempStr dup = str::DupTemp(str);
    str::ToLowerInPlace(dup);
    str::NormalizeWSInPlace(dup);
    // cf. AddTocItemToView
    return dup;
}

static bool MatchFuzzy(const char* s1, const char* s2, bool partially) {
    if (!partially) {
        return str::Eq(s1, s2);
    }

    // only match at the start of a word (at the beginning and after a space)
    for (const char* last = s1; (last = str::Find(last, s2)) != nullptr; last++) {
        if (last == s1 || *(last - 1) == ' ') {
            return true;
        }
    }
    return false;
}

// finds the first ToC entry that (partially) matches a given normalized name
// (ignoring case and whitespace differences)
IPageDestination* LinkHandler::FindTocItem(TocItem* item, const char* name, bool partially) {
    for (; item; item = item->next) {
        if (item->title) {
            TempStr fuzTitle = NormalizeFuzzyTemp(item->title);
            if (MatchFuzzy(fuzTitle, name, partially)) {
                return item->GetPageDestination();
            }
        }
        IPageDestination* dest = FindTocItem(item->child, name, partially);
        if (dest) {
            return dest;
        }
    }
    return nullptr;
}

void LinkHandler::GotoNamedDest(const char* name) {
    ReportIf(!win || win->linkHandler != this);
    DocController* ctrl = win->ctrl;
    if (!ctrl) {
        return;
    }

    // Match order:
    // 1. Exact match on internal destination name
    // 2. Fuzzy match on full ToC item title
    // 3. Fuzzy match on a part of a ToC item title
    // 4. Exact match on page label
    IPageDestination* dest = ctrl->GetNamedDest(name);
    bool hasDest = dest != nullptr;
    if (dest) {
        ScrollTo(dest);
        delete dest;
    } else if (ctrl->HasToc()) {
        auto* docTree = ctrl->GetToc();
        TocItem* root = docTree->root;
        TempStr fuzName = NormalizeFuzzyTemp(name);
        dest = FindTocItem(root, fuzName, false);
        if (!dest) {
            dest = FindTocItem(root, fuzName, true);
        }
        // TODO: would be nice if we also selected the exact toc item
        // currently we auto-detect based on heuristic
        if (dest) {
            ScrollTo(dest);
            hasDest = true;
        }
    }
    if (!hasDest && ctrl->HasPageLabels()) {
        int pageNo = ctrl->GetPageByLabel(name);
        if (ctrl->ValidPageNo(pageNo)) {
            ctrl->GoToPage(pageNo, true);
        }
    }
}

bool HasOpenedDocuments(MainWindow* win) {
    for (WindowTab* t : win->Tabs()) {
        if (!t->IsAboutTab()) {
            return true;
        }
    }
    return false;
}

void SyncSidebarScrollbarTheme(HWND hwnd) {
    if (!hwnd) return;
    SidebarScrollbarSync(hwnd);
}

static void SyncSidebarTreeViewTheme(HWND hwnd) {
    if (!hwnd) {
        return;
    }
    SyncSidebarScrollbarTheme(hwnd);
    if (IsCustomTreeView(hwnd)) {
        ThemeTooltip(TreeView_GetToolTips(hwnd));
        return;
    }
    if (!UseDarkModeLib()) return;
    // Sidebar tree views are nested under hwndTocBox/hwndFavBox, so frame-level
    // dark-mode setup does not reliably theme their scrollbars. Match canvas:
    // key off ThemeUsesDarkChrome() and force DarkMode_Explorer when dark.
    // setTreeViewWindowThemeEx alone follows view-bg lightness and can leave
    // TreeViewStyle::classic (light scrollbars) even with dark chrome.
    if (ThemeUsesDarkChrome()) {
        DarkMode::setDarkThemeExperimental(hwnd);
        SyncSidebarScrollbarTheme(hwnd);
        DarkMode::setDarkTooltips(hwnd, static_cast<int>(DarkMode::ToolTipsType::treeview));
    } else {
        DarkMode::setTreeViewWindowThemeEx(hwnd, true);
        SyncSidebarScrollbarTheme(hwnd);
        HWND tips = TreeView_GetToolTips(hwnd);
        if (tips && DynSetWindowTheme) {
            ThemeTooltip(tips);
        }
    }
}

void UpdateControlsColors(MainWindow* win) {
    COLORREF bgCol;
    COLORREF txtCol;
    ThemeSidebarColors(bgCol, txtCol);

    // logfa("retrieved doc colors in tree control: 0x%x 0x%x\n", treeTxtCol, treeBgCol);

    COLORREF splitterCol = ThemeUsesDarkChrome() ? ThemeSidebarBackgroundColor() : ThemeControlBackgroundColor();

    {
        auto tocTreeView = win->tocTreeView;
        tocTreeView->SetColors(txtCol, bgCol);

        win->tocLabelWithClose->SetColors(txtCol, bgCol);
        win->tocLabelWithClose->UpdateActionsTooltipTheme();
        if (win->tocFilterEdit) {
            win->tocFilterEdit->SetColors(txtCol, bgCol);
        }
        TocCalibUpdateTheme(win);
        SyncSidebarTreeViewTheme(tocTreeView->hwnd);
        win->sidebarSplitter->SetColors(kColorNoChange, splitterCol);
        InvalidateRect(tocTreeView->hwnd, nullptr, FALSE);
        if (win->hwndTocBox) {
            InvalidateRect(win->hwndTocBox, nullptr, FALSE);
        }
    }

    auto favTreeView = win->favTreeView;
    if (favTreeView) {
        favTreeView->SetColors(txtCol, bgCol);
        win->favLabelWithClose->SetColors(txtCol, bgCol);
        SyncSidebarTreeViewTheme(favTreeView->hwnd);
        win->favSplitter->SetColors(kColorNoChange, splitterCol);
        InvalidateRect(favTreeView->hwnd, nullptr, FALSE);
        if (win->hwndFavBox) {
            InvalidateRect(win->hwndFavBox, nullptr, FALSE);
        }
    }

    if (win->infotip) {
        win->infotip->UpdateTheme();
    }
    if (win->windowBtnTip) {
        win->windowBtnTip->UpdateTheme();
    }
}

bool IsRightDragging(MainWindow* win) {
    if (win->mouseAction != MouseAction::Dragging) {
        return false;
    }
    return win->dragRightClick;
}

// sometimes we stash MainWindow pointer, do something on a thread and
// then go back on main thread to finish things. At that point MainWindow
// could have been destroyed so we need to check if it's still valid
bool IsMainWindowValid(MainWindow* win) {
    return gWindows.Contains(win);
}

MainWindow* FindMainWindowByHwnd(HWND hwnd) {
    if (!::IsWindow(hwnd)) {
        return nullptr;
    }
    for (MainWindow* win : gWindows) {
        if ((win->hwndFrame == hwnd) || ::IsChild(win->hwndFrame, hwnd)) {
            return win;
        }
        // owned popups (compact find bar / floating find window) are not IsChild()
        // of the frame but still belong to this window
        if (IsFindUIHwnd(win, hwnd)) {
            return win;
        }
    }
    // Owned popups use GWLP_HWNDPARENT (not IsChild). After find UI teardown the
    // focus HWND can outlive win->findWindow briefly; walk parents to the frame.
    for (HWND h = hwnd; h;) {
        for (MainWindow* win : gWindows) {
            if (win->hwndFrame == h) {
                return win;
            }
        }
        HWND parent = ::GetParent(h);
        if (!parent || parent == h) {
            break;
        }
        h = parent;
    }
    return nullptr;
}

// Find MainWindow using WindowTab. Diffrent than WindowTab->win in that
// it validates that WindowTab is still valid
MainWindow* FindMainWindowByTab(WindowTab* tabToFind) {
    for (MainWindow* win : gWindows) {
        for (WindowTab* tab : win->Tabs()) {
            if (tab == tabToFind) {
                return win;
            }
        }
    }
    return nullptr;
}

bool IsWindowTabValid(WindowTab* tab) {
    return FindMainWindowByTab(tab) != nullptr;
}

// temporarily highlight this tab
void HighlightTab(MainWindow* win, WindowTab* tab) {
    if (!win) {
        return;
    }
    int idx = -1;
    if (tab) {
        idx = win->GetTabIdx(tab);
    }
    win->tabsCtrl->SetHighlighted(idx);
}

HWND GetHwndForNotification() {
    if (gWindows.Size() == 0) {
        return nullptr;
    }
    return gWindows[0]->hwndCanvas;
}
