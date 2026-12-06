/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/WinDynCalls.h"
#include "utils/FileUtil.h"
#include "utils/ThreadUtil.h"
#include "utils/UITask.h"
#include "utils/WinUtil.h"

#include "wingui/UIModels.h"
#include "Settings.h"
#include "DisplayMode.h"
#include "DocController.h"
#include "EngineBase.h"
#include "DisplayModel.h"
#include "FileHistory.h"
#include "GlobalPrefs.h"
#include "MainWindow.h"
#include "Notifications.h"
#include "SumatraPDF.h"
#include "Translations.h"
#include "WindowTab.h"
#include "Tabs.h"
#include "Commands.h"
#include "EbookAnnotations.h"
#include "FindBar.h"
#include "WindowCompare.h"

#include "utils/Log.h"

// Opening the target in a new window, then closing the old tab only after that
// load succeeds, keeps the original tab when the load fails. MaybeMigrateTab
// removes the tab before LoadDocument finishes, so a failed load would drop it.

constexpr UINT kWindowCompareMenuBase = 45000;

static bool gQuiet = false;
static char* gLastMessage = nullptr;
static bool gResultReady = false;
static bool gResultOk = false;

struct MonitorSlot {
    HMONITOR monitor = nullptr;
    Rect work;
};

struct MonitorList {
    MonitorSlot items[16];
    int count = 0;
};

enum class WindowCompareMenuAction {
    Layout = 0,
    ToggleSync = 1,
    OpenFile = 2,
    EmptyWindow = 3,
};

struct MenuChoice {
    WindowCompareMenuAction action = WindowCompareMenuAction::Layout;
    WindowCompareLayout layout = WindowCompareLayout::SideBySide;
    int monitorIndex = -1;
    bool sameDocument = false;
    HWND targetFrame = nullptr;
    int targetTabIndex = -1;
    char* targetPath = nullptr;
};

// Page number plus how far down that page the viewport top sits.
struct SyncPos {
    int page = 1;
    float ratio = 0;
    bool valid = false;
};

struct SyncDest {
    int page = 1;
    float ratio = 0;
    bool follow = false;
};

struct ComparePair {
    HWND frameA = nullptr;
    HWND frameB = nullptr;
};

// A window this one created for comparison. An already-open window that was only
// placed beside it is not recorded, so closing does not take that window with it.
struct SpawnedCompare {
    HWND parent = nullptr;
    HWND child = nullptr;
};

struct SyncState {
    bool on = false;
    HWND frameA = nullptr;
    HWND frameB = nullptr;
    char* pathA = nullptr;
    char* pathB = nullptr;
    DisplayModel* modelA = nullptr;
    DisplayModel* modelB = nullptr;
    bool sameDocument = false;
    bool aligned = false;
    SyncPos anchorA;
    SyncPos anchorB;
};

struct PendingCompare {
    bool waiting = false;
    bool closeOriginal = false;
    HWND sourceFrame = nullptr;
    int sourceTabIndex = -1;
    char* sourcePath = nullptr;
    HWND targetFrame = nullptr;
    char* targetPath = nullptr;
    HWND closeFrame = nullptr;
    int closeTabIndex = -1;
    char* closePath = nullptr;
    WindowCompareLayout layout = WindowCompareLayout::SideBySide;
    int monitorIndex = -1;
};

static Vec<MenuChoice> gMenuChoices;
static PendingCompare gPending;
// Newest arrangement is last. Several side-by-side windows can stay open; sync uses the
// latest one that still includes the window where the menu was used.
static Vec<ComparePair> gPairs;
static Vec<SpawnedCompare> gSpawned;
static SyncState gSync;
static DisplayModel* gSyncDriver = nullptr;
static int gSyncApplyDepth = 0;
static bool gSyncPosted = false;

static void RememberMessage(const char* msg) {
    str::ReplaceWithCopy(&gLastMessage, msg ? msg : "");
    logf("WindowCompare: %s\n", msg ? msg : "");
}

static void TellUser(MainWindow* win, const char* msg, bool modal) {
    RememberMessage(msg);
    if (gQuiet || !msg) {
        return;
    }
    const char* text = _TRA(msg);
    if (modal) {
        MessageBoxWarning(win ? win->hwndFrame : nullptr, text, _TRA("Compare in Two Windows"));
        return;
    }
    HWND parent = nullptr;
    if (win) {
        parent = win->hwndCanvas ? win->hwndCanvas : win->hwndFrame;
    }
    if (parent) {
        ShowTemporaryNotification(parent, text, kNotif5SecsTimeOut);
    }
}

static void MarkFinished(bool ok) {
    gResultReady = true;
    gResultOk = ok;
}

static void ClearPending() {
    str::Free(gPending.sourcePath);
    str::Free(gPending.targetPath);
    str::Free(gPending.closePath);
    gPending = PendingCompare{};
}

static void ClearMenuChoices() {
    for (MenuChoice& choice : gMenuChoices) {
        str::Free(choice.targetPath);
        choice.targetPath = nullptr;
    }
    gMenuChoices.Reset();
}

static BOOL CALLBACK CollectMonitorProc(HMONITOR monitor, HDC, LPRECT, LPARAM lp) {
    auto* list = (MonitorList*)lp;
    if (list->count >= dimof(list->items)) {
        return FALSE;
    }
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) {
        return TRUE;
    }
    MonitorSlot& slot = list->items[list->count++];
    slot.monitor = monitor;
    slot.work = ToRect(info.rcWork);
    return TRUE;
}

static MonitorList CollectMonitors() {
    MonitorList list;
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitorProc, (LPARAM)&list);
    return list;
}

static int MonitorIndexOf(const MonitorList& list, HMONITOR monitor) {
    for (int i = 0; i < list.count; i++) {
        if (list.items[i].monitor == monitor) {
            return i;
        }
    }
    return -1;
}

static Rect WorkAreaForFrame(HWND hwnd) {
    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MonitorList list = CollectMonitors();
    int index = MonitorIndexOf(list, monitor);
    if (index >= 0) {
        return list.items[index].work;
    }
    RECT work{};
    SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0);
    return ToRect(work);
}

bool WindowCompareDualScreenEnabled(int monitorCount) {
    return monitorCount >= 2;
}

WindowCompareSplit SplitWorkArea(Rect work, WindowCompareLayout layout, int minDx, int minDy) {
    WindowCompareSplit out;
    if (minDx < 1 || minDy < 1) {
        return out;
    }
    if (layout == WindowCompareLayout::SideBySide) {
        if (work.dx < minDx * 2 || work.dy < minDy) {
            return out;
        }
        int leftDx = work.dx / 2;
        int rightDx = work.dx - leftDx;
        if (leftDx < minDx || rightDx < minDx) {
            return out;
        }
        out.source = Rect(work.x, work.y, leftDx, work.dy);
        out.target = Rect(work.x + leftDx, work.y, rightDx, work.dy);
        out.ok = true;
        return out;
    }
    if (layout == WindowCompareLayout::Stacked) {
        if (work.dy < minDy * 2 || work.dx < minDx) {
            return out;
        }
        int topDy = work.dy / 2;
        int bottomDy = work.dy - topDy;
        if (topDy < minDy || bottomDy < minDy) {
            return out;
        }
        out.source = Rect(work.x, work.y, work.dx, topDy);
        out.target = Rect(work.x, work.y + topDy, work.dx, bottomDy);
        out.ok = true;
    }
    return out;
}

WindowCompareSplit PlaceOnMonitorWorkAreas(Rect sourceWork, Rect targetWork, int minDx, int minDy) {
    WindowCompareSplit out;
    if (sourceWork.dx < minDx || sourceWork.dy < minDy || targetWork.dx < minDx || targetWork.dy < minDy) {
        return out;
    }
    if (sourceWork.x == targetWork.x && sourceWork.y == targetWork.y && sourceWork.dx == targetWork.dx &&
        sourceWork.dy == targetWork.dy) {
        return out;
    }
    out.source = sourceWork;
    out.target = targetWork;
    out.ok = true;
    return out;
}

WindowComparePlan PlanWindowCompare(const WindowCompareDoc& source, const WindowCompareDoc* target,
                                    bool sameDocumentNewWindow) {
    WindowComparePlan plan;
    if (!source.path || !source.path[0] || source.tabIndex < 0) {
        plan.error = "The document tab is no longer open.";
        return plan;
    }
    if (sameDocumentNewWindow) {
        plan.prepare = WindowComparePrepare::DuplicateSource;
        return plan;
    }
    if (!target || !target->path || !target->path[0] || target->tabIndex < 0) {
        plan.error = "The comparison document is no longer open.";
        return plan;
    }
    if (target->windowId == source.windowId && target->tabIndex == source.tabIndex) {
        plan.error = "Choose a different document.";
        return plan;
    }
    if (target->windowId == source.windowId) {
        if (target->unsaved) {
            plan.error = "The other document has unsaved annotations. Save them before moving it to another window.";
            return plan;
        }
        plan.prepare = WindowComparePrepare::MoveTargetOut;
        return plan;
    }
    plan.prepare = WindowComparePrepare::ReuseWindows;
    plan.activateTarget = true;
    return plan;
}

bool WindowCompareSnapshotMatches(bool exists, const char* livePath, const char* snapPath) {
    return exists && livePath && snapPath && str::EqI(livePath, snapPath);
}

struct FoundTab {
    MainWindow* win = nullptr;
    WindowTab* tab = nullptr;
    int index = -1;
    bool ok = false;
};

static FoundTab FindTab(HWND frame, int preferIndex, const char* path) {
    FoundTab found;
    if (!frame || !path || !path[0]) {
        return found;
    }
    MainWindow* win = FindMainWindowByHwnd(frame);
    if (!IsMainWindowValid(win) || win->isBeingClosed) {
        return found;
    }
    int n = win->TabCount();
    if (preferIndex >= 0 && preferIndex < n) {
        WindowTab* tab = win->GetTab(preferIndex);
        if (tab && !tab->IsAboutTab() && tab->filePath && str::EqI(tab->filePath, path)) {
            found.win = win;
            found.tab = tab;
            found.index = preferIndex;
            found.ok = true;
            return found;
        }
    }
    int matches = 0;
    WindowTab* only = nullptr;
    int onlyIndex = -1;
    for (int i = 0; i < n; i++) {
        WindowTab* tab = win->GetTab(i);
        if (!tab || tab->IsAboutTab() || !tab->filePath || !str::EqI(tab->filePath, path)) {
            continue;
        }
        matches++;
        only = tab;
        onlyIndex = i;
    }
    if (matches != 1) {
        return found;
    }
    found.win = win;
    found.tab = only;
    found.index = onlyIndex;
    found.ok = true;
    return found;
}

static bool DocumentReady(MainWindow* win, const char* path) {
    if (!IsMainWindowValid(win) || !path) {
        return false;
    }
    for (int i = 0; i < win->TabCount(); i++) {
        WindowTab* tab = win->GetTab(i);
        if (!tab || tab->IsAboutTab() || !tab->filePath || !str::EqI(tab->filePath, path)) {
            continue;
        }
        if (tab->ctrl) {
            return true;
        }
    }
    return false;
}

static bool LoadInProgress(MainWindow* win, const char* path) {
    if (!IsMainWindowValid(win) || !path) {
        return false;
    }
    for (int i = 0; i < win->TabCount(); i++) {
        WindowTab* tab = win->GetTab(i);
        if (!tab || !tab->filePath || !str::EqI(tab->filePath, path)) {
            continue;
        }
        if (tab->asyncLoadPending) {
            return true;
        }
    }
    return false;
}

static void LeaveSpecialPlacement(MainWindow* win) {
    if (!win) {
        return;
    }
    if (win->isFullScreen || win->presentation != PM_DISABLED) {
        ExitFullScreen(win);
    }
}

// DWM otherwise plays restore, then each move, as its own animation.
struct CompareTransitions {
    HWND frame = nullptr;
    bool disabled = false;
    explicit CompareTransitions(HWND hwnd) : frame(hwnd) {
        if (!hwnd || !IsWindow(hwnd) || !DynDwmSetWindowAttribute) {
            return;
        }
        BOOL disable = TRUE;
        disabled =
            SUCCEEDED(DynDwmSetWindowAttribute(frame, DWMWA_TRANSITIONS_FORCEDISABLED, &disable, sizeof(disable)));
    }
    ~CompareTransitions() {
        if (!disabled || !IsWindow(frame) || !DynDwmSetWindowAttribute) {
            return;
        }
        BOOL disable = FALSE;
        DynDwmSetWindowAttribute(frame, DWMWA_TRANSITIONS_FORCEDISABLED, &disable, sizeof(disable));
    }
};

static void PaintFrameNow(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) {
        return;
    }
    RedrawWindow(hwnd, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME | RDW_UPDATENOW);
}

static void UncloakFrame(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) {
        return;
    }
    BOOL cloak = FALSE;
    dwm::SetWindowAttribute(hwnd, DWMWA_CLOAK, &cloak, sizeof(cloak));
}

static void MoveFrame(HWND hwnd, Rect rect) {
    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
    // A cross-monitor move applies WM_DPICHANGED's suggested size in between.
    // The second call puts the frame back on the work-area rectangle.
    SetWindowPos(hwnd, nullptr, rect.x, rect.y, rect.dx, rect.dy, flags);
    SetWindowPos(hwnd, nullptr, rect.x, rect.y, rect.dx, rect.dy, flags);
}

static void ShowFrameIfHidden(MainWindow* win) {
    if (!IsMainWindowValid(win) || !win->hwndFrame || IsWindowVisible(win->hwndFrame)) {
        return;
    }
    // Same first-show path as a normal window, but stay cloaked until the theme
    // has been painted so the new frame does not flash white.
    ShowMainWindow(win, SW_NORMAL, nullptr, true);
    PaintFrameNow(win->hwndFrame);
    UncloakFrame(win->hwndFrame);
}

