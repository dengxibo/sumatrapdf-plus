/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

struct DoubleBuffer;
struct Edit;
struct LinkHandler;
struct StressTest;
class SumatraUIAutomationProvider;
struct FrameRateWnd;
struct LabelWithCloseWnd;
struct Splitter;
struct Tooltip;
struct TreeView;
struct TabsCtrl;
struct TocTree;
struct SelectionToolbar;
struct DisplayFilterPanel;
struct FindBarWnd;
struct FindWindowWnd;
struct EbookAnnotation;
struct FindWindowWnd;
struct TocCalibBar;

// one search match with a text snippet around it, for the floating results list
struct FindMatch {
    int startPage = 0;
    int startGlyph = 0;
    int endPage = 0;
    int endGlyph = 0;
    char* snippet = nullptr;    // UTF-8, owned (freed when findMatches is rebuilt)
    int snippetMatchStart = -1; // byte range of this result's match inside snippet
    int snippetMatchEnd = -1;
    float relevance = 0; // BM25 result order; zero for exact matches
    int relatedPreviewGlyph = -1;
};

// factor by how large the non-maximized caption should be in relation to the tabbar
#define kCaptionTabBarDyFactor 1.0f

// gap in pixels between top of caption and tabs; this area allows dragging the window
#define kCaptionTopPadding 8

enum CaptionButtons {
    CB_BTN_FIRST = 0,
    CB_MINIMIZE = CB_BTN_FIRST,
    CB_MAXIMIZE,
    CB_RESTORE,
    CB_FULLSCREEN,
    CB_CLOSE,
    CB_MENU,
    CB_BTN_COUNT
};

struct ButtonInfo {
    int id = -1; // CaptionButtons value
    Rect rect{};
    bool highlighted = false;
    bool pressed = false;
    bool inactive = false;
    bool visible = true;
    ButtonInfo() = default;
};

struct IPageElement;
struct PageDestination;
struct TocItem;
struct DocController;
struct DocControllerCallback;
struct ChmModel;
struct DisplayModel;
struct WindowTab;

struct Annotation;
struct ILinkHandler;

// Current action being performed with a mouse
enum class MouseAction {
    None = 0,
    Dragging,
    Selecting,
    Scrolling,
    SelectingText,
    CreatingAnnotation,
    OcrRegion,
    ImageRegion
};

enum PresentationMode {
    PM_DISABLED = 0,
    PM_ENABLED,
    PM_BLACK_SCREEN,
    PM_WHITE_SCREEN
};

enum class UiMenuDocKind {
    None = 0,
    About,
    Chm,
    Fixed,
};

// WM_GESTURE handling
struct TouchState {
    bool panStarted = false;
    POINTS panPos{};
    int panScrollOrigX = 0;
    float zoomIntermediate = 0;
};

/* Describes position, the target (URL or file path) and infotip of a "hyperlink" */
struct StaticLink {
    Rect rect;
    char* target = nullptr;
    char* tooltip = nullptr;

    explicit StaticLink(Rect rect, const char* target, const char* infotip = nullptr);
    StaticLink() = default;
    ~StaticLink();
};

/* Describes information related to one window with (optional) a document
   on the screen */
struct MainWindow {
    explicit MainWindow(HWND hwnd);
    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;
    ~MainWindow();

    // TODO: error windows currently have
    //       !IsAboutWindow() && !IsDocLoaded()
    //       which doesn't allow distinction between PDF, XPS, etc. errors
    bool IsCurrentTabAbout() const;
    bool IsDocLoaded() const;
    bool HasDocsLoaded() const;

    DisplayModel* AsFixed() const;
    ChmModel* AsChm() const;

    // TODO: use CurrentTab()->ctrl instead
    DocController* ctrl = nullptr; // owned by CurrentTab()

    WindowTab* currentTabTemp = nullptr; // points into tabs
    WindowTab* CurrentTab() const;
    int TabCount() const;
    Vec<WindowTab*> Tabs() const;
    WindowTab* GetTab(int idx) const;
    int GetTabIdx(WindowTab*) const;

