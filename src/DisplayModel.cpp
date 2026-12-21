/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

/* How to think of display logic: physical screen of size
   viewPort.Size() is a window into (possibly much larger)
   total area (canvas) of size canvasSize.

   In DM_SINGLE_PAGE mode total area is the size of currently displayed page
   given current zoom level and rotation.
   In DM_CONTINUOUS mode canvas area consist of all pages rendered sequentially
   with a given zoom level and rotation. canvasSize.dy is the sum of heights
   of all pages plus spaces between them and canvasSize.dx is the size of
   the widest page.

   A possible configuration could look like this:

 -----------------------------------
 |                                 |
 |          -------------          |
 |          | window    |          |
 |          | i.e.      |          |
 |          | view port |          |
 |          -------------          |
 |                                 |
 |                                 |
 |    canvas                       |
 |                                 |
 |                                 |
 |                                 |
 |                                 |
 -----------------------------------

  We calculate the canvas size and position of each page we display on the
  canvas.

  Changing zoom level or rotation requires recalculation of canvas size and
  position of pages in it.

  We keep the offset of view port relative to canvas. The offset changes
  due to scrolling (with keys or using scrollbars).

  To draw we calculate which part of each page overlaps draw area, we render
  those pages to a bitmap and display those bitmaps.
*/

#include "utils/BaseUtil.h"
#include "utils/WinUtil.h"
#include "utils/ScopedWin.h"
#include "utils/Timer.h"

#include "wingui/UIModels.h"

#include "Settings.h"
#include "DisplayMode.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "DisplayModel.h"
#include "GlobalPrefs.h"
#include "SumatraPDF.h"

void NotifyEbookPagesLoadingProgress(const char* filePath, bool reloadToc);

#include "PdfSync.h"
#include "ProgressUpdateUI.h"
#include "OcrTextMerge.h"
#include "TextSelection.h"
#include "TextSearch.h"
#include "RenderCache.h"
#include "utils/UITask.h"
#include "WindowTab.h"
#include "MainWindow.h"

#include "utils/Log.h"
// if true, we pre-render the pages right before and after the visible pages
bool gPredictiveRender = true;

static const int kLayoutSyncBatch = 768;
// Progressive EPUB: grow pagesInfo / relayout in chunks during background load.
// Keep >= one engine burst (kReflowNotifyEveryNChapters * typical pages/chapter).
static const int kProgressiveGrowBatch = 1024;

static void ScheduleLayoutSyncChain(DisplayModel* dm);

static bool PagesNeedLayoutSync(const DisplayModel* dm) {
    if (!dm->pagesInfo || dm->pagesInfoCount <= 1) {
        return false;
    }
    if (!IsContinuous(dm->displayMode)) {
        return false;
    }
    if (dm->reflowLayoutValidUpto == 0) {
        return true;
    }
    if (dm->reflowLayoutValidUpto > 0 && dm->reflowLayoutValidUpto < dm->pagesInfoCount) {
        return true;
    }
    PageInfo* pi = dm->GetPageInfo(2);
    return pi && pi->pos.dy == 0;
}

static int ColumnsFromDisplayMode(DisplayMode displayMode) {
    if (!IsSingle(displayMode)) {
        return 2;
    }
    return 1;
}

// EPUB / AZW / MOBI pages are one window-sized paper. Fit-width must use one
// zoom for every page. A later page measured while its box was still a
// placeholder otherwise stays at its own zoom, and the same paragraph
// continues at a different size on the facing page.
static bool EbookPagesShareOneZoom(EngineBase* engine) {
    if (!engine) {
        return false;
    }
    if (engine->kind == kindEngineMobi) {
        return true;
    }
    if (engine->kind != kindEngineMupdf) {
        return false;
    }
    const char* ext = engine->defaultExt;
    if (ext && (str::EqI(ext, ".epub") || str::EqI(ext, ".mobi") || str::EqI(ext, ".prc") || str::EqI(ext, ".azw") ||
                str::EqI(ext, ".azw1") || str::EqI(ext, ".azw3"))) {
        return true;
    }
    const char* path = engine->FilePath();
    return path && (str::EndsWithI(path, ".epub") || str::EndsWithI(path, ".mobi") || str::EndsWithI(path, ".prc") ||
                    str::EndsWithI(path, ".azw") || str::EndsWithI(path, ".azw1") || str::EndsWithI(path, ".azw3"));
}

// PDF /PageLayout TwoPageLeft/Right is for portrait books. Landscape 图解/PPT
// files often keep that catalog flag; two-column zoom then sizes each page to
// half the canvas and book view parks page 1 in the right slot, so the cover
// looks like a clipped half-page. Probe a few pages so a lone landscape cover
// does not hide a portrait book, and a portrait flyleaf does not hide slides.
static bool EnginePagesLookMostlyLandscape(EngineBase* engine) {
    if (!engine || engine->kind != kindEngineMupdf || EngineIsProgressiveEbookLoading(engine)) {
        return false;
    }
    int n = engine->PageCount();
    if (n < 1) {
        return false;
    }
    const int kProbe[] = {1, 2, 3, 10};
    int landscape = 0;
    int counted = 0;
    for (int i = 0; i < dimofi(kProbe); i++) {
        int pageNo = kProbe[i];
        if (pageNo > n) {
            continue;
        }
        RectF box = engine->PageMediabox(pageNo);
        if (box.IsEmpty()) {
            continue;
        }
        SizeF sz = engine->Transform(box, pageNo, 1.0f, 0).Size();
        if (sz.dx <= 0 || sz.dy <= 0) {
            continue;
        }
        counted++;
        if (sz.dx > sz.dy * 1.02) {
            landscape++;
        }
    }
    return counted > 0 && landscape * 2 >= counted;
}

// Center each 1-column page that is narrower than the pane. Mixed FXL/reflow
// books can have a later page as wide as the viewport (so maxPageDx > inner)
// while the cover is still 520px; skipping those would leave the cover flush
// right after a stale viewPort.x / two-column-sized canvas.
static void CenterSingleColumnPagesIfTheyFit(DisplayModel* dm, int columns, int& canvasDx) {
    if (!dm || dm->viewPort.dx <= 0) {
        return;
    }
    // Use the effective margin so Fit Width pages sit flush with the viewport
    // edge instead of being re-centered into a windowMargin gutter.
    WindowMargin em = dm->GetEffectiveWindowMargin();
    int inner = dm->viewPort.dx - em.left - em.right;
    if (inner <= 0) {
        return;
    }
    // Book view parks page 1 in the right slot. A portrait FXL cover that
    // already fits the pane then looks flush-right with a black left gutter.
    // rendition:page-spread-center wants that cover in the middle.
    if (IsBookView(dm->GetDisplayMode()) && columns == 2) {
        PageInfo* p1 = dm->GetPageInfo(1);
        if (p1 && p1->isShown && p1->pos.dx > 0 && p1->pos.dx <= inner) {
            p1->pos.x = em.left + (inner - p1->pos.dx) / 2;
            if (p1->pos.x < 0) {
                p1->pos.x = 0;
            }
            if (dm->startPage <= 1) {
                dm->viewPort.x = 0;
            }
        }
        return;
    }
    if (columns != 1) {
        return;
    }
    int n = dm->PageCount();
    int centered = 0;
    int wide = 0;
    for (int pageNo = 1; pageNo <= n; pageNo++) {
        PageInfo* pi = dm->GetPageInfo(pageNo);
        if (!pi || !pi->isShown || pi->pos.dx <= 0) {
            continue;
        }
        if (pi->pos.dx <= inner) {
            pi->pos.x = em.left + (inner - pi->pos.dx) / 2;
            if (pi->pos.x < 0) {
                pi->pos.x = 0;
            }
            centered++;
        } else {
            wide++;
        }
    }
    if (centered == 0) {
        return;
    }
    if (wide == 0) {
        dm->viewPort.x = 0;
        canvasDx = dm->viewPort.dx;
    } else {
        int curNo = dm->startPage;
        if (curNo < 1) {
            curNo = 1;
        }
        PageInfo* cur = dm->GetPageInfo(curNo);
        if (cur && cur->isShown && cur->pos.dx > 0 && cur->pos.dx <= inner) {
            dm->viewPort.x = 0;
        }
    }
}

static void SyncPageOnScreenFromPos(DisplayModel* dm) {
    if (!dm || !dm->pagesInfo) {
        return;
    }
    int n = dm->PageCount();
    for (int pageNo = 1; pageNo <= n; pageNo++) {
        PageInfo* pi = dm->GetPageInfo(pageNo);
        if (!pi || !pi->isShown || pi->pos.dx <= 0) {
            continue;
        }
        pi->pageOnScreen = pi->pos;
        pi->pageOnScreen.Offset(-dm->viewPort.x, -dm->viewPort.y);
    }
}

// Extend the page layout for pages appended during progressive reflowable-EPUB
// loading, resuming from dm->reflowLayoutValidUpto (the last page with valid
// layout). Returns false if a full relayout is required instead.
//
// Resuming from the watermark (not from "pages added this batch") is what makes
// this correct: throttled batches advance pagesInfoCount without laying out, and
// because those batches never update reflowLayoutValidUpto, the next call here
// picks up exactly at the first un-laid-out page, leaving no blank gaps.
//
static bool IsIncrementalContinuousLayout(DisplayModel* dm) {
    if (!dm || !dm->engine) {
        return false;
    }
    DisplayMode mode = dm->GetDisplayMode();
    return IsContinuous(mode) && !IsBookView(mode) && ColumnsFromDisplayMode(mode) == 1;
}

// For reflowable EPUBs every page shares the viewport width, so appended pages
// get the same x centering a full relayout would produce.
static bool IsReflowContinuousSingleColumn(DisplayModel* dm) {
    if (!dm || !dm->engine || dm->engine->kind != kindEngineMupdf) {
        return false;
    }
    if (EngineMupdfIsFixedPageDocument(dm->engine)) {
        return false;
    }
    DisplayMode mode = dm->GetDisplayMode();
    return IsContinuous(mode) && !IsBookView(mode) && ColumnsFromDisplayMode(mode) == 1;
}

// In continuous single-column reflow mode pages are stacked vertically with
// monotonically increasing pos.y, so visible-page work can skip O(n) scans.
static int VisiblePageScanFrom(const DisplayModel* dm) {
    if (!IsReflowContinuousSingleColumn((DisplayModel*)dm) || !dm->pagesInfo || dm->pagesInfoCount <= 0) {
        return 1;
    }
    int lo = 1;
    int hi = dm->PageCount();
    int viewTop = dm->viewPort.y;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        PageInfo* pi = dm->GetPageInfo(mid);
        if (!pi || !pi->isShown || pi->pos.dy <= 0) {
            return 1;
        }
        if (pi->pos.y + pi->pos.dy <= viewTop) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo > 1 ? lo - 1 : 1;
}

static int VisiblePageScanTo(const DisplayModel* dm, int fromPage) {
    int lastPage = dm->PageCount();
    if (!IsReflowContinuousSingleColumn((DisplayModel*)dm)) {
        return lastPage;
    }
    int viewBottom = dm->viewPort.y + dm->viewPort.dy;
    for (int p = fromPage; p <= lastPage; p++) {
        PageInfo* pi = dm->GetPageInfo(p);
        if (!pi || !pi->isShown || pi->pos.dy <= 0) {
            return lastPage;
        }
        if (pi->pos.y >= viewBottom) {
            return std::min(p + 1, lastPage);
        }
    }
    return lastPage;
}

static float getZoomSafe(DisplayModel* dm, int pageNo, const PageInfo* pageInfo);

// Layout reflowed continuous pages (validUpto+1 .. toPage) without a full relayout.
// toPage <= 0 means layout through pagesInfoCount.
static bool LayoutReflowPagesUpto(DisplayModel* dm, int toPage) {
    if (!IsIncrementalContinuousLayout(dm)) {
        return false;
    }
    int validUpto = dm->reflowLayoutValidUpto;
    if (toPage <= 0) {
        toPage = dm->pagesInfoCount;
    }
    if (toPage > dm->pagesInfoCount) {
        toPage = dm->pagesInfoCount;
    }
    if (validUpto < 1 || validUpto > toPage) {
        return false;
    }
    if (validUpto >= toPage) {
        return true;
    }

    int columnMaxWidth = dm->reflowLayoutColumnWidth;
    if (columnMaxWidth <= 0) {
        return false;
    }

    PageInfo* prev = dm->GetPageInfo(validUpto);
    PageInfo* first = dm->GetPageInfo(1);
    if (!prev || !first || (prev->isShown && prev->pos.dy == 0)) {
        return false;
    }
    int currPosY = prev->pos.y + prev->pos.dy + dm->pageSpacing.dy;

    for (int p = validUpto + 1; p <= toPage; p++) {
        PageInfo* pi = dm->GetPageInfo(p);
        if (!pi) {
            return false;
        }
        if (!pi->isShown) {
            continue;
        }
        SizeF pageSize = dm->PageSizeAfterRotation(p);
        float zoom = dm->GetZoomReal(p);
        if (zoom < 0.01f) {
            // appended after the last CalcZoomReal (progressive load): a zero zoom lays the
            // page out as 0x0 and it can never be scrolled to
            zoom = getZoomSafe(dm, p, pi);
            pi->zoomReal = zoom;
        }
        Rect pos;
        pos.dx = (int)(pageSize.dx * zoom + 0.499);
        pos.dy = (int)(pageSize.dy * zoom + 0.499);
        if (pos.dx > columnMaxWidth) {
            return false;
        }
        pos.y = currPosY;
        pos.x = first->pos.x + (first->pos.dx - pos.dx) / 2;
        pi->pos = pos;
        currPosY += pos.dy + dm->pageSpacing.dy;
    }

    int canvasDy = currPosY + dm->windowMargin.bottom - dm->pageSpacing.dy;
    int canvasDx = dm->viewPort.x == 0 ? dm->viewPort.dx : dm->canvasSize.dx;
    dm->canvasSize = Size(std::max(canvasDx, dm->viewPort.dx), std::max(canvasDy, dm->viewPort.dy));
    dm->reflowLayoutValidUpto = toPage;
    return true;
}

static void SyncReflowLayoutUpto(DisplayModel* dm, int toPage) {
    if (!dm || toPage < 1) {
        return;
    }
    toPage = std::min(toPage, dm->pagesInfoCount);
    if (dm->reflowLayoutValidUpto >= toPage) {
        PageInfo* pi = dm->GetPageInfo(toPage);
        if (pi && pi->pos.dy > 0) {
            return;
        }
    }
    int from = dm->reflowLayoutValidUpto > 0 ? dm->reflowLayoutValidUpto : 0;
    if (toPage - from > kLayoutSyncBatch && dm->pagesInfoCount > kLayoutSyncBatch) {
        int batchEnd = std::min(from + kLayoutSyncBatch, toPage);
        if (LayoutReflowPagesUpto(dm, batchEnd)) {
            ScheduleLayoutSyncChain(dm);
        }
        return;
    }
    if (!LayoutReflowPagesUpto(dm, toPage)) {
        if (IsContinuous(dm->displayMode)) {
            for (int p = dm->reflowLayoutValidUpto + 1; p <= toPage; p++) {
                dm->GetPageInfo(p);
            }
        }
        dm->Relayout(dm->zoomVirtual, dm->rotation);
    }
}

static bool LayoutAppendedReflowPages(DisplayModel* dm) {
    return LayoutReflowPagesUpto(dm, 0);
}

static bool RelayoutReflowIncremental(DisplayModel* dm, float newZoomVirtual, int newRotation, int syncToPage) {
    if (!dm || !IsReflowContinuousSingleColumn(dm)) {
        return false;
    }
    dm->visibleScanTo = 0;
    dm->rotation = NormalizeRotation(newRotation);
    dm->viewPort = Rect(dm->viewPort.TL(), dm->totalViewPortSize);
    dm->CalcZoomReal(newZoomVirtual);

    // Use the effective margin so Fit Width on reflowable ebooks also sits
    // flush with the viewport edge (no horizontal gutter around the column).
    WindowMargin em = dm->GetEffectiveWindowMargin();
    int columnMaxWidth = dm->viewPort.dx - em.left - em.right;
    if (columnMaxWidth <= 0) {
        return false;
    }
    dm->reflowLayoutColumnWidth = columnMaxWidth;

    PageInfo* first = dm->GetPageInfo(1);
    if (!first) {
        return false;
    }
    SizeF pageSize = dm->PageSizeAfterRotation(1);
    float zoom = dm->GetZoomReal(1);
    if (zoom < 0.01f) {
        zoom = dm->zoomReal > 0 ? dm->zoomReal : 1.f;
    }
    first->pos.dx = (int)(pageSize.dx * zoom + 0.499);
    first->pos.dy = (int)(pageSize.dy * zoom + 0.499);
    first->pos.x = em.left + (columnMaxWidth - first->pos.dx) / 2;
    first->pos.y = dm->windowMargin.top;
    // A leftover viewPort.x from an estimated/wide canvas (FXL cover vs
    // reflow placeholder) keeps the camera on the right even after the page
    // is centered in the pane.
    if (first->pos.dx > 0 && first->pos.dx <= columnMaxWidth) {
        dm->viewPort.x = 0;
        if (dm->canvasSize.dx > dm->viewPort.dx) {
            dm->canvasSize.dx = dm->viewPort.dx;
        }
    }
    dm->reflowLayoutValidUpto = 1;

    int toPage = std::min(syncToPage, dm->pagesInfoCount);
    if (toPage < 1) {
        toPage = std::min(1 + kLayoutSyncBatch, dm->pagesInfoCount);
    }
    if (!LayoutReflowPagesUpto(dm, toPage)) {
        return false;
    }
    int canvasDx = dm->canvasSize.dx;
    CenterSingleColumnPagesIfTheyFit(dm, 1, canvasDx);
    dm->canvasSize.dx = std::max(canvasDx, dm->viewPort.dx);
    SyncPageOnScreenFromPos(dm);
    dm->RecalcVisibleParts();
    dm->RenderVisibleParts();
    if (dm->cb) {
        dm->cb->UpdateScrollbars(dm->canvasSize);
    }
    if (dm->reflowLayoutValidUpto < dm->pagesInfoCount) {
        ScheduleLayoutSyncChain(dm);
    }
    return true;
}

