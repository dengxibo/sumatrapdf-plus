/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "PdfCadDetect.h"
#include "EpubMeta.h"
#include "PdfTocEditModel.h"

struct PdfPageOrderUndo {
    Vec<pdf_obj*> pages;
    pdf_obj* labels = nullptr;
    Vec<PdfTocEditNode*> tocRoots;
    bool modifiedPdfToc = false;
};

struct Annotation;
struct DarkModePageAnalysis;
struct DarkModeEngineCache;

struct FitzPageImageInfo {
    fz_rect rect = fz_unit_rect;
    fz_matrix transform;
    IPageElement* imageElement = nullptr;
    fz_image* image = nullptr;
    // Destination of fill_image before clip (full photo). Empty if unknown.
    fz_rect unclipped = fz_empty_rect;
    ~FitzPageImageInfo() { delete imageElement; }
};

struct FzPageInfo {
    int pageNo = 0; // 1-based
    fz_page* page = nullptr;
    // RenderPage pins this while it holds the fz_page pointer across lock
    // gaps. TrimPageCaches skips a pinned page so a footer scan cannot
    // fz_drop_page out from under the OCR worker (page->doc becomes null).
    int renderHold = 0;

    // each containz fz_link for this page
    Vec<PageElementDestination*> links;
    // have to keep them alive because they are reverenced in links
    fz_link* retainedLinks = nullptr;
    // Distinguishes "not checked yet" from a page whose checked link list is empty.
    bool linksLoaded = false;

    Vec<Annotation*> annotations;
    // auto-detected links
    Vec<IPageElement*> autoLinks;
    // comments are made out of annotations
    Vec<IPageElement*> comments;

    Vec<IPageElement*> allElements;
    bool elementsNeedRebuilding = true;

    RectF mediabox{};
    // Small-angle scan correction in degrees (CCW). Display-only unless
    // deskewDirty (user Deskew Page / Deskew All); OCR may set deskewDeg
    // without dirty so Save does not bake it into the file.
    float deskewDeg = 0;
    bool deskewDirty = false;
    Vec<FitzPageImageInfo*> images;

    // if false, only loaded page (fast)
    // if true, loaded expensive info (extracted text etc.)
    bool fullyLoaded = false;

    // cached "View" rendering of the page; built lazily under
    // EngineMupdf::renderLock. fz_display_list is safe to *replay* across
    // cloned contexts in principle, but the image objects it references are
    // not -- shared images (notably JBIG2 with shared dictionaries) trigger
    // races inside mupdf's image store on concurrent decode. So renderLock
    // is engine-wide, not per-page.
    fz_display_list* displayList = nullptr;
    // UI sets this when renderLock is held by a dark-mode replay. The render
    // thread drops the stale list under that lock instead of blocking the UI.
    LONG annotRenderCacheStale = 0;

    // object-level PDF dark mode page analysis (immutable after build)
    DarkModePageAnalysis* darkModeAnalysis = nullptr;
    u32 darkModeAnalysisHash = 0;

    // True after FzCollectImagesFromPageContent (legacy dark-mode preserve only).
    bool contentImagesCollected = false;

    // Cached Legacy dark-mode preserve regions in page device pixels (absolute).
    u32 darkLegacySkipHash = 0;
    float darkLegacySkipZoom = 0.f;
    int darkLegacySkipRotation = 0;
    float darkLegacyArtworkPageBottom = 0.f;
    Vec<Rect> darkLegacySkipDevAbs;

    // Last reflow theme CSS epoch this page was loaded under (EPUB etc.).
    u32 reflowThemeCssEpoch = 0;

    // Cached text extraction for search/copy (default stext options, no images).
    // Built lazily by ExtractPageText; dropped with the page cache.
    fz_stext_page* searchStext = nullptr;

    // 0 unknown, 1 native text page, 2 scanned page dominated by a large image
    // (likely an OCR text-layer source for paragraph-merged copy).
    u8 scannedTextPage = 0;