// Returns true when the frame was revealed while cloaked. The caller uncloaks
// after restoring the source window's foreground.
static bool PlaceFrame(MainWindow* win, Rect rect) {
    if (!IsMainWindowValid(win)) {
        return false;
    }
    HWND hwnd = win->hwndFrame;
    if (!IsWindowVisible(hwnd)) {
        // Position first, then the normal first-show sequence (custom caption,
        // relayout, synchronous paint). A bare ShowWindow presents the default
        // white frame for the whole time until the message loop paints.
        MoveFrame(hwnd, rect);
        ShowMainWindow(win, SW_NORMAL, nullptr, true);
        MoveFrame(hwnd, rect);
        PaintFrameNow(hwnd);
        return true;
    }
    if (IsZoomed(hwnd) || IsIconic(hwnd)) {
        // Store the final rectangle as the restore position first, so un-maximize
        // does not travel through the old normal size.
        WINDOWPLACEMENT wp{};
        wp.length = sizeof(wp);
        if (GetWindowPlacement(hwnd, &wp)) {
            RECT work{};
            if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0)) {
                work = {};
            }
            wp.rcNormalPosition.left = rect.x - work.left;
            wp.rcNormalPosition.top = rect.y - work.top;
            wp.rcNormalPosition.right = wp.rcNormalPosition.left + rect.dx;
            wp.rcNormalPosition.bottom = wp.rcNormalPosition.top + rect.dy;
            SetWindowPlacement(hwnd, &wp);
        }
        ShowWindow(hwnd, SW_RESTORE);
    }
    MoveFrame(hwnd, rect);
    return false;
}

static WindowCompareSplit PlanPlacement(MainWindow* source, MainWindow* target, WindowCompareLayout layout,
                                        int monitorIndex) {
    WindowCompareSplit split;
    if (!IsMainWindowValid(source) || !IsMainWindowValid(target) || source->hwndFrame == target->hwndFrame) {
        return split;
    }
    LeaveSpecialPlacement(source);
    LeaveSpecialPlacement(target);
    if (layout == WindowCompareLayout::DualScreen) {
        MonitorList monitors = CollectMonitors();
        if (!WindowCompareDualScreenEnabled(monitors.count)) {
            return split;
        }
        Rect sourceWork = WorkAreaForFrame(source->hwndFrame);
        Rect targetWork;
        if (monitorIndex == -2) {
            HMONITOR sourceMonitor = MonitorFromWindow(source->hwndFrame, MONITOR_DEFAULTTONEAREST);
            HMONITOR targetMonitor = MonitorFromWindow(target->hwndFrame, MONITOR_DEFAULTTONEAREST);
            if (sourceMonitor != targetMonitor) {
                targetWork = WorkAreaForFrame(target->hwndFrame);
            } else if (monitors.count >= 2) {
                int sourceIndex = MonitorIndexOf(monitors, sourceMonitor);
                int other = sourceIndex == 0 ? 1 : 0;
                targetWork = monitors.items[other].work;
            } else {
                return split;
            }
        } else if (monitorIndex >= 0 && monitorIndex < monitors.count) {
            targetWork = monitors.items[monitorIndex].work;
        } else {
            return split;
        }
        return PlaceOnMonitorWorkAreas(sourceWork, targetWork, kWindowCompareMinDx, kWindowCompareMinDy);
    }
    Rect work = WorkAreaForFrame(source->hwndFrame);
    return SplitWorkArea(work, layout, kWindowCompareMinDx, kWindowCompareMinDy);
}

static float SyncLinear(const SyncPos& pos) {
    float ratio = pos.ratio;
    if (ratio < 0) {
        ratio = 0;
    }
    if (ratio > 1) {
        ratio = 1;
    }
    int page = pos.page < 1 ? 1 : pos.page;
    return (float)(page - 1) + ratio;
}

static SyncDest SyncDestFromLinear(float linear, int pageCount) {
    SyncDest dest;
    if (pageCount < 1) {
        return dest;
    }
    if (linear < 0) {
        linear = 0;
    }
    // linear == pageCount is the bottom of the last page.
    if (linear >= (float)pageCount) {
        dest.page = pageCount;
        dest.ratio = 1;
        dest.follow = true;
        return dest;
    }
    dest.page = (int)linear + 1;
    dest.ratio = linear - (float)(dest.page - 1);
    if (dest.page < 1) {
        dest.page = 1;
        dest.ratio = 0;
    }
    dest.follow = true;
    return dest;
}

// Same document: absolute page and in-page ratio. Different documents: the
// change since the user-aligned anchors. Either side can be the driver.
static SyncDest PlanSyncFollow(bool sameDocument, bool aligned, const SyncPos& anchorDriver,
                               const SyncPos& anchorFollow, const SyncPos& driver, int followPages) {
    SyncDest dest;
    if (!driver.valid || followPages < 1) {
        return dest;
    }
    float linear = 0;
    if (sameDocument) {
        linear = SyncLinear(driver);
    } else if (!aligned || !anchorDriver.valid || !anchorFollow.valid) {
        return dest;
    } else {
        linear = SyncLinear(anchorFollow) + (SyncLinear(driver) - SyncLinear(anchorDriver));
    }
    return SyncDestFromLinear(linear, followPages);
}

static bool SyncPropagates(bool enabled, int applyDepth, bool modelIsBound) {
    return enabled && applyDepth == 0 && modelIsBound;
}

static void FreeSync() {
    char* pathA = gSync.pathA;
    char* pathB = gSync.pathB;
    gSync.pathA = nullptr;
    gSync.pathB = nullptr;
    gSync = SyncState{};
    gSyncDriver = nullptr;
    str::Free(pathA);
    str::Free(pathB);
}

static void UnbindSync(const char* msg, HWND skip) {
    HWND frameA = gSync.frameA;
    HWND frameB = gSync.frameB;
    bool wasOn = gSync.on;
    FreeSync();
    if (!wasOn || !msg) {
        return;
    }
    if (frameA && frameA != skip) {
        TellUser(FindMainWindowByHwnd(frameA), msg, false);
    }
    if (frameB && frameB != frameA && frameB != skip) {
        TellUser(FindMainWindowByHwnd(frameB), msg, false);
    }
}

static bool SamePair(const ComparePair& pair, HWND a, HWND b) {
    return (pair.frameA == a && pair.frameB == b) || (pair.frameA == b && pair.frameB == a);
}

static void RememberPair(MainWindow* a, MainWindow* b) {
    if (!IsMainWindowValid(a) || !IsMainWindowValid(b) || a == b) {
        return;
    }
    HWND frameA = a->hwndFrame;
    HWND frameB = b->hwndFrame;
    for (int i = gPairs.Size() - 1; i >= 0; i--) {
        if (SamePair(gPairs.At(i), frameA, frameB)) {
            gPairs.RemoveAt((size_t)i);
        }
    }
    ComparePair pair;
    pair.frameA = frameA;
    pair.frameB = frameB;
    gPairs.Append(pair);
    while (gPairs.Size() > 16) {
        gPairs.RemoveAt(0);
    }
}

static void RememberSpawned(MainWindow* parent, MainWindow* child) {
    if (!IsMainWindowValid(parent) || !IsMainWindowValid(child) || parent == child) {
        return;
    }
    HWND parentFrame = parent->hwndFrame;
    HWND childFrame = child->hwndFrame;
    for (SpawnedCompare& spawned : gSpawned) {
        if (spawned.parent == parentFrame && spawned.child == childFrame) {
            return;
        }
    }
    SpawnedCompare spawned;
    spawned.parent = parentFrame;
    spawned.child = childFrame;
    gSpawned.Append(spawned);
}

static void ForgetSpawned(HWND frame) {
    if (!frame) {
        return;
    }
    for (int i = gSpawned.Size() - 1; i >= 0; i--) {
        SpawnedCompare spawned = gSpawned.At(i);
        if (spawned.parent == frame || spawned.child == frame) {
            gSpawned.RemoveAt((size_t)i);
        }
    }
}

static void CollectSpawned(MainWindow* parent, Vec<MainWindow*>& children) {
    children.Reset();
    if (!IsMainWindowValid(parent)) {
        return;
    }
    for (SpawnedCompare& spawned : gSpawned) {
        if (spawned.parent != parent->hwndFrame) {
            continue;
        }
        MainWindow* child = FindMainWindowByHwnd(spawned.child);
        if (!IsMainWindowValid(child) || child == parent || child->isBeingClosed) {
            continue;
        }
        children.Append(child);
    }
}

static void CloseSpawnedChildren(MainWindow* parent) {
    Vec<MainWindow*> children;
    CollectSpawned(parent, children);
    for (MainWindow* child : children) {
        if (IsMainWindowValid(child) && !child->isBeingClosed) {
            CloseWindow(child, true, false);
        }
    }
}

static void ForgetPairs(HWND frame) {
    if (!frame) {
        return;
    }
    for (int i = gPairs.Size() - 1; i >= 0; i--) {
        ComparePair pair = gPairs.At(i);
        if (pair.frameA == frame || pair.frameB == frame) {
            gPairs.RemoveAt((size_t)i);
        }
    }
}

static bool ResolveSyncWindows(MainWindow* prefer, MainWindow** outA, MainWindow** outB) {
    for (int i = gPairs.Size() - 1; i >= 0; i--) {
        ComparePair pair = gPairs.At(i);
        MainWindow* a = FindMainWindowByHwnd(pair.frameA);
        MainWindow* b = FindMainWindowByHwnd(pair.frameB);
        if (!IsMainWindowValid(a) || !IsMainWindowValid(b) || a == b || a->isBeingClosed || b->isBeingClosed) {
            continue;
        }
        if (prefer && a != prefer && b != prefer) {
            continue;
        }
        *outA = a;
        *outB = b;
        return true;
    }
    return false;
}

static bool OwnsSyncModel(MainWindow* win, const char* path, DisplayModel* dm) {
    if (!IsMainWindowValid(win) || win->isBeingClosed || !path || !dm || !DisplayModelIsAlive(dm)) {
        return false;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->filePath || !str::EqI(tab->filePath, path)) {
        return false;
    }
    if (tab->AsFixed() == dm) {
        return true;
    }
    return GetPdfSplitDisplayModel(win) == dm;
}

static DisplayModel* ActivePageModel(MainWindow* win) {
    if (!IsMainWindowValid(win)) {
        return nullptr;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->filePath) {
        return nullptr;
    }
    DocController* ctrl = GetActivePdfPageController(win);
    DisplayModel* dm = ctrl ? ctrl->AsFixed() : nullptr;
    if (!dm || !OwnsSyncModel(win, tab->filePath, dm)) {
        return nullptr;
    }
    return dm;
}

static SyncPos ReadSyncPos(DisplayModel* dm) {
    SyncPos pos;
    if (!dm || !DisplayModelIsAlive(dm)) {
        return pos;
    }
    int page = dm->FirstVisiblePageNo();
    if (!dm->ValidPageNo(page)) {
        page = dm->CurrentPageNo();
    }
    if (!dm->ValidPageNo(page)) {
        return pos;
    }
    pos.page = page;
    pos.valid = true;
    PageInfo* info = dm->GetPageInfo(page);
    if (info && info->pageOnScreen.dy > 0 && info->pageOnScreen.y < 0) {
        pos.ratio = (float)(-info->pageOnScreen.y) / (float)info->pageOnScreen.dy;
        if (pos.ratio < 0) {
            pos.ratio = 0;
        }
        if (pos.ratio > 1) {
            pos.ratio = 1;
        }
    }
    return pos;
}

static void ApplySyncPos(DisplayModel* dm, int page, float ratio) {
    if (!dm || !DisplayModelIsAlive(dm) || dm->PageCount() < 1) {
        return;
    }
    int pageCount = dm->PageCount();
    if (page < 1) {
        page = 1;
        ratio = 0;
    }
    if (page > pageCount) {
        page = pageCount;
        ratio = 1;
    }
    if (ratio < 0) {
        ratio = 0;
    }
    if (ratio > 1) {
        ratio = 1;
    }
    int keepX = dm->GetViewPort().x;
    gSyncApplyDepth++;
    if (!IsContinuous(dm->GetDisplayMode()) && dm->CurrentPageNo() != page) {
        dm->GoToPage(page, false);
    }
    PageInfo* info = dm->GetPageInfo(page);
    if (info && info->pos.dy > 0) {
        int y = info->pos.y + (int)(ratio * (float)info->pos.dy + 0.5f);
        int maxY = dm->canvasSize.dy - dm->GetViewPort().dy;
        if (maxY < 0) {
            maxY = 0;
        }
        if (y < 0) {
            y = 0;
        }
        if (y > maxY) {
            y = maxY;
        }
        if (y != dm->GetViewPort().y) {
            dm->ScrollYTo(y);
        }
    } else if (dm->CurrentPageNo() != page) {
        dm->GoToPage(page, false);
    }
    if (DisplayModelIsAlive(dm) && dm->GetViewPort().x != keepX) {
        dm->ScrollXTo(keepX);
    }
    gSyncApplyDepth--;
}

static void ApplyPostedSync() {
    gSyncPosted = false;
    if (!SyncPropagates(gSync.on, gSyncApplyDepth, true)) {
        return;
    }
    DisplayModel* driver = gSyncDriver;
    if (!driver || !DisplayModelIsAlive(driver)) {
        UnbindSync("Sync scrolling stopped because a compared document changed.", nullptr);
        return;
    }
    bool driverIsA = driver == gSync.modelA;
    bool driverIsB = driver == gSync.modelB;
    if (!driverIsA && !driverIsB) {
        return;
    }
    DisplayModel* follow = driverIsA ? gSync.modelB : gSync.modelA;
    MainWindow* driverWin = FindMainWindowByHwnd(driverIsA ? gSync.frameA : gSync.frameB);
    MainWindow* followWin = FindMainWindowByHwnd(driverIsA ? gSync.frameB : gSync.frameA);
    const char* driverPath = driverIsA ? gSync.pathA : gSync.pathB;
    const char* followPath = driverIsA ? gSync.pathB : gSync.pathA;
    if (!OwnsSyncModel(driverWin, driverPath, driver) || !OwnsSyncModel(followWin, followPath, follow)) {
        UnbindSync("Sync scrolling stopped because a compared document changed.", nullptr);
        return;
    }
    SyncPos now = ReadSyncPos(driver);
    SyncPos anchorDriver = driverIsA ? gSync.anchorA : gSync.anchorB;
    SyncPos anchorFollow = driverIsA ? gSync.anchorB : gSync.anchorA;
    SyncDest dest =
        PlanSyncFollow(gSync.sameDocument, gSync.aligned, anchorDriver, anchorFollow, now, follow->PageCount());
    if (!dest.follow) {
        return;
    }
    ApplySyncPos(follow, dest.page, dest.ratio);
}