    HWND hwndFrame = nullptr;
    HWND hwndCanvas = nullptr;
    HWND hwndPdfSplit = nullptr;

    HWND hwndReBar = nullptr;
    HWND hwndToolbar = nullptr;
    HWND hwndMenuReBar = nullptr;
    HWND hwndMenuToolbar = nullptr;
    HWND hwndFindEdit = nullptr;
    FindBarWnd* findBar = nullptr;
    FindWindowWnd* findWindow = nullptr;
    // Permanent toolbar search box (right side). Not the old docked overlay.
    HWND hwndToolbarFind = nullptr;
    Vec<int> toolbarOverflow;
    bool toolbarLayoutBusy = false;
    int toolbarDpi = 96;
    int toolbarMetricsDpi = 96;
    Size toolbarBasePadding;
    Size toolbarBaseSpacing;
    int toolbarPageSlotX = -1;
    // Kept for compatibility with toolbar theming code; the floating bar owns
    // the actual edit control.
    HWND hwndFindLabel = nullptr;
    HWND hwndFindBg = nullptr;
    HWND hwndPageEdit = nullptr;
    HWND hwndPageBg = nullptr;
    HWND hwndPageTotal = nullptr;

    // state related to table of contents (PDF bookmarks etc.)
    HWND hwndTocBox = nullptr;
    UINT_PTR tocBoxSubclassId = 0;
    UINT_PTR tocTreeSubclassId = 0;

    LabelWithCloseWnd* tocLabelWithClose = nullptr;
    HWND hwndSidebarThumbs = nullptr;
    HWND hwndAiSidebar = nullptr;
    // Last non-AI sidebar width, and the AI page width. AI width is runtime only.
    int plainSidebarDx = 0;
    int aiSidebarDx = 0;
    bool sidebarWidthIsAi = false;
    Edit* tocFilterEdit = nullptr;
    // Search text kept per sidebar view: 0 bookmarks, 1 thumbnails, 2 favorites.
    AutoFreeStr sidebarFindText[3];
    int sidebarFindBound = -1;
    TreeView* tocTreeView = nullptr;
    TocTree* tocFilteredTree = nullptr;
    TocCalibBar* tocCalibBar = nullptr;

    // Acrobat-style multi-select overlay (Win32 TreeView is single-select).
    Vec<int> tocSelectedIds;
    int tocAnchorId = 0;
    bool tocSuppressGoTo = false;
    bool tocLabelEditFromF2 = false;
    HTREEITEM tocLabelEditItem = nullptr;
    bool tocSelectionOwned = false;
    bool tocDragArmed = false;
    bool tocDragging = false;
    bool tocDragWasSelected = false;
    POINT tocDragStart{};
    int tocDragItemId = 0;
    int tocRenameItemId = 0;
    bool tocRenameClickWasSelected = false;
    bool tocRenameSuppress = false;
    HTREEITEM tocDropItem = nullptr;
    int tocDropPos = 1; // 0=Before, 1=After, 2=Child

    // whether the current tab's ToC has been loaded into the tree
    bool tocLoaded = false;
    // whether the ToC sidebar is currently visible
    bool tocVisible = false;
    // set to temporarily disable UpdateTocSelection
    bool tocKeepSelection = false;
    int tocLastSyncedPageNo = 0;

    // state related to favorites
    HWND hwndFavBox = nullptr;
    LabelWithCloseWnd* favLabelWithClose = nullptr;
    TreeView* favTreeView = nullptr;
    Vec<FileState*> expandedFavorites;

    // vertical splitter for resizing left side panel
    Splitter* sidebarSplitter = nullptr;
    // Covers native TreeView scrollbars during a live sidebar resize without
    // changing their non-client layout.
    HWND hwndTocScrollbarMask = nullptr;
    HWND hwndFavScrollbarMask = nullptr;

    // horizontal splitter for resizing favorites and bookmars parts
    Splitter* favSplitter = nullptr;

    TabsCtrl* tabsCtrl = nullptr;
    bool tabsVisible = false;
    bool tabsInTitlebar = false;
    // keeps the sequence of tab selection. This is needed for restoration
    // of the previous tab when the current one is closed. (Points into tabs.)
    Vec<WindowTab*>* tabSelectionHistory = nullptr;