    // Follow-theme direct: cached PdfDarkModeProbeFollowThemeScanPage (see FollowThemeScanProbe).
    u8 followThemeScanProbe = 0;
    // Cached source colors: 0 unknown, 1 regular page, 2 dark paper with light text.
    u8 nativeDarkPage = 0;
    // 0 unknown, 1 no, 2 yes — office-paper scan wants display-res binarize.
    u8 followThemePaperBinarize = 0;

    // LaTeX / dense-text follow-theme: one recolored view bitmap per page (zoom/rotation/profile).
    RenderedBitmap* followThemePageBitmap = nullptr;
    float followThemePageBitmapZoom = 0.f;
    float followThemePageBitmapDeskew = 0.f;
    int followThemePageBitmapRotation = 0;
    u32 followThemePageBitmapProfileHash = 0;
    fz_irect followThemePageBitmapDevBounds{};
};

class EngineMupdf : public EngineBase {
  public:
    EngineMupdf();
    ~EngineMupdf() override;
    EngineBase* Clone() override;

    RectF PageMediabox(int pageNo) override;
    RectF PageContentBox(int pageNo, RenderTarget target = RenderTarget::View) override;

    RenderedBitmap* RenderPage(RenderPageArgs& args) override;

    RectF Transform(const RectF& rect, int pageNo, float zoom, int rotation, bool inverse = false) override;

    ByteSlice GetFileData() override;
    bool SaveFileAs(const char* copyFileName) override;
    PageText ExtractPageText(int pageNo) override;
    PageTextUtf8 ExtractPageTextUtf8(int pageNo) override;
    bool TryExtractPageText(int pageNo, PageText* out) override;
    bool TryExtractPageTextUtf8(int pageNo, PageTextUtf8* out) override;

    bool HasClipOptimizations(int pageNo) override;
    TempStr GetPropertyTemp(const char* name) override;
    void GetProperties(StrVec& keyValOut) override;

    bool BenchLoadPage(int pageNo) override;

    bool IsProgressiveEbookLoading() override;

    Vec<IPageElement*> GetElements(int pageNo) override;
    IPageElement* GetElementAtPos(int pageNo, PointF pt) override;
    bool HandleLink(IPageDestination*, ILinkHandler*) override;

    RenderedBitmap* GetImageForPageElement(IPageElement*) override;

    void GetBitmapRecolorSkipRects(int pageNo, float zoom, int rotation, const RectF& renderPageRect, Size bmpSize,
                                   Vec<Rect>& skipRects) override;

    IPageDestination* GetNamedDest(const char* name) override;
    TocTree* GetToc() override;
    TocTree* PeekCachedToc() override { return tocTree; }

    TempStr GetPageLabeTemp(int pageNo) const override;
    int GetPageByLabel(const char* label) const override;

    fz_context* Ctx() const;

    // Lock hierarchy (acquire in this order; never go upward):
    //   pagesLock           - protects the pages[] vector / FzPageInfo lookup
    //   renderLock          - serializes any mupdf call that may run a page
    //                         or replay a display list, i.e. anything that
    //                         can decode an image. Engine-wide (not per-page)
    //                         because shared image objects (e.g. JBIG2 with
    //                         shared dictionaries) race in mupdf's image
    //                         store under concurrent decode -- crashes
    //                         in template_image_compose_opt with use-after-
    //                         free on the source pixmap. Also acquired under
    //                         pagesLock inside GetFzPageInfo.
    //   docLock             - serializes document-scope mupdf operations:
    //                         outline, fonts, info, named dests, page-tree
    //                         access, annotation mutations. Independent of
    //                         renderLock; never acquire pagesLock while
    //                         holding docLock.
    //
    // docLock must NOT alias one of fz_locks[] -- mupdf takes those briefly
    // for its own internal coordination, and reusing one as a long-held outer
    // lock would serialize every cloned-context allocation across all threads.
    CRITICAL_SECTION pagesLock;
    CRITICAL_SECTION renderLock;
    CRITICAL_SECTION docLock;