void WindowCompareNoteUserScroll(DisplayModel* dm) {
    if (!dm || !SyncPropagates(gSync.on, gSyncApplyDepth, dm == gSync.modelA || dm == gSync.modelB)) {
        return;
    }
    if (!DisplayModelIsAlive(dm)) {
        UnbindSync("Sync scrolling stopped because a compared document changed.", nullptr);
        return;
    }
    gSyncDriver = dm;
    if (gSyncPosted) {
        return;
    }
    gSyncPosted = true;
    uitask::Post(MkFunc0Void(ApplyPostedSync), "WindowCompareSync");
}

static void DropSyncForWindow(MainWindow* win, const char* msg) {
    if (!gSync.on || !win) {
        return;
    }
    if (win->hwndFrame == gSync.frameA || win->hwndFrame == gSync.frameB) {
        UnbindSync(msg, nullptr);
    }
}

void WindowCompareOnViewChanged(MainWindow* win) {
    if (!gSync.on || !IsMainWindowValid(win)) {
        return;
    }
    if (win->hwndFrame == gSync.frameA && !OwnsSyncModel(win, gSync.pathA, gSync.modelA)) {
        UnbindSync("Sync scrolling stopped because a compared document changed.", nullptr);
    } else if (win->hwndFrame == gSync.frameB && !OwnsSyncModel(win, gSync.pathB, gSync.modelB)) {
        UnbindSync("Sync scrolling stopped because a compared document changed.", nullptr);
    }
}

void WindowCompareOnDocumentUnloaded(MainWindow* win) {
    DropSyncForWindow(win, "Sync scrolling stopped because a compared document changed.");
}

void WindowCompareOnSplitClosing(MainWindow* win) {
    if (!gSync.on || !win) {
        return;
    }
    DisplayModel* splitModel = GetPdfSplitDisplayModel(win);
    if (splitModel && (splitModel == gSync.modelA || splitModel == gSync.modelB)) {
        UnbindSync("Sync scrolling stopped because a compared pane was closed.", nullptr);
    }
}

static void TellSync(MainWindow* a, MainWindow* b, const char* msg) {
    TellUser(a, msg, false);
    if (b && b != a) {
        TellUser(b, msg, false);
    }
}

static bool EnableSync(MainWindow* notify) {
    MainWindow* a = nullptr;
    MainWindow* b = nullptr;
    if (!ResolveSyncWindows(notify, &a, &b)) {
        TellUser(notify ? notify : a, "Open two comparison windows before syncing.", false);
        return false;
    }
    DisplayModel* modelA = ActivePageModel(a);
    DisplayModel* modelB = ActivePageModel(b);
    if (!modelA || !modelB) {
        TellSync(a, b, "Sync scrolling follows page position. One of these documents has no pages.");
        return false;
    }
    FreeSync();
    gSync.on = true;
    gSync.frameA = a->hwndFrame;
    gSync.frameB = b->hwndFrame;
    gSync.pathA = str::Dup(a->CurrentTab()->filePath);
    gSync.pathB = str::Dup(b->CurrentTab()->filePath);
    gSync.modelA = modelA;
    gSync.modelB = modelB;
    gSync.sameDocument = str::EqI(gSync.pathA, gSync.pathB);
    // Different files start from the pages already on screen.
    if (!gSync.sameDocument) {
        gSync.anchorA = ReadSyncPos(modelA);
        gSync.anchorB = ReadSyncPos(modelB);
        gSync.aligned = gSync.anchorA.valid && gSync.anchorB.valid;
    }
    TellSync(a, b, "Sync scrolling is on.");
    return true;
}

static void ToggleSync(MainWindow* notify) {
    if (gSync.on) {
        UnbindSync("Sync scrolling is off.", nullptr);
        return;
    }
    EnableSync(notify);
}

static bool ArrangeWindows(MainWindow* source, MainWindow* target, WindowCompareLayout layout, int monitorIndex) {
    WindowCompareSplit split = PlanPlacement(source, target, layout, monitorIndex);
    if (!split.ok) {
        const char* msg = layout == WindowCompareLayout::DualScreen ? "One window per screen needs two monitors."
                                                                    : "The screen is too small to place both windows.";
        TellUser(source, msg, false);
        return false;
    }
    // A new layout starts with sync off. The user turns it on after the windows are in place.
    if (gSync.on) {
        UnbindSync("Sync scrolling is off.", nullptr);
    }
    // Both frames jump to the final rectangles together. Restore and move
    // animations would otherwise play one after another.
    CompareTransitions holdSource(source->hwndFrame);
    CompareTransitions holdTarget(target->hwndFrame);
    PlaceFrame(source, split.source);
    bool revealTarget = PlaceFrame(target, split.target);
    RememberPair(source, target);
    if (IsMainWindowValid(source)) {
        SetWindowPos(source->hwndFrame, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetForegroundWindow(source->hwndFrame);
    }
    // The new window may have laid out its toolbar at the old width. Do it
    // again now that both frames have their final size, before it is shown.
    if (IsMainWindowValid(source)) {
        ToolbarFindLayout(source);
    }
    if (IsMainWindowValid(target)) {
        ToolbarFindLayout(target);
    }
    if (revealTarget && IsMainWindowValid(target)) {
        PaintFrameNow(target->hwndFrame);
        UncloakFrame(target->hwndFrame);
    }
    return true;
}

static void FinishOpenedCompare() {
    bool closeOriginal = gPending.closeOriginal;
    HWND sourceFrame = gPending.sourceFrame;
    int sourceTabIndex = gPending.sourceTabIndex;
    AutoFreeStr sourcePath = str::Dup(gPending.sourcePath);
    HWND closeFrame = gPending.closeFrame;
    int closeTabIndex = gPending.closeTabIndex;
    AutoFreeStr closePath = str::Dup(gPending.closePath);
    HWND targetFrame = gPending.targetFrame;
    WindowCompareLayout layout = gPending.layout;
    int monitorIndex = gPending.monitorIndex;
    ClearPending();

    MainWindow* target = FindMainWindowByHwnd(targetFrame);
    MainWindow* source = FindMainWindowByHwnd(sourceFrame);
    if (!IsMainWindowValid(source) || source->isBeingClosed || !IsMainWindowValid(target) || target->isBeingClosed) {
        ShowFrameIfHidden(target);
        TellUser(IsMainWindowValid(source) ? source : target, "The document tab is no longer open.", false);
        MarkFinished(false);
        return;
    }
    FoundTab sourceTab = FindTab(sourceFrame, sourceTabIndex, sourcePath);
    if (!sourceTab.ok) {
        ShowFrameIfHidden(target);
        TellUser(source, "The document tab is no longer open.", false);
        MarkFinished(false);
        return;
    }
    if (!PlanPlacement(sourceTab.win, target, layout, monitorIndex).ok) {
        const char* msg = layout == WindowCompareLayout::DualScreen ? "One window per screen needs two monitors."
                                                                    : "The screen is too small to place both windows.";
        ShowFrameIfHidden(target);
        TellUser(sourceTab.win, msg, false);
        MarkFinished(false);
        return;
    }
    if (closeOriginal && closePath) {
        FoundTab old = FindTab(closeFrame, closeTabIndex, closePath);
        if (old.ok && old.win != target && old.tab != sourceTab.tab) {
            CloseTab(old.tab, false);
            source = FindMainWindowByHwnd(sourceFrame);
            if (!IsMainWindowValid(source) || source->isBeingClosed) {
                ShowFrameIfHidden(FindMainWindowByHwnd(targetFrame));
                TellUser(nullptr, "The document tab is no longer open.", false);
                MarkFinished(false);
                return;
            }
            sourceTab = FindTab(sourceFrame, sourceTabIndex, sourcePath);
            if (!sourceTab.ok) {
                ShowFrameIfHidden(FindMainWindowByHwnd(targetFrame));
                TellUser(source, "The document tab is no longer open.", false);
                MarkFinished(false);
                return;
            }
        }
    }
    target = FindMainWindowByHwnd(targetFrame);
    if (!IsMainWindowValid(target) || target->isBeingClosed) {
        TellUser(sourceTab.win, "The comparison document is no longer open.", false);
        MarkFinished(false);
        return;
    }
    TabsSelect(sourceTab.win, sourceTab.index);
    bool arranged = ArrangeWindows(sourceTab.win, target, layout, monitorIndex);
    if (!arranged) {
        ShowFrameIfHidden(target);
    }
    MarkFinished(arranged);
}

static MainWindow* OpenDocumentInNewWindow(const char* path) {
    if (!path || !file::Exists(path)) {
        return nullptr;
    }
    // Stay hidden until ArrangeWindows shows it already on its half of the screen.
    MainWindow* created = CreateAndShowMainWindow(nullptr, false);
    if (!created) {
        return nullptr;
    }
    LoadArgs args(path, created);
    args.showWin = false;
    args.noPlaceWindow = true;
    args.activateExisting = false;
    args.noSavePrefs = true;
    LoadDocument(&args);
    if (!IsMainWindowValid(created) || created->isBeingClosed) {
        return nullptr;
    }
    return created;
}

static void ArmPending(MainWindow* source, FoundTab sourceTab, MainWindow* target, const char* targetPath,
                       bool closeOriginal, FoundTab closeTab, WindowCompareLayout layout, int monitorIndex) {
    if (gSync.on) {
        UnbindSync("Sync scrolling is off.", nullptr);
    }
    ClearPending();
    gPending.waiting = true;
    gPending.closeOriginal = closeOriginal;
    gPending.sourceFrame = source->hwndFrame;
    gPending.sourceTabIndex = sourceTab.index;
    gPending.sourcePath = str::Dup(sourceTab.tab->filePath);
    gPending.targetFrame = target->hwndFrame;
    gPending.targetPath = str::Dup(targetPath);
    if (closeOriginal && closeTab.ok) {
        gPending.closeFrame = closeTab.win->hwndFrame;
        gPending.closeTabIndex = closeTab.index;
        gPending.closePath = str::Dup(closeTab.tab->filePath);
    }
    gPending.layout = layout;
    gPending.monitorIndex = monitorIndex;
    gResultReady = false;
    gResultOk = false;
}

struct CompareStart {
    HWND sourceFrame = nullptr;
    int sourceTabIndex = -1;
    const char* sourcePath = nullptr;
    bool sameDocument = false;
    HWND targetFrame = nullptr;
    int targetTabIndex = -1;
    const char* targetPath = nullptr;
    WindowCompareLayout layout = WindowCompareLayout::SideBySide;
    int monitorIndex = -1;
    // The path is not open yet. The file dialog has already returned it.
    bool openNewFile = false;
};

static FoundTab FindOtherDocument(WindowTab* skip, const char* path) {
    FoundTab sameWindow;
    FoundTab otherWindow;
    if (!skip || !path || !path[0]) {
        return otherWindow;
    }
    for (MainWindow* win : gWindows) {
        if (!IsMainWindowValid(win) || win->isBeingClosed) {
            continue;
        }
        for (int i = 0; i < win->TabCount(); i++) {
            WindowTab* tab = win->GetTab(i);
            if (!tab || tab == skip || tab->IsAboutTab() || !tab->filePath || !str::EqI(tab->filePath, path)) {
                continue;
            }
            FoundTab found;
            found.win = win;
            found.tab = tab;
            found.index = i;
            found.ok = true;
            if (win == skip->win) {
                if (!sameWindow.ok) {
                    sameWindow = found;
                }
            } else if (!otherWindow.ok) {
                otherWindow = found;
            }
        }
    }
    if (otherWindow.ok) {
        return otherWindow;
    }
    return sameWindow;
}

static bool ArmOpenedWindow(MainWindow* source, FoundTab sourceTab, MainWindow* created, const char* path,
                            bool closeOriginal, FoundTab closeTab, WindowCompareLayout layout, int monitorIndex) {
    if (!created || !sourceTab.ok) {
        TellUser(sourceTab.win ? sourceTab.win : source,
                 "Could not open the comparison document. The original window was left unchanged.", false);
        MarkFinished(false);
        return false;
    }
    RememberSpawned(source, created);
    if (DocumentReady(created, path)) {
        ArmPending(source, sourceTab, created, path, closeOriginal, closeTab, layout, monitorIndex);
        FinishOpenedCompare();
        return gResultOk;
    }
    if (!LoadInProgress(created, path)) {
        ShowFrameIfHidden(created);
        TellUser(source, "Could not open the comparison document. The original window was left unchanged.", false);
        MarkFinished(false);
        return false;
    }
    ArmPending(source, sourceTab, created, path, closeOriginal, closeTab, layout, monitorIndex);
    return true;
}

static bool StartCompare(const CompareStart& request) {
    gResultReady = false;
    gResultOk = false;
    FoundTab sourceTab = FindTab(request.sourceFrame, request.sourceTabIndex, request.sourcePath);
    if (!WindowCompareSnapshotMatches(sourceTab.ok, sourceTab.ok ? sourceTab.tab->filePath : nullptr,
                                      request.sourcePath)) {
        TellUser(sourceTab.win, "The document tab is no longer open.", false);
        MarkFinished(false);
        return false;
    }

    WindowCompareDoc sourceDoc;
    sourceDoc.windowId = 1;
    sourceDoc.tabIndex = sourceTab.index;
    sourceDoc.path = sourceTab.tab->filePath;

    if (request.sameDocument) {
        WindowComparePlan plan = PlanWindowCompare(sourceDoc, nullptr, true);
        if (plan.prepare != WindowComparePrepare::DuplicateSource) {
            TellUser(sourceTab.win, plan.error, false);
            MarkFinished(false);
            return false;
        }
        int tabsBefore = sourceTab.win->TabCount();
        MainWindow* created = DuplicateTabInNewWindow(sourceTab.tab, false);
        sourceTab = FindTab(request.sourceFrame, sourceDoc.tabIndex, sourceDoc.path);
        if (!created || !sourceTab.ok) {
            TellUser(sourceTab.win, "Could not open a comparison window.", true);
            MarkFinished(false);
            return false;
        }
        if (sourceTab.win->TabCount() < tabsBefore) {
            TellUser(sourceTab.win, "The document tab is no longer open.", false);
            MarkFinished(false);
            return false;
        }
        return ArmOpenedWindow(sourceTab.win, sourceTab, created, sourceDoc.path, false, FoundTab{}, request.layout,
                               request.monitorIndex);
    }

    if (request.openNewFile) {
        const char* path = request.targetPath;
        if (!path || !file::Exists(path)) {
            TellUser(sourceTab.win, "Could not open the comparison document. The original window was left unchanged.",
                     false);
            MarkFinished(false);
            return false;
        }
        FoundTab existing = FindOtherDocument(sourceTab.tab, path);
        if (existing.ok) {
            CompareStart again = request;
            again.openNewFile = false;
            again.sameDocument = false;
            again.targetFrame = existing.win->hwndFrame;
            again.targetTabIndex = existing.index;
            again.targetPath = existing.tab->filePath;
            return StartCompare(again);
        }
        if (str::EqI(path, sourceTab.tab->filePath)) {
            CompareStart again = request;
            again.openNewFile = false;
            again.sameDocument = true;
            again.targetFrame = nullptr;
            again.targetPath = nullptr;
            return StartCompare(again);
        }
        MainWindow* created = OpenDocumentInNewWindow(path);
        sourceTab = FindTab(request.sourceFrame, sourceDoc.tabIndex, sourceDoc.path);
        return ArmOpenedWindow(sourceTab.win, sourceTab, created, path, false, FoundTab{}, request.layout,
                               request.monitorIndex);
    }

    FoundTab targetTab = FindTab(request.targetFrame, request.targetTabIndex, request.targetPath);
    if (!targetTab.ok) {
        TellUser(sourceTab.win, "The comparison document is no longer open.", false);
        MarkFinished(false);
        return false;
    }
    WindowCompareDoc targetDoc;
    targetDoc.windowId = targetTab.win == sourceTab.win ? 1 : 2;
    targetDoc.tabIndex = targetTab.index;
    targetDoc.path = targetTab.tab->filePath;
    targetDoc.unsaved = TabHasUnsavedAnnotations(targetTab.tab);
    WindowComparePlan plan = PlanWindowCompare(sourceDoc, &targetDoc, false);
    if (plan.prepare == WindowComparePrepare::Invalid) {
        TellUser(sourceTab.win, plan.error, plan.error && str::Find(plan.error, "unsaved"));
        MarkFinished(false);
        return false;
    }

    if (plan.prepare == WindowComparePrepare::ReuseWindows) {
        if (plan.activateTarget) {
            TabsSelect(targetTab.win, targetTab.index);
        }
        TabsSelect(sourceTab.win, sourceTab.index);
        targetTab = FindTab(request.targetFrame, targetDoc.tabIndex, targetDoc.path);
        sourceTab = FindTab(request.sourceFrame, sourceDoc.tabIndex, sourceDoc.path);
        if (!sourceTab.ok || !targetTab.ok) {
            TellUser(sourceTab.win, "The comparison document is no longer open.", false);
            MarkFinished(false);
            return false;
        }
        bool arranged = ArrangeWindows(sourceTab.win, targetTab.win, request.layout, request.monitorIndex);
        MarkFinished(arranged);
        return arranged;
    }

    // Same window: open the target path in a new window. The original tab stays
    // until that window has a document, so cancel and load failure keep it.
    const char* path = targetTab.tab->filePath;
    MainWindow* created = OpenDocumentInNewWindow(path);
    sourceTab = FindTab(request.sourceFrame, sourceDoc.tabIndex, sourceDoc.path);
    targetTab = FindTab(request.targetFrame, targetDoc.tabIndex, targetDoc.path);
    return ArmOpenedWindow(sourceTab.win, sourceTab, created, path, true, targetTab, request.layout,
                           request.monitorIndex);
}

void WindowCompareOnDocumentReady(MainWindow* win, const char* path, bool ok) {
    if (!gPending.waiting || !win || win->hwndFrame != gPending.targetFrame) {
        return;
    }
    if (gPending.targetPath && path && !str::EqI(gPending.targetPath, path)) {
        return;
    }
    if (!ok) {
        HWND sourceFrame = gPending.sourceFrame;
        HWND targetFrame = gPending.targetFrame;
        ClearPending();
        MainWindow* source = FindMainWindowByHwnd(sourceFrame);
        ShowFrameIfHidden(FindMainWindowByHwnd(targetFrame));
        TellUser(source, "Could not open the comparison document. The original window was left unchanged.", false);
        MarkFinished(false);
        return;
    }
    FinishOpenedCompare();
}

void WindowCompareOfferCloseSpawned(MainWindow* win) {
    if (!win || win->isBeingClosed || gQuiet) {
        return;
    }
    Vec<MainWindow*> children;
    CollectSpawned(win, children);
    if (children.Size() == 0) {
        return;
    }
    int answer =
        MsgBox(win->hwndFrame, _TRA("Comparison windows opened from this window are still open. Close them too?"),
               _TRA("Compare in Two Windows"), MB_YESNO | MB_ICONQUESTION | MbRtlReadingMaybe());
    if (answer != IDYES) {
        return;
    }
    CloseSpawnedChildren(win);
}

void WindowCompareOnWindowClosed(MainWindow* win) {
    if (win) {
        ForgetPairs(win->hwndFrame);
        ForgetSpawned(win->hwndFrame);
        if (gSync.on && (win->hwndFrame == gSync.frameA || win->hwndFrame == gSync.frameB)) {
            UnbindSync("Sync scrolling stopped because a comparison window was closed.", win->hwndFrame);
        }
    }
    if (!win || !gPending.waiting) {
        return;
    }
    if (win->hwndFrame != gPending.sourceFrame && win->hwndFrame != gPending.targetFrame) {
        return;
    }
    ClearPending();
    RememberMessage("The comparison document is no longer open.");
    MarkFinished(false);
}

static char* DupMenuLabel(const char* text) {
    StrBuilder sb;
    int chars = 0;
    if (!text) {
        text = "";
    }
    for (const char* p = text; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (chars >= 48 && (c & 0xC0) != 0x80) {
            sb.Append("...");
            break;
        }
        if (*p == '&') {
            sb.AppendChar('&');
        }
        sb.AppendChar(*p);
        if ((c & 0xC0) != 0x80) {
            chars++;
        }
    }
    return sb.StealData();
}

static UINT AddChoice(HMENU menu, const char* title, MenuChoice choice) {
    int index = gMenuChoices.Size();
    choice.targetPath = choice.targetPath ? str::Dup(choice.targetPath) : nullptr;
    gMenuChoices.Append(choice);
    UINT id = kWindowCompareMenuBase + (UINT)index;
    TempWStr label = ToWStrTemp(_TRA(title));
    AppendMenuW(menu, MF_STRING, id, label);
    return id;
}

static void AddDisabled(HMENU menu, const char* title) {
    TempWStr label = ToWStrTemp(_TRA(title));
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, label);
}