    ButtonInfo captionBtn[CB_BTN_COUNT];
    bool isMenuOpen = false;
    Rect captionRect{};
    // Tooltips for minimize / maximize / fullscreen / close. The host is the
    // frame in a normal window and the toolbar while fullscreen.
    Tooltip* windowBtnTip = nullptr;
    HWND windowBtnTipHost = nullptr;
    int windowBtnTipId[CB_BTN_COUNT] = {};

    Tooltip* infotip = nullptr;

    HMENU menu = nullptr;

    DoubleBuffer* buffer = nullptr;

    MouseAction mouseAction = MouseAction::None;
    bool dragRightClick = false; // if true, drag was initiated with right mouse click
    bool dragStartPending = false;
    bool textDragPending = false;  // true when mouse down on selected text, waiting for drag
    bool imageDragPending = false; // true when mouse down on image, waiting for drag
    IPageElement* imageDragElement = nullptr;

    /* when dragging the document around, this is previous position of the
       cursor. A delta between previous and current is by how much we
       moved */
    Point dragPrevPos;
    /* when dragging, mouse x/y position when dragging was started */
    Point dragStart;
    // Page where a left- or right-button pan started. The drag stays on that page.
    int dragPanPageNo = 0;

    Size annotationBeingMovedSize;
    Point annotationBeingMovedOffset;
    HBITMAP bmpMovePattern = nullptr;
    HBRUSH brMovePattern = nullptr;
    Annotation* annotationBeingDragged = nullptr;
    EbookAnnotation* ebookAnnotationBeingDragged = nullptr;
    EbookAnnotation* ebookAnnotationDragPending = nullptr;

    // Vars for resizing annotations
    int resizeHandle = 0; // ResizeHandle enum casted to int
    bool annotationBeingResized = false;
    RectF annotationOriginalRect;
    // While a resize drag is active, at most one page render is in flight.
    // Further moves only move the frame until that render finishes.
    int annotResizeSerial = 0;
    int annotResizeSubmitted = 0;
    bool annotResizeFlight = false;
    // Live shape drawn in the frame. The page bitmap stays as it was at
    // mouse-down so a slow dark render cannot leave the circle behind the frame.
    bool annotResizePreview = false;
    Annotation* annotResizePreviewAnnot = nullptr;
    HBITMAP annotResizeBg = nullptr;
    Rect annotResizeBgRect;
    HBITMAP annotResizeShape = nullptr;
    Rect annotResizeShapeRect;
    // Live move. The captured shape follows the cursor; the page is updated on mouse-up.
    bool annotMovePreview = false;
    bool annotMovePatternOn = false;
    bool annotMovePreviewFailed = false;
    Rect annotMoveDest;
    Point annotMoveGrab;

    // Toolbar quick-annotation tool (CmdCreateAnnotSquare etc.; 0 = inactive)
    int annotCreateToolCmd = 0;
    bool annotCreateToolLocked = false;
    // Previous toolbar press, so a second press inside the system double-click
    // time locks the tool the same way Ctrl+click does.
    int annotCreateToolClickCmd = 0;
    DWORD annotCreateToolClickTick = 0;
    Point annotCreateDragStart;
    Vec<PointF> annotCreateInkPoints;
    // Polyline draft stays on this page until Enter or a double-click commits it.
    int annotCreatePolyPage = 0;
    bool annotCreatePolyIgnoreUp = false;
    bool annotCreatePolyRightClick = false;
    bool ocrRegionPending = false;
    bool imageRegionPending = false;
    bool imageRegionForAskAi = false;
    int imageRegionPageNo = 0;
    WindowTab* imageRegionTab = nullptr; // borrowed only while the mouse is captured
    // True when OCR region drag was started with Alt+LMB (temporary tool), not sticky mode.
    bool ocrRegionFromModifier = false;

    /* when moving the document by smooth scrolling, this keeps track of
       the speed at which we should scroll, which depends on the distance
       of the mouse from the point where the user middle clicked. */
    int xScrollSpeed = 0;
    int yScrollSpeed = 0;