static void ApplyPagesUiUpdate(DisplayModel* dm) {
    if (!dm || !dm->pagesInfo || !dm->cb) {
        return;
    }
    if (!LayoutAppendedReflowPages(dm)) {
        dm->Relayout(dm->zoomVirtual, dm->rotation);
    }
    dm->RecalcVisibleParts();
    dm->RenderVisibleParts();
    dm->cb->UpdateScrollbars(dm->canvasSize);
    dm->TryApplyPendingRestoreScroll();
}

static const DWORD kProgressRelayoutIntervalMs = 250;
static const DWORD kProgressRelayoutIntervalLargeMs = 500;
static const int kProgressRelayoutLargeThreshold = 512;
static DWORD gLastProgressRelayoutMs = 0;
static DWORD gLastProgressChainMs = 0;

static void ScheduleLayoutSyncChain(DisplayModel* dm) {
    if (!dm || !dm->engine || !dm->engine->FilePath()) {
        return;
    }
    if (dm->reflowLayoutValidUpto >= dm->pagesInfoCount) {
        return;
    }
    // A layout batch has no independent timer. Dropping this notification when
    // it lands inside the throttle interval permanently strands the watermark
    // at the current batch boundary (and a pending find-result jump never
    // reaches its target). EbookPagesProgress coalesces queued notifications,
    // so always enqueue the successor; each UI task still processes only one
    // bounded batch and yields back to the message loop.
    gLastProgressChainMs = GetTickCount();
    NotifyEbookPagesLoadingProgress(dm->engine->FilePath(), false);
}

static bool ApplyPagesLayoutSyncBatched(DisplayModel* dm) {
    if (!dm || !dm->pagesInfo || !dm->cb) {
        return false;
    }
    int from = dm->reflowLayoutValidUpto;
    if (from < 1) {
        if (!RelayoutReflowIncremental(dm, dm->zoomVirtual, dm->rotation, kLayoutSyncBatch)) {
            return false;
        }
        from = dm->reflowLayoutValidUpto;
    }
    // Use the effective margin so Fit Width on reflowable ebooks also computes
    // the column width against the full viewport width (no horizontal gutter).
    WindowMargin em = dm->GetEffectiveWindowMargin();
    int columnMaxWidth = dm->viewPort.dx - em.left - em.right;
    if (columnMaxWidth > 0) {
        dm->reflowLayoutColumnWidth = columnMaxWidth;
    }
    dm->CalcZoomReal(dm->zoomVirtual);
    int toPage = std::min(from + kLayoutSyncBatch, dm->pagesInfoCount);
    if (toPage <= from) {
        return true;
    }
    if (!LayoutReflowPagesUpto(dm, toPage)) {
        if (!RelayoutReflowIncremental(dm, dm->zoomVirtual, dm->rotation, toPage)) {
            return false;
        }
    }
    dm->RecalcVisibleParts();
    dm->RenderVisibleParts();
    dm->cb->UpdateScrollbars(dm->canvasSize);
    dm->TryApplyPendingRestoreScroll();
    if (dm->reflowLayoutValidUpto < dm->pagesInfoCount) {
        ScheduleLayoutSyncChain(dm);
    }
    return dm->reflowLayoutValidUpto >= dm->pagesInfoCount;
}

static void ApplyPagesUiUpdateIfNeeded(DisplayModel* dm, bool growAll) {
    if (!growAll && PagesNeedLayoutSync(dm) && dm->pagesInfoCount > kLayoutSyncBatch) {
        ApplyPagesLayoutSyncBatched(dm);
    } else {
        ApplyPagesUiUpdate(dm);
    }
}

static bool ShouldThrottleProgressUiUpdate(DisplayModel* dm, int enginePageCount) {
    if (!dm || !EngineIsProgressiveEbookLoading(dm->engine)) {
        return false;
    }
    if (dm->pagesInfoCount < 256) {
        return false;
    }
    DWORD interval = kProgressRelayoutIntervalMs;
    if (dm->pagesInfoCount >= kProgressRelayoutLargeThreshold) {
        interval = kProgressRelayoutIntervalLargeMs;
    }
    if (dm->pagesInfoCount >= enginePageCount) {
        return false;
    }
    DWORD now = GetTickCount();
    if (gLastProgressRelayoutMs == 0 || now - gLastProgressRelayoutMs >= interval) {
        gLastProgressRelayoutMs = now;
        return false;
    }
    return true;
}

ScrollState::ScrollState(int page, double x, double y) {
    this->page = page;
    this->x = x;
    this->y = y;
}

bool ScrollState::operator==(const ScrollState& other) const {
    return page == other.page && x == other.x && y == other.y;
}

const char* DisplayModel::GetFilePath() const {
    return engine->FilePath();
}

const char* DisplayModel::GetDefaultFileExt() const {
    return engine->defaultExt;
}

int DisplayModel::PageCount() const {
    if (!engine) {
        return 0;
    }
    int n = engine->PageCount();
    // during progressive ebook loading the engine may know about more pages
    // than DisplayModel has layout info for yet
    if (pagesInfo) {
        n = std::min(n, pagesInfoCount);
    }
    return n;
}

TempStr DisplayModel::GetPropertyTemp(const char* name) {
    return engine->GetPropertyTemp(name);
}

void DisplayModel::GoToPage(int pageNo, bool addNavPoint) {
    GoToPage(pageNo, 0, addNavPoint);
}

DisplayMode DisplayModel::GetDisplayMode() const {
    return displayMode;
}

bool DisplayModel::HasToc() {
    if (!engine) {
        return false;
    }
    if (engine->kind == kindEngineMupdf) {
        return EngineMupdfHasOutline(engine);
    }
    return GetToc() != nullptr;
}

TocTree* DisplayModel::GetToc() {
    if (!engine) {
        return nullptr;
    }
    return engine->GetToc();
}

IPageDestination* DisplayModel::GetNamedDest(const char* name) {
    return engine->GetNamedDest(name);
}

void DisplayModel::CreateThumbnail(Size size, const OnBitmapRendered* saveThumbnail) {
    cb->RenderThumbnail(this, size, saveThumbnail);
}

// page labels (optional)
bool DisplayModel::HasPageLabels() const {
    return engine->HasPageLabels();
}

TempStr DisplayModel::GetPageLabeTemp(int pageNo) const {
    return engine->GetPageLabeTemp(pageNo);
}

int DisplayModel::GetPageByLabel(const char* label) const {
    return engine->GetPageByLabel(label);
}

// common shortcuts
bool DisplayModel::ValidPageNo(int pageNo) const {
    if (!engine) {
        return false;
    }
    int maxPage = engine->PageCount();
    if (pagesInfo) {
        maxPage = std::min(maxPage, pagesInfoCount);
    }
    return 1 <= pageNo && pageNo <= maxPage;
}

void DisplayModel::PreparePageNavigation(int pageNo) {
    EnsurePagesInfoForPage(pageNo);
}

bool DisplayModel::GoToPrevPage(bool toBottom) {
    return GoToPrevPage(toBottom ? -1 : 0);
}

DisplayModel* DisplayModel::AsFixed() {
    return this;
}

EngineBase* DisplayModel::GetEngine() const {
    return engine;
}

Kind DisplayModel::GetEngineType() const {
    if (!engine) {
        return nullptr;
    }
    return engine->kind;
}

int DisplayModel::GetRotation() const {
    return rotation;
}

Rect DisplayModel::GetViewPort() const {
    return viewPort;
}

bool DisplayModel::IsHScrollbarVisible() const {
    return viewPort.dx < totalViewPortSize.dx;
}

bool DisplayModel::IsVScrollbarVisible() const {
    return viewPort.dy < totalViewPortSize.dy;
}

bool DisplayModel::NeedHScroll() const {
    return viewPort.dx < canvasSize.dx;
}

bool DisplayModel::NeedVScroll() const {
    return viewPort.dy < canvasSize.dy;
}

bool DisplayModel::CanScrollRight() const {
    return viewPort.x + viewPort.dx < canvasSize.dx;
}

bool DisplayModel::CanScrollLeft() const {
    return viewPort.x > 0;
}

Size DisplayModel::GetCanvasSize() const {
    return canvasSize;
}

void DisplayModel::SetDisplayR2L(bool r2l) {
    displayR2L = r2l;
}

bool DisplayModel::GetDisplayR2L() const {
    return displayR2L;
}

void DisplayModel::RepaintDisplay() {
    cb->Repaint();
}

#if !OS_WIN
extern "C" bool CoreHostDisplayModelAlive(const DisplayModel* dm);
extern "C" bool CoreHostDisplayModelCurrent(const DisplayModel* dm);
#endif

bool DisplayModelIsAlive(const DisplayModel* dm) {
    if (!dm) {
        return false;
    }
#if OS_WIN
    for (MainWindow* win : gWindows) {
        if (GetPdfSplitDisplayModel(win) == dm) return true;
        for (WindowTab* tab : win->Tabs()) {
            if (tab->AsFixed() == dm) {
                return true;
            }
        }
    }
    return false;
#else
    return CoreHostDisplayModelAlive(dm);
#endif
}

static bool IsDisplayModelValid(DisplayModel* dm) {
    return DisplayModelIsAlive(dm);
}

static bool IsDisplayModelCurrentTab(DisplayModel* dm) {
#if OS_WIN
    for (MainWindow* win : gWindows) {
        WindowTab* tab = win->CurrentTab();
        if ((tab && tab->AsFixed() == dm) || GetPdfSplitDisplayModel(win) == dm) {
            return true;
        }
    }
    return false;
#else
    return CoreHostDisplayModelCurrent(dm);
#endif
}

static void RenderFinishedOnUIThread(PageRenderRequest* req) {
    if (!IsDisplayModelValid(req->dm)) {
        delete req;
        return;
    }
    req->dm->RenderFinished(req);
    delete req;
}

void DisplayModel::RenderFinishedAsync(PageRenderRequest* req) {
    if (req->abort) {
        return;
    }
    auto* copy = new PageRenderRequest(*req);
    auto fn = MkFunc0(RenderFinishedOnUIThread, copy);
    uitask::Post(fn, "RenderFinished");
}

void DisplayModel::RenderFinished(PageRenderRequest* req) {
    PageInfo* pageInfo = GetPageInfo(req->pageNo);
    if (req->errorCode != 0) {
        if (pageInfo) {
            if (EngineIsProgressiveEbookLoading(engine) || EngineMupdfIsReflowWarmActive(engine)) {
                // docLock contention can fail rendering transiently during background
                // load or while the chapter pre-layout warmer is running
                if (IsDisplayModelCurrentTab(this)) {
                    RepaintDisplay();
                }
                return;
            }
            // for reflowable ebooks a failure can also be transient (stale chapter
            // layout, store eviction mid-render): retry a few times before latching
            bool isReflowableEbook =
                engine && engine->kind == kindEngineMupdf && !EngineMupdfIsFixedPageDocument(engine);
            if (isReflowableEbook && pageInfo->renderFailCount < 3) {
                pageInfo->renderFailCount++;
                if (IsDisplayModelCurrentTab(this)) {
                    RepaintDisplay();
                }
                return;
            }
            pageInfo->failedToRender = true;
        }
        if (IsDisplayModelCurrentTab(this)) {
            ContinueAnnotationResizeRender(this, req->pageNo);
            RepaintDisplay();
        }
        return;
    }
    if (pageInfo) {
        pageInfo->failedToRender = false;
        pageInfo->renderFailCount = 0;
    }
    // After a theme/color switch the visible-page scan can briefly be stale.
    // The bitmap may already be in the cache, but PageVisibleNearby() then
    // suppresses the repaint until an unrelated UI action (e.g. a TOC click).
    // Repaint the active tab for every completed request; predictive renders
    // are bounded and this makes completed pages appear immediately.
    if (IsDisplayModelCurrentTab(this)) {
        // Drop the live resize shape before this paint, so the finished tile
        // is not drawn under a second copy of the circle.
        ContinueAnnotationResizeRender(this, req->pageNo);
        RepaintDisplay();
        // The visible page is in the cache now. Prefetch its neighbors so the
        // next slow scroll is ready, without having blocked this paint.
        if (PageVisible(req->pageNo)) {
            RenderVisibleParts();
        }
    }
}

bool DisplayModel::InPresentation() const {
    return inPresentation;
}

void DisplayModel::GetDisplayState(FileState* fs) {
    const char* fileNameA = engine->FilePath();
    SetFileStatePath(fs, fileNameA);

    fs->useDefaultState = !gGlobalPrefs->rememberStatePerDocument;

    str::ReplaceWithCopy(&fs->displayMode, DisplayModeToString(inPresentation ? presDisplayMode : GetDisplayMode()));
    ZoomToString(&fs->zoom, inPresentation ? presZoomVirtual : zoomVirtual, fs);

    ScrollState ss;
    if (hasPendingRestoreScroll) {
        ss = pendingRestoreScroll;
    } else {
        ss = GetScrollState();
    }
    fs->pageNo = ss.page;
    fs->scrollPos = PointF();
    if (!inPresentation) {
        fs->scrollPos = PointF((float)ss.x, (float)ss.y);
    }
    fs->rotation = rotation;
    fs->displayR2L = displayR2L;

    free(fs->decryptionKey);
    fs->decryptionKey = engine->decryptionKey.s ? str::Dup(engine->decryptionKey.s) : nullptr;
}

SizeF DisplayModel::PageSizeAfterRotation(int pageNo, bool fitToContent) const {
    PageInfo* pageInfo = GetPageInfo(pageNo);
    // Progressive reflow (docx/epub) lays out only the first batch. A restored
    // page past that batch has no PageInfo yet; an empty size skips the zoom
    // instead of asserting in the middle of reload.
    if (!pageInfo) {
        return SizeF();
    }

    if (fitToContent && pageInfo->contentBox.IsEmpty()) {
        pageInfo->contentBox = engine->PageContentBox(pageNo);
        if (pageInfo->contentBox.IsEmpty()) {
            return PageSizeAfterRotation(pageNo);
        }
    }

    RectF pageBox = PageMediaBox(pageNo);
    RectF box = fitToContent ? pageInfo->contentBox : pageBox;
    return engine->Transform(box, pageNo, 1.0, rotation).Size();
}

/* given 'columns' and an absolute 'pageNo', return the number of the first
   page in a row to which a 'pageNo' belongs e.g. if 'columns' is 2 and we
   have 5 pages in 3 rows (depending on showCover):

   Pages   Result           Pages   Result           Pages   Result (R2L)
   (1,2)   1                  (1)   1                (2,1)   1
   (3,4)   3                (2,3)   2                (4,3)   3
   (5)     5                (4,5)   4                  (5)   5
 */
static int FirstPageInARowNo(int pageNo, int columns, bool showCover) {
    if (showCover && columns > 1) {
        pageNo++;
    }
    int firstPageNo = pageNo - ((pageNo - 1) % columns);
    if (showCover && columns > 1 && firstPageNo > 1) {
        firstPageNo--;
    }
    return firstPageNo;
}

static int LastPageInARowNo(int pageNo, int columns, bool showCover, int pageCount) {
    int lastPageNo = FirstPageInARowNo(pageNo, columns, showCover) + columns - 1;
    if (showCover && pageNo < columns) {
        lastPageNo--;
    }
    return std::min(lastPageNo, pageCount);
}

// must call SetInitialViewSettings() after creation
DisplayModel::DisplayModel(EngineBase* engine, DocControllerCallback* cb) : DocController(cb) {
    this->engine = engine;
    ReportIf(!engine || engine->PageCount() <= 0);
    engineType = engine->kind;

    if (!engine->IsImageCollection()) {
        windowMargin = gGlobalPrefs->fixedPageUI.windowMargin;
        pageSpacing = gGlobalPrefs->fixedPageUI.pageSpacing;
    } else {
        windowMargin = gGlobalPrefs->comicBookUI.windowMargin;
        pageSpacing = gGlobalPrefs->comicBookUI.pageSpacing;
    }
#ifdef DRAW_PAGE_SHADOWS
    windowMargin.top += 3;
    windowMargin.bottom += 5;
    windowMargin.right += 3;
    windowMargin.left += 1;
    pageSpacing.dx += 4;
    pageSpacing.dy += 4;
#endif

    textSelection = new TextSelection(engine);
    textSearch = new TextSearch(engine);
}

DisplayModel::~DisplayModel() {
    logf("~DisplayModel: 0x%p\n", this);
    pauseRendering = true;
    if (cb) {
        cb->CleanUp(this);
    }

    searchSession.Clear();
    delete pdfSync;
    delete textSearch;
    delete textSelection;
    SafeEngineRelease(&engine);
    free(pagesInfo);
}

RectF DisplayModel::PageMediaBox(int pageNo) const {
    PageInfo* pi = GetPageInfo(pageNo);
    if (!pi) {
        return RectF();
    }
    if (pi->state == PageInfoState::Known) {
        return pi->_mediaBox;
    }
    if (pi->state == PageInfoState::Error) {
        return RectF();
    }
    pi->_mediaBox = engine->PageMediabox(pageNo);
    if (pi->_mediaBox.IsEmpty()) {
        float fileDPI = engine->GetFileDPI();
        if (0 == GetMeasurementSystem()) {
            pi->_mediaBox = RectF(0, 0, 21.0 / 2.54 * fileDPI, 29.7 / 2.54 * fileDPI);
        } else {
            pi->_mediaBox = RectF(0, 0, 8.5 * fileDPI, 11 * fileDPI);
        }
        pi->state = PageInfoState::Error;
    } else if (!EngineIsProgressiveEbookLoading(engine)) {
        pi->state = PageInfoState::Known;
    }
    return pi->_mediaBox;
}

PageInfo* DisplayModel::GetPageInfo(int pageNo) const {
    if (!ValidPageNo(pageNo)) {
        return nullptr;
    }
    ReportIf(!pagesInfo);
    if (!pagesInfo || pageNo > pagesInfoCount) {
        return nullptr;
    }
    PageInfo* pi = &(pagesInfo[pageNo - 1]);
    return pi;
}