static void AddLayoutChoices(HMENU parent, MenuChoice base, const MonitorList& monitors, int sourceMonitor,
                             HMONITOR targetMonitor) {
    MenuChoice side = base;
    side.layout = WindowCompareLayout::SideBySide;
    side.monitorIndex = -1;
    AddChoice(parent, "Side by Side", side);

    MenuChoice stacked = base;
    stacked.layout = WindowCompareLayout::Stacked;
    stacked.monitorIndex = -1;
    AddChoice(parent, "Top and Bottom", stacked);

    bool haveTargetWindow = base.targetFrame != nullptr;
    bool onDifferentScreens = false;
    if (haveTargetWindow && targetMonitor && sourceMonitor >= 0) {
        onDifferentScreens = monitors.items[sourceMonitor].monitor != targetMonitor;
    }
    if (!WindowCompareDualScreenEnabled(monitors.count)) {
        AddDisabled(parent, "One Window per Screen");
        return;
    }
    if (onDifferentScreens) {
        MenuChoice keep = base;
        keep.layout = WindowCompareLayout::DualScreen;
        keep.monitorIndex = -2;
        AddChoice(parent, "One Window per Screen", keep);
        return;
    }
    int others = 0;
    int onlyOther = -1;
    for (int i = 0; i < monitors.count; i++) {
        if (i == sourceMonitor) {
            continue;
        }
        others++;
        onlyOther = i;
    }
    if (others <= 0) {
        AddDisabled(parent, "One Window per Screen");
        return;
    }
    if (others == 1) {
        MenuChoice one = base;
        one.layout = WindowCompareLayout::DualScreen;
        one.monitorIndex = onlyOther;
        AddChoice(parent, "One Window per Screen", one);
        return;
    }
    HMENU screens = CreatePopupMenu();
    for (int i = 0; i < monitors.count; i++) {
        if (i == sourceMonitor) {
            continue;
        }
        MenuChoice picked = base;
        picked.layout = WindowCompareLayout::DualScreen;
        picked.monitorIndex = i;
        Rect work = monitors.items[i].work;
        TempStr title = str::FormatTemp(_TRA("Screen %d (%dx%d)"), i + 1, work.dx, work.dy);
        int index = gMenuChoices.Size();
        picked.targetPath = picked.targetPath ? str::Dup(picked.targetPath) : nullptr;
        gMenuChoices.Append(picked);
        AppendMenuW(screens, MF_STRING, kWindowCompareMenuBase + index, ToWStrTemp(title));
    }
    AppendMenuW(parent, MF_POPUP, (UINT_PTR)screens, ToWStrTemp(_TRA("One Window per Screen")));
}

void WindowCompareAppendMenu(HMENU popup, MainWindow* win, WindowTab* sourceTab) {
    ClearMenuChoices();
    if (!popup || !IsMainWindowValid(win) || !sourceTab || sourceTab->IsAboutTab() || !sourceTab->filePath) {
        return;
    }
    HMENU root = CreatePopupMenu();
    MonitorList monitors = CollectMonitors();
    int sourceMonitor = MonitorIndexOf(monitors, MonitorFromWindow(win->hwndFrame, MONITOR_DEFAULTTONEAREST));

    MenuChoice openFile;
    openFile.action = WindowCompareMenuAction::OpenFile;
    HMENU openMenu = CreatePopupMenu();
    AddLayoutChoices(openMenu, openFile, monitors, sourceMonitor, nullptr);
    AppendMenuW(root, MF_POPUP, (UINT_PTR)openMenu, ToWStrTemp(_TRA("Open a File...")));

    MenuChoice emptyWin;
    emptyWin.action = WindowCompareMenuAction::EmptyWindow;
    HMENU emptyMenu = CreatePopupMenu();
    AddLayoutChoices(emptyMenu, emptyWin, monitors, sourceMonitor, nullptr);
    AppendMenuW(root, MF_POPUP, (UINT_PTR)emptyMenu, ToWStrTemp(_TRA("New Empty Window")));

    MenuChoice same;
    same.sameDocument = true;
    HMENU sameMenu = CreatePopupMenu();
    AddLayoutChoices(sameMenu, same, monitors, sourceMonitor, nullptr);
    AppendMenuW(root, MF_POPUP, (UINT_PTR)sameMenu, ToWStrTemp(_TRA("Open Same Document in New Window")));

    bool anyOther = false;
    for (MainWindow* otherWin : gWindows) {
        if (!IsMainWindowValid(otherWin)) {
            continue;
        }
        HMONITOR otherMonitor = MonitorFromWindow(otherWin->hwndFrame, MONITOR_DEFAULTTONEAREST);
        for (int i = 0; i < otherWin->TabCount(); i++) {
            WindowTab* tab = otherWin->GetTab(i);
            if (!tab || tab->IsAboutTab() || !tab->filePath) {
                continue;
            }
            if (tab == sourceTab) {
                continue;
            }
            if (!anyOther) {
                AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
                anyOther = true;
            }
            MenuChoice base;
            base.sameDocument = false;
            base.targetFrame = otherWin->hwndFrame;
            base.targetTabIndex = i;
            base.targetPath = (char*)tab->filePath;
            AutoFreeStr label = DupMenuLabel(tab->GetTabTitle());
            HMENU docMenu = CreatePopupMenu();
            AddLayoutChoices(docMenu, base, monitors, sourceMonitor, otherMonitor);
            AppendMenuW(root, MF_POPUP, (UINT_PTR)docMenu, ToWStrTemp(label.Get()));
        }
    }
    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
    MenuChoice syncChoice;
    syncChoice.action = WindowCompareMenuAction::ToggleSync;
    UINT syncId = AddChoice(root, "Sync Scrolling", syncChoice);
    if (gSync.on) {
        CheckMenuItem(root, syncId, MF_BYCOMMAND | MF_CHECKED);
    }
    AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(popup, MF_POPUP, (UINT_PTR)root, ToWStrTemp(_TRA("Compare in Two Windows")));
}

