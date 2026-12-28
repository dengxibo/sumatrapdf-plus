/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

struct AnnotCreateArgs;
class EngineBase;
struct MainWindow;
struct DisplayModel;
struct DocController;
bool IsReadingSplitChecked(MainWindow* win, int command);
DisplayModel* GetPdfSplitDisplayModel(MainWindow* win);
void ShowEpubParagraphLayoutMenu(MainWindow* win);
DocController* GetActivePdfPageController(MainWindow* win);
void ActivatePrimaryPdfPane(MainWindow* win);

#include "OverlayScrollbar.h"

#define CANVAS_CLASS_NAME L"SUMATRA_PDF_CANVAS"
#define FRAME_CLASS_NAME L"SUMATRA_PDF_FRAME"

constexpr int kFrameResizeHitTest = 5;
// Rounded corners clip the outer pixels, so the diagonal resize grab is larger than the edge strip.
int FrameResizeCornerHitTest(HWND hwnd);

extern bool gRedrawLog;
extern bool gOcrAutoBench;
bool RunEpubFontPositionRegression(const char* path);
void NotifyEbookFontViewportPainted(MainWindow* win, bool rendered, bool failed = false);
// A finished font reload can stay on the old frame until some other layout
// (for example dragging the TOC splitter) relayouts the canvas. Call this
// after the new pages are ready, and after a viewport change.
void PresentEbookFontReloadAfterLayout(MainWindow* win);
// EPUB, AZW and classic MOBI: size the page to the window. No-op for PDF and other formats.
void ApplyReadestEbookPage(MainWindow* win);
// automation hook: when set (env SUMATRA_COPY_BENCH=<path>), copy the
// select-all text via the merged-copy path into this file and exit
extern char* gCopyBenchOutPath;
bool IsSidebarSplitterLiveDrag();
// The live-resize mask covers the native scrollbar plus this many client pixels,
// so a themed bar cannot peek out. The selection stroke sits on that edge.
constexpr int kSidebarScrollbarMaskClientOverlap = 2;
bool HandleSidebarSplitterHit(MainWindow* win, HWND sourceHwnd, UINT msg, LPARAM lp);
bool IsSidebarSplitterHit(MainWindow* win, HWND sourceHwnd, POINT screenPoint);
// Grow the ToC sidebar to at least minDx (clamped to half the frame). No-op if already wide enough.
void EnsureSidebarDxAtLeast(MainWindow* win, int minDx);
void SetSidebarColumnDx(MainWindow* win, int dx);

constexpr const char* kWebsiteURL = "https://github.com/dengxibo/sumatrapdf-plus";
constexpr const char* kManualURL = "https://github.com/dengxibo/sumatrapdf-plus/blob/main/docs/plus-manual.md";
constexpr const char* kContributeTranslationsURL = "https://www.sumatrapdfreader.org/docs/Contribute-translation";

#ifndef CRASH_REPORT_URL
#define CRASH_REPORT_URL "https://www.sumatrapdfreader.org/docs/Contribute-to-SumatraPDF"
#endif

// scrolls half a page down/up (needed for Shift+Up/Down)
#define SB_HALF_PAGEUP (WM_USER + 102)
#define SB_HALF_PAGEDOWN (WM_USER + 103)

constexpr int kHideCursorTimerID = 3;
constexpr int kHideCursorDelayInMs = 3000;

#define REPAINT_TIMER_ID 1
#define REPAINT_MESSAGE_DELAY_IN_MS 1000

#define AUTO_RELOAD_TIMER_ID 5
#define AUTO_RELOAD_DELAY_IN_MS 100

#define REFLOW_THEME_RETRY_TIMER_ID 9
#define REFLOW_THEME_RETRY_DELAY_IN_MS 50

#define READ_ALOUD_HIGHLIGHT_TIMER_ID 8
#define READ_ALOUD_HIGHLIGHT_DELAY_IN_MS 80