    // per-FZ_LOCK-index critical sections used by mupdf via fz_locks_ctx
    // callbacks. Mupdf holds these only momentarily; do not hold them across
    // your own code.
    CRITICAL_SECTION fz_locks[FZ_LOCK_MAX];

    fz_context* _ctx = nullptr;
    fz_locks_context fz_locks_ctx;
    int displayDPI{96};
    EngineBase* (*reopenSource)(const char*, int) = nullptr;
    StrVec noteKeys;
    StrVec notePreviews;
    void* notePreviewIndex = nullptr;
    fz_document* _doc = nullptr;
    pdf_document* pdfdoc = nullptr;
    Vec<PdfPageOrderUndo*> pageOrderUndo;
    volatile LONG pageStructureVersion = 0;
    Vec<FzPageInfo*> pages;
    fz_outline* outline = nullptr;
    // True when the document Info carries the OCR-save marker (saved searchable
    // PDF produced by EngineMupdfSaveSearchablePdf): all pages with a text
    // layer are treated as OCR pages for paragraph-merged copy.
    bool ocrSavedTextMarker = false;
    // per engine page (1-based index - 1): 0 unknown, 1 native text, 2 scanned
    Vec<u8> scannedPageCache;
    // Previous outline trees still referenced by TocItem dests until GetToc/DiscardTocTree.
    Vec<fz_outline*> retiredOutlines;
    fz_outline* attachments = nullptr;
    pdf_obj* pdfInfo = nullptr;
    StrVec* pageLabels = nullptr;

    TocTree* tocTree = nullptr;
    bool tocTreeStale = false;
    // True while GetToc() is building the tree on the UI thread. Skips per-entry
    // fz_resolve_link_dest calls that would layout HTML for every bookmark.
    bool bulkBuildingToc = false;
    // Serializes GetToc() tree building. The background reflow loader pre-builds
    // the tree at completion (off the UI thread) so the UI only pays the Win32
    // tree-insert cost; this lock prevents a racing UI GetToc() from double-building.
    CRITICAL_SECTION tocBuildLock;

    // password used to decrypt the document (needed for re-encryption/decryption)
    char* pdfPassword = nullptr;
    // Password used to open an encrypted OOXML file. The viewing copy is a temp ZIP.
    char* officePassword = nullptr;
    bool officePasswordProtected = false;