bool WindowCompareHandleCommand(HWND sourceFrame, int sourceTabIndex, const char* sourcePath, int cmdId) {
    if (cmdId < (int)kWindowCompareMenuBase) {
        return false;
    }
    int index = cmdId - (int)kWindowCompareMenuBase;
    if (index < 0 || index >= gMenuChoices.Size()) {
        return false;
    }
    MenuChoice choice = gMenuChoices.At(index);
    MainWindow* from = FindMainWindowByHwnd(sourceFrame);
    if (choice.action == WindowCompareMenuAction::ToggleSync) {
        ToggleSync(from);
        return true;
    }
    if (choice.action == WindowCompareMenuAction::EmptyWindow) {
        FoundTab sourceTab = FindTab(sourceFrame, sourceTabIndex, sourcePath);
        if (!WindowCompareSnapshotMatches(sourceTab.ok, sourceTab.ok ? sourceTab.tab->filePath : nullptr, sourcePath)) {
            TellUser(sourceTab.win, "The document tab is no longer open.", false);
            return true;
        }
        MainWindow* created = CreateAndShowMainWindow(nullptr, false);
        sourceTab = FindTab(sourceFrame, sourceTabIndex, sourcePath);
        if (!created || !sourceTab.ok) {
            TellUser(sourceTab.win, "Could not open a comparison window.", true);
            return true;
        }
        RememberSpawned(sourceTab.win, created);
        ArrangeWindows(sourceTab.win, created, choice.layout, choice.monitorIndex);
        return true;
    }
    if (choice.action == WindowCompareMenuAction::OpenFile) {
        AutoFreeStr path = PickCompareDocumentPath(sourceFrame);
        if (!path) {
            return true;
        }
        CompareStart request;
        request.sourceFrame = sourceFrame;
        request.sourceTabIndex = sourceTabIndex;
        request.sourcePath = sourcePath;
        request.openNewFile = true;
        request.targetPath = path.Get();
        request.layout = choice.layout;
        request.monitorIndex = choice.monitorIndex;
        StartCompare(request);
        return true;
    }
    CompareStart request;
    request.sourceFrame = sourceFrame;
    request.sourceTabIndex = sourceTabIndex;
    request.sourcePath = sourcePath;
    request.sameDocument = choice.sameDocument;
    request.targetFrame = choice.targetFrame;
    request.targetTabIndex = choice.targetTabIndex;
    request.targetPath = choice.targetPath;
    request.layout = choice.layout;
    request.monitorIndex = choice.monitorIndex;
    StartCompare(request);
    return true;
}

static int gFails = 0;
static FILE* gReport = nullptr;

static void Check(bool ok, const char* name) {
    if (!gReport) {
        return;
    }
    if (!ok) {
        gFails++;
    }
    fprintf(gReport, "%s %s\n", ok ? "PASS" : "FAIL", name);
    fflush(gReport);
}

static bool Near(int a, int b, int tol) {
    int d = a - b;
    if (d < 0) {
        d = -d;
    }
    return d <= tol;
}

static bool NearRect(Rect a, Rect b, int tol) {
    return Near(a.x, b.x, tol) && Near(a.y, b.y, tol) && Near(a.dx, b.dx, tol) && Near(a.dy, b.dy, tol);
}

static bool RectInside(Rect outer, Rect inner) {
    return inner.x >= outer.x && inner.y >= outer.y && inner.Right() <= outer.Right() &&
           inner.Bottom() <= outer.Bottom();
}

static Rect FrameRect(HWND hwnd) {
    RECT rc{};
    GetWindowRect(hwnd, &rc);
    return ToRect(rc);
}

static bool PumpUntilReady(int timeoutMs) {
    ULONGLONG end = GetTickCount64() + (ULONGLONG)timeoutMs;
    while (!gResultReady && GetTickCount64() < end) {
        uitask::DrainQueue();
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!gResultReady) {
            Sleep(20);
        }
    }
    return gResultReady;
}

static void TestLogic() {
    Check(!WindowCompareDualScreenEnabled(1), "single monitor disables one-window-per-screen");
    Check(WindowCompareDualScreenEnabled(2), "two monitors enable one-window-per-screen");

    Rect wide(10, 20, 1200, 700);
    WindowCompareSplit side = SplitWorkArea(wide, WindowCompareLayout::SideBySide, 500, 320);
    Check(side.ok, "side by side fits a 1200x700 work area");
    Check(side.source.x == 10 && side.source.y == 20 && side.source.dx == 600 && side.source.dy == 700,
          "source window is the left half");
    Check(side.target.x == 610 && side.target.dx == 600 && side.target.y == 20, "target window is the right half");
    Check(side.source.Right() == side.target.x && side.target.Right() == wide.Right(),
          "side by side halves cover the work area");

    Rect odd(-1600, -200, 1001, 800);
    WindowCompareSplit neg = SplitWorkArea(odd, WindowCompareLayout::SideBySide, 100, 100);
    Check(neg.ok && neg.source.x == -1600 && neg.source.dx == 500 && neg.target.x == -1100 && neg.target.dx == 501,
          "negative coordinates keep source on the left and the extra pixel on the right");

    WindowCompareSplit stacked = SplitWorkArea(wide, WindowCompareLayout::Stacked, 500, 320);
    Check(stacked.ok && stacked.source.y == 20 && stacked.source.dy == 350 && stacked.target.y == 370 &&
              stacked.target.dy == 350,
          "source window is the top half and target is the bottom half");
    Check(stacked.source.Bottom() == stacked.target.y && stacked.target.Bottom() == wide.Bottom(),
          "stacked halves cover the work area");

    WindowCompareSplit tooNarrow = SplitWorkArea(Rect(0, 0, 900, 800), WindowCompareLayout::SideBySide, 500, 320);
    Check(!tooNarrow.ok, "side by side is rejected when a half is below the minimum width");
    WindowCompareSplit tooShort = SplitWorkArea(Rect(0, 0, 800, 600), WindowCompareLayout::Stacked, 500, 320);
    Check(!tooShort.ok, "stacked layout is rejected when a half is below the minimum height");

    Rect leftScreen(-1920, 0, 1920, 1040);
    Rect rightScreen(0, 0, 1600, 900);
    WindowCompareSplit dual = PlaceOnMonitorWorkAreas(leftScreen, rightScreen, 500, 320);
    Check(dual.ok && dual.source.x == -1920 && dual.source.dx == 1920 && dual.target.x == 0 && dual.target.dx == 1600,
          "each window keeps the work area of its own monitor");
    Check(RectInside(leftScreen, dual.source) && RectInside(rightScreen, dual.target),
          "dual-screen rectangles stay inside the work areas and off the taskbar");
    WindowCompareSplit sameScreen = PlaceOnMonitorWorkAreas(rightScreen, rightScreen, 500, 320);
    Check(!sameScreen.ok, "dual screen is rejected when both work areas are the same screen");

    WindowCompareDoc docA{1, 0, "C:\\docs\\A.pdf", false};
    WindowCompareDoc docB{1, 1, "C:\\docs\\B.pdf", false};
    WindowComparePlan move = PlanWindowCompare(docA, &docB, false);
    Check(move.prepare == WindowComparePrepare::MoveTargetOut && !move.error,
          "two documents in one window move the target out and keep the source");

    WindowCompareDoc docBOther{2, 0, "C:\\docs\\B.pdf", false};
    WindowComparePlan reuse = PlanWindowCompare(docA, &docBOther, false);
    Check(reuse.prepare == WindowComparePrepare::ReuseWindows && reuse.activateTarget,
          "documents already in different windows are reused and the target tab is activated");

    WindowComparePlan dup = PlanWindowCompare(docA, nullptr, true);
    Check(dup.prepare == WindowComparePrepare::DuplicateSource && !dup.error,
          "the same document opens through the new-window copy");

    WindowCompareDoc unsaved = docB;
    unsaved.unsaved = true;
    WindowComparePlan blocked = PlanWindowCompare(docA, &unsaved, false);
    Check(blocked.prepare == WindowComparePrepare::Invalid && blocked.error && str::Find(blocked.error, "unsaved"),
          "unsaved annotations block the move and name the reason");

    WindowComparePlan missing = PlanWindowCompare(docA, nullptr, false);
    Check(missing.prepare == WindowComparePrepare::Invalid && missing.error, "a missing target is rejected");

    WindowCompareDoc gone{1, -1, "C:\\docs\\A.pdf", false};
    WindowComparePlan stale = PlanWindowCompare(gone, &docB, false);
    Check(stale.prepare == WindowComparePrepare::Invalid, "a tab that is already gone is rejected");

    Check(WindowCompareSnapshotMatches(true, "C:\\docs\\A.pdf", "c:\\docs\\a.pdf"),
          "a live tab still matches the snapshot path");
    Check(!WindowCompareSnapshotMatches(false, "C:\\docs\\A.pdf", "C:\\docs\\A.pdf"),
          "a closed tab does not match the snapshot");
    Check(!WindowCompareSnapshotMatches(true, "C:\\docs\\B.pdf", "C:\\docs\\A.pdf"),
          "a tab whose path changed does not match the snapshot");

    SyncPos pageTwo;
    pageTwo.page = 2;
    pageTwo.ratio = 0.25f;
    pageTwo.valid = true;
    SyncDest same = PlanSyncFollow(true, false, SyncPos{}, SyncPos{}, pageTwo, 5);
    Check(same.follow && same.page == 2 && same.ratio > 0.24f && same.ratio < 0.26f,
          "the same pdf follows the absolute page and position");

    SyncPos start;
    start.page = 1;
    start.ratio = 0;
    start.valid = true;
    SyncDest beforeAlign = PlanSyncFollow(false, false, start, start, pageTwo, 5);
    Check(!beforeAlign.follow, "different versions do not follow before an anchor exists");

    SyncDest aligned = PlanSyncFollow(false, true, start, start, pageTwo, 2);
    Check(aligned.follow && aligned.page == 2 && aligned.ratio > 0.24f && aligned.ratio < 0.26f,
          "aligned versions follow the change from the anchor");

    SyncDest clamped = PlanSyncFollow(false, true, start, start, pageTwo, 1);
    Check(clamped.follow && clamped.page == 1 && clamped.ratio == 1.f, "a follow past the last page clamps to the end");

    SyncDest clampedTop = PlanSyncFollow(false, true, pageTwo, start, start, 4);
    Check(clampedTop.follow && clampedTop.page == 1 && clampedTop.ratio == 0.f,
          "a follow before the first page clamps to the start");

    Check(SyncPropagates(true, 0, true), "a user scroll propagates while sync is on");
    Check(!SyncPropagates(true, 1, true), "a scroll applied to the peer does not propagate back");
    Check(!SyncPropagates(false, 0, true), "sync off does not propagate");
    Check(!SyncPropagates(true, 0, false), "a scroll in an unbound pane does not propagate");
}

static WindowTab* FindByPath(MainWindow* win, const char* path) {
    if (!IsMainWindowValid(win) || !path) {
        return nullptr;
    }
    for (int i = 0; i < win->TabCount(); i++) {
        WindowTab* tab = win->GetTab(i);
        if (tab && tab->filePath && str::EqI(tab->filePath, path)) {
            return tab;
        }
    }
    return nullptr;
}

static bool WaitCompare() {
    if (!gResultReady) {
        PumpUntilReady(20000);
    }
    return gResultReady && gResultOk;
}