#define HOME_SCROLL_TIMER_ID 7
#define HOME_SCROLL_TIMER_MS 16

// permissions that can be revoked through sumatrapdfrestrict.ini or the -restrict command line flag
enum class Perm : uint {
    // enables Update checks, crash report submitting and hyperlinks
    InternetAccess = 1 << 0,
    // enables opening and saving documents and launching external viewers
    DiskAccess = 1 << 1,
    // enables persistence of preferences to disk (includes the Frequently Read page and Favorites)
    SavePreferences = 1 << 2,
    // enables setting as default viewer
    RegistryAccess = 1 << 3,
    // enables printing
    PrinterAccess = 1 << 4,
    // enables image/text selections and selection copying (if permitted by the document)
    CopySelection = 1 << 5,
    // enables fullscreen and presentation view modes
    FullscreenAccess = 1 << 6,
    // enables all of the above
    All = 0x0FFFFFF,
    // set if either sumatrapdfrestrict.ini or the -restrict command line flag is present
    RestrictedUse = 0x1000000,
};

inline constexpr Perm operator|(Perm lhs, Perm rhs) {
    using T = std::underlying_type_t<Perm>;
    return static_cast<Perm>(static_cast<T>(lhs) | static_cast<T>(rhs));
}

inline constexpr Perm operator&(Perm lhs, Perm rhs) {
    using T = std::underlying_type_t<Perm>;
    return static_cast<Perm>(static_cast<T>(lhs) & static_cast<T>(rhs));
}

inline constexpr Perm operator<<(Perm lhs, uint rhs) {
    using T = std::underlying_type_t<Perm>;
    return static_cast<Perm>(static_cast<T>(lhs) << static_cast<T>(rhs));
}

inline constexpr Perm operator~(Perm lhs) {
    using T = std::underlying_type_t<Perm>;
    T v = static_cast<T>(lhs);
    v = ~v;
    return static_cast<Perm>(v);
}

struct Favorites;
struct FileHistory;
struct Annotation;
struct MainWindow;
struct NotificationWnd;
struct RenderCache;
struct WindowTab;
struct LabelWithCloseWnd;
struct SessionData;
struct Flags;

// all defined in SumatraPDF.cpp
extern Flags* gCli;
extern bool gShowFrameRate;

extern const char* gPluginURL;
extern bool gMyWindowWasEmbedded;
extern Favorites gFavorites;
extern WNDPROC DefWndProcCloseButton;
extern RenderCache* gRenderCache;

extern bool gSupressNextAltMenuTrigger;
extern HCURSOR gCursorDrag;
extern bool gCrashOnOpen;
extern HWND gLastActiveFrameHwnd;

// Process one message like the main loop (including global Ctrl+F). Returns false on WM_QUIT.
bool PumpAppMessage(MSG& msg);

struct DocController;
extern DocController* gMostRecentlyOpenedDoc;

struct DocControllerCallback;
DocControllerCallback* CreateControllerCallbackHandler(MainWindow* win);

#define gPluginMode (gPluginURL != nullptr)

bool NeedsWindowEmbeddingHacks();
bool SettingsUseTabs();
bool SettingsRestoreSession();
bool SettingsRememberOpenedFiles();

void InitializePolicies(bool restrict);
void RestrictPolicies(Perm revokePermission);
bool HasPermission(Perm permission);
bool CanAccessDisk();
bool AnnotationsAreDisabled();
bool IsUIRtl();
void SaveSearchablePdfAs(MainWindow* win, bool extractTocWhenDone = false);
bool ConfirmOcrAutoSave(MainWindow* win);
bool SumatraLaunchBrowser(const char* url);
void OpenPlusManual();
void OpenPlusShortcuts();
bool OpenFileExternally(const char* path);
void CloseCurrentTab(MainWindow* win, bool quitIfLast);
void CloseTab(WindowTab* tab, bool quitIfLast);
// true if read aloud was paused and can be resumed in this tab
bool CanContinueReadAloud(WindowTab* tab);
void ReadAloudPauseRememberPos();
void ReadAloudContinueInTab(WindowTab* tab);
// empty-canvas double-click while read-aloud is active: pause, then continue
bool ReadAloudHandleCanvasDoubleClick(MainWindow* win);
WindowTab* GetReadAloudSourceTab();
void ReadAloudOnOcrPageReady(EngineBase* engine, int pageNo);
void ReadAloudResumeIfIdle(WindowTab* tab);

