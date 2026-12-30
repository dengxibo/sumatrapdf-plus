/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

class EngineBase;
struct SelectionOnPage;
struct WatchedFile;
struct EditAnnotationsWindow;
struct EbookAnnotationsWindow;
struct EbookAnnotations;
struct EbookAnnotation;
struct MainWindow;
struct TocCalibSession;
struct StrBuilder;
struct ReadAloudHighlightMap;
struct PdfDeletedAnnotCover;
struct NotificationWnd;

/* Data related to a single document loaded into a tab/window */
/* (none of these depend on MainWindow, so that a WindowTab could
   be moved between windows once this is supported) */
struct WindowTab {
    enum class Type {
        None,
        About,
        Document,
    };
    Type type = Type::None;
    const char* filePath = nullptr;
    MainWindow* win = nullptr;
    DocController* ctrl = nullptr;
    struct SplitViewState {
        int primaryPage = 0;
        double primaryX = 0;
        double primaryY = 0;
        int otherPage = 0;
        double otherX = 0;
        double otherY = 0;
        float otherZoom = kInvalidZoom;
        DisplayMode otherMode = DisplayMode::Automatic;
        int otherRotation = 0;
        int firstPaneShare = 500;
        bool primaryInSecondPane = false;
        bool stacked = false;
        bool chmRightActive = false;
    } splitView;
    // text of win->hwndFrame when the tab is selected
    const char* frameTitle = nullptr;
    // state of the table of contents
    bool showToc = false;
    bool sidebarVisibilityManual = false;
    // Max digit count of this book's page total. Layout never shrinks it.
    // 0 means the total is not known yet and must not be stored as a width.
    int toolbarPageDigits = 0;
    // Whether any stored page label differs from its physical number.
    // -1 unknown, 0 no, 1 yes. Keyed by the engine so a reload rescans.
    int toolbarDistinctPageLabels = -1;
    EngineBase* toolbarDistinctPageLabelsEngine = nullptr;
    int toolbarDistinctPageLabelsCount = -1;
    bool showTocPresentation = false;
    // SidebarView: 0 bookmarks, 1 thumbnails, 2 favorites, 3 AI
    int sidebarView = 0;
    // Runtime Ask AI conversation for this tab. Owned by InlineTranslate.cpp.
    // Not written to settings.
    void* askAiState = nullptr;
    // an array of ids for ToC items that have been expanded/collapsed by user
    Vec<int> tocState;
    // canvas dimensions when the document was last visible
    Rect canvasRc;
    // whether to auto-reload the document when the tab is selected
    bool reloadOnFocus = false;
    // ebook font change on a background tab: full reload deferred until focus
    bool reloadForEbookFontChange = false;
    i64 fileTimeAtLoad = 0;
    // distinguishes a metrics-only size/layout change from a font-family change
    bool reloadForEbookFontSizeChange = false;
    int restorePageAfterFontReload = 0;
    double restoreScrollXAfterFontReload = -1;
    double restoreScrollYAfterFontReload = -1;
    float restoreInPageScrollRatioAfterFontReload = -1.f;
    float restoreZoomAfterFontReload = kInvalidZoom;
    DisplayMode restoreDisplayModeAfterFontReload = DisplayMode::Automatic;
    int restoreRotationAfterFontReload = 0;
    // First visible line (whitespace removed) and its spine chapter, so a font
    // reflow can return to that text instead of the old page number.
    char* fontReloadAnchor = nullptr;
    // Explicit column selection belongs to the book, even when its engine is recreated.
    bool readestColumnsUserLocked = false;
    int fontReloadLineInset = 0;
    int fontReloadChapter = -1;
    int fontReloadAnchorPage = 0;
    RectF fontReloadAnchorRect;
    // Reuse the same text across size changes while the reader stays at the
    // restored view. Fit Page can move that text away from the page's first line.
    char* lastFontReloadAnchor = nullptr;
    int lastFontReloadChapter = -1;
    int lastFontReloadPage = 0;
    double lastFontReloadX = -1;
    double lastFontReloadY = -1;
    float lastFontReloadZoom = kInvalidZoom;
    DisplayMode lastFontReloadDisplayMode = DisplayMode::Automatic;
    // Keep the previous frame on screen until that line is in place.
    bool holdPaintForFontReload = false;
    bool fontReloadProgressPending = false;
    int fontReloadProgress = 0;
    NotificationWnd* fontReloadProgressNotif = nullptr;
    u32 lastDarkModeEpoch = 0;
    // CSS/theme generation last applied to this reflowable document.
    u32 reflowThemeEpoch = 0;
    // FileWatcher token for unsubscribing
    WatchedFile* watcher = nullptr;
    // list of rectangles of the last rectangular, text or image selection
    // (split by page, in user coordinates)
    Vec<SelectionOnPage>* selectionOnPage = nullptr;
    // previous View settings, needed when unchecking the Fit Width/Page toolbar buttons
    float prevZoomVirtual{kInvalidZoom};
    DisplayMode prevDisplayMode{DisplayMode::Automatic};
    TocTree* currToc = nullptr; // not owned by us
    TocCalibSession* tocCalib = nullptr;
    // TOC wrap-label heights were computed while this tab was last shown.
    bool tocWrapHeightsReady = false;
    EditAnnotationsWindow* editAnnotsWindow = nullptr;
    EbookAnnotationsWindow* editEbookAnnotsWindow = nullptr;
    Rect lastEditAnnotsWindowPos = {};
    // DPI used when lastEditAnnotsWindowPos client size was saved; 0 = legacy/unknown.
    int lastEditAnnotsWindowDpi = 0;
    // Main window frame width when lastEditAnnotsWindowPos client size was saved; 0 = legacy/unknown.
    int lastEditAnnotsWindowMainWidth = 0;
    // Recreate annotation windows after a cross-monitor DPI move (close during drag).
    bool reopenEditAnnotsAfterDpiMove = false;
    bool reopenEbookAnnotsAfterDpiMove = false;