static void TestLive() {
    gQuiet = true;
    gGlobalPrefs->useTabs = true;

    MainWindow* left = CreateAndShowMainWindow(nullptr, true);
    MainWindow* right = CreateAndShowMainWindow(nullptr, true);
    Check(left && right && left != right, "two top-level windows can be created");
    if (!left || !right) {
        return;
    }
    ShowWindow(left->hwndFrame, SW_MAXIMIZE);
    Check(IsZoomed(left->hwndFrame), "source window starts maximized");
    bool arranged = ArrangeWindows(left, right, WindowCompareLayout::SideBySide, -1);
    WindowCompareSplit expected = SplitWorkArea(WorkAreaForFrame(left->hwndFrame), WindowCompareLayout::SideBySide,
                                                kWindowCompareMinDx, kWindowCompareMinDy);
    Check(arranged, "maximized source can be placed side by side");
    if (arranged && expected.ok) {
        Check(!IsZoomed(left->hwndFrame) && !IsZoomed(right->hwndFrame),
              "arranged windows are restored from maximized");
        Check(NearRect(FrameRect(left->hwndFrame), expected.source, 8), "left window matches the left work-area half");
        Check(NearRect(FrameRect(right->hwndFrame), expected.target, 8),
              "right window matches the right work-area half");
        Rect work = WorkAreaForFrame(left->hwndFrame);
        Check(RectInside(work, FrameRect(left->hwndFrame)) && RectInside(work, FrameRect(right->hwndFrame)),
              "both windows stay inside the source monitor work area");
    }

    arranged = ArrangeWindows(left, right, WindowCompareLayout::Stacked, -1);
    expected = SplitWorkArea(WorkAreaForFrame(left->hwndFrame), WindowCompareLayout::Stacked, kWindowCompareMinDx,
                             kWindowCompareMinDy);
    Check(arranged && expected.ok, "stacked layout is applied");
    if (arranged && expected.ok) {
        Check(NearRect(FrameRect(left->hwndFrame), expected.source, 8), "source window is above the other");
        Check(NearRect(FrameRect(right->hwndFrame), expected.target, 8), "target window is below the source");
    }

    MonitorList monitors = CollectMonitors();
    fprintf(gReport, "INFO monitors=%d\n", monitors.count);
    if (!WindowCompareDualScreenEnabled(monitors.count)) {
        WindowCompareSplit rejected = PlanPlacement(left, right, WindowCompareLayout::DualScreen, 0);
        Check(!rejected.ok, "one monitor rejects one-window-per-screen placement");
        fprintf(gReport, "INFO dual-screen device check skipped: this machine has one monitor\n");
    } else {
        int sourceIndex = MonitorIndexOf(monitors, MonitorFromWindow(left->hwndFrame, MONITOR_DEFAULTTONEAREST));
        int other = sourceIndex == 0 ? 1 : 0;
        arranged = ArrangeWindows(left, right, WindowCompareLayout::DualScreen, other);
        Check(arranged, "one window per screen is applied");
        HMONITOR leftMonitor = MonitorFromWindow(left->hwndFrame, MONITOR_DEFAULTTONEAREST);
        HMONITOR rightMonitor = MonitorFromWindow(right->hwndFrame, MONITOR_DEFAULTTONEAREST);
        Check(leftMonitor != rightMonitor, "the two windows land on different monitors");
        Check(RectInside(WorkAreaForFrame(left->hwndFrame), FrameRect(left->hwndFrame)) &&
                  RectInside(WorkAreaForFrame(right->hwndFrame), FrameRect(right->hwndFrame)),
              "each window stays inside its monitor work area");
    }

    const char* pdfA = "C:\\src\\sumatrapdf\\ext\\zlib\\zlib.3.pdf";
    const char* pdfB = "C:\\src\\sumatrapdf\\tests\\issue-35-single.pdf";
    if (!file::Exists(pdfA) || !file::Exists(pdfB)) {
        fprintf(gReport, "INFO document pairing skipped: sample pdf missing\n");
        return;
    }

    LoadArgs argsA(pdfA, left);
    argsA.syncLoad = true;
    argsA.showWin = true;
    argsA.noSavePrefs = true;
    argsA.noPlaceWindow = true;
    argsA.activateExisting = false;
    MainWindow* loadedA = LoadDocument(&argsA);
    LoadArgs argsB(pdfB, loadedA ? loadedA : left);
    argsB.syncLoad = true;
    argsB.showWin = true;
    argsB.noSavePrefs = true;
    argsB.noPlaceWindow = true;
    argsB.activateExisting = false;
    argsB.forceReuse = false;
    LoadDocument(&argsB);
    MainWindow* shared = loadedA ? loadedA : left;
    WindowTab* tabA = FindByPath(shared, pdfA);
    WindowTab* tabB = FindByPath(shared, pdfB);
    Check(tabA && tabB && tabA->win == tabB->win && tabA->ctrl && tabB->ctrl,
          "two PDFs open as tabs in the same window");
    if (!tabA || !tabB || !tabA->AsFixed()) {
        return;
    }
    TabsSelect(shared, shared->GetTabIdx(tabA));
    DisplayModel* modelA = tabA->AsFixed();
    int pageWanted = modelA->PageCount() >= 2 ? 2 : 1;
    modelA->SetZoomVirtual(150.f, nullptr);
    modelA->GoToPage(pageWanted, false);
    float zoomBefore = modelA->GetZoomVirtual();
    int pageBefore = modelA->CurrentPageNo();
    int tabsBefore = shared->TabCount();

    CompareStart request;
    request.sourceFrame = shared->hwndFrame;
    request.sourceTabIndex = shared->GetTabIdx(tabA);
    request.sourcePath = tabA->filePath;
    request.targetFrame = shared->hwndFrame;
    request.targetTabIndex = shared->GetTabIdx(tabB);
    request.targetPath = tabB->filePath;
    request.layout = WindowCompareLayout::SideBySide;
    request.monitorIndex = -1;
    StartCompare(request);
    Check(WaitCompare(), "same-window compare finishes and places the windows");

    MainWindow* source = FindMainWindowByHwnd(request.sourceFrame);
    WindowTab* keptA = source ? FindByPath(source, pdfA) : nullptr;
    Check(keptA && keptA->ctrl, "source window still shows document A");
    if (keptA && keptA->AsFixed()) {
        TabsSelect(source, source->GetTabIdx(keptA));
        DisplayModel* again = keptA->AsFixed();
        Check(again->CurrentPageNo() == pageBefore, "document A keeps its page");
        Check(Near((int)again->GetZoomVirtual(), (int)zoomBefore, 1), "document A keeps its zoom");
    }
    MainWindow* other = nullptr;
    for (MainWindow* win : gWindows) {
        if (win != source && FindByPath(win, pdfB)) {
            other = win;
        }
    }
    Check(other && other != source, "document B is in the other window");
    if (source && other) {
        WindowTab* stillB = FindByPath(other, pdfB);
        int otherPage = stillB && stillB->ctrl ? stillB->ctrl->CurrentPageNo() : -1;
        for (int i = 0; i < source->TabCount(); i++) {
            WindowTab* tab = source->GetTab(i);
            if (tab && tab->IsAboutTab()) {
                TabsSelect(source, i);
                break;
            }
        }
        WindowTab* afterSwitch = FindByPath(other, pdfB);
        Check(afterSwitch && afterSwitch->ctrl && afterSwitch->ctrl->CurrentPageNo() == otherPage,
              "switching tabs in one window leaves the other document in place");
        if (keptA) {
            TabsSelect(source, source->GetTabIdx(keptA));
        }
        SendMessageW(source->hwndFrame, WM_COMMAND, CmdToggleStackedSplit, 0);
        bool sourceSplit = IsReadingSplitChecked(source, CmdToggleStackedSplit);
        SendMessageW(other->hwndFrame, WM_COMMAND, CmdTogglePdfSplit, 0);
        bool otherSplit = IsReadingSplitChecked(other, CmdTogglePdfSplit);
        Check(sourceSplit && otherSplit, "each window can open its own split");
        Check(FindByPath(source, pdfA) && FindByPath(other, pdfB), "splits do not replace the other window's document");
        SendMessageW(source->hwndFrame, WM_COMMAND, CmdToggleStackedSplit, 0);
        SendMessageW(other->hwndFrame, WM_COMMAND, CmdTogglePdfSplit, 0);
    }
    Check(source && FindByPath(source, pdfA), "source tab remains after the move");
    (void)tabsBefore;

    int windowsBeforeFail = gWindows.Size();
    CompareStart stale;
    stale.sourceFrame = source ? source->hwndFrame : nullptr;
    stale.sourceTabIndex = 0;
    stale.sourcePath = "C:\\docs\\missing-tab.pdf";
    stale.targetFrame = other ? other->hwndFrame : nullptr;
    stale.targetTabIndex = 0;
    stale.targetPath = pdfB;
    stale.layout = WindowCompareLayout::SideBySide;
    StartCompare(stale);
    Check(!gResultOk && gWindows.Size() == windowsBeforeFail, "a stale source tab fails without opening a window");

    if (source && keptA && file::Exists(pdfA)) {
        TabsSelect(source, source->GetTabIdx(keptA));
        int pages = keptA->ctrl ? keptA->ctrl->PageCount() : 0;
        CompareStart copy;
        copy.sourceFrame = source->hwndFrame;
        copy.sourceTabIndex = source->GetTabIdx(keptA);
        copy.sourcePath = keptA->filePath;
        copy.sameDocument = true;
        copy.layout = WindowCompareLayout::SideBySide;
        StartCompare(copy);
        Check(WaitCompare(), "same document opens a second window");
        MainWindow* copyWin = nullptr;
        int copies = 0;
        for (MainWindow* win : gWindows) {
            if (FindByPath(win, pdfA)) {
                copies++;
                if (win != source) {
                    copyWin = win;
                }
            }
        }
        Check(copies >= 2 && copyWin, "the original window and the copy are both open");
        if (copyWin && pages >= 2) {
            WindowTab* original = FindByPath(source, pdfA);
            WindowTab* duplicated = FindByPath(copyWin, pdfA);
            if (original && original->ctrl && duplicated && duplicated->ctrl) {
                original->ctrl->GoToPage(1, false);
                duplicated->ctrl->GoToPage(2, false);
                Check(original->ctrl->CurrentPageNo() == 1 && duplicated->ctrl->CurrentPageNo() == 2,
                      "the two copies can stand on different pages");
            }
        } else {
            fprintf(gReport, "INFO different-page check skipped: %s has %d pages\n", pdfA, pages);
        }
        if (copyWin && gWindows.Size() > 1) {
            CloseWindow(copyWin, true, true);
        }
    }

    // Load failure after the new window exists must not drop the original tab.
    if (source && other) {
        WindowTab* stay = FindByPath(other, pdfB);
        int countBefore = other->TabCount();
        MainWindow* empty = CreateAndShowMainWindow(nullptr, false);
        if (stay && empty) {
            ArmPending(other, FindTab(other->hwndFrame, other->GetTabIdx(stay), stay->filePath), empty, pdfB, true,
                       FindTab(other->hwndFrame, other->GetTabIdx(stay), stay->filePath),
                       WindowCompareLayout::SideBySide, -1);
            WindowCompareOnDocumentReady(empty, pdfB, false);
            Check(!gResultOk && other->TabCount() == countBefore && FindByPath(other, pdfB),
                  "a failed load keeps the original tab");
            if (gWindows.Size() > 1) {
                CloseWindow(empty, true, true);
            }
        }
    }

    // Closing the target window while a compare is waiting cancels the arrange.
    if (source && keptA) {
        MainWindow* waiting = CreateAndShowMainWindow(nullptr, false);
        FoundTab src = FindTab(source->hwndFrame, source->GetTabIdx(keptA), keptA->filePath);
        if (waiting && src.ok) {
            ArmPending(source, src, waiting, pdfA, false, FoundTab{}, WindowCompareLayout::SideBySide, -1);
            HWND doomed = waiting->hwndFrame;
            if (gWindows.Size() > 1) {
                CloseWindow(waiting, true, true);
            }
            Check(!gPending.waiting || gPending.targetFrame != doomed, "closing the target window cancels the compare");
        }
    }
}