    // true while selecting and when CurrentTab()->selectionOnPage != nullptr
    bool showSelection = false;
    // selection rectangle in screen coordinates (only needed while selecting)
    Rect selectionRect;
    // size of the current rectangular selection in document units
    SizeF selectionMeasure;

    // a list of static links (mainly used for About and Frequently Read pages)
    Vec<StaticLink*> staticLinks;

    // home page thumbnail scrolling
    int homePageScrollY = 0;
    int homePageScrollTargetY = 0;
    int homePageMaxScrollY = 0;
    int homePageThumbsVisibleDy = 0;
    Rect homePageThumbsArea;
    int homePageThumbsStartX = 0;
    int homePageThumbsTopY = 0;
    int homePageThumbsCols = 0;
    int homePageThumbDx = 0;
    int homePageThumbDy = 0;
    int homePageRowDy = 0;
    int homePageColDx = 0;
    bool homePageListView = false;
    int homePagePaintScrollY = 0;
    bool homePageBlitScrollReady = false;
    AutoFreeStr homePageHoverPath;
    Vec<FileState*> homePageFileStates;
    Vec<char*> homePageSelPaths;
    int homePageSelAnchor = -1;
    StrVec homePageFilterWords;
    Vec<u8> homePageHighlighted;
    UINT_PTR homePageScrollTimer = 0;

    // home page search filter
    HWND hwndHomeSearch = nullptr;

    bool isToolbarVisible = false;
    // Fullscreen auto-hide draws the rebar over the page. Layout does not reserve its height.
    bool fullscreenToolbarOverlay = false;
    DWORD fullscreenToolbarOutsideTick = 0;
    bool isFullScreen = false;
    UiMenuDocKind uiMenuDocKind = UiMenuDocKind::None;
    PresentationMode presentation = PM_DISABLED;
    int windowStateBeforePresentation = 0;
    bool suppressFrameRedraw = false;
    bool inSizeMove = false;
    // Set when the user picks single or facing for this document. The window
    // page then keeps that column count instead of the 720px rule.
    bool changingEbookFitPreset = false;
    // Set while the split divider is down. Painting stretches a frozen frame
    // so fit-width zooms live without relayouting on every pixel.
    bool pdfSplitDividerDragging = false;
    // After the divider is released, the first paint must cover the whole pane.
    // A page-sized update leaves the scaled drag frame beside the new page.
    bool pdfSplitSettlePaint = false;
    DoubleBuffer* pdfSplitDragFrame = nullptr;
    // Preserve the tab grab point throughout a detached-window move, including
    // native move-loop adjustments and monitor DPI changes.
    bool tabDragActive = false;
    bool tabDragPositioning = false;
    Point tabDragGrabOffset;
    int tabDragSourceDpi = 96;
    bool tabDragAnchorValid = false;
    Point tabDragFrameOffset;
    Rect tabDragAnchorTabRect;

    long nonFullScreenWindowStyle = 0;
    Rect nonFullScreenFrameRect;
    // True when fullscreen was entered from a maximized window.
    bool fullscreenRestoreMaximized = false;
    // Close from fullscreen must keep WIN_STATE_FULLSCREEN. Later teardown
    // that leaves fullscreen must not overwrite it.
    bool preserveSavedWindowState = false;

    Rect canvasRc; // size of the canvas (excluding any scroll bars)

    // state snapshot used to skip redundant RelayoutFrame calls
    struct LayoutState {
        Rect rc;
        int presentation = 0;
        bool tabsInTitlebar = false;
        bool isFullScreen = false;
        bool tabsVisible = false;
        bool isToolbarVisible = false;
        bool tocVisible = false;
        bool showFavorites = false;
        bool showMenuBarRebar = false;
        bool hasFileTabs = false;
    };
    LayoutState lastLayoutState;

    // Coalesce bursts of TOC splitter mouse moves into one layout pass.
    int pendingSidebarDx = -1;
    bool sidebarRelayoutPending = false;