constexpr UINT CmdTtsVoiceDefault = 0x7100;
constexpr UINT CmdTtsVoiceFirst = 0x7101;
constexpr UINT CmdTtsVoiceLast = 0x71ff;
constexpr UINT CmdTtsMenuReadCurrentPage = 0x7200;
constexpr UINT CmdTtsMenuContinueReading = 0x7201;
constexpr UINT CmdTtsMenuReadSelection = 0x7202;
constexpr UINT CmdTtsMenuPauseReading = 0x7203;
constexpr UINT CmdTtsMenuReadFromCursor = 0x7204;
constexpr UINT CmdTtsMenuStopReading = 0x7205;
constexpr UINT CmdTtsVoiceSmartBilingual = 0x7206;
constexpr UINT CmdTtsSmartBilingualSettings = 0x7207;
constexpr UINT CmdTtsVoiceSmartOnlineBilingual = 0x7208;
constexpr UINT CmdTtsSmartOnlineBilingualSettings = 0x7209;
constexpr UINT CmdTtsVoiceMultilingual = 0x720A;
constexpr UINT CmdTtsMultilingualSettings = 0x720B;
// Global speed menu: separate Chinese / English rates
constexpr UINT CmdTtsSpeedZhFirst = 0x7310;
constexpr UINT CmdTtsSpeedZhLast = 0x7316;
constexpr UINT CmdTtsSpeedZhCustom = 0x7317;
constexpr UINT CmdTtsSpeedEnFirst = 0x7320;
constexpr UINT CmdTtsSpeedEnLast = 0x7326;
constexpr UINT CmdTtsSpeedEnCustom = 0x7327;

// pseudo voice ids stored in prefs: smart bilingual modes pick a Chinese or
// English voice per text chunk instead of using a single fixed voice
constexpr const char* kTtsSmartBilingualVoiceId = "smart:zh-en";
constexpr const char* kTtsSmartOnlineBilingualVoiceId = "smart-online:zh-en";
constexpr const char* kTtsMultilingualVoiceId = "online:multilingual";

void RebuildReadAloudMenu(MainWindow* win, HMENU menu, bool useContextMenuCursorPoint = false);
HMENU BuildOcrToolbarMenu(MainWindow* win);
bool HandleReadAloudMenuCommand(MainWindow* win, int cmdId);
// Settings > Read Aloud page; changes are applied on OK only
void ReadAloudSettingsPageInit(HWND hDlg);
void ReadAloudSettingsPageOnCommand(HWND hDlg, int id, int code);
bool ReadAloudSettingsPageDrawItem(DRAWITEMSTRUCT* dis);
// id of the first control with an invalid value, 0 if all are valid
bool ReadAloudSettingsPageNeedsOfflineVoice(HWND hDlg);
void ReadAloudSettingsPageApply(HWND hDlg);
void ReadAloudSettingsPageDestroy();
bool CanCloseWindow(MainWindow* win);
void CloseWindow(MainWindow* win, bool quitIfLast, bool forceClose);
void SetSidebarVisibility(MainWindow* win, bool tocVisible, bool showFavorites, bool relayout = true);
bool ResolveRestoredSidebarVisibility(WindowTab* tab, bool showToc);
void RememberFavTreeExpansionState(MainWindow* win);
void LayoutTreeContainer(LabelWithCloseWnd* l, HWND hwndTree);
void AdvanceFocus(MainWindow* win);
void SetCurrentLanguageAndRefreshUI(const char* langCode);
void UpdateDocumentColors(bool rerender = true, bool updateReflowDocuments = true);
void UpdateAfterEbookLayoutChange();
void RequestEbookFontSizeChange(MainWindow* win, int direction);
void UpdateFixedPageScrollbarsVisibility();

