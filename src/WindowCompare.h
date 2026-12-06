/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

struct DisplayModel;
struct MainWindow;
struct WindowTab;

enum class WindowCompareLayout {
    SideBySide = 0,
    Stacked = 1,
    DualScreen = 2,
};

// How the two documents become two top-level windows.
enum class WindowComparePrepare {
    Invalid = 0,
    ReuseWindows,
    MoveTargetOut,
    DuplicateSource,
};

struct WindowCompareDoc {
    int windowId = 0;
    int tabIndex = -1;
    const char* path = nullptr;
    bool unsaved = false;
};

struct WindowComparePlan {
    WindowComparePrepare prepare = WindowComparePrepare::Invalid;
    bool activateTarget = false;
    // English source string. Null when the plan can run.
    const char* error = nullptr;
};

// Matches the frame's minimum track size so a half that cannot be shown is rejected.
constexpr int kWindowCompareMinDx = 500;
constexpr int kWindowCompareMinDy = 320;

struct WindowCompareSplit {
    Rect source;
    Rect target;
    bool ok = false;
};

WindowCompareSplit SplitWorkArea(Rect work, WindowCompareLayout layout, int minDx, int minDy);
WindowCompareSplit PlaceOnMonitorWorkAreas(Rect sourceWork, Rect targetWork, int minDx, int minDy);
WindowComparePlan PlanWindowCompare(const WindowCompareDoc& source, const WindowCompareDoc* target,
                                    bool sameDocumentNewWindow);
bool WindowCompareSnapshotMatches(bool exists, const char* livePath, const char* snapPath);
bool WindowCompareDualScreenEnabled(int monitorCount);

// Inserts the tab context-menu entry. The command id is handled by WindowCompareHandleCommand.
void WindowCompareAppendMenu(HMENU popup, MainWindow* win, WindowTab* sourceTab);
// Returns true when cmdId belongs to the comparison menu, including a failed attempt.
bool WindowCompareHandleCommand(HWND sourceFrame, int sourceTabIndex, const char* sourcePath, int cmdId);

// LoadDocumentFinish / load errors / window teardown. Arrangement waits until the target is ready.
void WindowCompareOnDocumentReady(MainWindow* win, const char* path, bool ok);
void WindowCompareOnWindowClosed(MainWindow* win);
// A window that opened comparison windows asks, before it closes, whether to close those too.
void WindowCompareOfferCloseSpawned(MainWindow* win);

// Page sync scrolling for any paginated document. A user scroll notes the model that moved. Layout, zoom, and
// the initial viewport do not. The association lasts for this session only.
void WindowCompareNoteUserScroll(DisplayModel* dm);
void WindowCompareOnViewChanged(MainWindow* win);
void WindowCompareOnDocumentUnloaded(MainWindow* win);
void WindowCompareOnSplitClosing(MainWindow* win);

bool WindowCompareRunTests(FILE* report);