// Call this before the first Relayout
void DisplayModel::SetInitialViewSettings(DisplayMode newDisplayMode, int newStartPage, Size viewPort, int screenDPI) {
    totalViewPortSize = viewPort;
    dpiFactor = 1.0f * screenDPI / engine->GetFileDPI();
    // pagesInfo does not exist yet, so ValidPageNo() is the engine count.
    // Progressive reflow only lays out kEbookInitialPages on this pass.
    int layoutPages = engine->PageCount();
    if (EngineIsProgressiveEbookLoading(engine)) {
        layoutPages = std::min(layoutPages, kEbookInitialPages);
    }
    if (newStartPage >= 1 && newStartPage <= layoutPages) {
        startPage = newStartPage;
    } else if (newStartPage >= 1 && engine->PageCount() >= newStartPage) {
        pendingRestoreScroll = ScrollState(newStartPage, -1, -1);
        hasPendingRestoreScroll = true;
        startPage = 1;
    } else if (layoutPages >= 1) {
        startPage = 1;
    }

    displayMode = newDisplayMode;
    presDisplayMode = newDisplayMode;
    PageLayout layout = engine->preferredLayout;
    bool resolvedFromAutomatic = DisplayMode::Automatic == displayMode;
    if (resolvedFromAutomatic) {
        switch (layout.type) {
            case PageLayout::Type::Single:
                displayMode = DisplayMode::Continuous;
                if (layout.nonContinuous) {
                    displayMode = DisplayMode::SinglePage;
                }
                break;
            case PageLayout::Type::Facing:
                displayMode = DisplayMode::ContinuousFacing;
                if (layout.nonContinuous) {
                    displayMode = DisplayMode::Facing;
                }
                break;
            case PageLayout::Type::Book:
                displayMode = DisplayMode::ContinuousBookView;
                if (layout.nonContinuous) {
                    displayMode = DisplayMode::BookView;
                }
                break;
        }
    }
    // Remembered "continuous book view" from a previous Automatic open of a
    // landscape 图解 still clips on the next launch; only honor an explicit
    // two-column default (DefaultDisplayMode = facing / book view).
    if ((resolvedFromAutomatic || gGlobalPrefs->defaultDisplayModeEnum == DisplayMode::Automatic) &&
        (IsFacing(displayMode) || IsBookView(displayMode)) && EnginePagesLookMostlyLandscape(engine)) {
        displayMode = layout.nonContinuous ? DisplayMode::SinglePage : DisplayMode::Continuous;
        presDisplayMode = displayMode;
        dropNextRestoredScrollX = true;
    }
    displayR2L = layout.r2l;
    if (newStartPage == 1) {
        this->viewPort = Rect();
    }
    BuildPagesInfo();
}

void DisplayModel::BuildPagesInfo() {
    ReportIf(pagesInfo);
    int pageCount = engine->PageCount();
    // while reflowable ebooks load pages in the background, only lay out the
    // pages available now so the first screen can appear without waiting for the
    // full chapter count (OnMorePagesAvailable grows pagesInfo later)
    if (EngineIsProgressiveEbookLoading(engine)) {
        pageCount = std::min(pageCount, kEbookInitialPages);
    }
    pagesInfo = AllocArray<PageInfo>(pageCount);
    pagesInfoCount = pageCount;
    // +1 so we can index by pageNo (1-based)
    log("DisplayModel::BuildPagesInfo started\n");
    auto timeStart = TimeGet();
    defer {
        auto dur = TimeSinceInMs(timeStart);
        logf("DisplayModel::BuildPagesInfo took %.2f ms\n", dur);
    };

    int columns = ColumnsFromDisplayMode(displayMode);
    int newStartPage = startPage;
    if (IsBookView(displayMode) && newStartPage == 1 && columns > 1) {
        newStartPage--;
    }

    bool isCont = IsContinuous(displayMode);
    for (int pageNo = 1; pageNo <= pageCount; pageNo++) {
        PageInfo* pageInfo = &pagesInfo[pageNo - 1];
        pageInfo->visibleRatio = 0.0;
        pagesInfo[pageNo - 1].isShown = false;
        if (isCont) {
            pagesInfo[pageNo - 1].isShown = true;
        } else if (newStartPage <= pageNo && pageNo < newStartPage + columns) {
            pagesInfo[pageNo - 1].isShown = true;
        }
    }

    if (isCont) {
        // in continuous mode, we need page sizes for all pages upfront for layout
        for (int pageNo = 1; pageNo <= pageCount; pageNo++) {
            GetPageInfo(pageNo); // triggers lazy load of page mediabox
        }
    }
    // in non-continuous mode, GetPageInfo() will lazily load page sizes on demand
}

void DisplayModel::EnsureReflowLayoutForPage(int pageNo) {
    if (totalViewPortSize.dy <= 0) {
        return;
    }
    EnsurePagesInfoForPage(pageNo);
    if (pageNo < 1 || pageNo > pagesInfoCount) {
        return;
    }
    // Font reload already knows its reading anchor. Don't make that visible
    // page wait for the background UI layout chain to walk the entire prefix.
    if (LayoutReflowPagesUpto(this, pageNo)) {
        ScheduleLayoutSyncChain(this);
    }
}

void DisplayModel::EnsurePagesInfoForPage(int pageNo) {
    if (!engine || pageNo < 1 || !pagesInfo) {
        return;
    }
    int enginePageCount = engine->PageCount();
    if (pageNo > enginePageCount) {
        return;
    }
    // After a far jump during progressive loading, pagesInfo may cover only up
    // to the jump target while the engine already knows more pages. Kick the
    // grow chain (OnMorePagesAvailable) so the user can scroll past the target
    // even when no more loading notifications are coming.
    defer {
        if (engine->FilePath() && pagesInfoCount < engine->PageCount()) {
            // during progressive loading throttle to avoid UI churn (more
            // notifications keep coming anyway); after loading nothing else
            // will re-kick the chain, so always notify or scrolling gets
            // stuck at the jump target
            bool loading = EngineIsProgressiveEbookLoading(engine);
            DWORD now = GetTickCount();
            if (!loading || gLastProgressChainMs == 0 || now - gLastProgressChainMs >= kProgressRelayoutIntervalMs) {
                gLastProgressChainMs = now;
                NotifyEbookPagesLoadingProgress(engine->FilePath(), false);
            }
        }
    };
    if (pageNo <= pagesInfoCount) {
        if (IsContinuous(displayMode)) {
            SyncReflowLayoutUpto(this, pageNo);
        }
        return;
    }

    int growTo = pageNo;
    PageInfo* newPagesInfo = (PageInfo*)realloc(pagesInfo, growTo * sizeof(PageInfo));
    if (!newPagesInfo) {
        return;
    }
    pagesInfo = newPagesInfo;

    bool isCont = IsContinuous(displayMode);
    int columns = ColumnsFromDisplayMode(displayMode);
    int newStartPage = startPage;
    if (IsBookView(displayMode) && newStartPage == 1 && columns > 1) {
        newStartPage--;
    }

    int oldCount = pagesInfoCount;
    for (int p = oldCount + 1; p <= growTo; p++) {
        PageInfo* pageInfo = &pagesInfo[p - 1];
        memset(pageInfo, 0, sizeof(PageInfo));
        pageInfo->visibleRatio = 0.0;
        pageInfo->isShown = false;
        if (isCont) {
            pageInfo->isShown = true;
        } else if (newStartPage <= p && p < newStartPage + columns) {
            pageInfo->isShown = true;
        }
    }
    pagesInfoCount = growTo;

    if (isCont) {
        for (int p = oldCount + 1; p <= growTo; p++) {
            GetPageInfo(p);
        }
        SyncReflowLayoutUpto(this, growTo);
    } else {
        Relayout(zoomVirtual, rotation);
    }
    RecalcVisibleParts();
    RenderVisibleParts();
    cb->UpdateScrollbars(canvasSize);
}

void DisplayModel::OnMorePagesAvailablePreservingScroll(bool updateUi, bool growAll) {
    Point savedViewport;
    ScrollState ss;
    bool restoreScroll = updateUi && pagesInfo && ValidPageNo(startPage) && zoomReal > 0;
    bool isCont = IsContinuous(displayMode);
    if (restoreScroll) {
        savedViewport = viewPort.TL();
        if (!isCont) {
            ss = GetScrollState();
        }
    }
    OnMorePagesAvailable(updateUi, growAll);
    if (!restoreScroll) {
        return;
    }
    // Continuous view keeps a canvas scroll offset. GetScrollState() often returns
    // y=-1 for in-page positions, and SetScrollState() would snap to the page top.
    if (isCont) {
        viewPort.x = limitValue(savedViewport.x, 0, std::max(0, canvasSize.dx - viewPort.dx));
        viewPort.y = limitValue(savedViewport.y, 0, std::max(0, canvasSize.dy - viewPort.dy));
        RecalcVisibleParts();
        RenderVisibleParts();
        cb->UpdateScrollbars(canvasSize);
        int pageNo = CurrentPageNo();
        if (ValidPageNo(pageNo)) {
            cb->PageNoChanged(this, pageNo);
        }
        RepaintDisplay();
        return;
    }
    if (ValidPageNo(ss.page)) {
        SetScrollState(ss);
    }
}

void DisplayModel::OnMorePagesAvailable(bool updateUi, bool growAll) {
    if (!engine || !pagesInfo) {
        return;
    }
    int enginePageCount = engine->PageCount();
    if (EngineIsProgressiveEbookLoading(engine)) {
        int formatted = EngineGetProgressivePageCount(engine);
        if (formatted < enginePageCount) {
            enginePageCount = formatted;
        }
    }
    if (enginePageCount <= pagesInfoCount) {
        if (enginePageCount < pagesInfoCount) {
            SyncPageCountWithEngine(updateUi);
            return;
        }
        if (updateUi && !tabSwitchLayoutSyncPending && (growAll || PagesNeedLayoutSync(this))) {
            ApplyPagesUiUpdateIfNeeded(this, growAll);
        } else if (updateUi && !tabSwitchLayoutSyncPending && cb) {
            // Pages are already positioned. Still publish the canvas, or a
            // document that was fully laid out on the first pass never gets a bar.
            cb->UpdateScrollbars(canvasSize);
        }
        return;
    }

    int oldCount = pagesInfoCount;
    int growTo = enginePageCount;
    // batching (with the chained-notification dance) exists only to stay
    // responsive while background loading keeps adding pages; once loading is
    // done, grow to the full count in one step with a single relayout - the
    // batched chain re-lays out the document dozens of times and makes
    // scrolling crawl
    bool progressiveLoading = EngineIsProgressiveEbookLoading(engine);
    if (!growAll && !updateUi) {
        // background tab: sync all pages silently in one step (no Notify chain)
        growTo = enginePageCount;
    } else if (!growAll && progressiveLoading && enginePageCount - oldCount > kProgressiveGrowBatch) {
        growTo = oldCount + kProgressiveGrowBatch;
    }

    PageInfo* newPagesInfo = (PageInfo*)realloc(pagesInfo, growTo * sizeof(PageInfo));
    if (!newPagesInfo) {
        return;
    }
    pagesInfo = newPagesInfo;

    bool isCont = IsContinuous(displayMode);
    int columns = ColumnsFromDisplayMode(displayMode);
    int newStartPage = startPage;
    if (IsBookView(displayMode) && newStartPage == 1 && columns > 1) {
        newStartPage--;
    }

    for (int pageNo = oldCount + 1; pageNo <= growTo; pageNo++) {
        PageInfo* pageInfo = &pagesInfo[pageNo - 1];
        memset(pageInfo, 0, sizeof(PageInfo));
        pageInfo->visibleRatio = 0.0;
        pageInfo->isShown = false;
        if (isCont) {
            pageInfo->isShown = true;
        } else if (newStartPage <= pageNo && pageNo < newStartPage + columns) {
            pageInfo->isShown = true;
        }
    }
    pagesInfoCount = growTo;

    if (updateUi && isCont) {
        for (int pageNo = oldCount + 1; pageNo <= growTo; pageNo++) {
            GetPageInfo(pageNo);
        }
    }

    if (updateUi && !tabSwitchLayoutSyncPending) {
        if (!ShouldThrottleProgressUiUpdate(this, enginePageCount)) {
            ApplyPagesUiUpdate(this);
        }
    }

    // Grow pagesInfo in batches so Relayout stays incremental on huge reflowed
    // EPUBs (8000+ pages). Throttle chained UI tasks so the message loop stays
    // responsive while background loading continues.
    if (updateUi && engine->FilePath() && pagesInfoCount < engine->PageCount()) {
        bool loading = EngineIsProgressiveEbookLoading(engine);
        DWORD now = GetTickCount();
        // when loading is done there are no more external notifications, so the
        // chain must be self-sustaining: dropping a link here would permanently
        // strand pagesInfoCount below the engine page count
        if (!loading || gLastProgressChainMs == 0 || now - gLastProgressChainMs >= kProgressRelayoutIntervalMs) {
            gLastProgressChainMs = now;
            NotifyEbookPagesLoadingProgress(engine->FilePath(), false);
        }
    }
}

void DisplayModel::InvalidateReflowLayoutAfterEngineReparse() {
    if (!pagesInfo || pagesInfoCount <= 0) {
        reflowLayoutValidUpto = 0;
        return;
    }
    for (int pageNo = 1; pageNo <= pagesInfoCount; pageNo++) {
        PageInfo* pi = &pagesInfo[pageNo - 1];
        pi->state = PageInfoState::Unknown;
        pi->_mediaBox = {};
        pi->contentBox = {};
        pi->pos = {};
        pi->failedToRender = false;
        pi->renderFailCount = 0;
    }
    reflowLayoutValidUpto = 0;
}

void DisplayModel::RelayoutAfterReflowEngineReparsePreservingScroll() {
    if (!pagesInfo) {
        return;
    }
    int anchorPage = CurrentPageNo();
    if (!ValidPageNo(anchorPage)) {
        anchorPage = 1;
    }
    InvalidateReflowLayoutAfterEngineReparse();
    SyncPageCountWithEngine(true);
    Relayout(zoomVirtual, rotation);
    if (ValidPageNo(anchorPage)) {
        suppressTocSelectionUpdate = true;
        GoToPage(anchorPage, 0);
        suppressTocSelectionUpdate = false;
    }
    RecalcVisibleParts();
    RenderVisibleParts();
    if (cb) {
        cb->UpdateScrollbars(canvasSize);
    }
    RepaintDisplay();
}

void DisplayModel::RelayoutPreservingAnchorPageAfterViewPortUpdate() {
    if (!pagesInfo) {
        return;
    }
    int anchorPage = CurrentPageNo();
    if (!ValidPageNo(anchorPage)) {
        anchorPage = 1;
    }
    Relayout(zoomVirtual, rotation);
    if (ValidPageNo(anchorPage)) {
        suppressTocSelectionUpdate = true;
        GoToPage(anchorPage, 0);
        suppressTocSelectionUpdate = false;
    }
    RecalcVisibleParts();
    RenderVisibleParts();
    if (cb) {
        cb->UpdateScrollbars(canvasSize);
    }
    RepaintDisplay();
}

void DisplayModel::SyncPageCountWithEngine(bool updateUi) {
    if (!engine || !pagesInfo) {
        return;
    }
    int enginePageCount = engine->PageCount();
    if (enginePageCount == pagesInfoCount) {
        if (updateUi && PagesNeedLayoutSync(this)) {
            ApplyPagesUiUpdateIfNeeded(this, false);
        }
        return;
    }
    if (enginePageCount < pagesInfoCount) {
        pagesInfoCount = enginePageCount;
        reflowLayoutValidUpto = std::min(reflowLayoutValidUpto, pagesInfoCount);
        int cur = CurrentPageNo();
        if (cur > pagesInfoCount && pagesInfoCount > 0) {
            GoToPage(pagesInfoCount, false);
        }
        if (updateUi) {
            Relayout(zoomVirtual, rotation);
            ApplyPagesUiUpdate(this);
            if (cb) {
                cb->UpdateScrollbars(canvasSize);
            }
        }
        return;
    }
    OnMorePagesAvailable(updateUi, true);
}

bool DisplayModel::ShouldSkipTocSelectionUpdate() const {
    if (suppressTocSelectionUpdate || hasPendingRestoreScroll) {
        return true;
    }
    if (!engine) {
        return false;
    }
    // Reflowable MuPDF documents expose stable page numbers for chapters that
    // have already been counted, so keep the TOC following normal scrolling
    // while the remaining chapters load in the background. Other progressive
    // ebook engines still need the old guard until their page map is complete.
    if (EngineIsProgressiveEbookLoading(engine) && engine->kind != kindEngineMupdf) {
        return true;
    }
    return false;
}

bool DisplayModel::ShouldDeferLayoutSyncOnTabFocus() const {
    if (!IsReflowContinuousSingleColumn(const_cast<DisplayModel*>(this))) {
        return false;
    }
    if (pagesInfoCount <= kLayoutSyncBatch) {
        return false;
    }
    return PagesNeedLayoutSync(this);
}

bool DisplayModel::ShouldDeferZoomRelayout() const {
    if (tabSwitchLayoutSyncPending) {
        return true;
    }
    if (!IsReflowContinuousSingleColumn(const_cast<DisplayModel*>(this))) {
        return false;
    }
    if (pagesInfoCount <= kLayoutSyncBatch) {
        return false;
    }
    return PagesNeedLayoutSync(this);
}

void DisplayModel::TryApplyPendingRestoreScroll() {
    if (!hasPendingRestoreScroll || !ValidPageNo(pendingRestoreScroll.page)) {
        return;
    }
    if (reflowLayoutValidUpto > 0 && reflowLayoutValidUpto < pendingRestoreScroll.page) {
        return;
    }
    if (fontReloadInPageRatio >= 0.f) {
        int page = pendingRestoreScroll.page;
        float ratio = fontReloadInPageRatio;
        fontReloadInPageRatio = -1.f;
        hasPendingRestoreScroll = false;
        suppressTocSelectionUpdate = true;
        defer {
            suppressTocSelectionUpdate = false;
        };
        RestoreFontReloadInPageScroll(page, ratio);
        return;
    }
    ScrollState state = pendingRestoreScroll;
    logf("SESSIONTRACE TryApplyPending begin targetPage=%d scroll=%.1f,%.1f actualPage=%d validUpto=%d\n", state.page,
         state.x, state.y, CurrentPageNo(), reflowLayoutValidUpto);
    hasPendingRestoreScroll = false;
    suppressTocSelectionUpdate = true;
    defer {
        suppressTocSelectionUpdate = false;
    };
    // GoToPage() stores canvas scroll offsets in pendingRestoreScroll; SetScrollState()
    // would reinterpret them as document coordinates and jump to the wrong place.
    if (IsContinuous(displayMode) && state.y >= 0) {
        int scrollX = state.x >= 0 ? (int)state.x : -1;
        GoToPage(state.page, (int)state.y, false, scrollX);
        return;
    }
    SetScrollState(state);
    ScrollState actual = GetScrollState();
    logf("SESSIONTRACE TryApplyPending end actualPage=%d scroll=%.1f,%.1f pending=%d pendingPage=%d\n", actual.page,
         actual.x, actual.y, hasPendingRestoreScroll, pendingRestoreScroll.page);
}