static void DrainPosted() {
    for (int i = 0; i < 8; i++) {
        uitask::DrainQueue();
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}

static bool RatioNear(float a, float b, float tol) {
    float d = a - b;
    if (d < 0) {
        d = -d;
    }
    return d <= tol;
}

static bool LoadPdf(MainWindow* win, const char* path) {
    LoadArgs args(path, win);
    args.syncLoad = true;
    args.showWin = true;
    args.noSavePrefs = true;
    args.noPlaceWindow = true;
    args.activateExisting = false;
    LoadDocument(&args);
    WindowTab* tab = FindByPath(win, path);
    if (!tab || !tab->AsFixed()) {
        return false;
    }
    TabsSelect(win, win->GetTabIdx(tab));
    return true;
}

static int MenuCommand(MainWindow* win, WindowTab* tab, WindowCompareMenuAction action) {
    if (!win || !tab) {
        return 0;
    }
    HMENU popup = CreatePopupMenu();
    WindowCompareAppendMenu(popup, win, tab);
    DestroyMenu(popup);
    for (int i = 0; i < gMenuChoices.Size(); i++) {
        if (gMenuChoices.At(i).action == action) {
            return (int)kWindowCompareMenuBase + i;
        }
    }
    return 0;
}

static void MoveTo(DisplayModel* dm, int page, float ratio) {
    if (!dm || !dm->ValidPageNo(page)) {
        return;
    }
    if (dm->CurrentPageNo() != page || !IsContinuous(dm->GetDisplayMode())) {
        dm->GoToPage(page, false);
    }
    PageInfo* info = dm->GetPageInfo(page);
    if (!info || info->pos.dy <= 0) {
        return;
    }
    int y = info->pos.y + (int)(ratio * (float)info->pos.dy);
    int maxY = dm->canvasSize.dy - dm->GetViewPort().dy;
    if (maxY < 0) {
        maxY = 0;
    }
    if (y < 0) {
        y = 0;
    }
    if (y > maxY) {
        y = maxY;
    }
    if (y != dm->GetViewPort().y) {
        dm->ScrollYTo(y);
    }
}

static void TestSync() {
    gQuiet = true;
    gGlobalPrefs->useTabs = true;
    const char* pdfA = "C:\\src\\sumatrapdf\\ext\\zlib\\zlib.3.pdf";
    const char* pdfShort = "C:\\src\\sumatrapdf\\tests\\issue-35-single.pdf";
    if (!file::Exists(pdfA)) {
        fprintf(gReport, "INFO sync scrolling skipped: sample pdf missing\n");
        return;
    }
    MainWindow* wa = CreateAndShowMainWindow(nullptr, true);
    MainWindow* wb = CreateAndShowMainWindow(nullptr, true);
    Check(wa && wb && wa != wb, "sync test can open two windows");
    if (!wa || !wb) {
        return;
    }
    bool arranged = ArrangeWindows(wa, wb, WindowCompareLayout::SideBySide, -1);
    Check(arranged, "sync test places the two windows");
    if (!arranged || !LoadPdf(wa, pdfA) || !LoadPdf(wb, pdfA)) {
        fprintf(gReport, "INFO sync scrolling skipped: sample pdf did not load\n");
        return;
    }
    WindowTab* tabA = FindByPath(wa, pdfA);
    WindowTab* tabB = FindByPath(wb, pdfA);
    DisplayModel* modelA = tabA ? tabA->AsFixed() : nullptr;
    DisplayModel* modelB = tabB ? tabB->AsFixed() : nullptr;
    if (!modelA || !modelB || modelA->PageCount() < 2) {
        fprintf(gReport, "INFO sync scrolling skipped: need a two-page pdf\n");
        return;
    }
    modelA->SetDisplayMode(DisplayMode::Continuous, false);
    modelB->SetDisplayMode(DisplayMode::Continuous, false);
    modelA->SetZoomVirtual(180.f, nullptr);
    modelB->SetZoomVirtual(320.f, nullptr);
    MoveTo(modelA, 1, 0);
    MoveTo(modelB, 1, 0);
    float zoomA = modelA->GetZoomVirtual();
    float zoomB = modelB->GetZoomVirtual();
    DisplayMode modeA = modelA->GetDisplayMode();
    DisplayMode modeB = modelB->GetDisplayMode();

    int syncCmd = MenuCommand(wa, tabA, WindowCompareMenuAction::ToggleSync);
    Check(syncCmd != 0, "the compare menu has sync scrolling");
    if (!syncCmd) {
        return;
    }
    WindowCompareHandleCommand(wa->hwndFrame, wa->GetTabIdx(tabA), tabA->filePath, syncCmd);
    Check(gSync.on && gSync.sameDocument && gSync.modelA == modelA && gSync.modelB == modelB,
          "sync scrolling binds the selected pdf pane in each window");

    int peerPage = modelB->CurrentPageNo();
    modelA->SetZoomVirtual(200.f, nullptr);
    DrainPosted();
    Check(modelB->CurrentPageNo() == peerPage && wa->CurrentTab() == tabA && wb->CurrentTab() == tabB,
          "zoom and relayout do not move the peer");
    modelA->SetZoomVirtual(zoomA, nullptr);
    zoomA = modelA->GetZoomVirtual();
    int xA = modelA->GetViewPort().x;
    int xB = modelB->GetViewPort().x;

    MoveTo(modelA, 1, 0.45f);
    SyncPos driven = ReadSyncPos(modelA);
    WindowCompareNoteUserScroll(modelA);
    DrainPosted();
    SyncPos followed = ReadSyncPos(modelB);
    Check(followed.valid && followed.page == driven.page && RatioNear(followed.ratio, driven.ratio, 0.08f),
          "same pdf follows from the first window to the same page and position");
    Check(Near((int)modelA->GetZoomVirtual(), (int)zoomA, 1) && Near((int)modelB->GetZoomVirtual(), (int)zoomB, 1),
          "different zoom stays on each window");
    Check(modelA->GetViewPort().x == xA && modelB->GetViewPort().x == xB, "horizontal position stays on each window");
    Check(modelA->GetDisplayMode() == modeA && modelB->GetDisplayMode() == modeB, "display mode stays on each window");
    SyncPos driverAfter = ReadSyncPos(modelA);
    DrainPosted();
    SyncPos driverSettled = ReadSyncPos(modelA);
    Check(driverSettled.page == driverAfter.page && RatioNear(driverSettled.ratio, driverAfter.ratio, 0.02f),
          "sync does not bounce the driver");

    MoveTo(modelB, 2, 0.2f);
    SyncPos drivenB = ReadSyncPos(modelB);
    WindowCompareNoteUserScroll(modelB);
    DrainPosted();
    SyncPos followedA = ReadSyncPos(modelA);
    Check(followedA.page == drivenB.page && RatioNear(followedA.ratio, drivenB.ratio, 0.08f),
          "same pdf follows from the second window");
    Check(Near((int)modelA->GetZoomVirtual(), (int)zoomA, 1) && Near((int)modelB->GetZoomVirtual(), (int)zoomB, 1),
          "following back leaves both zoom levels unchanged");

    MoveTo(modelA, 1, 0);
    WindowCompareNoteUserScroll(modelA);
    DrainPosted();
    SendMessageW(wa->hwndFrame, WM_COMMAND, CmdGoToNextPage, 0);
    DrainPosted();
    Check(modelA->CurrentPageNo() == 2 && modelB->CurrentPageNo() == 2, "keyboard page turn follows");

    bool oldSmooth = gGlobalPrefs->smoothScroll;
    gGlobalPrefs->smoothScroll = false;
    MoveTo(modelA, 1, 0);
    WindowCompareNoteUserScroll(modelA);
    DrainPosted();
    SyncPos beforeBar = ReadSyncPos(modelA);
    SendMessageW(wa->hwndCanvas, WM_VSCROLL, SB_PAGEDOWN, 0);
    DrainPosted();
    SyncPos afterBar = ReadSyncPos(modelA);
    SyncPos peerBar = ReadSyncPos(modelB);
    Check((afterBar.page != beforeBar.page || !RatioNear(afterBar.ratio, beforeBar.ratio, 0.02f)) &&
              afterBar.page == peerBar.page && RatioNear(afterBar.ratio, peerBar.ratio, 0.08f),
          "scrollbar scroll follows");
    gGlobalPrefs->smoothScroll = oldSmooth;

    MoveTo(modelA, 1, 0);
    WindowCompareNoteUserScroll(modelA);
    DrainPosted();
    WPARAM wheel = (WPARAM)((DWORD)((short)-WHEEL_DELTA) << 16);
    for (int i = 0; i < 4; i++) {
        SendMessageW(wa->hwndCanvas, WM_MOUSEWHEEL, wheel, 0);
    }
    DrainPosted();
    Check(ReadSyncPos(modelA).page == ReadSyncPos(modelB).page &&
              RatioNear(ReadSyncPos(modelA).ratio, ReadSyncPos(modelB).ratio, 0.12f),
          "mouse wheel follows");
    Check(Near((int)modelB->GetZoomVirtual(), (int)zoomB, 1), "mouse wheel leaves the peer zoom unchanged");

    MoveTo(modelA, 1, 0.1f);
    WindowCompareNoteUserScroll(modelA);
    MoveTo(modelA, 2, 0.15f);
    WindowCompareNoteUserScroll(modelA);
    DrainPosted();
    SyncPos latest = ReadSyncPos(modelA);
    SyncPos peerLatest = ReadSyncPos(modelB);
    Check(latest.page == 2 && peerLatest.page == latest.page && RatioNear(peerLatest.ratio, latest.ratio, 0.08f),
          "coalesced scroll uses the latest position");

    WindowCompareHandleCommand(wb->hwndFrame, wb->GetTabIdx(tabB), tabB->filePath, syncCmd);
    Check(!gSync.on, "turning sync off from either window clears both");
    int stayed = modelB->CurrentPageNo();
    float stayedRatio = ReadSyncPos(modelB).ratio;
    MoveTo(modelA, 1, 0);
    WindowCompareNoteUserScroll(modelA);
    DrainPosted();
    Check(modelB->CurrentPageNo() == stayed && RatioNear(ReadSyncPos(modelB).ratio, stayedRatio, 0.02f),
          "scrolling after sync is off leaves the peer in place");

    WindowCompareHandleCommand(wa->hwndFrame, wa->GetTabIdx(tabA), tabA->filePath, syncCmd);
    Check(gSync.on, "sync scrolling can be turned on again");
    MoveTo(modelA, 1, 0);
    WindowCompareNoteUserScroll(modelA);
    DrainPosted();
    SendMessageW(wa->hwndFrame, WM_COMMAND, CmdToggleStackedSplit, 0);
    DisplayModel* splitModel = GetPdfSplitDisplayModel(wa);
    Check(splitModel && splitModel != gSync.modelA, "the split pane is not the bound pane");
    if (splitModel && gSync.on) {
        splitModel->GoToPage(2, false);
        int splitPage = splitModel->CurrentPageNo();
        MoveTo(modelA, 1, 0.3f);
        WindowCompareNoteUserScroll(modelA);
        DrainPosted();
        Check(splitModel->CurrentPageNo() == splitPage, "split pane that was not selected stays put");
        int peerBefore = modelB->CurrentPageNo();
        float peerRatio = ReadSyncPos(modelB).ratio;
        splitModel->GoToPage(2, false);
        WindowCompareNoteUserScroll(splitModel);
        DrainPosted();
        Check(modelB->CurrentPageNo() == peerBefore && RatioNear(ReadSyncPos(modelB).ratio, peerRatio, 0.02f),
              "scrolling the other split pane does not move the peer");
    }
    SendMessageW(wa->hwndFrame, WM_COMMAND, CmdToggleStackedSplit, 0);
    Check(gSync.on && OwnsSyncModel(wa, gSync.pathA, gSync.modelA), "closing the unbound split keeps sync");

    int otherTab = -1;
    for (int i = 0; i < wa->TabCount(); i++) {
        WindowTab* tab = wa->GetTab(i);
        if (tab && tab != tabA) {
            otherTab = i;
            break;
        }
    }
    if (otherTab < 0 && file::Exists(pdfShort)) {
        TempStr switchPath = str::FormatTemp("C:\\src\\sumatrapdf\\out\\dbg64\\window-compare-tab-switch.pdf");
        if (file::Copy(switchPath, pdfShort, false) && LoadPdf(wa, switchPath)) {
            tabA = FindByPath(wa, pdfA);
            for (int i = 0; i < wa->TabCount(); i++) {
                WindowTab* tab = wa->GetTab(i);
                if (tab && tab != tabA) {
                    otherTab = i;
                    break;
                }
            }
        }
    }
    if (otherTab >= 0 && tabA) {
        int peerBeforeSwitch = modelB->CurrentPageNo();
        TabsSelect(wa, otherTab);
        DrainPosted();
        Check(wa->CurrentTab() != tabA && !gSync.on, "switching tabs turns sync off");
        modelA = tabA->AsFixed();
        if (modelA) {
            TabsSelect(wa, wa->GetTabIdx(tabA));
            MoveTo(modelA, 1, 0);
            WindowCompareNoteUserScroll(modelA);
            DrainPosted();
            Check(modelB->CurrentPageNo() == peerBeforeSwitch, "scrolling after a tab switch does not move the peer");
        }
    } else {
        fprintf(gReport, "INFO tab-switch unbind skipped: the window had no other tab\n");
    }

    TempStr copyPath = str::FormatTemp("C:\\src\\sumatrapdf\\out\\dbg64\\window-compare-zlib-copy.pdf");
    if (!file::Copy(copyPath, pdfA, false) || !LoadPdf(wb, copyPath)) {
        fprintf(gReport, "INFO different-version sync skipped: could not copy the sample pdf\n");
    } else {
        ArrangeWindows(wa, wb, WindowCompareLayout::SideBySide, -1);
        tabA = FindByPath(wa, pdfA);
        WindowTab* tabCopy = FindByPath(wb, copyPath);
        modelA = tabA ? tabA->AsFixed() : nullptr;
        modelB = tabCopy ? tabCopy->AsFixed() : nullptr;
        if (modelA && modelB && tabA && tabCopy) {
            modelA->SetDisplayMode(DisplayMode::Continuous, false);
            modelB->SetDisplayMode(DisplayMode::Continuous, false);
            modelA->SetZoomVirtual(180.f, nullptr);
            modelB->SetZoomVirtual(260.f, nullptr);
            zoomA = modelA->GetZoomVirtual();
            zoomB = modelB->GetZoomVirtual();
            MoveTo(modelA, 1, 0);
            MoveTo(modelB, 1, 0);
            MoveTo(modelA, 2, 0);
            MoveTo(modelB, 1, 0);
            syncCmd = MenuCommand(wa, tabA, WindowCompareMenuAction::ToggleSync);
            WindowCompareHandleCommand(wa->hwndFrame, wa->GetTabIdx(tabA), tabA->filePath, syncCmd);
            Check(gSync.on && !gSync.sameDocument && gSync.aligned && modelA->CurrentPageNo() == 2 &&
                      modelB->CurrentPageNo() == 1,
                  "different files start from the pages already on screen");
            MoveTo(modelA, 2, 0.3f);
            WindowCompareNoteUserScroll(modelA);
            DrainPosted();
            Check(modelA->CurrentPageNo() == 2 && modelB->CurrentPageNo() == 1 &&
                      RatioNear(ReadSyncPos(modelB).ratio, ReadSyncPos(modelA).ratio, 0.12f),
                  "different files follow from the pages where sync was turned on");
            Check(Near((int)modelA->GetZoomVirtual(), (int)zoomA, 1) &&
                      Near((int)modelB->GetZoomVirtual(), (int)zoomB, 1),
                  "aligned follow leaves both zoom levels unchanged");
            MoveTo(modelB, 1, 0);
            WindowCompareNoteUserScroll(modelB);
            DrainPosted();
            Check(modelA->CurrentPageNo() == 2 && ReadSyncPos(modelA).ratio < 0.08f,
                  "the other file can drive back to the starting alignment");
            MoveTo(modelA, 1, 0);
            WindowCompareNoteUserScroll(modelA);
            DrainPosted();
            Check(modelB->CurrentPageNo() == 1, "scrolling toward the start clamps at the first page");

            MoveTo(modelA, 2, 0);
            WindowCompareNoteUserScroll(modelA);
            DrainPosted();
            MoveTo(modelB, 2, 0);
            WindowCompareHandleCommand(wb->hwndFrame, wb->GetTabIdx(tabCopy), tabCopy->filePath, syncCmd);
            WindowCompareHandleCommand(wb->hwndFrame, wb->GetTabIdx(tabCopy), tabCopy->filePath, syncCmd);
            MoveTo(modelA, 2, 0);
            WindowCompareNoteUserScroll(modelA);
            DrainPosted();
            Check(gSync.on && gSync.aligned && modelA->CurrentPageNo() == 2 && modelB->CurrentPageNo() == 2,
                  "turning sync off and on adopts the pages on screen");
            Check(MenuCommand(wa, tabA, WindowCompareMenuAction::ToggleSync) != 0,
                  "the compare menu keeps sync scrolling");
        }
    }

    if (file::Exists(pdfShort)) {
        MainWindow* wshort = CreateAndShowMainWindow(nullptr, true);
        if (wshort && LoadPdf(wshort, pdfShort) && IsMainWindowValid(wa)) {
            ArrangeWindows(wa, wshort, WindowCompareLayout::SideBySide, -1);
            tabA = FindByPath(wa, pdfA);
            WindowTab* tabShort = FindByPath(wshort, pdfShort);
            modelA = tabA ? tabA->AsFixed() : nullptr;
            DisplayModel* modelShort = tabShort ? tabShort->AsFixed() : nullptr;
            if (modelA && modelShort && tabA) {
                modelA->SetDisplayMode(DisplayMode::Continuous, false);
                MoveTo(modelA, 1, 0);
                modelShort->GoToPage(1, false);
                syncCmd = MenuCommand(wa, tabA, WindowCompareMenuAction::ToggleSync);
                WindowCompareHandleCommand(wa->hwndFrame, wa->GetTabIdx(tabA), tabA->filePath, syncCmd);
                MoveTo(modelA, 2, 0.9f);
                WindowCompareNoteUserScroll(modelA);
                DrainPosted();
                Check(modelShort->CurrentPageNo() == 1 && modelShort->PageCount() == 1, "positions clamp at the ends");
            }
            if (gWindows.Size() > 1) {
                CloseWindow(wshort, true, true);
            }
        }
    }

    tabA = FindByPath(wa, pdfA);
    WindowTab* tabOther = IsMainWindowValid(wb) ? wb->CurrentTab() : nullptr;
    if (tabA && tabA->AsFixed() && tabOther && tabOther->AsFixed() && tabA->AsFixed()->PageCount() >= 2 &&
        tabOther->AsFixed()->PageCount() >= 2) {
        ArrangeWindows(wa, wb, WindowCompareLayout::SideBySide, -1);
        TabsSelect(wa, wa->GetTabIdx(tabA));
        TabsSelect(wb, wb->GetTabIdx(tabOther));
        modelA = tabA->AsFixed();
        modelB = tabOther->AsFixed();
        modelA->SetDisplayMode(DisplayMode::Continuous, false);
        modelB->SetDisplayMode(DisplayMode::SinglePage, false);
        MoveTo(modelA, 1, 0);
        modelB->GoToPage(1, false);
        syncCmd = MenuCommand(wa, tabA, WindowCompareMenuAction::ToggleSync);
        WindowCompareHandleCommand(wa->hwndFrame, wa->GetTabIdx(tabA), tabA->filePath, syncCmd);
        MoveTo(modelA, 2, 0);
        WindowCompareNoteUserScroll(modelA);
        DrainPosted();
        Check(gSync.on && modelB->CurrentPageNo() == 2 && modelA->GetDisplayMode() != modelB->GetDisplayMode(),
              "single page and continuous follow by page");
        if (gSync.on) {
            ReloadDocument(wa, false);
            DrainPosted();
            Check(!gSync.on, "reloading a bound document turns sync off");
        }
    } else {
        fprintf(gReport, "INFO single-page and reload checks skipped: the two pdf windows were not available\n");
    }

    tabA = FindByPath(wa, pdfA);
    modelA = tabA ? tabA->AsFixed() : nullptr;
    if (modelA && IsMainWindowValid(wb) && wb->CurrentTab() && wb->CurrentTab()->AsFixed() && gWindows.Size() > 1) {
        ArrangeWindows(wa, wb, WindowCompareLayout::SideBySide, -1);
        TabsSelect(wa, wa->GetTabIdx(tabA));
        modelA = tabA->AsFixed();
        syncCmd = MenuCommand(wa, tabA, WindowCompareMenuAction::ToggleSync);
        WindowCompareHandleCommand(wa->hwndFrame, wa->GetTabIdx(tabA), tabA->filePath, syncCmd);
        if (gSync.on && modelA) {
            WindowCompareNoteUserScroll(modelA);
            CloseWindow(wb, true, true);
            DrainPosted();
            Check(!gSync.on, "closing a window during sync does not crash and clears sync");
        }
    }

    MainWindow* about = CreateAndShowMainWindow(nullptr, true);
    tabA = IsMainWindowValid(wa) ? FindByPath(wa, pdfA) : nullptr;
    const char* imagePath = "C:\\src\\sumatrapdf\\ext\\mujs\\docs\\mujs-logo.png";
    if (file::Exists(imagePath) && IsMainWindowValid(wa) && FindByPath(wa, pdfA)) {
        MainWindow* wimg = CreateAndShowMainWindow(nullptr, true);
        if (wimg && LoadPdf(wimg, imagePath)) {
            ArrangeWindows(wa, wimg, WindowCompareLayout::SideBySide, -1);
            tabA = FindByPath(wa, pdfA);
            WindowTab* tabImg = FindByPath(wimg, imagePath);
            modelA = tabA ? tabA->AsFixed() : nullptr;
            DisplayModel* modelImg = tabImg ? tabImg->AsFixed() : nullptr;
            if (modelA && modelImg && tabA && modelA->PageCount() >= 2) {
                MoveTo(modelA, 1, 0);
                modelImg->GoToPage(1, false);
                syncCmd = MenuCommand(wa, tabA, WindowCompareMenuAction::ToggleSync);
                WindowCompareHandleCommand(wa->hwndFrame, wa->GetTabIdx(tabA), tabA->filePath, syncCmd);
                Check(gSync.on && !gSync.sameDocument && gSync.modelB == modelImg,
                      "a pdf and an image can scroll together");
                MoveTo(modelA, 2, 0);
                WindowCompareNoteUserScroll(modelA);
                DrainPosted();
                Check(modelImg->PageCount() == 1 && modelImg->CurrentPageNo() == 1,
                      "a one-page image stays on its only page");
            }
            if (gWindows.Size() > 1) {
                CloseWindow(wimg, true, true);
            }
        } else {
            fprintf(gReport, "INFO pdf-and-image sync skipped: the image did not open\n");
        }
    }

    if (about && tabA && !ActivePageModel(about)) {
        ArrangeWindows(wa, about, WindowCompareLayout::SideBySide, -1);
        int cmd = MenuCommand(wa, tabA, WindowCompareMenuAction::ToggleSync);
        WindowCompareHandleCommand(wa->hwndFrame, wa->GetTabIdx(tabA), tabA->filePath, cmd);
        Check(!gSync.on, "a window without pages does not turn sync on");
        if (gWindows.Size() > 1) {
            CloseWindow(about, true, true);
        }
    } else if (about) {
        fprintf(gReport, "INFO non-pdf rejection skipped: the new window already had a pdf\n");
        if (gWindows.Size() > 1) {
            CloseWindow(about, true, true);
        }
    }

    tabA = IsMainWindowValid(wa) ? FindByPath(wa, pdfA) : nullptr;
    if (tabA && tabA->AsFixed()) {
        Check(MenuCommand(wa, tabA, WindowCompareMenuAction::OpenFile) != 0, "the compare menu can open a file");
        Check(MenuCommand(wa, tabA, WindowCompareMenuAction::EmptyWindow) != 0,
              "the compare menu can create an empty window");
        int pageBefore = tabA->AsFixed()->CurrentPageNo();
        float zoomBefore = tabA->AsFixed()->GetZoomVirtual();
        HWND seen[16]{};
        int seenCount = 0;
        for (MainWindow* win : gWindows) {
            if (seenCount < dimof(seen)) {
                seen[seenCount++] = win->hwndFrame;
            }
        }
        int emptyCmd = MenuCommand(wa, tabA, WindowCompareMenuAction::EmptyWindow);
        WindowCompareHandleCommand(wa->hwndFrame, wa->GetTabIdx(tabA), tabA->filePath, emptyCmd);
        MainWindow* empty = nullptr;
        for (MainWindow* win : gWindows) {
            bool known = false;
            for (int i = 0; i < seenCount; i++) {
                if (seen[i] == win->hwndFrame) {
                    known = true;
                }
            }
            if (!known) {
                empty = win;
            }
        }
        Check(empty && !HasOpenedDocuments(empty), "a new empty window opens with no document");
        Vec<MainWindow*> spawnedFromMenu;
        CollectSpawned(wa, spawnedFromMenu);
        bool emptyIsSpawned = false;
        for (MainWindow* child : spawnedFromMenu) {
            if (child == empty) {
                emptyIsSpawned = true;
            }
        }
        Check(emptyIsSpawned, "an empty comparison window is remembered as opened from this window");
        if (empty) {
            Rect src = FrameRect(wa->hwndFrame);
            Rect dst = FrameRect(empty->hwndFrame);
            Check(src.x < dst.x && Near(src.y, dst.y, 8), "the empty window is placed to the right of the source");
        }
        DisplayModel* still = tabA->AsFixed();
        Check(still && still->CurrentPageNo() == pageBefore && Near((int)still->GetZoomVirtual(), (int)zoomBefore, 1),
              "the source document stays put when an empty window opens");
        if (empty && gWindows.Size() > 1) {
            CloseWindow(empty, true, true);
        }

        if (file::Exists(pdfShort) && IsMainWindowValid(wa) && FindByPath(wa, pdfA)) {
            tabA = FindByPath(wa, pdfA);
            CompareStart opened;
            opened.sourceFrame = wa->hwndFrame;
            opened.sourceTabIndex = wa->GetTabIdx(tabA);
            opened.sourcePath = tabA->filePath;
            opened.openNewFile = true;
            opened.targetPath = pdfShort;
            opened.layout = WindowCompareLayout::SideBySide;
            StartCompare(opened);
            Check(WaitCompare(), "opening a new file for comparison places both windows");
            MainWindow* openedWin = nullptr;
            for (MainWindow* win : gWindows) {
                if (win != wa && FindByPath(win, pdfShort)) {
                    openedWin = win;
                }
            }
            Check(openedWin && FindByPath(wa, pdfA), "the picked file opens in the other window and the source stays");
            if (openedWin && gWindows.Size() > 1) {
                CloseWindow(openedWin, true, true);
            }
        }

        MainWindow* older = CreateAndShowMainWindow(nullptr, true);
        MainWindow* newer = CreateAndShowMainWindow(nullptr, true);
        if (older && newer && LoadPdf(older, pdfA) && LoadPdf(newer, pdfA) && IsMainWindowValid(wa)) {
            tabA = FindByPath(wa, pdfA);
            WindowTab* tabOlder = FindByPath(older, pdfA);
            WindowTab* tabNewer = FindByPath(newer, pdfA);
            DisplayModel* modelSource = tabA ? tabA->AsFixed() : nullptr;
            DisplayModel* modelOlder = tabOlder ? tabOlder->AsFixed() : nullptr;
            DisplayModel* modelNewer = tabNewer ? tabNewer->AsFixed() : nullptr;
            if (modelSource && modelOlder && modelNewer && tabA && modelSource->PageCount() >= 2) {
                modelSource->SetDisplayMode(DisplayMode::Continuous, false);
                modelOlder->SetDisplayMode(DisplayMode::Continuous, false);
                modelNewer->SetDisplayMode(DisplayMode::Continuous, false);
                MoveTo(modelSource, 1, 0);
                MoveTo(modelOlder, 1, 0);
                MoveTo(modelNewer, 1, 0);
                Check(ArrangeWindows(wa, older, WindowCompareLayout::SideBySide, -1),
                      "an earlier side-by-side window stays available");
                Check(ArrangeWindows(wa, newer, WindowCompareLayout::SideBySide, -1),
                      "a later side-by-side window can open too");
                int cmd = MenuCommand(wa, tabA, WindowCompareMenuAction::ToggleSync);
                WindowCompareHandleCommand(wa->hwndFrame, wa->GetTabIdx(tabA), tabA->filePath, cmd);
                Check(gSync.on && (gSync.modelA == modelNewer || gSync.modelB == modelNewer) &&
                          gSync.modelA != modelOlder && gSync.modelB != modelOlder,
                      "sync follows the latest side-by-side window");
                MoveTo(modelSource, 2, 0);
                WindowCompareNoteUserScroll(modelSource);
                DrainPosted();
                Check(modelNewer->CurrentPageNo() == 2 && modelOlder->CurrentPageNo() == 1,
                      "an earlier side-by-side window stays put while a newer one is bound");
                if (gWindows.Size() > 1) {
                    CloseWindow(newer, true, true);
                }
                Check(!gSync.on, "closing the bound window turns sync off");
                tabA = IsMainWindowValid(wa) ? FindByPath(wa, pdfA) : nullptr;
                modelSource = tabA ? tabA->AsFixed() : nullptr;
                tabOlder = IsMainWindowValid(older) ? FindByPath(older, pdfA) : nullptr;
                modelOlder = tabOlder ? tabOlder->AsFixed() : nullptr;
                if (tabA && modelSource && modelOlder) {
                    MoveTo(modelSource, 1, 0);
                    MoveTo(modelOlder, 1, 0);
                    cmd = MenuCommand(wa, tabA, WindowCompareMenuAction::ToggleSync);
                    WindowCompareHandleCommand(wa->hwndFrame, wa->GetTabIdx(tabA), tabA->filePath, cmd);
                    Check(gSync.on && (gSync.modelA == modelOlder || gSync.modelB == modelOlder),
                          "sync uses the side-by-side window that is still open");
                    MoveTo(modelSource, 2, 0);
                    WindowCompareNoteUserScroll(modelSource);
                    DrainPosted();
                    Check(modelOlder->CurrentPageNo() == 2, "the earlier window follows after the later one is closed");
                }
            }
            if (IsMainWindowValid(older) && gWindows.Size() > 1) {
                CloseWindow(older, true, true);
            }
            if (IsMainWindowValid(newer) && gWindows.Size() > 1) {
                CloseWindow(newer, true, true);
            }
        }

        if (IsMainWindowValid(wa)) {
            MainWindow* kept = CreateAndShowMainWindow(nullptr, true);
            MainWindow* spawned = CreateAndShowMainWindow(nullptr, true);
            if (kept && spawned) {
                ArrangeWindows(wa, kept, WindowCompareLayout::SideBySide, -1);
                RememberSpawned(wa, spawned);
                Vec<MainWindow*> listed;
                CollectSpawned(wa, listed);
                bool keptListed = false;
                bool spawnedListed = false;
                for (MainWindow* child : listed) {
                    if (child == kept) {
                        keptListed = true;
                    }
                    if (child == spawned) {
                        spawnedListed = true;
                    }
                }
                Check(spawnedListed && !keptListed,
                      "only a window opened for comparison is offered for closing together");
                CloseSpawnedChildren(wa);
                Check(!IsMainWindowValid(spawned) && IsMainWindowValid(kept) && IsMainWindowValid(wa),
                      "closing together closes the opened comparison window and leaves the other");
                if (IsMainWindowValid(kept) && gWindows.Size() > 1) {
                    CloseWindow(kept, true, true);
                }
            }
        }
    }
}

bool WindowCompareRunTests(FILE* report) {
    gFails = 0;
    gReport = report;
    gQuiet = true;
    if (!report) {
        return false;
    }
    TestLogic();
    TestLive();
    TestSync();
    fprintf(report, "SUMMARY %s failures=%d\n", gFails ? "FAIL" : "PASS", gFails);
    fflush(report);
    gReport = nullptr;
    return gFails == 0;
}