    // reflowable (EPUB etc.) progressive open
    float reflowLayoutW = 612.f;
    float reflowLayoutH = 792.f;
    // Readest window page in CSS px. Layout multiplies by displayDPI/96.
    bool readestPageActive = false;
    float readestPageW = 0;
    float readestPageH = 0;
    float readestMarginT = 0;
    float readestMarginR = 0;
    float readestMarginB = 0;
    float readestMarginL = 0;
    volatile LONG reflowableLoadingInProgress = 0;
    // 1 while this document is in a background tab: do not count/warm chapters
    // until the user actually selects it (session restore often never will).
    volatile LONG reflowSuspendBackgroundLoad = 1;
    // Follow-theme content probe deferred until after first paint (dark+follow open).
    volatile LONG pdfFollowThemeProbePending = 0;
    volatile LONG pdfFollowThemeProbeScheduled = 0;
    volatile LONG reflowableLoadAbort = 0;
    volatile LONG reflowChaptersCounted = 0;
    // set while the UI/render thread needs exclusive docLock access
    volatile LONG reflowUiWantsDocLock = 0;
    // nesting depth while UI-critical operations (theme change, annotation edit) run;
    // the background chapter loader fully pauses so it doesn't starve the UI
    // thread's docLock acquisitions for the whole remaining load.
    volatile LONG reflowUiPaused = 0;
    // Set by the background chapter loader while blocked on reflowUiPaused.
    volatile LONG reflowBackgroundYielding = 0;
    // 0-based global page index at the start of each chapter (built during background load)
    Vec<int> reflowChapterStartPage;
    // Serializes chapter counting so the background loader and on-demand (TOC
    // navigation) counting on the UI thread cooperate instead of corrupting
    // reflowChapterStartPage. Held per-chapter, never across the whole loop.
    CRITICAL_SECTION reflowCountLock;
    // total pages of all counted chapters == global start page of the next chapter
    int reflowPagesCounted = 0;
    // fz_count_chapters() result, cached once counting starts (0 = not yet known)
    int reflowNumChapters = 0;
    // Bumped on theme toggle; pages/chapters restyle lazily when rendered.
    u32 reflowThemeCssEpoch = 1;
    // Palette-only CSS does not change chapter geometry. Skip fz_count_chapter_pages
    // on the next page load so a huge anthology chapter is not laid out twice.
    volatile LONG reflowPaletteKeepsPageMap = 0;
    // Synthesized HTML for .md/.txt kept for fast theme reparse (styles are baked at parse time).
    ByteSlice reflowHtmlSource;
    bool txtUsesRenderPalette = false;
    // Temp .docx from Word COM conversion of classic .doc (deleted in destructor).
    char* convertedOfficeTempPath = nullptr;
    // Set when single-chapter HTML reparse discards cached TocItem destinations.
    bool reflowTocNeedsUiReload = false;

    // TOC navigation into a chapter that is not counted yet during progressive load.
    CRITICAL_SECTION pendingReflowNavLock;
    char* pendingReflowNavUri = nullptr;
    int pendingReflowNavChapter = -1;
    float pendingReflowNavDestX = DEST_USE_DEFAULT;
    float pendingReflowNavDestY = DEST_USE_DEFAULT;
    volatile LONG reflowNavCountAsyncActive = 0;
    // TOC #fragment resolve after progressive meta apply; not covered by
    // reflowableLoadingInProgress (that flag is cleared before this worker starts)
    volatile LONG reflowFragmentsAsyncActive = 0;
    // background chapter-layout warmer (runs after loading completes; pre-lays
    // out every chapter so page renders and #fragment jumps become instant)
    volatile LONG reflowWarmActive = 0;
    // most recently accessed page (1-based); the warmer centers on its chapter
    // and expands outward so the area the user is reading gets warm first
    volatile LONG reflowLastAccessedPageNo = 0;
    // GetTickCount of the most recent page access; the warmer backs off while
    // the user is actively reading so chapter layouts don't stall scrolling
    volatile LONG reflowLastPageAccessMs = 0;
    // Exclusive theme/document-color recount; blocks parallel CountReflowChaptersUpTo.
    volatile LONG reflowThemeRecountInProgress = 0;
    // Sidecar .epubmeta cache (chapter starts, fragment table, toc pages).
    EpubMetaData epubMeta;
    bool epubMetaLoaded = false;
    DWORD epubOpenStartTick = 0;
    // Fragment (#anchor) resolution needs a full chapter layout; the async
    // worker does it off the UI thread and stores the result here (guarded by
    // pendingReflowNavLock, valid only while pendingReflowNavUri matches).
    bool pendingReflowNavResolved = false;
    int pendingReflowNavResolvedPageNo = 0;
    fz_link_dest pendingReflowNavResolvedDest{};

    // used to track "dirty" state of annotations. not perfect because if we add and delete
    // the same annotation, we should be back to 0
    bool modifiedAnnotations = false;
    bool modifiedPdfToc = false;
    // Edited DOC/DOCX outline. When active, GetToc uses this instead of heading HTML.
    struct WordTocModel* wordToc = nullptr;
    // True after Deskew Page until Save (or all page deskews cleared). Not auto-saved.
    bool modifiedDeskew = false;