void DisplayModel::RestoreFontReloadInPageScroll(int page, float ratio) {
    if (page < 1 || ratio < 0.f || !pagesInfo) {
        return;
    }
    EnsurePagesInfoForPage(page);
    PageInfo* pageInfo = GetPageInfo(page);
    if (!pageInfo || pageInfo->pos.dy <= 0) {
        GoToPage(page, 0, false, -1);
        return;
    }
    int scrollY = (int)(ratio * pageInfo->pos.dy - viewPort.dy * 0.5f);
    int maxScrollY = std::max(0, pageInfo->pos.dy - viewPort.dy);
    scrollY = limitValue(scrollY, 0, maxScrollY);
    GoToPage(page, scrollY, false, -1);
}

// TODO: a better name e.g. ShouldShow() to better distinguish between
// before-layout info and after-layout visibility checks
bool DisplayModel::PageShown(int pageNo) const {
    if (!ValidPageNo(pageNo) || !pagesInfo) {
        return false;
    }
    return pagesInfo[pageNo - 1].isShown;
}

bool DisplayModel::PageVisible(int pageNo) const {
    PageInfo* pageInfo = GetPageInfo(pageNo);
    if (!pageInfo) {
        return false;
    }
    return pageInfo->visibleRatio > 0.0;
}

/* Return true if a page is visible or a page in a row below or above is visible */
bool DisplayModel::PageVisibleNearby(int pageNo) const {
    if (!pagesInfo) {
        return false;
    }
    DisplayMode mode = GetDisplayMode();
    int columns = ColumnsFromDisplayMode(mode);

    int requested = pageNo;
    pageNo = FirstPageInARowNo(pageNo, columns, IsBookView(mode));
    for (int i = pageNo - columns; i < pageNo + 2 * columns; i++) {
        if (ValidPageNo(i) && PageVisible(i)) {
            return true;
        }
    }
    if (engine && engine->kind == kindEngineMobi && gPredictiveRender) {
        for (int i = pageNo - 2 * columns; i < pageNo - columns; i++)
            if (ValidPageNo(i) && PageVisible(i)) return EngineMobiStartsSection(engine, requested);
    }
    return false;
}

/* Return true if the first page is fully visible and alone on a line in
   show cover mode (i.e. it's not possible to flip to a previous page) */
bool DisplayModel::FirstBookPageVisible() const {
    if (!IsBookView(GetDisplayMode())) {
        return false;
    }
    if (CurrentPageNo() != 1) {
        return false;
    }
    return true;
}

/* Return true if the last page is fully visible and alone on a line in
   facing or show cover mode (i.e. it's not possible to flip to a next page) */
bool DisplayModel::LastBookPageVisible() const {
    int count = PageCount();
    DisplayMode mode = GetDisplayMode();
    if (IsSingle(mode)) {
        return false;
    }
    if (CurrentPageNo() == count) {
        return true;
    }
    if (GetPageInfo(count)->visibleRatio < 1.0) {
        return false;
    }
    if (FirstPageInARowNo(count, ColumnsFromDisplayMode(mode), IsBookView(mode)) < count) {
        return false;
    }
    return true;
}

/* Given a zoom level that can include a "virtual" zoom levels like kZoomFitWidth,
   kZoomFitPage or kZoomFitContent, calculate an absolute zoom level */
float DisplayModel::ZoomRealFromVirtualForPage(float zoomVirtual, int pageNo) const {
    bool isShrinkToFit = (kZoomShrinkToFit == zoomVirtual);
    if (isShrinkToFit) {
        zoomVirtual = kZoomFitPage;
    }
    if (zoomVirtual != kZoomFitWidth && zoomVirtual != kZoomFitPage && zoomVirtual != kZoomFitContent) {
        return zoomVirtual * 0.01f * dpiFactor;
    }

    SizeF row;
    int columns = ColumnsFromDisplayMode(GetDisplayMode());

    bool fitToContent = (kZoomFitContent == zoomVirtual);
    if (fitToContent && columns > 1) {
        // Fit the content of all the pages in the same row into the visible area
        // (i.e. don't crop inner margins but just the left-most, right-most, etc.)
        int first = FirstPageInARowNo(pageNo, columns, IsBookView(GetDisplayMode()));
        int last = LastPageInARowNo(pageNo, columns, IsBookView(GetDisplayMode()), PageCount());
        RectF box;
        for (int i = first; i <= last; i++) {
            PageInfo* pageInfo = GetPageInfo(i);
            if (pageInfo->contentBox.IsEmpty()) {
                pageInfo->contentBox = engine->PageContentBox(i);
            }

            RectF mbox = PageMediaBox(i);
            RectF pageBox = engine->Transform(mbox, i, 1.0, rotation);
            RectF contentBox = engine->Transform(pageInfo->contentBox, i, 1.0, rotation);
            if (contentBox.IsEmpty()) {
                contentBox = pageBox;
            }

            contentBox.x += row.dx;
            box = box.Union(contentBox);
            row.dx += pageBox.dx + pageSpacing.dx;
        }
        row = box.Size();
    } else {
        row = PageSizeAfterRotation(pageNo, fitToContent);
        row.dx *= columns;
        row.dx += (double)pageSpacing.dx * (double)(columns - 1);
    }

    if (RectF(PointF(), row).IsEmpty()) {
        return 0;
    }

    // Fit Width on single-column documents must compute zoom against the full
    // viewport width (no horizontal gutter); use the effective margin so the
    // page actually fills the pane instead of leaving a thin canvas strip.
    WindowMargin em = GetEffectiveWindowMargin();
    int areaForPagesDx = viewPort.dx - em.left - em.right;
    int areaForPagesDy = viewPort.dy - em.top - em.bottom;
    if (areaForPagesDx <= 0 || areaForPagesDy <= 0) {
        return 0;
    }

    float zoomX = areaForPagesDx / (float)row.dx;
    float zoomY = areaForPagesDy / (float)row.dy;
    float zoom;
    if (zoomX < zoomY || kZoomFitWidth == zoomVirtual) {
        zoom = zoomX;
    } else {
        zoom = zoomY;
    }
    if (isShrinkToFit) {
        float maxZoom = 1.0f * dpiFactor;
        if (zoom > maxZoom) {
            zoom = maxZoom;
        }
    }
    if (kZoomFitPage == zoomVirtual && columns > 1) {
        // Facing layout rounds page widths up; shrink slightly so the row fits without
        // clipping the right page when overlay scrollbars skip needHScroll relayout.
        zoom *= 0.998f;
    }
    // A progressive reflowable ebook can briefly expose placeholder page
    // geometry while its chapter map is growing. If that geometry is only a
    // few pixels wide, fit-width produces a huge real zoom (often clamped to
    // 6400% by the first zoom command). Keep the semantic fit mode and use
    // actual size for this transient pass; the next page-layout update will
    // recompute fit width from coherent page dimensions.
    if (EngineIsProgressiveEbookLoading(engine) && zoom > 8.0f * dpiFactor) {
        zoom = dpiFactor;
    }
    // docx/EPUB fixed page box: Fit Content on a sparse page (short table, blank
    // lower half) must not exceed Fit Page — empty chrome is not croppable margin.
    if (fitToContent && EngineMupdfIsFixedPageReflow(engine)) {
        SizeF pageRow = PageSizeAfterRotation(pageNo, false);
        pageRow.dx *= columns;
        pageRow.dx += (double)pageSpacing.dx * (double)(columns - 1);
        if (!RectF(PointF(), pageRow).IsEmpty()) {
            float zoomPageX = areaForPagesDx / (float)pageRow.dx;
            float zoomPageY = areaForPagesDy / (float)pageRow.dy;
            float zoomPage = (zoomPageX < zoomPageY) ? zoomPageX : zoomPageY;
            if (zoomPage > 0.01f && zoom > zoomPage) {
                zoom = zoomPage;
            }
        }
    }
    return zoom;
}

int DisplayModel::FirstVisiblePageNo() const {
    ReportIf(!pagesInfo);
    if (!pagesInfo) {
        return kInvalidPageNo;
    }

    for (int pageNo = 1; pageNo <= PageCount(); ++pageNo) {
        PageInfo* pageInfo = GetPageInfo(pageNo);
        if (pageInfo->visibleRatio > 0.0) {
            return pageNo;
        }
    }

    /* If no pages are visible */
    return kInvalidPageNo;
}

// we consider the most visible page the current one
// (in continuous layout, there's no better criteria)
int DisplayModel::CurrentPageNo() const {
    if (!IsContinuous(GetDisplayMode())) {
        if (ValidPageNo(startPage)) {
            return startPage;
        }
        return PageCount() >= 1 ? 1 : kInvalidPageNo;
    }

    ReportIf(!pagesInfo);
    if (!pagesInfo) {
        return kInvalidPageNo;
    }
    // determine the most visible page
    int mostVisiblePage = kInvalidPageNo;
    float ratio = 0;

    int scanFrom = VisiblePageScanFrom(this);
    int scanTo = VisiblePageScanTo(this, scanFrom);
    for (int pageNo = scanFrom; pageNo <= scanTo; pageNo++) {
        PageInfo* pageInfo = GetPageInfo(pageNo);
        if (!pageInfo) {
            continue;
        }
        if (pageInfo->visibleRatio > ratio) {
            mostVisiblePage = pageNo;
            ratio = pageInfo->visibleRatio;
        }
    }

    /* if no page is visible, default to either the first or the last one */
    if (kInvalidPageNo == mostVisiblePage) {
        PageInfo* pageInfo = GetPageInfo(1);
        if (pageInfo && viewPort.y > pageInfo->pos.y + pageInfo->pos.dy) {
            // During progressive loading PageCount() is only the initial batch
            // (kEbookInitialPages), not the document end — stay at startPage.
            if (EngineIsProgressiveEbookLoading(engine) && pagesInfoCount < engine->PageCount() &&
                ValidPageNo(startPage)) {
                mostVisiblePage = startPage;
            } else {
                mostVisiblePage = PageCount();
            }
        } else {
            mostVisiblePage = 1;
        }
    }

    int n = PageCount();
    if (mostVisiblePage < 1 || mostVisiblePage > n) {
        if (ValidPageNo(startPage)) {
            return startPage;
        }
        return n >= 1 ? 1 : kInvalidPageNo;
    }
    return mostVisiblePage;
}

void DisplayModel::CalcZoomReal(float newZoomVirtual) {
    ReportIf(!IsValidZoom(newZoomVirtual));
    zoomVirtual = newZoomVirtual;
    int nPages = PageCount();
    if ((kZoomFitWidth == newZoomVirtual) || (kZoomFitPage == newZoomVirtual) || (kZoomShrinkToFit == newZoomVirtual)) {
        /* we want the same zoom for all pages, so use the smallest zoom
           across the pages so that the largest page fits. In most documents
           all pages are the same size anyway */
        float minZoom = (float)HUGE_VAL;
        for (int pageNo = 1; pageNo <= nPages; pageNo++) {
            PageInfo* pi = GetPageInfo(pageNo);
            if (!pi) break;
            if (pi->isShown) {
                float zoom = ZoomRealFromVirtualForPage(newZoomVirtual, pageNo);
                // During progressive ebook loading a page may not have dimensions yet,
                // or the viewport can be transiently empty during early display.
                if (zoom < 0.01f) {
                    continue;
                }
                pi->zoomReal = zoom;
                if (minZoom > zoom) {
                    minZoom = zoom;
                }
            }
        }
        if (minZoom == (float)HUGE_VAL) {
            zoomReal = 0;
        } else {
            zoomReal = minZoom;
            bool oneZoom = EbookPagesShareOneZoom(engine);
            // Pages whose Fit zoom was skipped (empty box during progressive
            // EPUB load) must not fall through to zoom 1.0 — a 1398-wide FXL
            // cover at 100% makes a canvas wider than the pane, then the
            // viewPort.x clamp shows the right edge (cover flush right).
            for (int pageNo = 1; pageNo <= nPages; pageNo++) {
                PageInfo* pi = GetPageInfo(pageNo);
                if (!pi) break;
                if (!pi->isShown) {
                    continue;
                }
                if (oneZoom || pi->zoomReal < 0.01f) {
                    pi->zoomReal = minZoom;
                }
            }
        }
    } else if (kZoomFitContent == newZoomVirtual) {
        float newZoom = ZoomRealFromVirtualForPage(newZoomVirtual, CurrentPageNo());
        // limit zooming in to 800% on almost empty pages
        if (newZoom > 8.0) {
            newZoom = 8.0;
        }
        // Word/HTML fixed page boxes: don't let a sparse page 2 (short table,
        // blank lower half) Fit-Content past Fit Page — looks like the doc
        // "suddenly became huge" when flipping pages.
        if (EngineMupdfIsFixedPageReflow(engine)) {
            float fitPageZoom = ZoomRealFromVirtualForPage(kZoomFitPage, CurrentPageNo());
            if (fitPageZoom > 0.01f && newZoom > fitPageZoom) {
                newZoom = fitPageZoom;
            }
        }
        // don't zoom in by just a few pixels (throwing away a prerendered page)
        if (newZoom < zoomReal || zoomReal / newZoom < 0.95 ||
            zoomReal < ZoomRealFromVirtualForPage(kZoomFitPage, CurrentPageNo())) {
            zoomReal = newZoom;
        }
        ReportIf(zoomReal < 0.01f);
        for (int pageNo = 1; pageNo <= nPages; pageNo++) {
            PageInfo* pageInfo = GetPageInfo(pageNo);
            if (!pageInfo) break;
            pageInfo->zoomReal = zoomReal;
        }
    } else {
        zoomReal = zoomVirtual * 0.01f * dpiFactor;
        ReportIf(zoomReal < 0.01f);
        for (int pageNo = 1; pageNo <= nPages; pageNo++) {
            PageInfo* pageInfo = GetPageInfo(pageNo);
            if (!pageInfo) break;
            pageInfo->zoomReal = zoomReal;
        }
    }
}

static float getZoomSafe(DisplayModel* dm, int pageNo, const PageInfo* pageInfo);

float DisplayModel::GetZoomReal(int pageNo) const {
    DisplayMode mode = GetDisplayMode();
    if (IsContinuous(mode)) {
        // One zoom for the whole ebook, even if a page still has a stale
        // per-page value from before its real size was known.
        if (EbookPagesShareOneZoom(engine) && zoomReal > 0.01f) {
            return zoomReal;
        }
        PageInfo* pageInfo = GetPageInfo(pageNo);
        if (!pageInfo) {
            return ZoomRealFromVirtualForPage(zoomVirtual, pageNo);
        }
        return pageInfo->zoomReal;
    }
    if (IsSingle(mode)) {
        return ZoomRealFromVirtualForPage(zoomVirtual, pageNo);
    }
    pageNo = FirstPageInARowNo(pageNo, ColumnsFromDisplayMode(mode), IsBookView(mode));
    if (pageNo == PageCount() || pageNo == 1 && IsBookView(mode)) {
        return ZoomRealFromVirtualForPage(zoomVirtual, pageNo);
    }
    float zoomCurr = ZoomRealFromVirtualForPage(zoomVirtual, pageNo);
    float zoomNext = ZoomRealFromVirtualForPage(zoomVirtual, pageNo + 1);
    return std::min(zoomCurr, zoomNext);
}

float DisplayModel::GetZoomSafe(int pageNo) const {
    PageInfo* pageInfo = GetPageInfo(pageNo);
    if (!pageInfo) {
        if (zoomReal > 0) {
            return zoomReal;
        }
        if (zoomVirtual > 0) {
            return zoomVirtual;
        }
        return 1.f;
    }
    return getZoomSafe(const_cast<DisplayModel*>(this), pageNo, pageInfo);
}

bool DisplayModel::IsFlushFitWidth() const {
    if (kZoomFitWidth != zoomVirtual) {
        return false;
    }
    if (engine && engine->IsImageCollection()) {
        return false;
    }
    int columns = ColumnsFromDisplayMode(GetDisplayMode());
    return columns == 1;
}

WindowMargin DisplayModel::GetEffectiveWindowMargin() const {
    WindowMargin m = windowMargin;
    if (IsFlushFitWidth()) {
        m.left = 0;
        m.right = 0;
    }
    return m;
}

/* Given zoom and rotation, calculate the position of each page on a
   large sheet that is continuous view. Needs to be recalculated when:
     * zoom changes
     * rotation changes
     * switching between display modes
     * navigating to another page in non-continuous mode */