// scrollbar mode values: "windows\0smart\0overlay\0hidden\0"
constexpr int kScrollbarWindows = 0;
constexpr int kScrollbarSmart = 1;
constexpr int kScrollbarOverlay = 2;
constexpr int kScrollbarHidden = 3;
extern SeqStrings gScrollbarModeNames;
int ScrollbarModeFromPrefs();

bool ScrollbarsUseOverlay();
void UpdateTabFileDisplayStateForTab(WindowTab* tab);
void ReloadDocument(MainWindow* win, bool autoRefresh);
void ReloadDocumentPreservingScroll(MainWindow* win);
void ApplyTabReloadOnFocus(MainWindow* win, WindowTab* tab, bool autoRefresh);
void RemapAnchorsAfterReflow(WindowTab* tab, MainWindow* win);
void ToggleFullScreen(MainWindow* win, bool presentation = false);
void OnCaptionDoubleClick(MainWindow* win);
void RelayoutWindow(MainWindow* win);
void SyncMenuBarForTabsInTitlebar(MainWindow* win);
void SyncMainWindowForNoTabsInTitlebar(MainWindow* win);
MainWindow* DuplicateTabInNewWindow(WindowTab* tab, bool showWin = true);
void CopyFilePath(WindowTab*);
bool SwitchCurrentTabToSavedFile(MainWindow* win, const char* destPath, const char* replaceFromTemp = nullptr);

// note: background tabs are only searched if focusTab is true
MainWindow* FindMainWindowByFile(const char* file, bool focusTab);
MainWindow* FindMainWindowBySyncFile(const char* file, bool focusTab);
WindowTab* FindTabByFile(const char* file);
void SelectTabInWindow(WindowTab*);

class EngineBase;
struct DocController;
struct FileArgs;

// LoadDocument carries a lot of state, this holds them in one place
struct LoadArgs {
    explicit LoadArgs(const char* origPath, MainWindow* win);
    ~LoadArgs();
    LoadArgs(const LoadArgs&) = delete;
    LoadArgs& operator=(const LoadArgs&) = delete;

    const char* FilePath() const;
    void SetFilePath(const char* path);
    LoadArgs* Clone();

    // we don't own those values
    EngineBase* engine = nullptr;
    MainWindow* win = nullptr;

    bool showWin = true;
    bool forceReuse = false;
    // over-writes placeWindow and other flags and forces no changing
    // of window location after loading
    bool noPlaceWindow = false;

    // for internal use
    bool isNewWindow = false;
    bool placeWindow = true;
    // TODO: this is hacky. I save prefs too frequently. Need to go over
    // and rationalize all SaveSettings() calls
    bool noSavePrefs = false;

    bool lazyLoad = false;
    bool async = false;
    // When true, LoadDocument loads on the calling thread (needed for link navigation).
    bool syncLoad = false;
    // Show a determinate startup bar until a progressive ebook publishes its first batch.
    bool showLoadingProgress = false;
    bool activateExisting = false;
    // Set when this load added a document tab. Load finish then closes the
    // leftmost document tab if MaxOpenDocuments is exceeded.
    bool enforceOpenLimit = false;
    // Session restore must reopen every saved tab, even past MaxOpenDocuments.
    bool sessionRestore = false;

    DocController* ctrl = nullptr;

    FileArgs* fileArgs = nullptr;

    // Owned by this LoadArgs. Clone() deep-copies it. Freed in the destructor
    // unless a finish handler has taken it (and nulled this pointer).
    TabState* tabState = nullptr;