    // last known DPI of hwndFrame; used to refresh UI after display topology changes
    int frameDpi = 0;
    int tocSidebarDpi = 0;
    int favSidebarDpi = 0;
    bool tocDpiRecreatePending = false;
    bool favDpiRecreatePending = false;
    bool deferDpiChromeRefresh = false;
    bool dpiChromeRefreshPending = false;

    int currPageNo = 0; // cached value, needed to determine when to auto-update the ToC selection

    // overlay scrollbars (used when scrollbars mode is "smart" or "overlay")
    struct OverlayScrollbar* overlayScrollV = nullptr;
    struct OverlayScrollbar* overlayScrollH = nullptr;

    int wheelAccumDelta = 0;
    int wheelPixelRemainder = 0;
    int wheelScrollLinesSetting = 0;
    // Touchpad and trackpoint scrolling repeat while held. One page per press.
    DWORD edgePageTurnTick = 0;
    // Ctrl/right-button wheel zoom: coalesce a flick into one SetZoomVirtual
    bool wheelZoomPending = false;
    bool wheelZoomApplying = false;
    int wheelZoomRemainder = 0;
    float wheelZoomTarget = 0;
    Point wheelZoomPt{};
    DWORD wheelZoomLastMsgTime = 0;
    int wheelZoomCoalesced = 0;
    UINT_PTR delayedRepaintTimer = 0;

    HANDLE printThread = nullptr;
    bool printCanceled = false;

    HANDLE findThread = nullptr;
    bool findCancelled = false;
    bool findMatchCase = false;
    bool findRelatedSearch = false; // session-only related search mode
    bool findMatchWholeWord = false;
    // true after the user edits the find text and before they press Enter to search
    bool findEnterPending = false;
    bool findResultsDismissed = false;
    // animated status while find/count runs: "." -> ".." -> "..."
    bool findStatusAnimating = false;
    int findStatusDotPhase = 0;
    // 1-based index of the highlighted match shown in the status bar during search
    int findStatusCurrentIndex = 0;
    int findCountLatestFound = 0; // running total from the count worker (UI reads)
    volatile LONG findCountAnimTaskPending = 0;

    // find bar "n / m" match counter (see SearchAndDDE.cpp). The positions of all
    // matches for findCountText are cached so prev/next is instant; a background
    // thread (re)builds the cache when the search term or match-case changes.
    HANDLE findCountThread = nullptr;
    LONG findCountEpoch = 0;
    WCHAR* findCountText = nullptr;
    bool findCountMatchCase = false;
    bool findCountMatchWholeWord = false;
    bool findCountValid = false;
    bool findCountPartial = false;     // valid for loaded pages, but the ebook is still growing
    int findCountPageLimit = 0;        // dm->PageCount() when the cache was built
    int findCountStartPage = 1;        // page the scan started from
    int findCountContinuationPage = 0; // earliest boundary candidate to rescan when pages grow
    u32 findCountTextCacheGeneration = 0;
    // after a finished count: jump to the first document-order match on/after this page
    int findPendingFromPage = 0;
    // Next/Prev clicks that arrived before the count cache could step. Applied
    // once the current match is known, so a click is never only "fill in n".
    int findPendingNavDelta = 0;
    void* findCountEngine = nullptr; // engine the cache was built for (compared, never deref'd)
    // (page<<32 | startOffset) of each match, in document order after the count finishes
    Vec<u64> findCountPositions;
    // a newer count request that arrived while a scan was running; the running
    // worker picks it up when it finishes (coalesces rapid typing to one scan)
    WCHAR* findCountPendingText = nullptr;
    bool findCountPendingMatchCase = false;
    bool findCountPendingMatchWholeWord = false;
    // per-match positions (and optional snippets for the floating results list);
    // per-match snippets for the floating results list (see SearchAndDDE.cpp)
    Vec<FindMatch> findMatches;
    bool findCountHasSnippets = false;