void DisplayModel::Relayout(float newZoomVirtual, int newRotation) {
    ReportIf(!pagesInfo);
    if (!pagesInfo) {
        return;
    }

    int newRot = NormalizeRotation(newRotation);

    int nPages = PageCount();
    if (IsIncrementalContinuousLayout(this) && nPages > kLayoutSyncBatch && reflowLayoutValidUpto > 0 &&
        reflowLayoutValidUpto < pagesInfoCount) {
        if (RelayoutReflowIncremental(this, newZoomVirtual, newRotation, reflowLayoutValidUpto + kLayoutSyncBatch)) {
            return;
        }
    }

    visibleScanTo = 0;
    rotation = NormalizeRotation(newRotation);

    bool needHScroll = false;
    bool needVScroll = false;
    viewPort = Rect(viewPort.TL(), totalViewPortSize);
    // A fitted non-continuous view still has a vertical page navigator.
    // Reserve its standard gutter before calculating fit-page zoom.
    if (nPages > 1 && !inPresentation && !ScrollbarsAreHidden() &&
        UsesPageScrollbar(GetDisplayMode(), newZoomVirtual, gGlobalPrefs->scrollbarInSinglePage)) {
        needVScroll = true;
        viewPort.dx = std::max(1, viewPort.dx - GetSystemMetrics(SM_CXVSCROLL));
    }

RestartLayout:
    int currPosY = windowMargin.top;
    float currZoomReal = zoomReal;
    CalcZoomReal(newZoomVirtual);
    // Fit Width on a single-column document must fill the viewport horizontally
    // (no left/right gutter); compute the effective margin once per restart so
    // all horizontal geometry below stays consistent.
    WindowMargin em = GetEffectiveWindowMargin();

    int newViewPortOffsetX = 0;
    if (0 != currZoomReal && kInvalidZoom != currZoomReal) {
        newViewPortOffsetX = (int)(viewPort.x * zoomReal / currZoomReal);
    }
    viewPort.x = newViewPortOffsetX;
    /* calculate the position of each page on the canvas, given current zoom,
       rotation, columns parameters. You can think of it as a simple
       table layout i.e. rows with a fixed number of columns. */
    int columns = ColumnsFromDisplayMode(GetDisplayMode());
    int columnMaxWidth[2] = {0, 0};
    int pageInARow = 0;
    int rowMaxPageDy = 0;
    bool hideScrollbars = ScrollbarsAreHidden();
    // Standard and auto-hide both reserve the same stable gutter.

    for (int pageNo = 1; pageNo <= nPages; ++pageNo) {
        PageInfo* pi = GetPageInfo(pageNo);
        if (!pi) {
            // Progressive pagination can change the valid range mid-pass.
            nPages = pageNo - 1;
            break;
        }
        if (!pi->isShown) {
            // ReportIf(0.0 != pageInfo->visibleRatio);
            continue;
        }
        SizeF pageSize = PageSizeAfterRotation(pageNo);
        Rect pos;
        // don't add the full 0.5 for rounding to account for precision errors
        float zoom = GetZoomReal(pageNo);
        if (zoom < 0.01f) {
            zoom = getZoomSafe(this, pageNo, pi);
        }
        pos.dx = (int)(pageSize.dx * zoom + 0.499);
        pos.dy = (int)(pageSize.dy * zoom + 0.499);

        if (rowMaxPageDy < pos.dy) {
            rowMaxPageDy = pos.dy;
        }
        pos.y = currPosY;

        // restart the layout if we detect we need to show scrollbars, skip if
        //   scrollbars are being hidden or if `needVScroll` has already been
        //   set to true (i.e., the block has been processed)
        if (!hideScrollbars && (!needVScroll) && viewPort.dy < currPosY + rowMaxPageDy) {
            needVScroll = true;
            viewPort.dx -= GetSystemMetrics(SM_CXVSCROLL);
            goto RestartLayout;
        }

        if (IsBookView(GetDisplayMode()) && pageNo == 1 && columns - pageInARow > 1) {
            pageInARow++;
        }
        ReportIf(pageInARow >= dimofi(columnMaxWidth));
        if (columnMaxWidth[pageInARow] < pos.dx) {
            columnMaxWidth[pageInARow] = pos.dx;
        }

        // restart the layout if we detect we need to show scrollbars, skip if
        //   scrollbars are being hidden or if `needHScroll` has already been
        //   set to true (i.e., the block has been processed)
        if (!hideScrollbars && (!needHScroll) &&
            viewPort.dx <
                em.left + columnMaxWidth[0] + (columns == 2 ? pageSpacing.dx + columnMaxWidth[1] : 0) + em.right) {
            needHScroll = true;
            viewPort.dy -= GetSystemMetrics(SM_CYHSCROLL);
            goto RestartLayout;
        }

        pi->pos = pos;

        pageInARow++;
        ReportIf(pageInARow > columns);
        if (pageInARow == columns) {
            /* starting next row */
            currPosY += rowMaxPageDy + pageSpacing.dy;
            rowMaxPageDy = 0;
            pageInARow = 0;
        }
    }

    if (pageInARow != 0) {
        /* this is a partial row */
        currPosY += rowMaxPageDy + pageSpacing.dy;
    }
    // restart the layout if we detect we need to show scrollbars
    // (there are some edge cases we can't catch in the above loop)
    int canvasDy = currPosY + windowMargin.bottom - pageSpacing.dy;
    if (!hideScrollbars && (!needVScroll) && canvasDy > viewPort.dy) {
        needVScroll = true;
        viewPort.dx -= GetSystemMetrics(SM_CXVSCROLL);
        goto RestartLayout;
    }

    if (columns == 2 && nPages == 1) {
        /* don't center a single page over two columns */
        if (IsBookView(GetDisplayMode())) {
            columnMaxWidth[0] = columnMaxWidth[1];
        } else {
            columnMaxWidth[1] = columnMaxWidth[0];
        }
    }

    // restart the layout if we detect we need to show scrollbars
    // (there are some edge cases we can't catch in the above loop)
    int canvasDx = em.left + columnMaxWidth[0] + (columns == 2 ? pageSpacing.dx + columnMaxWidth[1] : 0) + em.right;
    if (!hideScrollbars && (!needHScroll) && canvasDx > viewPort.dx) {
        needHScroll = true;
        viewPort.dy -= GetSystemMetrics(SM_CYHSCROLL);
        goto RestartLayout;
    }

    /* since pages can be smaller than the drawing area, center them in x axis */
    int offX = 0;
    if (canvasDx < viewPort.dx) {
        viewPort.x = 0;
        offX = (viewPort.dx - canvasDx) / 2;
        canvasDx = viewPort.dx;
    }

    ReportIf(offX < 0);
    pageInARow = 0;
    int pageOffX = offX + em.left;
    for (int pageNo = 1; pageNo <= nPages; ++pageNo) {
        PageInfo* pageInfo = GetPageInfo(pageNo);
        if (!pageInfo) {
            nPages = pageNo - 1;
            break;
        }
        if (!pageInfo->isShown) continue;
        // leave first spot empty in cover page mode
        if (IsBookView(GetDisplayMode()) && pageNo == 1) {
            ReportIf(pageInARow >= dimofi(columnMaxWidth));
            pageOffX += columnMaxWidth[pageInARow] + pageSpacing.dx;
            ++pageInARow;
        }
        ReportIf(pageInARow >= dimofi(columnMaxWidth));
        // center pages in a single column but right/left align them when using two columns
        if (1 == columns) {
            pageInfo->pos.x = pageOffX + (columnMaxWidth[0] - pageInfo->pos.dx) / 2;
        } else if (0 == pageInARow) {
            pageInfo->pos.x = pageOffX + columnMaxWidth[0] - pageInfo->pos.dx;
        } else {
            pageInfo->pos.x = pageOffX;
        }
        // center the cover page over the first two spots in non-continuous mode
        if (IsBookView(GetDisplayMode()) && pageNo == 1 && !IsContinuous(GetDisplayMode())) {
            pageInfo->pos.x =
                offX + em.left + (columnMaxWidth[0] + pageSpacing.dx + columnMaxWidth[1] - pageInfo->pos.dx) / 2;
        }
        // mirror the page layout when displaying a Right-to-Left document
        if (displayR2L && columns > 1) {
            pageInfo->pos.x = canvasDx - pageInfo->pos.x - pageInfo->pos.dx;
        }

        ReportIf(pageInARow >= dimofi(columnMaxWidth));
        pageOffX += columnMaxWidth[pageInARow] + pageSpacing.dx;
        ++pageInARow;
        ReportIf(!(pageOffX >= 0 && pageInfo->pos.x >= 0));

        if (pageInARow == columns) {
            pageOffX = offX + em.left;
            pageInARow = 0;
        }
    }

    /* if after resizing we would have blank space on the right due to x offset
       being too much, make x offset smaller so that there's no blank space */
    if (viewPort.dx - (canvasDx - newViewPortOffsetX) > 0) {
        viewPort.x = canvasDx - viewPort.dx;
    }

    /* if a page is smaller than drawing area in y axis, y-center the page */
    if (canvasDy < viewPort.dy) {
        int offY = windowMargin.top + (viewPort.dy - canvasDy) / 2;
        ReportIf(offY < 0.0);
        for (int pageNo = 1; pageNo <= nPages; ++pageNo) {
            PageInfo* pageInfo = GetPageInfo(pageNo);
            if (!pageInfo) {
                nPages = pageNo - 1;
                break;
            }
            if (pageInfo->isShown) pageInfo->pos.y += offY;
        }
    }

    // for kZoomFitPage in single-page modes, clamp canvas to viewport to avoid
    // 1px scrollbar from floating point rounding in zoom calculation.
    // Don't clamp in continuous modes where canvasDy spans all pages.
    // Only snap when already within bounds — clamping overflow hides content
    // without enabling scroll (overlay scrollbar skips needHScroll relayout).
    // Facing / book view (columns > 1): never clamp canvasDx.
    // (kZoomFitContent intentionally overflows because content box != full page)
    if (zoomVirtual == kZoomFitPage && !IsContinuous(displayMode)) {
        if (canvasDy <= viewPort.dy) {
            canvasDy = std::min(canvasDy, viewPort.dy);
        }
        if (columns == 1 && canvasDx <= viewPort.dx) {
            canvasDx = std::min(canvasDx, viewPort.dx);
        }
    }
    CenterSingleColumnPagesIfTheyFit(this, columns, canvasDx);
    canvasSize = Size(std::max(canvasDx, viewPort.dx), std::max(canvasDy, viewPort.dy));
    SyncPageOnScreenFromPos(this);
    // A full relayout positions every page, so the incremental reflow layout can
    // safely resume appending after the last page (reusing this column width).
    reflowLayoutValidUpto = nPages;
    reflowLayoutColumnWidth = columnMaxWidth[0];
}

void DisplayModel::ChangeStartPage(int newStartPage) {
    if (!pagesInfo) {
        return;
    }
    ReportIf(!ValidPageNo(newStartPage));
    ReportIf(IsContinuous(GetDisplayMode()));

    int columns = ColumnsFromDisplayMode(GetDisplayMode());
    startPage = newStartPage;
    if (IsBookView(GetDisplayMode()) && newStartPage == 1 && columns > 1) {
        newStartPage--;
    }
    for (int pageNo = 1; pageNo <= PageCount(); pageNo++) {
        if (IsContinuous(GetDisplayMode())) {
            pagesInfo[pageNo - 1].isShown = true;
        } else if (pageNo >= newStartPage && pageNo < newStartPage + columns) {
            pagesInfo[pageNo - 1].isShown = true;
        } else {
            pagesInfo[pageNo - 1].isShown = false;
        }
        PageInfo* pageInfo = GetPageInfo(pageNo);
        pageInfo->visibleRatio = 0.0;
    }
    Relayout(zoomVirtual, rotation);
}

/* Given positions of each page in a large sheet that is continuous view and
   coordinates of a current view into that large sheet, calculate which
   parts of each page is visible on the screen.
   Needs to be recalucated after scrolling the view. */
void DisplayModel::RecalcVisibleParts() const {
    ReportIf(!pagesInfo);
    if (!pagesInfo) {
        return;
    }

    int from = VisiblePageScanFrom(this);
    int to = VisiblePageScanTo(this, from);
    if (visibleScanTo > 0) {
        for (int pageNo = visibleScanFrom; pageNo < from; pageNo++) {
            if (pageNo >= 1 && pageNo <= pagesInfoCount && pagesInfo[pageNo - 1].isShown) {
                pagesInfo[pageNo - 1].visibleRatio = 0.0;
            }
        }
        for (int pageNo = to + 1; pageNo <= visibleScanTo; pageNo++) {
            if (pageNo >= 1 && pageNo <= pagesInfoCount && pagesInfo[pageNo - 1].isShown) {
                pagesInfo[pageNo - 1].visibleRatio = 0.0;
            }
        }
    }

    for (int pageNo = from; pageNo <= to; ++pageNo) {
        if (!pagesInfo[pageNo - 1].isShown) {
            continue;
        }
        PageInfo* pageInfo = GetPageInfo(pageNo);
        if (!pageInfo) {
            continue;
        }

        Rect pageRect = pageInfo->pos;
        Rect visiblePart = pageRect.Intersect(viewPort);

        pageInfo->visibleRatio = 0.0;
        if (!visiblePart.IsEmpty()) {
            ReportIf(pageRect.dx <= 0 || pageRect.dy <= 0);
            // calculate with floating point precision to prevent an integer overflow
            pageInfo->visibleRatio = 1.0f * visiblePart.dx * visiblePart.dy / ((float)pageRect.dx * pageRect.dy);
        }
        pageInfo->pageOnScreen = pageRect;
        pageInfo->pageOnScreen.Offset(-viewPort.x, -viewPort.y);
    }

    visibleScanFrom = from;
    visibleScanTo = to;
}

int DisplayModel::GetPageNoByPoint(Point pt) const {
    // no reasonable answer possible, if zoom hasn't been set yet
    if (zoomReal <= 0) {
        return -1;
    }

    if (IsReflowContinuousSingleColumn((DisplayModel*)this)) {
        // RecalcVisibleParts() already maintains a small, authoritative band
        // whose pageOnScreen rectangles are current. Prefer it for hit testing.
        // When progressive loading finishes, pagesInfo grows to the final count
        // before every appended page necessarily has a layout position. A binary
        // search across that mixed table can land on an unlaid-out midpoint and
        // incorrectly conclude that text on the visible page belongs to no page.
        int visibleFrom = std::max(visibleScanFrom, 1);
        int visibleTo = std::min(visibleScanTo, PageCount());
        if (visibleFrom <= visibleTo) {
            for (int pageNo = visibleFrom; pageNo <= visibleTo; pageNo++) {
                PageInfo* pageInfo = GetPageInfo(pageNo);
                if (pageInfo && pageInfo->isShown && pageInfo->pageOnScreen.Contains(pt)) {
                    return pageNo;
                }
            }
        }

        int canvasY = viewPort.y + pt.y;
        int lo = 1;
        int hi = std::min(PageCount(), reflowLayoutValidUpto);
        if (hi < 1) {
            return -1;
        }
        while (lo < hi) {
            int mid = lo + (hi - lo + 1) / 2;
            PageInfo* pi = GetPageInfo(mid);
            if (!pi || !pi->isShown || pi->pos.dy <= 0) {
                hi = mid - 1;
                continue;
            }
            if (pi->pos.y <= canvasY) {
                lo = mid;
            } else {
                hi = mid - 1;
            }
        }
        for (int pageNo = lo; pageNo <= std::min(lo + 1, PageCount()); pageNo++) {
            if (!pagesInfo[pageNo - 1].isShown) {
                continue;
            }
            PageInfo* pageInfo = GetPageInfo(pageNo);
            if (pageInfo && pageInfo->pageOnScreen.Contains(pt)) {
                return pageNo;
            }
        }
        return -1;
    }

    for (int pageNo = 1; pageNo <= PageCount(); ++pageNo) {
        if (!pagesInfo[pageNo - 1].isShown) {
            continue;
        }
        PageInfo* pageInfo = GetPageInfo(pageNo);

        if (pageInfo->pageOnScreen.Contains(pt)) {
            return pageNo;
        }
    }

    return -1;
}

int DisplayModel::GetPageNextToPoint(Point pt) const {
    if (zoomReal <= 0) {
        return startPage;
    }

    unsigned int maxDist = UINT_MAX;
    int closest = startPage;

    for (int pageNo = 1; pageNo <= PageCount(); ++pageNo) {
        if (!pagesInfo[pageNo - 1].isShown) {
            continue;
        }
        PageInfo* pageInfo = GetPageInfo(pageNo);

        if (pageInfo->pageOnScreen.Contains(pt)) {
            return pageNo;
        }

        Rect r = pageInfo->pageOnScreen;
        unsigned int dist = distSq(pt.x - r.x - r.dx / 2, pt.y - r.y - r.dy / 2);
        if (dist < maxDist) {
            closest = pageNo;
            maxDist = dist;
        }
    }

    return closest;
}

// TODO: try to track down why sometimes zoom on a page is 0
// like https://github.com/sumatrapdfreader/sumatrapdf/issues/2014
static float getZoomSafe(DisplayModel* dm, int pageNo, const PageInfo* pageInfo) {
    float zoom = pageInfo->zoomReal;
    if (zoom > 0) {
        return zoom;
    }
    if (dm->zoomReal > 0) {
        return dm->zoomReal;
    }
    if (dm->zoomVirtual == kZoomFitWidth || dm->zoomVirtual == kZoomFitPage || dm->zoomVirtual == kZoomShrinkToFit ||
        dm->zoomVirtual == kZoomFitContent) {
        float z = dm->ZoomRealFromVirtualForPage(dm->zoomVirtual, pageNo);
        if (z > 0.01f) {
            return z;
        }
    }
    if (dm->zoomVirtual > 0) {
        return dm->zoomVirtual;
    }
    return 1.f;
}

Point DisplayModel::CvtToScreen(int pageNo, PointF pt) {
    PageInfo* pageInfo = GetPageInfo(pageNo);
    if (!pageInfo) {
        const char* isValid = ValidPageNo(pageNo) ? "yes" : "no";
        logf("DisplayModel::CvtToScreen: GetPageInfo(%d) failed, is valid page: %s\n", pageNo, isValid);
        ReportIf(!pageInfo);
        return Point();
    }

    float zoom = getZoomSafe(this, pageNo, pageInfo);

    PointF p = engine->Transform(pt, pageNo, zoom, rotation);
    // Use layout pos, not pageOnScreen: RecalcVisibleParts only refreshes pageOnScreen
    // for a scan band; find/selection highlights must stay aligned after zoom/scroll.
    int ox = pageInfo->pos.x - viewPort.x;
    int oy = pageInfo->pos.y - viewPort.y;
    p.x += 0.499f + ox;
    p.y += 0.499f + oy;

    return ToPoint(p);
}

Rect DisplayModel::CvtToScreen(int pageNo, RectF r) {
    Point TL = CvtToScreen(pageNo, r.TL());
    Point BR = CvtToScreen(pageNo, r.BR());
    return Rect::FromXY(TL, BR);
}

PointF DisplayModel::CvtFromScreen(Point pt, int pageNo) {
    if (!ValidPageNo(pageNo)) {
        pageNo = GetPageNextToPoint(pt);
    }

    const PageInfo* pageInfo = GetPageInfo(pageNo);
    ReportIf(!pageInfo);
    if (!pageInfo) {
        return PointF();
    }

    int ox = pageInfo->pos.x - viewPort.x;
    int oy = pageInfo->pos.y - viewPort.y;
    PointF p = PointF(pt.x - 0.499f - ox, pt.y - 0.499f - oy);

    float zoom = getZoomSafe(this, pageNo, pageInfo);
    return engine->Transform(p, pageNo, zoom, rotation, true);
}