    // TODO: terrible hack
    bool askedToSaveAnnotations = false;
    bool acceptedPdfTocSignatureWarning = false;
    // One-shot: do not loop auto-rebuild of a stale embedded official outline.
    bool attemptedOfficialTocRepair = false;

    TabState* tabState = nullptr; // when lazy loading
    // Set by PrepareLoadingTab before AddTabToWindow selects the tab. Prevents
    // LoadModelIntoTab from starting a second LoadDocument for the same open.
    bool asyncLoadPending = false;

    Annotation* selectedAnnotation = nullptr;
    EbookAnnotation* selectedEbookAnnotation = nullptr;
    bool didScrollToSelectedAnnotation = false; // only automatically scroll once

    bool hideAnnotations = false;
    bool revealAllCovers = false;
    EbookAnnotation* hoveredCover = nullptr;
    ULONGLONG coverAnimationEnd = 0;
    ULONGLONG allCoversFadeStarted = 0;
    float allCoversFadeFrom = 1.f;
    // Auto OCR for this tab. Manual only; restored from this document's FileState.
    bool autoOcrOn = false;
    EbookAnnotations* ebookAnnotations = nullptr;

    // PDF text markup drawn as overlay until page tiles catch up in the background.
    struct PdfMarkupOverlayAnnot {
        int pageNo = 0;
        Annotation* annot = nullptr;
        HBITMAP appearanceBitmap = nullptr;
        HBITMAP markupBackdrop = nullptr;
        Rect markupBackdropRect;
        bool trackingMarkupHeight = false;
        Point appearanceOrigin;
        float appearanceZoom = 0.f;
        int appearanceRotation = 0;
    };
    Vec<PdfMarkupOverlayAnnot> pdfMarkupOverlays;

    // Deleted marks stay in the old page bitmap until that tile is rendered again.
    // These covers hide them on the next paint. Owned pointers; free with
    // ClearPdfDeletedAnnotCovers.
    Vec<PdfDeletedAnnotCover*> pdfDeletedAnnotCovers;

    HWND hwndPDFInfo = nullptr;
    HWND hwndPDFOutline = nullptr;

    // per-document background color from FileState; kColorUnset = use default
    COLORREF bgColor = kColorUnset;
    // true if per-document background is explicitly set to checkered pattern
    bool bgColorCheckered = false;
    // per-document tab color from FileState; kColorUnset = use default
    COLORREF tabColor = kColorUnset;

    // per-document display filter; 0=off, 4=auto (1/2/3 migrate to auto on load)
    int displayFilterMode = 0;
    int displayFilterBrightness = 0;
    int displayFilterContrast = 0;
    int displayFilterSharpness = 0;
    // 0 standard, 1 light, 2 strong. Kept while the wand is off.
    int displayFilterStrength = 0;
    // last non-Off mode for toolbar toggle; default Auto
    int displayFilterLastMode = 4;

    // TODO: arguably a hack
    bool ignoreNextAutoReload = false;

    // read aloud: cleaned text that was being read and the utf8 offset
    // within it where the user stopped reading; enables "Continue reading"
    char* readAloudText = nullptr;
    int readAloudResumePos = -1;
    ReadAloudHighlightMap* readAloudHighlight = nullptr;
    int readAloudHighlightBase = 0;
    int readAloudChunkStart = 0;
    int readAloudChunkEnd = 0;
    int readAloudBuiltEndPage = 0;
    int readAloudStartPage = 0;
    int readAloudStartGlyph = 0;
    bool readAloudAutoScroll = false;
    bool readAloudAutoScrollHold = false;
    int readAloudAutoScrollHoldPageNo = -1;
    float readAloudAutoScrollHoldLineY = -1.f;
    // Font reload replaces pagination. Old page numbers and glyph boxes must
    // not drive the highlight or follow until they are rebuilt.
    bool readAloudLayoutStale = false;
    int readAloudStaleScanPages = -1;

    enum ReadAloudScope {
        ReadAloudScopeSmart = 1,
        ReadAloudScopeViewport = 2,
        ReadAloudScopeSelection = 3,
        ReadAloudScopeCursor = 4,
    };
    int readAloudScope = 0;

    WindowTab(MainWindow* win);
    ~WindowTab();

    bool IsAboutTab() const;

    DisplayModel* AsFixed() const;

    void SetFilePath(const char* path);

    // only if AsFixed()
    EngineBase* GetEngine() const;
    Kind GetEngineType() const;

    ChmModel* AsChm() const;

    const char* GetTabTitle() const;
    bool IsDocLoaded() const;
    void MoveDocBy(int dx, int dy, bool turnPageAtEdge = true) const;
    void ToggleZoom() const;
};

bool SaveDataToFile(HWND hwndParent, char* fileName, ByteSlice data);