    // Smart Dark Mode engine-level image caches (Phase 6).
    DarkModeEngineCache* darkModeEngineCache = nullptr;

    // CAD/engineering drawing display (PdfCadDetect).
    bool cadDetectEnable = false;
    int cadDetectScore = 0;
    bool cadRasterDominant = false;
    bool cadHairlineVector = false;
    CadEnhanceOverride cadEnhanceOverride = CadEnhanceOverride::Unset;
    bool cadDetectDone = false;
    // Follow-theme: 0=unknown, 1=micro-text/LaTeX-like doc, 2=layout/photo doc.
    u8 followThemeDocBitmapRecolor = 0;
    bool followThemeContentProbed = false;

    // JoinSplitPdfImages: display page i -> engine (raw PDF) page number (1-based).
    // Empty when the feature is off or no strip pages were detected.
    Vec<int> joinDisplayToEngine;
    // Engine page -> display page (1-based). Skipped strip pages map to the
    // nearest kept display page for TOC/link navigation.
    Vec<int> joinEngineToDisplay;
    int joinRawPageCount = 0;
    // Keeper engine page (0-based) -> full-image dest in page space. Empty dest
    // means this page is not a joined keeper.
    struct JoinSplitExtend {
        fz_image* image = nullptr;
        RectF dest{};
    };
    Vec<JoinSplitExtend> joinExtend;

    bool CadEnhanceActive() const;
    bool CadEnhanceUseHairlineBoost() const;
    void RunCadDetection();
    void ToggleCadEnhanceOverride();

    bool Load(const char* filePath, PasswordUI* pwdUI = nullptr);
    bool Load(IStream* stream, const char* nameHint, PasswordUI* pwdUI = nullptr, const char* filePath = nullptr);
    // TODO(port): fz_stream can no-longer be re-opened (fz_clone_stream)
    // bool Load(fz_stream* stm, PasswordUI* pwdUI = nullptr);
    bool LoadFromStream(fz_stream* stm, const char* nameHing, PasswordUI* pwdUI = nullptr);
    bool FinishLoading();
    RenderedBitmap* GetPageImage(int pageNo, RectF rect, int imageIdx);

    FzPageInfo* GetFzPageInfoCanFail(int pageNo);
    FzPageInfo* GetFzPageInfoFast(int pageNo);
    FzPageInfo* GetFzPageInfo(int pageNo, bool loadQuick, fz_cookie* cookie = nullptr, bool loadLinks = true,
                              bool backgroundAccess = false);
    fz_matrix viewctm(int pageNo, float zoom, int rotation);
    fz_matrix viewctm(fz_page* page, float zoom, int rotation) const;
    TocItem* BuildTocTree(TocItem* parent, fz_outline* outline, int& idCounter, bool isAttachment, int& outlineIdx);
    int OutlinePageNoForItem(fz_link* link, fz_outline* outline, int outlineIndex);
    void InvalidateTocTree();
    void DiscardTocTree();
    TempStr ExtractFontListTemp();

    ByteSlice LoadStreamFromPDFFile(const char* filePath);
};

EngineMupdf* AsEngineMupdf(EngineBase* engine);

// True when pageNo (1-based engine page) is a scanned page carrying an OCR
// text layer: the document was saved by the OCR save (Info marker) or the
// page is dominated by a large image (same heuristic as the save path).
bool EngineMupdfIsScannedTextPage(EngineBase* engine, int pageNo);

// set while the application is quitting; EngineMupdf skips slow per-page teardown
extern bool gEngineMupdfFastShutdown;

fz_rect ToFzRect(RectF rect);
RectF ToRectF(fz_rect rect);
void MarkNotificationAsModified(EngineMupdf*, Annotation*, AnnotationChange = AnnotationChange::Modify);
Annotation* MakeAnnotationWrapper(EngineMupdf* engine, pdf_annot* annot, int pageNo);