    ILinkHandler* linkHandler = nullptr;
    IPageElement* linkOnLastButtonDown = nullptr;
    // OCR selection owns this gesture even if release lands outside its glyphs.
    bool ocrImageLinkSelection = false;
    AutoFreeStr urlOnLastButtonDown;
    Annotation* annotationUnderCursor = nullptr;
    // highlight rectangle for element under cursor during context menu (in page coordinates)
    RectF contextMenuHighlightRect{};
    int contextMenuHighlightPageNo = 0;
    Point contextMenuPt{};
    bool contextMenuPtValid = false;
    // last canvas position where the mouse was over document text (for read-aloud menu)
    Point readAloudLastTextPt{};
    bool readAloudLastTextPtValid = false;
    // last left-click on document text (preferred start for menubar/toolbar read-aloud)
    Point readAloudLastClickTextPt{};
    bool readAloudLastClickTextPtValid = false;
    // true when the read-aloud menu was opened from the document context menu
    bool readAloudMenuFromContext = false;
    HBRUSH brControlBgColor = nullptr;

    DocControllerCallback* cbHandler = nullptr;

    // The target y offset for smooth scrolling.
    // We use a timer to gradually scroll there.
    int scrollTargetY = 0;

    // suppress Read Aloud user-scroll detection during programmatic follow scrolling
    mutable bool readAloudScrollFromCode = false;

    /* when doing a forward search, the result location is highlighted with
     * rectangular marks in the document. These variables indicate the position of the markers
     * and whether they should be shown. */
    struct {
        bool show = false; // are the markers visible?
        Vec<Rect> rects;   // location of the markers in user coordinates
        int page = 0;
        int hideStep = 0; // value used to gradually hide the markers
    } fwdSearchMark;

    StressTest* stressTest = nullptr;

    TouchState touchState;

    FrameRateWnd* frameRateWnd = nullptr;

    // small floating toolbar shown after a text selection in PDF documents
    // that support annotations (controlled by Annotations.SelectionToolbar)
    SelectionToolbar* selectionToolbar = nullptr;
    DisplayFilterPanel* displayFilterPanel = nullptr;

    // set at the beginning of CloseWindow() to prevent
    // processing commands while closing (e.g. reentrancy
    // via modal dialogs pumping messages)
    bool isBeingClosed = false;

    SumatraUIAutomationProvider* uiaProvider = nullptr;

    void UpdateCanvasSize();
    Size GetViewPortSize() const;
    void RedrawAll(bool update = false) const;
    void RedrawAllIncludingNonClient() const;

    void ChangePresentationMode(PresentationMode mode);
    bool InPresentation() const;

    void Focus() const;

    void ToggleZoom() const;
    void MoveDocBy(int dx, int dy, bool turnPageAtEdge = true) const;

    void ShowToolTip(const char* text, Rect& rc, bool multiline = false) const;
    void DeleteToolTip() const;

    bool CreateUIAProvider();
};

bool HasOpenedDocuments(MainWindow*);
void UpdateControlsColors(MainWindow*);
void ScheduleRepaint(MainWindow*, int delay);
void CreateMovePatternLazy(MainWindow*);
void ClearMouseState(MainWindow*);
void SetAnnotCreateTool(MainWindow* win, int cmdId);
void UpdateAnnotToolToolbarButtons(MainWindow* win);
bool IsRightDragging(MainWindow*);
MainWindow* FindMainWindowByTab(WindowTab*);
MainWindow* FindMainWindowByHwnd(HWND);
bool IsMainWindowValid(MainWindow*);
bool IsWindowTabValid(WindowTab*);
extern Vec<MainWindow*> gWindows;
void HighlightTab(MainWindow*, WindowTab*);
HWND GetHwndForNotification();

void RelayoutCaption(MainWindow* win);
void OpenSystemMenu(MainWindow* win);

// Native sidebar scrollbars share a theme class and invalidate their non-client cache.
void SyncSidebarScrollbarTheme(HWND hwnd);

// Frozen frame used to zoom a split pane live while the divider moves.
DoubleBuffer* ClonePaintFrame(HWND hwnd, DoubleBuffer* src);
void PaintSplitDragPreview(HDC hdc, DoubleBuffer* frame, Size dest);
// Scale the frozen frame into hwnd in one blit. Clears the pending paint.
void PaintSplitDragPreviewNow(HWND hwnd, DoubleBuffer* frame);