  private:
    AutoFreeStr fileName;
};

struct PasswordUI;

// User-initiated open: focus an already-open tab unless Ctrl is held.
void SetUserOpenActivateExisting(LoadArgs& args);

MainWindow* LoadDocument(LoadArgs* args);
MainWindow* LoadDocumentFinish(LoadArgs* args);
void StartLoadDocument(LoadArgs* args);
// Owned path from the standard Open dialog. Null when the user cancels or disk access is blocked.
char* PickCompareDocumentPath(HWND owner);
MainWindow* CreateAndShowMainWindow(SessionData* data = nullptr, bool showWin = true);
// A drag can finalize its grab-point geometry before the first visible paint.
// cloakFirstPaint keeps the window cloaked through that paint. The caller uncloaks
// after it has restored z-order, so the first frame the user sees is already themed.
// A normal first show also cloaks until the custom caption replaces the standard
// frame, then uncloaks itself.
void ShowMainWindow(MainWindow* win, int windowState, const Func0* beforeFirstPaint = nullptr,
                    bool cloakFirstPaint = false);
DocController* CreateControllerForEngineOrFile(EngineBase* engine, const char* path, PasswordUI* pwdUI,
                                               MainWindow* win);

uint MbRtlReadingMaybe();
void MessageBoxWarning(HWND hwnd, const char* msg, const char* title = nullptr);
void UpdateCursorPositionHelper(MainWindow* win, Point pos, NotificationWnd* wnd);
void EnterFullScreen(MainWindow* win, bool presentation = false);
// toMaximized leaves fullscreen directly into a maximized window.
// Otherwise the window returns to the size it had before fullscreen.
void ExitFullScreen(MainWindow* win, bool toMaximized = false);
int FullscreenToolbarWindowButtonsDx(MainWindow* win);
void LayoutFullscreenToolbarWindowButtons(MainWindow* win);
void PaintFullscreenToolbarWindowButtons(MainWindow* win, HDC hdc);
bool OnFullscreenToolbarWindowButtonMsg(MainWindow* win, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
void UpdateWindowCaptionButtonTooltips(MainWindow* win);
void SetCurrentLang(const char* langCode);
void RebuildMenuBarForWindow(MainWindow* win);
void DeleteMainWindow(MainWindow* win);
void SwitchToDisplayMode(MainWindow* win, DisplayMode displayMode, bool keepContinuous = false);
void MainWindowRerender(MainWindow* win, bool includeNonClientArea = false);
// Repaint annotation overlays on the current page bitmap. Does not drop
// cached tiles, so a newly drawn stroke stays on screen.
void RefreshAnnotationOverlay(MainWindow* win);
void MainWindowRerenderAnnotationChange(MainWindow* win, int pageNo, Annotation* overlayAnnot = nullptr);
// Keep a stand-in on the page until the tile that includes this annotation is ready.
void MarkPdfAnnotationStandIn(WindowTab* tab, Annotation* annot);
// A resize-drag render finished. Start the next one if the frame moved again.
void ContinueAnnotationResizeRender(DisplayModel* dm, int pageNo);
LRESULT CALLBACK WndProcSumatraFrame(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
void ShutdownCleanup();
bool DocIsSupportedFileType(Kind);
TempStr GetLogFilePathTemp();
void ShowErrorLoadingNotification(MainWindow* win, const char* path, bool noSavePrefs);
void RequestHomePageThumbnail(FileState* fs);
void SumatraOpenPathInDefaultFileManager(const char* path);
void SmartZoom(MainWindow* win, float factor, Point* pt, bool smartZoom);
void ShowZoomNotification(MainWindow* win, float zoomLevel);
TempStr GetNotImportantDataDirTemp();
TempStr GetCrashInfoDirTemp();
TempStr GetVerDirNameTemp(const char* prefix);