RectF DisplayModel::CvtFromScreen(Rect r, int pageNo) {
    if (!ValidPageNo(pageNo)) {
        pageNo = GetPageNextToPoint(r.TL());
    }

    PointF TL = CvtFromScreen(r.TL(), pageNo);
    PointF BR = CvtFromScreen(r.BR(), pageNo);
    return RectF::FromXY(TL, BR);
}

// Given position 'x'/'y' in the draw area, returns a structure describing
// a link or nullptr if there is no link at this position.
// don't delete the result
IPageElement* DisplayModel::GetElementAtPos(Point pt, int* pageNoOut, bool eagerLoadLinks) {
    int pageNo = GetPageNoByPoint(pt);
    if (!ValidPageNo(pageNo)) {
        return nullptr;
    }
    // only return visible elements (for cursor interaction)
    if (!Rect(Point(), viewPort.Size()).Contains(pt)) {
        return nullptr;
    }
    if (pageNoOut) {
        *pageNoOut = pageNo;
    }
    if (eagerLoadLinks && engine && engine->kind == kindEngineMupdf) {
        EngineMupdfEnsurePageLinksForHitTest(engine, pageNo);
        EngineMupdfEnsurePageImagesForHitTest(engine, pageNo);
    }
    PointF pos = CvtFromScreen(pt, pageNo);
    return engine->GetElementAtPos(pageNo, pos);
}

Annotation* DisplayModel::GetAnnotationAtPos(Point pt, Annotation* annot, bool load) {
    if (AnnotationsAreDisabled()) {
        return nullptr;
    }
    int pageNo = GetPageNoByPoint(pt);
    if (!ValidPageNo(pageNo)) {
        return nullptr;
    }
    // only return visible elements (for cursor interaction)
    if (!Rect(Point(), viewPort.Size()).Contains(pt)) {
        return nullptr;
    }

    PointF pos = CvtFromScreen(pt, pageNo);
    if (!load && engine->kind == kindEngineMupdf) {
        return EngineMupdfGetAnnotationAtPos(engine, pageNo, pos, annot, false);
    }
    return EngineGetAnnotationAtPos(engine, pageNo, pos, annot);
}

// note: returns false for non-text areas (text is fetched on demand via GetTextForPage)
bool DisplayModel::IsOverText(Point pt, bool loadText) {
    int pageNo = GetPageNoByPoint(pt);
    if (!ValidPageNo(pageNo)) {
        return false;
    }
    // only return visible elements (for cursor interaction)
    if (!Rect(Point(), viewPort.Size()).Contains(pt)) {
        return false;
    }
    // Cursor hit-testing must not extract structured text: for anthology EPUB
    // chapters fz_new_stext_page_from_page walks the whole chapter and blocks
    // the UI for seconds on every mouse move over a new page.
    if (!loadText && !engine->HasTextForPage(pageNo)) {
        return false;
    }

    PointF pos = CvtFromScreen(pt, pageNo);
    return textSelection->IsOverGlyph(pageNo, pos.x, pos.y);
}

void DisplayModel::RenderVisibleParts() {
    if (!pagesInfo) {
        return;
    }

    int firstVisiblePage = 0;
    int lastVisiblePage = 0;

    int scanFrom = VisiblePageScanFrom(this);
    int scanTo = VisiblePageScanTo(this, scanFrom);
    for (int pageNo = scanFrom; pageNo <= scanTo; ++pageNo) {
        PageInfo* pageInfo = GetPageInfo(pageNo);
        if (!pageInfo) {
            continue;
        }
        if (pageInfo->visibleRatio > 0.0) {
            ReportIf(!pagesInfo[pageNo - 1].isShown);
            if (0 == firstVisiblePage) {
                firstVisiblePage = pageNo;
            }
            lastVisiblePage = pageNo;
        }
    }
    // no page is visible if e.g. the window is resized
    // vertically until only the title bar remains visible
    if (0 == firstVisiblePage) {
        return;
    }

    // Paint the on-screen page before any neighbor. A far bookmark jump used to
    // queue the pages around it first; those held the one render lock, so the
    // page the user clicked waited. Neighbors are requested only once the
    // visible page is already cached, which is what makes a slow scroll smooth.
    bool visibleReady = true;
    for (int pageNo = lastVisiblePage; pageNo >= firstVisiblePage; pageNo--) {
        cb->RequestRendering(pageNo, true);
        if (!cb->IsRenderCached(pageNo)) {
            visibleReady = false;
        }
    }
    if (!gPredictiveRender || !visibleReady) {
        return;
    }
    // Queue at most one section opener beyond the immediate neighbours.
    // The cache consumes newest requests first, so nearby pages take priority.
    if (engine && engine->kind == kindEngineMobi) {
        int columns = ColumnsFromDisplayMode(GetDisplayMode());
        for (int i = lastVisiblePage + columns + 1; i <= lastVisiblePage + 2 * columns && i <= PageCount(); i++) {
            if (EngineMobiStartsSection(engine, i)) {
                cb->RequestRendering(i);
                break;
            }
        }
    }
    // prerender two more pages in facing and book view modes
    // if the rendering queue still has place for them
    if (!IsSingle(GetDisplayMode())) {
        if (firstVisiblePage > 2) {
            cb->RequestRendering(firstVisiblePage - 2);
        }
        if (lastVisiblePage + 1 < PageCount()) {
            cb->RequestRendering(lastVisiblePage + 2);
        }
    }
    if (firstVisiblePage > 1) {
        cb->RequestRendering(firstVisiblePage - 1);
    }
    if (lastVisiblePage < PageCount()) {
        cb->RequestRendering(lastVisiblePage + 1);
    }
}

// pos is current for this page (incremental reflow lays out lazily past reflowLayoutValidUpto)
static bool PageIsLaidOut(DisplayModel* dm, int pageNo) {
    PageInfo* pi = dm->GetPageInfo(pageNo);
    if (!pi || pi->pos.dy <= 0) {
        return false;
    }
    return !(IsReflowContinuousSingleColumn(dm) && dm->reflowLayoutValidUpto > 0 && pageNo > dm->reflowLayoutValidUpto);
}

void DisplayModel::SetViewPortSize(Size newViewPortSize) {
    ScrollState ss;
    Point savedCanvasOrigin = viewPort.TL();
    // Fit Width / Fit Page change zoom with the viewport. Margins and page gaps
    // don't scale, so keep the top edge relative to its page, not the canvas.
    int topPage = kInvalidPageNo;
    float topFrac = 0;
    if (pagesInfo && IsContinuous(displayMode)) {
        int first = FirstVisiblePageNo();
        if (ValidPageNo(first) && PageIsLaidOut(this, first)) {
            Rect pos = GetPageInfo(first)->pos;
            topPage = first;
            topFrac = (float)(viewPort.y - pos.y) / (float)pos.dy;
        }
    }

    bool isDocReady = pagesInfo && ValidPageNo(startPage) && zoomReal > 0;
    if (isDocReady) {
        ss = GetScrollState();
        if (EngineIsProgressiveEbookLoading(engine) && startPage == 1 && !hasPendingRestoreScroll &&
            ss.page > pagesInfoCount) {
            ss.page = 1;
            ss.x = -1;
            ss.y = -1;
        }
    }

    totalViewPortSize = newViewPortSize;
    if (!IsValidZoom(zoomVirtual)) {
        cb->UpdateScrollbars(canvasSize);
        return;
    }
    Relayout(zoomVirtual, rotation);

    if (isDocReady) {
        // when fitting to content, let GoToPage do the necessary scrolling
        if (zoomVirtual != kZoomFitContent) {
            // Continuous EPUB: GetScrollState() often has y=-1; SetScrollState snaps to
            // page top and drops the in-page scroll offset (e.g. closing the TOC).
            if (IsContinuous(displayMode) && ss.x < 0 && ss.y < 0) {
                int y = savedCanvasOrigin.y;
                if (ValidPageNo(topPage) && PageIsLaidOut(this, topPage)) {
                    Rect pos = GetPageInfo(topPage)->pos;
                    y = pos.y + (int)(topFrac * pos.dy);
                }
                viewPort.y = limitValue(y, 0, std::max(0, canvasSize.dy - viewPort.dy));
                PageInfo* cur = GetPageInfo(ss.page >= 1 ? ss.page : CurrentPageNo());
                bool pageFits =
                    ColumnsFromDisplayMode(displayMode) == 1 && cur && cur->pos.dx > 0 && cur->pos.dx <= viewPort.dx;
                if (pageFits) {
                    // Relayout centered a page that fits; a stale origin from
                    // before TOC / FXL size change would shove it to the right.
                    viewPort.x = 0;
                } else {
                    viewPort.x = limitValue(savedCanvasOrigin.x, 0, std::max(0, canvasSize.dx - viewPort.dx));
                }
                RecalcVisibleParts();
                RenderVisibleParts();
                cb->UpdateScrollbars(canvasSize);
                int pageNo = CurrentPageNo();
                if (ValidPageNo(pageNo)) {
                    cb->PageNoChanged(this, pageNo);
                }
                RepaintDisplay();
            } else {
                SetScrollState(ss);
            }
        } else {
            GoToPage(ss.page, 0);
        }
    } else {
        RecalcVisibleParts();
        RenderVisibleParts();
        cb->UpdateScrollbars(canvasSize);
    }
}

RectF DisplayModel::GetContentBox(int pageNo) const {
    RectF cbox{};
    // we cache the contentBox
    PageInfo* pageInfo = GetPageInfo(pageNo);
    if (!pageInfo) {
        return cbox;
    }
    if (pageInfo->contentBox.IsEmpty()) {
        pageInfo->contentBox = engine->PageContentBox(pageNo);
    }
    cbox = pageInfo->contentBox;
    float zoom = pageInfo->zoomReal;
    // TODO: must be a better way
    if (zoom == 0) {
        zoom = zoomReal;
    }
    return engine->Transform(cbox, pageNo, zoom, rotation);
}

/* get the (screen) coordinates of the point where a page's actual
   content begins (relative to the page's top left corner) */
Point DisplayModel::GetContentStart(int pageNo) const {
    RectF contentBox = GetContentBox(pageNo);
    if (contentBox.IsEmpty()) {
        return Point(0, 0);
    }
    return ToPoint(contentBox.TL());
}

// TODO: what's GoToPage supposed to do for Facing at 400% zoom?
void DisplayModel::GoToPage(int pageNo, int scrollY, bool addNavPt, int scrollX) {
    if (engine && EngineIsProgressiveEbookLoading(engine)) {
        EngineMupdfTouchReadingActivity(engine);
    }
    if (!pagesInfo) {
        if (EngineIsProgressiveEbookLoading(engine) && pageNo >= 1) {
            pendingRestoreScroll = ScrollState(pageNo, scrollX >= 0 ? scrollX : -1, scrollY >= 0 ? scrollY : -1);
            hasPendingRestoreScroll = true;
        }
        return;
    }
    if (engine && pageNo > engine->PageCount()) {
        pageNo = engine->PageCount();
    }
    EnsurePagesInfoForPage(pageNo);
    if (IsReflowContinuousSingleColumn(this) && reflowLayoutValidUpto > 0 && reflowLayoutValidUpto < pageNo) {
        pendingRestoreScroll = ScrollState(pageNo, scrollX >= 0 ? scrollX : -1, scrollY >= 0 ? scrollY : -1);
        hasPendingRestoreScroll = true;
        pageNo = reflowLayoutValidUpto;
    }
    if (!engine || pageNo < 1 || pageNo > engine->PageCount()) {
        logf("DisplayModel::GoToPage: invalid pageNo: %d, nPages: %d\n", pageNo, engine ? engine->PageCount() : 0);
        if (EngineIsProgressiveEbookLoading(engine) && pageNo >= 1) {
            pendingRestoreScroll = ScrollState(pageNo, scrollX >= 0 ? scrollX : -1, scrollY >= 0 ? scrollY : -1);
            hasPendingRestoreScroll = true;
            if (ValidPageNo(1)) {
                int curPage = CurrentPageNo();
                if (!ValidPageNo(curPage) || curPage <= 1) {
                    GoToPage(1, 0, false, scrollX);
                }
            }
        }
        return;
    }

    if (addNavPt) {
        AddNavPoint();
    }

    /* in facing mode only start at odd pages (odd because page
       numbering starts with 1, so odd is really an even page) */
    bool scrollToNextPage = false;
    if (!IsSingle(GetDisplayMode())) {
        int actualPageNo = pageNo;
        pageNo = FirstPageInARowNo(pageNo, ColumnsFromDisplayMode(GetDisplayMode()), IsBookView(GetDisplayMode()));
        scrollToNextPage = pageNo == actualPageNo - 1;
    }

    if (!IsContinuous(GetDisplayMode())) {
        /* in single page mode going to another page involves recalculating
           the size of canvas */
        ChangeStartPage(pageNo);
    } else if (kZoomFitContent == zoomVirtual) {
        // make sure that CalcZoomReal uses the correct page to calculate
        // the zoom level for (visibility will be recalculated below anyway)
        for (int i = PageCount(); i > 0; i--) {
            GetPageInfo(i)->visibleRatio = (i == pageNo ? 1.0f : 0);
        }
        Relayout(zoomVirtual, rotation);
    }
    // lf("DisplayModel::GoToPage(pageNo=%d, scrollY=%d)", pageNo, scrollY);
    PageInfo* pageInfo = GetPageInfo(pageNo);

    // intentionally ignore scrollX and scrollY when fitting to content
    if (kZoomFitContent == zoomVirtual) {
        // scroll down to where the actual content starts
        Point start = GetContentStart(pageNo);
        scrollX = start.x;
        scrollY = start.y;
        if (ColumnsFromDisplayMode(GetDisplayMode()) > 1) {
            int nColumns = ColumnsFromDisplayMode(GetDisplayMode());
            bool isBook = IsBookView(GetDisplayMode());
            int nPages = PageCount();
            int lastPageNo = LastPageInARowNo(pageNo, nColumns, isBook, nPages);
            Point second = GetContentStart(lastPageNo);
            scrollY = std::min(scrollY, second.y);
        }
        viewPort.x = scrollX + pageInfo->pos.x - GetEffectiveWindowMargin().left;
    } else if (-1 != scrollX) {
        viewPort.x = scrollX;
    } else if (!IsContinuous(GetDisplayMode())) {
        // Non-continuous page changes must not keep horizontal scroll from a prior page
        // (TOC jumps with scrollX=-1 otherwise show the wrong slice of the canvas).
        int firstInRow =
            FirstPageInARowNo(pageNo, ColumnsFromDisplayMode(GetDisplayMode()), IsBookView(GetDisplayMode()));
        PageInfo* firstPi = GetPageInfo(firstInRow);
        if (kZoomFitPage == zoomVirtual || kZoomShrinkToFit == zoomVirtual) {
            viewPort.x = 0;
        } else if (firstPi) {
            // Pages are positioned with the effective (Fit-Width-flushed) left
            // margin; subtract the same value so the page's left edge is shown.
            viewPort.x = firstPi->pos.x - GetEffectiveWindowMargin().left;
        } else {
            viewPort.x = 0;
        }
    } else if (viewPort.x >= pageInfo->pos.x + pageInfo->pos.dx) {
        // make sure that at least part of the page is visible
        viewPort.x = pageInfo->pos.x;
    }
    // make sure to scroll to the correct page
    if (-1 != scrollX && scrollToNextPage) {
        viewPort.x += pageInfo->pos.dx;
    }

    /* Hack: if an image is smaller in Y axis than the draw area, then we center
       the image by setting pageInfo->currPos.y in RecalcPagesInfo. So we shouldn't
       scroll (adjust viewPort.y) there because it defeats the purpose.
       TODO: is there a better way of y-centering? */
    viewPort.y = scrollY;
    // Move the next page to the top (unless the remaining pages fit onto a single screen)
    if (IsContinuous(GetDisplayMode())) {
        viewPort.y = pageInfo->pos.y - windowMargin.top + scrollY;
    }

    viewPort.x = limitValue(viewPort.x, 0, canvasSize.dx - viewPort.dx);
    viewPort.y = limitValue(viewPort.y, 0, canvasSize.dy - viewPort.dy);

    RecalcVisibleParts();
    RenderVisibleParts();
    cb->UpdateScrollbars(canvasSize);
    cb->PageNoChanged(this, pageNo);
    RepaintDisplay();
}

void DisplayModel::SetDisplayMode(DisplayMode newDisplayMode, bool keepContinuous) {
    if (keepContinuous && IsContinuous(displayMode)) {
        switch (newDisplayMode) {
            case DisplayMode::SinglePage:
                newDisplayMode = DisplayMode::Continuous;
                break;
            case DisplayMode::Facing:
                newDisplayMode = DisplayMode::ContinuousFacing;
                break;
            case DisplayMode::BookView:
                newDisplayMode = DisplayMode::ContinuousBookView;
                break;
            default:
                // no-op
                break;
        }
    }
    if (displayMode == newDisplayMode) {
        return;
    }

    int currPageNo = CurrentPageNo();
    if (IsFacing(newDisplayMode) && IsBookView(displayMode) && currPageNo < PageCount()) {
        currPageNo++;
    }
    displayMode = newDisplayMode;
    if (IsContinuous(newDisplayMode)) {
        /* mark all pages as shown but not yet visible. The equivalent code
           for non-continuous mode is in DisplayModel::changeStartPage() called
           from DisplayModel::GoToPage() */
        for (int pageNo = 1; pageNo <= PageCount(); pageNo++) {
            pagesInfo[pageNo - 1].isShown = true;
            PageInfo* pageInfo = &(pagesInfo[pageNo - 1]);
            pageInfo->visibleRatio = 0.0;
        }
        Relayout(zoomVirtual, rotation);
    }
    GoToPage(currPageNo, 0);
}

void DisplayModel::SetInPresentation(bool inPres) {
    inPresentation = inPres;
    if (inPresentation) {
        presDisplayMode = displayMode;
        presZoomVirtual = zoomVirtual;
        // disable the window margin during presentations
        windowMargin.top = windowMargin.right = windowMargin.bottom = windowMargin.left = 0;
        SetDisplayMode(DisplayMode::SinglePage);
        SetZoomVirtual(kZoomFitPage, nullptr);
        return;
    }
    if (engine && engine->IsImageCollection()) {
        windowMargin = gGlobalPrefs->comicBookUI.windowMargin;
    } else {
        windowMargin = gGlobalPrefs->fixedPageUI.windowMargin;
    }
#ifdef DRAW_PAGE_SHADOWS
    windowMargin.top += 3;
    windowMargin.bottom += 5;
    windowMargin.right += 3;
    windowMargin.left += 1;
#endif
    SetDisplayMode(presDisplayMode);
    if (!IsValidZoom(presZoomVirtual)) {
        presZoomVirtual = zoomVirtual;
    }
    SetZoomVirtual(presZoomVirtual, nullptr);
}

/* In continuous mode just scrolls to the next page. In single page mode
   rebuilds the display model for the next page.
   Returns true if advanced to the next page or false if couldn't advance
   (e.g. because already was at the last page) */
bool DisplayModel::GoToNextPage() {
    int columns = ColumnsFromDisplayMode(GetDisplayMode());
    int currPageNo = CurrentPageNo();
    // Fully display the current page, if the previous page is still visible
    if (ValidPageNo(currPageNo - columns) && PageVisible(currPageNo - columns) &&
        GetPageInfo(currPageNo)->visibleRatio < 1.0) {
        GoToPage(currPageNo, false);
        cb->OnUserPageTurn(this);
        return true;
    }
    int firstPageInNewRow = FirstPageInARowNo(currPageNo + columns, columns, IsBookView(GetDisplayMode()));
    // Reflow reload can show the engine page count in the toolbar while only
    // the first page is laid out. Grow before treating this as the last page.
    if (firstPageInNewRow > PageCount() && engine && PageCount() < engine->PageCount()) {
        EnsurePagesInfoForPage(engine->PageCount());
        firstPageInNewRow = FirstPageInARowNo(currPageNo + columns, columns, IsBookView(GetDisplayMode()));
    }
    if (firstPageInNewRow > PageCount()) {
        /* we're on a last row or after it, can't go any further */
        return false;
    }
    GoToPage(firstPageInNewRow, false);
    cb->OnUserPageTurn(this);
    return true;
}

bool DisplayModel::GoToPrevPage(int scrollY) {
    int columns = ColumnsFromDisplayMode(GetDisplayMode());
    int currPageNo = CurrentPageNo();

    Point top;
    if ((0 == scrollY || -1 == scrollY) && zoomVirtual == kZoomFitContent) {
        currPageNo = FirstVisiblePageNo();
        top = GetContentStart(currPageNo);
    }

    PageInfo* pageInfo = GetPageInfo(currPageNo);
    if (!pageInfo) {
        return false;
    }
    if (zoomVirtual == kZoomFitContent && -pageInfo->pageOnScreen.y <= top.y) {
        scrollY = 0; // continue, even though the current page isn't fully visible
    } else if (IsContinuous(GetDisplayMode()) && scrollY >= 0 && pageInfo->pageOnScreen.y < 0) {
        // Ordinary previous-page navigation reveals the hidden top first.
        // A negative offset explicitly requests the previous page's bottom;
        // do not consume that request by navigating within the current page.
        int yBefore = viewPort.y;
        GoToPage(currPageNo, scrollY);
        if (viewPort.y != yBefore) {
            cb->OnUserPageTurn(this);
            return true;
        }
    }
    int firstPageInNewRow = FirstPageInARowNo(currPageNo - columns, columns, IsBookView(GetDisplayMode()));
    if (firstPageInNewRow < 1 || 1 == currPageNo) {
        /* we're on a first page, can't go back */
        return false;
    }

    // scroll to the bottom of the page
    if (-1 == scrollY) {
        PageInfo* prevInfo = GetPageInfo(firstPageInNewRow);
        if (IsContinuous(GetDisplayMode())) {
            // GoToPage adds scrollY to the page top. The full page height lands the
            // view on the next page again, so fit-page wheel-up never left it.
            scrollY = prevInfo->pos.dy - viewPort.dy + windowMargin.top + windowMargin.bottom;
            if (scrollY < 0) {
                scrollY = 0;
            }
        } else {
            scrollY = prevInfo->pageOnScreen.dy;
        }
    }

    GoToPage(firstPageInNewRow, scrollY);
    cb->OnUserPageTurn(this);
    return true;
}

bool DisplayModel::GoToLastPage() {
    int columns = ColumnsFromDisplayMode(GetDisplayMode());
    int currPageNo = CurrentPageNo();
    int newPageNo = PageCount();
    int firstPageInLastRow = FirstPageInARowNo(newPageNo, columns, IsBookView(GetDisplayMode()));

    if (currPageNo == firstPageInLastRow) { /* are we on the last page already ? */
        return false;
    }
    GoToPage(firstPageInLastRow, 0, true);
    return true;
}

bool DisplayModel::GoToFirstPage() {
    if (IsContinuous(GetDisplayMode())) {
        if (0 == viewPort.y) {
            return false;
        }
    } else {
        ReportIf(!PageShown(startPage));
        if (1 == startPage) {
            /* we're on a first page already */
            return false;
        }
    }
    GoToPage(1, 0, true);
    return true;
}

bool DisplayModel::HandleLink(IPageDestination* dest, ILinkHandler* lh) {
    return engine->HandleLink(dest, lh);
}

void DisplayModel::ScrollXTo(int xOff) {
    int currPageNo = CurrentPageNo();
    viewPort.x = xOff;
    RecalcVisibleParts();
    cb->UpdateScrollbars(canvasSize);

    if (CurrentPageNo() != currPageNo) {
        cb->PageNoChanged(this, CurrentPageNo());
    }
    RepaintDisplay();
}

void DisplayModel::ScrollXBy(int dx) {
    int newOffX = limitValue(viewPort.x + dx, 0, canvasSize.dx - viewPort.dx);
    if (newOffX != viewPort.x) {
        ScrollXTo(newOffX);
    }
}

void DisplayModel::ScrollYTo(int yOff) {
    if (engine && pagesInfo && pagesInfoCount > engine->PageCount()) {
        SyncPageCountWithEngine(false);
    }
    int currPageNo = CurrentPageNo();
    viewPort.y = yOff;
    RecalcVisibleParts();
    RenderVisibleParts();

    int newPageNo = CurrentPageNo();
    if (newPageNo != currPageNo) {
        cb->PageNoChanged(this, newPageNo);
    }
    RepaintDisplay();
}

/* Scroll the doc in y-axis by 'dy'. If 'changePage' is TRUE, automatically
   switch to prev/next page in non-continuous mode if we scroll past the edges
   of current page */
void DisplayModel::ScrollYBy(int dy, bool changePage) {
    PageInfo* pageInfo;
    int currYOff = viewPort.y;
    int newPageNo;
    int currPageNo;

    ReportIf(0 == dy);
    if (0 == dy) {
        return;
    }

    int newYOff = currYOff;

    if (!IsContinuous(GetDisplayMode()) && changePage) {
        if ((dy < 0) && (0 == currYOff)) {
            if (startPage > 1) {
                newPageNo = startPage - 1;
                ReportIf(!ValidPageNo(newPageNo));
                pageInfo = GetPageInfo(newPageNo);
                newYOff = pageInfo->pos.dy - viewPort.dy;
                if (newYOff < 0) {
                    newYOff = 0; /* TODO: center instead? */
                }
                GoToPrevPage(newYOff);
                return;
            }
        }

        /* see if we have to change page when scrolling forward */
        if ((dy > 0) && (startPage < PageCount())) {
            if (viewPort.y + viewPort.dy >= canvasSize.dy) {
                GoToNextPage();
                return;
            }
        }
    }

    newYOff += dy;
    newYOff = limitValue(newYOff, 0, canvasSize.dy - viewPort.dy);
    if (newYOff == currYOff) {
        // Continuous reflow: the canvas may still be only the first laid-out
        // page. Extend it so scrolling can reach pages the engine already counted.
        bool moreEnginePages = engine && pagesInfo && pagesInfoCount < engine->PageCount();
        bool layoutBehind = pagesInfo && reflowLayoutValidUpto > 0 && reflowLayoutValidUpto < pagesInfoCount;
        if (dy > 0 && engine && (moreEnginePages || layoutBehind)) {
            EnsurePagesInfoForPage(engine->PageCount());
            newYOff = limitValue(currYOff + dy, 0, canvasSize.dy - viewPort.dy);
        }
        if (newYOff == currYOff) {
            return;
        }
    }

    currPageNo = CurrentPageNo();
    viewPort.y = newYOff;
    RecalcVisibleParts();
    RenderVisibleParts();
    cb->UpdateScrollbars(canvasSize);
    newPageNo = CurrentPageNo();
    if (newPageNo != currPageNo) {
        cb->PageNoChanged(this, newPageNo);
    }
    RepaintDisplay();
}

int DisplayModel::yOffset() {
    return viewPort.y;
}

void DisplayModel::SetZoomVirtual(float zoomLevel, Point* fixPt) {
    if (zoomLevel > 0) {
        zoomLevel = limitValue(zoomLevel, kZoomMin, kZoomMax);
    }
    if (!IsValidZoom(zoomLevel)) {
        return;
    }

    bool scrollToFitPage = kZoomFitPage == zoomLevel || kZoomFitContent == zoomLevel || kZoomShrinkToFit == zoomLevel;
    if (zoomVirtual == zoomLevel && (fixPt || !scrollToFitPage)) {
        return;
    }

    ScrollState ss = GetScrollState();

    if (scrollToFitPage) {
        ss.page = CurrentPageNo();
        // SetScrollState's first call to GoToPage will already scroll to fit
        ss.x = ss.y = -1;
    }

    // Zoom with an explicit anchor, or continuous zoom, keeps a point on a page
    // under the same screen point.
    // Anchor on the page, not on canvas coordinates: margins and page gaps don't
    // scale, so scaling viewPort.y drifts by (pages above) * gap * (scale - 1) and
    // lands deep in the document. Without a cursor, the current page's top stays
    // put when it is on screen (switching from single page shows the page from its
    // top, not its middle); otherwise the viewport center is the anchor.
    bool preserveAnchor = (fixPt || IsContinuous(displayMode)) && !scrollToFitPage;
    int anchorPage = kInvalidPageNo;
    float anchorFracX = 0.5f;
    float anchorFracY = 0;
    int anchorX = fixPt ? fixPt->x : viewPort.dx / 2;
    int anchorY = fixPt ? fixPt->y : viewPort.dy / 2;
    if (preserveAnchor) {
        if (!fixPt) {
            int cur = CurrentPageNo();
            PageInfo* pi = GetPageInfo(cur);
            int top = pi ? pi->pos.y - viewPort.y : -1;
            if (pi && pi->pos.dy > 0 && top >= 0 && top < viewPort.dy) {
                anchorPage = cur;
                anchorY = top;
                anchorFracY = 0;
            }
        }
        if (!ValidPageNo(anchorPage)) {
            anchorPage = GetPageNoByPoint(Point(anchorX, anchorY));
            if (!ValidPageNo(anchorPage)) {
                anchorPage = CurrentPageNo();
            }
            PageInfo* pi = GetPageInfo(anchorPage);
            if (pi && pi->pos.dy > 0) {
                anchorFracY = (float)(viewPort.y + anchorY - pi->pos.y) / (float)pi->pos.dy;
            }
        }
        PageInfo* pi = GetPageInfo(anchorPage);
        if (pi && pi->pos.dx > 0) {
            anchorFracX = (float)(viewPort.x + anchorX - pi->pos.x) / (float)pi->pos.dx;
        }
    }

    Relayout(zoomLevel, rotation);

    PageInfo* anchorPi = preserveAnchor ? GetPageInfo(anchorPage) : nullptr;
    bool anchorLaidOut = anchorPi && PageIsLaidOut(this, anchorPage);
    if (preserveAnchor && anchorPi && !anchorLaidOut) {
        // page not laid out at the new zoom yet (incremental reflow): GoToPage defers,
        // so estimate the in-page offset from the page size at the new zoom
        int estDy = (int)(PageSizeAfterRotation(anchorPage).dy * GetZoomReal(anchorPage));
        int scrollY = (int)(anchorFracY * estDy) - anchorY + windowMargin.top;
        GoToPage(anchorPage, scrollY, false, -1);
    } else if (preserveAnchor) {
        if (anchorPi) {
            Rect pos = anchorPi->pos;
            viewPort.x = pos.x + (int)(anchorFracX * pos.dx) - anchorX;
            viewPort.y = pos.y + (int)(anchorFracY * pos.dy) - anchorY;
        }
        viewPort.x = limitValue(viewPort.x, 0, std::max(0, canvasSize.dx - viewPort.dx));
        viewPort.y = limitValue(viewPort.y, 0, std::max(0, canvasSize.dy - viewPort.dy));
        RecalcVisibleParts();
        RenderVisibleParts();
        cb->UpdateScrollbars(canvasSize);
        int pageNo = CurrentPageNo();
        if (ValidPageNo(pageNo)) {
            cb->PageNoChanged(this, pageNo);
        }
        RepaintDisplay();
    } else {
        SetScrollState(ss);
    }

    cb->ZoomChanged(this, zoomLevel);
}

float DisplayModel::GetZoomVirtual(bool absolute) const {
    if (absolute) {
        // revert the dpiFactor premultiplication for converting zoomReal back to zoomVirtual
        return zoomReal * 100 / dpiFactor;
    }
    return zoomVirtual;
}

bool MaybeGetNextZoomByIncrement(float* currZoomInOut, float towardsLevel) {
    auto zoomIncrPerc = gGlobalPrefs->zoomIncrement;
    if (zoomIncrPerc <= 0) {
        return false;
    }
    float factor = (zoomIncrPerc / 100) + 1;
    float currZoom = *currZoomInOut;
    float newZoom = currZoom;
    if (currZoom < towardsLevel) {
        newZoom = std::min(currZoom * factor, towardsLevel);
    } else if (currZoom > towardsLevel) {
        newZoom = std::max(currZoom / factor, towardsLevel);
    }
    *currZoomInOut = newZoom;
    return true;
}

// differences to Adobe Reader: starts at 8.33 (instead of 1 and 6.25)
// and has four additional intermediary zoom levels ("added")
// clang-format off
static float defaultZoomLevels[] = {
    8.33f, 12.5f, 18 /* added */, 25, 33.33f, 50, 66.67f, 75,
    100, 125, 150, 200, 300, 400, 600, 800, 1000 /* added */,
    1200, 1600, 2000 /* added */, 2400, 3200, 4800 /* added */, 6400
};
// clang-format on

float* GetDefaultZoomLevels(int* nZoomLevelsOut) {
    float* zoomLevels = defaultZoomLevels;
    int nZoomLevels = dimofi(defaultZoomLevels);

    int nCustomZooms = gGlobalPrefs->zoomLevels->Size();
    if (nCustomZooms > 0) {
        // ReportIf((defaultZooms->at(0) < kZoomMin || defaultZooms->Last() > kZoomMax));
        // ReportIf(defaultZooms->at(0) > defaultZooms->Last());
        zoomLevels = gGlobalPrefs->zoomLevels->LendData();
        nZoomLevels = nCustomZooms;
    }
    *nZoomLevelsOut = nZoomLevels;
    return zoomLevels;
}

float DisplayModel::GetNextZoomStep(float towardsLevel) const {
    float currZoom = GetZoomVirtual(true);
    if (currZoom == towardsLevel) {
        return towardsLevel;
    }

    if (MaybeGetNextZoomByIncrement(&currZoom, towardsLevel)) {
        return currZoom;
    }

    // ReportIf(defaultZooms[0] != kZoomMin || defaultZooms[dimof(defaultZooms)-1] != kZoomMax);

    int nZoomLevels;
    float* zoomLevels = GetDefaultZoomLevels(&nZoomLevels);

    float pageZoom = (float)HUGE_VAL, widthZoom = (float)HUGE_VAL;
    int nPages = PageCount();
    for (int pageNo = 1; pageNo <= nPages; pageNo++) {
        if (PageShown(pageNo)) {
            float pagePageZoom = ZoomRealFromVirtualForPage(kZoomFitPage, pageNo);
            pageZoom = std::min(pageZoom, pagePageZoom);
            float pageWidthZoom = ZoomRealFromVirtualForPage(kZoomFitWidth, pageNo);
            widthZoom = std::min(widthZoom, pageWidthZoom);
        }
    }
    ReportIf(pageZoom == (float)HUGE_VAL || widthZoom == (float)HUGE_VAL);
    ReportIf(pageZoom > widthZoom);
    pageZoom *= 100 / dpiFactor;
    widthZoom *= 100 / dpiFactor;

    const float FUZZ = 0.01f;
    float newZoom = towardsLevel;
    // Only insert fit-page / fit-width stops while in a fit mode. At an explicit
    // percentage (e.g. 100%) those stops can sit between the current and next
    // preset level and hijack zoom-in/out (notably on CHM / ebook fixed-page UI).
    bool allowFitZoomStops = zoomVirtual <= 0;
    if (currZoom + FUZZ < towardsLevel) {
        for (int i = 0; i < nZoomLevels; i++) {
            float zoom = zoomLevels[i];
            if (zoom - FUZZ > currZoom) {
                newZoom = zoom;
                break;
            }
        }
        if (allowFitZoomStops) {
            if (currZoom + FUZZ < pageZoom && pageZoom < newZoom - FUZZ) {
                newZoom = kZoomFitPage;
            } else if (currZoom + FUZZ < widthZoom && widthZoom < newZoom - FUZZ) {
                newZoom = kZoomFitWidth;
            }
        }
    } else if (currZoom - FUZZ > towardsLevel) {
        for (int i = nZoomLevels - 1; i >= 0; i--) {
            float zoom = zoomLevels[i];
            if (zoom + FUZZ < currZoom) {
                newZoom = zoom;
                break;
            }
        }
        if (allowFitZoomStops) {
            // skip Fit Width if it results in the same value as Fit Page (same as when zooming in)
            if (newZoom + FUZZ < widthZoom && widthZoom < currZoom - FUZZ && widthZoom != pageZoom) {
                newZoom = kZoomFitWidth;
            } else if (newZoom + FUZZ < pageZoom && pageZoom < currZoom - FUZZ) {
                newZoom = kZoomFitPage;
            }
        }
    }

    // logf("currZoom: %.2f, towardsLevel: %.2f, newZoom: %.2f\n", currZoom, towardsLevel, newZoom);
    return newZoom;
}

void DisplayModel::RotateBy(int newRotation) {
    newRotation = NormalizeRotation(newRotation);
    ReportIf(0 == newRotation);
    if (0 == newRotation) {
        return;
    }
    newRotation = NormalizeRotation(newRotation + rotation);

    int currPageNo = CurrentPageNo();
    Relayout(zoomVirtual, newRotation);
    GoToPage(currPageNo, 0);
}

/* Given <region> (in user coordinates ) on page <pageNo>, copies text in that region
 * into a newly allocated buffer (which the caller needs to free()). */
char* DisplayModel::GetTextInRegion(int pageNo, RectF region, bool mergeLines) const {
    Rect* coords;
    const WCHAR* pageText = engine->GetTextForPage(pageNo, nullptr, &coords);
    if (str::IsEmpty(pageText)) {
        return nullptr;
    }

    WStrBuilder result;
    Rect regionI = region.Round();
    int nKeep = 0;
    int nBreak = 0;

    // File-backed text, whether OCR-generated or native, merges soft-wrapped
    // layout lines back into paragraphs. Cached OCR pages already carry their
    // paragraph structure in the '\n' markers.
    bool mergeLayoutLines = mergeLines && engine->kind == kindEngineMupdf && !engine->HasCachedOcrText(pageNo);
    if (mergeLayoutLines && EngineMupdfUsesEpubLayout(engine) &&
        AppendEpubParagraphText(result, pageText, coords, (int)str::Len(pageText), L"\r\n", &regionI)) {
        return ToUtf8(result.Get());
    }
    bool verticalLayout = mergeLayoutLines && PageHasVerticalGlyphLayout(engine, pageNo);
    if (mergeLayoutLines && !verticalLayout) {
        StrVec rawLines;
        Vec<Rect> lineBoxes;
        WStrBuilder lineText;
        Rect lineBox;
        bool lineOpen = false;
        bool pendingSpace = false;
        auto flushLine = [&]() {
            if (lineOpen && lineText.size() > 0) {
                rawLines.Append(ToUtf8Temp(lineText.Get()));
                lineBoxes.Append(lineBox);
            }
            lineText.Reset();
            lineOpen = false;
            pendingSpace = false;
        };
        int idx = 0;
        for (const WCHAR* src = pageText; *src; src++, idx++) {
            if (*src != '\n') {
                if (*src == L' ' || *src == L'\t') {
                    if (lineOpen) pendingSpace = true;
                    continue;
                }
                Rect rect = coords[idx];
                Rect isect = regionI.Intersect(rect);
                if (!isect.IsEmpty() && 1.0 * isect.dx * isect.dy / (rect.dx * rect.dy) >= 0.3) {
                    if (pendingSpace) lineText.AppendChar(L' ');
                    pendingSpace = false;
                    lineText.AppendChar(*src);
                    if (lineOpen) {
                        lineBox = lineBox.Union(rect);
                    } else {
                        lineBox = rect;
                        lineOpen = true;
                    }
                } else {
                    pendingSpace = false;
                }
            } else {
                flushLine();
            }
        }
        flushLine();

        int n = std::min(rawLines.Size(), lineBoxes.Size());
        if (n > 0) {
            Vec<OcrMergeLine> mls;
            for (int i = 0; i < n; i++) {
                OcrMergeLine ml;
                ml.text = rawLines.At(i);
                ml.bbox = lineBoxes.At(i);
                mls.Append(ml);
            }
            StrVec merged;
            OcrMergeLayoutLines(merged, mls, false);
            for (int i = 0; i < merged.Size(); i++) {
                if (result.size() > 0) {
                    result.Append(L"\r\n", 2);
                }
                TempStr u8s = merged.At(i);
                WCHAR* ws = ToWStrTemp(u8s);
                result.Append(ws);
            }
            return ToUtf8(result.Get());
        }
        // nothing survived the merge (e.g. empty region): fall through
        return nullptr;
    }

    if (verticalLayout) {
        // vertical page: band glyphs into columns (right to left, top to
        // bottom) and merge the columns into paragraphs
        Vec<OcrMergeGlyph> mgs;
        int idx = 0;
        for (const WCHAR* src = pageText; *src; src++, idx++) {
            if (*src == '\n') {
                continue;
            }
            Rect rect = coords[idx];
            Rect isect = regionI.Intersect(rect);
            if (isect.IsEmpty() || 1.0 * isect.dx * isect.dy / (rect.dx * rect.dy) < 0.3) {
                continue;
            }
            OcrMergeGlyph mg;
            mg.ch = *src;
            mg.bbox = engine->Transform(ToRectF(rect), pageNo, 1.0, 0);
            mgs.Append(mg);
        }
        StrVec merged;
        OcrMergeVerticalGlyphs(merged, mgs);
        for (int i = 0; i < merged.Size(); i++) {
            if (result.size() > 0) {
                result.Append(L"\r\n", 2);
            }
            TempStr u8s = merged.At(i);
            WCHAR* ws = ToWStrTemp(u8s);
            result.Append(ws);
        }
        if (result.size() > 0) {
            return ToUtf8(result.Get());
        }
        // nothing survived the merge (e.g. empty region): fall through
        return nullptr;
    }

    for (const WCHAR* src = pageText; *src; src++) {
        if (*src != '\n') {
            Rect rect = coords[src - pageText];
            Rect isect = regionI.Intersect(rect);
            if (!isect.IsEmpty() && 1.0 * isect.dx * isect.dy / (rect.dx * rect.dy) >= 0.3) {
                result.AppendChar(*src);
                nKeep++;
            }
        } else if (result.size() > 0 && result.Last() != '\n') {
            result.Append(L"\r\n", 2);
            nBreak++;
        }
    }

    WCHAR* ws = result.Get();
    return ToUtf8(ws);
}

// returns true if it was necessary to scroll the display (horizontally or vertically)
bool DisplayModel::ShowResultRectToScreen(TextSel* res) {
    if (!res->len) {
        return false;
    }

    Rect extremes;
    for (int i = 0; i < res->len; i++) {
        Rect rc = CvtToScreen(res->pages[i], ToRectF(res->rects[i]));
        extremes = extremes.Union(rc);
    }
    return ScrollScreenToRect(res->pages[0], extremes);
}

bool DisplayModel::ScrollScreenToRect(int pageNo, Rect extremes) {
    // don't scroll if the whole result is already visible
    if (Rect(Point(), viewPort.Size()).Intersect(extremes) == extremes) {
        return false;
    }

    PageInfo* pageInfo = GetPageInfo(pageNo);
    int sx = 0, sy = 0;

    // vertically, we try to position the search result between 40%
    // (scrolling up) and 60% (scrolling down) of the screen, so that
    // the search direction remains obvious and we still display some
    // context before and after the found text
    if (extremes.y < viewPort.dy * 2 / 5) {
        sy = extremes.y - viewPort.dy * 2 / 5;
    } else if (extremes.y + extremes.dy > viewPort.dy * 3 / 5) {
        sy = std::min(extremes.y + extremes.dy - viewPort.dy * 3 / 5,
                      extremes.y + extremes.dy / 2 - viewPort.dy * 2 / 5);
    }

    // horizontally, we try to position the search result at the
    // center of the screen, but don't scroll further than page
    // boundaries, so that as much context as possible remains visible
    if (extremes.x < 0) {
        sx = std::max(extremes.x + extremes.dx / 2 - viewPort.dx / 2, pageInfo->pageOnScreen.x);
    } else if (extremes.x + extremes.dx >= viewPort.dx) {
        sx = std::min(extremes.x + extremes.dx / 2 - viewPort.dx / 2,
                      pageInfo->pageOnScreen.x + pageInfo->pageOnScreen.dx - viewPort.dx);
    }

    if (sx != 0) {
        ScrollXBy(sx);
    }
    if (sy != 0) {
        ScrollYBy(sy, false);
    }

    return sx != 0 || sy != 0;
}

ScrollState DisplayModel::GetScrollState() {
    ScrollState state(FirstVisiblePageNo(), -1, -1);
    if (!ValidPageNo(state.page)) {
        state.page = CurrentPageNo();
    }
    if (!ValidPageNo(state.page)) {
        // No visible page yet (progressive ebook load, empty viewport, etc.)
        if (ValidPageNo(1)) {
            state.page = 1;
        }
        return state;
    }

    PageInfo* pageInfo = GetPageInfo(state.page);
    // Shortcut: don't calculate precise positions, if the
    // page wasn't scrolled right/down at all
    if (!pageInfo || (pageInfo->pageOnScreen.x > 0 && pageInfo->pageOnScreen.y > 0)) {
        return state;
    }

    if (pageInfo->zoomReal <= 0) {
        return state;
    }

    Rect screen(Point(), viewPort.Size());
    Rect pageVis = pageInfo->pageOnScreen.Intersect(screen);
    int pageAtPt = GetPageNextToPoint(pageVis.TL());
    if (ValidPageNo(pageAtPt)) {
        state.page = pageAtPt;
    }
    PointF ptD = CvtFromScreen(pageVis.TL(), state.page);
    // Remember to show the margin, if it's currently visible
    if (pageInfo->pageOnScreen.x <= 0) {
        state.x = ptD.x;
    }
    if (pageInfo->pageOnScreen.y <= 0) {
        state.y = ptD.y;
    }
    return state;
}

void DisplayModel::SetScrollState(const ScrollState& state) {
    logf("SESSIONTRACE SetScrollState request page=%d scroll=%.1f,%.1f actualPage=%d valid=%d validUpto=%d\n",
         state.page, state.x, state.y, CurrentPageNo(), ValidPageNo(state.page), reflowLayoutValidUpto);
    if (!ValidPageNo(state.page)) {
        if (EngineIsProgressiveEbookLoading(engine) && state.page >= 1) {
            pendingRestoreScroll = state;
            hasPendingRestoreScroll = true;
            logf("SESSIONTRACE SetScrollState pending-invalid targetPage=%d\n", state.page);
            if (ValidPageNo(1)) {
                int curPage = CurrentPageNo();
                if (!ValidPageNo(curPage) || curPage <= 1) {
                    GoToPage(1, false);
                }
            }
            return;
        }
        return;
    }
    if (pagesInfo && IsReflowContinuousSingleColumn(this) && reflowLayoutValidUpto > 0 &&
        state.page > reflowLayoutValidUpto + kLayoutSyncBatch) {
        pendingRestoreScroll = state;
        hasPendingRestoreScroll = true;
        logf("SESSIONTRACE SetScrollState pending-layout targetPage=%d validUpto=%d\n", state.page,
             reflowLayoutValidUpto);
        SyncReflowLayoutUpto(this, reflowLayoutValidUpto + kLayoutSyncBatch);
        RecalcVisibleParts();
        RenderVisibleParts();
        if (cb) {
            cb->UpdateScrollbars(canvasSize);
        }
        if (reflowLayoutValidUpto < state.page) {
            ScheduleLayoutSyncChain(this);
        }
        return;
    }
    hasPendingRestoreScroll = false;
    ScrollState use = state;
    if (dropNextRestoredScrollX && use.x >= 0) {
        dropNextRestoredScrollX = false;
        use.x = -1;
    }
    // must have both GoToPage() calls
    GoToPage(use.page, false);
    logf("SESSIONTRACE SetScrollState navigated targetPage=%d actualPage=%d\n", use.page, CurrentPageNo());
    // Bail out, if the page wasn't scrolled
    if (use.x < 0 && use.y < 0) {
        return;
    }

    PointF newPtD(std::max(use.x, (double)0), std::max(use.y, (double)0));
    Point newPt = CvtToScreen(use.page, newPtD);

    // Also show the margins, if this has been requested
    if (use.x < 0) {
        newPt.x = -1;
    } else {
        newPt.x += viewPort.x;
    }
    if (use.y < 0) {
        newPt.y = 0;
    }
    GoToPage(use.page, newPt.y, false, newPt.x);
}

// don't remember more than "enough" history entries (same number as Firefox uses)
#define MAX_NAV_HISTORY_LEN 50

/* Records the current scroll state for later navigating back to. */
void DisplayModel::AddNavPoint() {
    ScrollState ss = GetScrollState();
    // remove the current and all Forward history entries
    if (navHistoryIdx < navHistory.size()) {
        navHistory.RemoveAt(navHistoryIdx, navHistory.size() - navHistoryIdx);
    }
    // don't add another entry for the exact same position
    if (navHistoryIdx > 0 && ss == navHistory.at(navHistoryIdx - 1)) {
        return;
    }
    // make sure that the history doesn't grow overly large
    if (navHistoryIdx >= MAX_NAV_HISTORY_LEN) {
        ReportIf(navHistoryIdx > MAX_NAV_HISTORY_LEN);
        navHistory.RemoveAt(0, navHistoryIdx - MAX_NAV_HISTORY_LEN + 1);
        navHistoryIdx = MAX_NAV_HISTORY_LEN - 1;
    }
    // add a new Back history entry
    navHistory.Append(ss);
    navHistoryIdx++;
}

bool DisplayModel::CanNavigate(int dir) const {
    ReportIf(navHistoryIdx > navHistory.size());
    if (dir < 0) {
        return navHistoryIdx >= (size_t)-dir;
    }
    return navHistoryIdx + dir < navHistory.size();
}

/* Navigates |dir| steps forward or backwards. */
void DisplayModel::Navigate(int dir) {
    if (!CanNavigate(dir)) {
        return;
    }
    // update the current history entry
    ScrollState ss = GetScrollState();
    if (navHistoryIdx < navHistory.size()) {
        navHistory.at(navHistoryIdx) = ss;
    } else {
        navHistory.Append(ss);
    }
    navHistoryIdx += dir;
    SetScrollState(navHistory.at(navHistoryIdx));
}

void DisplayModel::CopyNavHistory(DisplayModel& orig) {
    navHistory = orig.navHistory;
    navHistoryIdx = orig.navHistoryIdx;
    // remove navigation history entries for all no longer valid pages
    for (size_t i = navHistory.size(); i > 0; i--) {
        if (!ValidPageNo(navHistory.at(i - 1).page)) {
            navHistory.RemoveAt(i - 1);
            if (i - 1 < navHistoryIdx) {
                navHistoryIdx--;
            }
        }
    }
}

bool DisplayModel::ShouldCacheRendering(int) const {
    // recommend caching for all documents
    return true;
}

#if 0
void DisplayModel::ScrollToLink(IPageDestination* dest) {
    ReportIf(!dest || dest->GetPageNo() <= 0);
    if (!dest) {
        return;
    }
    int pageNo = dest->GetPageNo();
    RectF rect = dest->GetRect();
    float zoom = dest->GetZoom();
    ScrollTo(pageNo, rect, zoom);
}
#endif

void DisplayModel::ScrollTo(int pageNo, RectF rect, float zoom) {
    if (engine && pageNo > engine->PageCount()) {
        pageNo = engine->PageCount();
    }
    EnsurePagesInfoForPage(pageNo);
    if (!engine || pageNo < 1 || pageNo > engine->PageCount()) {
        return;
    }
    PageInfo* pageInfo = GetPageInfo(pageNo);
    if (!pageInfo) {
        return;
    }
    Point scroll(-1, 0);
    // use per-page zoom which may differ from global zoomReal
    // when pages have varying sizes in fit-width/fit-page mode
    float pageZoom = getZoomSafe(this, pageNo, pageInfo);

    if (rect.IsEmpty() || (rect.dx == DEST_USE_DEFAULT && rect.dy == DEST_USE_DEFAULT)) {
        // PDF: /XYZ top left zoom
        // scroll to rect.TL()
        if (zoom) {
            SetZoomVirtual(100 * zoom, nullptr);
            CalcZoomReal(zoomVirtual);
            pageInfo = GetPageInfo(pageNo);
            if (pageInfo) {
                pageZoom = getZoomSafe(this, pageNo, pageInfo);
            }
        }
        PointF scrollD = engine->Transform(rect.TL(), pageNo, pageZoom, rotation);
        scroll = ToPoint(scrollD);

        // default values for the coordinates mean: keep the current position
        if (DEST_USE_DEFAULT == rect.x) {
            scroll.x = -1;
        }
        if (DEST_USE_DEFAULT == rect.y) {
            PageInfo* currPageInfo = GetPageInfo(CurrentPageNo());
            scroll.y = -(currPageInfo->pageOnScreen.y - windowMargin.top);
        }
    } else if (rect.dx != DEST_USE_DEFAULT && rect.dy != DEST_USE_DEFAULT) {
        // PDF: /FitR left bottom right top
        RectF rectD = engine->Transform(rect, pageNo, pageZoom, rotation);
        scroll = ToPoint(rectD.TL());
    } else if (rect.y != DEST_USE_DEFAULT) {
        // PDF: /FitH top  or  /FitBH top
        PointF scrollD = engine->Transform(rect.TL(), pageNo, pageZoom, rotation);
        scroll.y = (int)scrollD.y;
    }
    // else if (Fit || FitV) zoom = kZoomFitPage
    // else if (FitB || FitBV) zoom = kZoomFitContent
    /* // ignore author-set zoom settings (at least as long as there's no way to overrule them)
    if (zoom != kInvalidZoom) {
        // TODO: adjust the zoom level before calculating the scrolling coordinates
        SetZoomVirtual(zoom);
        UpdateToolbarState(owner);
    }
    // */
    // TODO: prevent scroll.y from getting too large?
    if (scroll.y < 0) {
        scroll.y = 0; // Adobe Reader never shows the previous page
    }
    GoToPage(pageNo, scroll.y, true, scroll.x);
}

void DisplayModel::RefreshPageStructure(int pageNo) {
    free(pagesInfo);
    pagesInfo = nullptr;
    startPage = limitValue(pageNo, 1, engine->PageCount());
    BuildPagesInfo();
    navHistory.Reset();
    navHistoryIdx = 0;
    delete textSelection;
    delete textSearch;
    textSelection = new TextSelection(engine);
    textSearch = new TextSearch(engine);
    Relayout(zoomVirtual, rotation);
    GoToPage(startPage, false);
    if (cb) cb->UpdateScrollbars(canvasSize);
    RepaintDisplay();
}
