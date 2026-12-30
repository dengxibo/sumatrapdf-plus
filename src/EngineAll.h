/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

struct Annotation;
enum class AnnotationType;
struct PasswordUI;
struct FileArgs;
struct AnnotCreateArgs;
struct TocTree;

#include "EbookTypography.h"
#include "EbookFontConfig.h"
#include "PdfTocEditModel.h"

/* EngineDjVu.cpp */
void CleanupEngineDjVu();
bool IsEngineDjVuSupportedFileType(Kind kind);
EngineBase* CreateEngineDjVuFromFile(const char* path);
EngineBase* CreateEngineDjVuFromStream(IStream* stream);

/* EngineEbook.cpp */
EngineBase* CreateEngineEpubFromFile(const char* fileName);
EngineBase* CreateEngineEpubFromStream(IStream* stream);
EngineBase* CreateEngineFb2FromFile(const char* fileName);
EngineBase* CreateEngineFb2FromStream(IStream* stream);
struct MobiDoc;
EngineBase* CreateEngineMobiFromFile(const char* fileName, MobiDoc* parsed = nullptr);
EngineBase* CreateEngineMobiFromStream(IStream* stream);
EngineBase* CreateEnginePdbFromFile(const char* fileName);
EngineBase* CreateEngineChmFromFile(const char* fileName);
EngineBase* CreateEngineHtmlFromFile(const char* fileName);
EngineBase* CreateEngineTxtFromFile(const char* fileName);

void SetDefaultEbookFont(const char* name, float size);
bool EngineIsFixedLayoutEbook(EngineBase* engine);
bool EngineEbookHitTestText(EngineBase* engine, int pageNo, PointF pagePt, EbookTextHit* hitOut);
TempWStr EngineEbookGetRunTextTemp(EngineBase* engine, int pageNo, int instrIndex);
bool EngineEbookGetCharRangeBbox(EngineBase* engine, int pageNo, int instrIndex, int charStart, int charEnd,
                                 RectF* out);
bool EngineEbookGetSourceOffset(EngineBase* engine, int pageNo, int glyphIndex, bool endBoundary, int* offsetOut);
bool EngineEbookGetSourceRangeRects(EngineBase* engine, int pageNo, int sourceStart, int sourceEnd,
                                    Vec<RectF>& rectsOut);
int EngineEbookGetSourcePageNo(EngineBase* engine, int sourceOffset);
void EngineEbookCleanup();
bool EngineEbookIsProgressiveLoadingInProgress(EngineBase* engine);
int EngineEbookGetFormattedPageCount(EngineBase* engine);
bool EngineMobiStartsSection(EngineBase* engine, int pageNo);
int EngineGetProgressivePageCount(EngineBase* engine);
void EngineMupdfAckPdfDeferredUi(EngineBase* engine);
bool EngineMupdfIsFollowThemeProbePending(EngineBase* engine);
void EngineMupdfScheduleFollowThemeProbe(EngineBase* engine);
// Runs the deferred content probe synchronously (for -render diagnostics / tests).
void EngineMupdfEnsureFollowThemeProbeDone(EngineBase* engine);
// 0=unknown/pending, 1=bitmap-recolor doc, 2=layout/wrap doc
int EngineMupdfGetFollowThemeDocClass(EngineBase* engine);
// Cached page probe: 0=unset, 1=PureScan, 2=BitmapRecolor, 3=Mixed (see FollowThemeScanProbe)
int EngineMupdfGetFollowThemePageProbe(EngineBase* engine, int pageNo);
void NotifyPdfFollowThemeProbeComplete(const char* filePath);
int EngineEbookParseTocLinkFilePos(EngineBase* engine, IPageDestination* dest);
TempStr EngineMobiNotePreview(EngineBase* engine, IPageDestination* dest);
bool EngineEbookIsTocFilePosReachable(EngineBase* engine, int filePos);
int EngineEbookPageNoForTocFilePos(EngineBase* engine, int filePos);

struct DocController;
bool IsInternalPageLinkReachable(DocController* ctrl, IPageDestination* dest);
bool IsPageElementLinkReachable(DocController* ctrl, IPageElement* el);

void SetCreateEngineForThumbnail(bool value);
bool IsCreateEngineForThumbnail();

constexpr int kEbookInitialPages = 1;

/* EngineImages.cpp */

bool IsEngineImageSupportedFileType(Kind);
EngineBase* CreateEngineImageFromFile(const char* fileName);
EngineBase* CreateEngineImageFromStream(IStream* stream);

bool IsEngineImageDirSupportedFile(const char* fileName, bool sniff = false);
EngineBase* CreateEngineImageDirFromFile(const char* fileName);

bool IsEngineCbxSupportedFileType(Kind kind);
EngineBase* CreateEngineCbxFromFile(const char* path, PasswordUI* pwdUI = nullptr, Kind hintKind = nullptr,
                                    const char* realPath = nullptr);
EngineBase* CreateEngineCbxFromStream(IStream* stream);

bool IsEngineImages(EngineBase*);
void EngineImagesGetImageProperties(EngineBase*, int pageNo, StrVec& keyValOut);

/* EngineMupdf.cpp */

using ShowErrorCb = Func1<const char*>;

bool IsEngineMupdfSupportedFileType(Kind);
EngineBase* CreateEngineMupdfFromFile(const char* path, Kind kind, int displayDPI, PasswordUI* pwdUI = nullptr);
EngineBase* CreateEngineMupdfFromStream(IStream* stream, const char* nameHint, PasswordUI* pwdUI = nullptr,
                                        const char* sourcePath = nullptr, int dpi = 96,
                                        EngineBase* (*reopen)(const char*, int) = nullptr);
EngineBase* CreateEngineKf8FromFile(const char* path, int dpi);
EngineBase* TestKf8Epub(const char* path, FILE* report);
EngineBase* CreateEngineMupdfFromData(const ByteSlice& data, const char* nameHint, PasswordUI* pwdUI);
ByteSlice LoadEmbeddedPDFFile(const char* path);
const char* ParseEmbeddedStreamNumber(const char* path, int* streamNoOut);
Annotation* EngineMupdfCreateAnnotation(EngineBase*, int pageNo, PointF pos, AnnotCreateArgs* args);
Annotation* EngineMupdfCreateAnnotationInRect(EngineBase*, int pageNo, RectF rect, AnnotCreateArgs* args);
Annotation* EngineMupdfCreateAnnotationInkStroke(EngineBase*, int pageNo, PointF* pts, int count,
                                                 AnnotCreateArgs* args);
Annotation* EngineMupdfCreateAnnotationPolyLine(EngineBase*, int pageNo, PointF* pts, int count, AnnotCreateArgs* args);
Annotation* EngineMupdfCreateAnnotationInkStrokes(EngineBase*, int pageNo, PointF* pts, const int* counts, int nstrokes,
                                                  AnnotCreateArgs* args, float borderWidth);
// Photo signature: a stamp whose appearance is the PNG, with contents "Signature".
Annotation* EngineMupdfCreateAnnotationStampPng(EngineBase*, int pageNo, RectF rect, const ByteSlice& png);
void EngineMupdfGetAnnotations(EngineBase*, Vec<Annotation*>&);
int EngineMupdfAnnotationId(Annotation*);
Annotation* EngineMupdfFindAnnotation(EngineBase*, int pageNo, int objectId);
bool EngineMupdfHasUnsavedAnnotations(EngineBase*);
bool EngineMupdfHasUnsavedPdfChanges(EngineBase*);
bool EngineMupdfIsPdfTocModified(EngineBase*);
void EngineMupdfSetPdfTocModified(EngineBase*, bool modified);
bool EngineMupdfSupportsAnnotations(EngineBase*);
bool EngineMupdfIsEncrypted(EngineBase* engine);
bool EngineMupdfIsOfficePasswordProtected(EngineBase* engine);
const char* EngineMupdfGetOfficePassword(EngineBase* engine);
// Includes both in-session OCR and a PDF's existing invisible text over images.
bool EngineMupdfPageUsesOcrText(EngineBase* engine, int pageNo);
bool EngineMupdfTextRunsDownward(EngineBase* engine, int pageNo, RectF rect);
bool EngineMupdfGetTextLineMetrics(EngineBase* engine, int pageNo, RectF rect, float* baseline, float* size,
                                   float* strikeY);
bool EngineMupdfIsReflowableLoadingInProgress(EngineBase* engine);
bool EngineMupdfIsReflowWarmActive(EngineBase* engine);
bool EngineMupdfUsesEpubLayout(EngineBase* engine);
void EngineMupdfSetNotePreviews(EngineBase* engine, const StrVec& keys, const StrVec& notes);
const char* EngineMupdfNotePreview(EngineBase* engine, IPageDestination* dest);
// Index EPUB footnote and endnote bodies so a noteref can show the same preview as KF8.
void EngineMupdfCollectEpubNotes(EngineBase* engine, const char* path);
char* EngineMupdfCopyDestUri(IPageDestination* dest);
bool EngineMupdfGetReflowPageChapter(EngineBase* engine, int pageNo, int* chapterOut, int* chapterStartPageOut);
int EngineMupdfGetReflowChaptersCounted(EngineBase* engine);
bool EngineMupdfGetReflowChapterPageRange(EngineBase* engine, int chapter, int* startPageOut, int* endPageOut);
// 1 found, 0 unavailable/not found, -1 retry after progressive loading releases the document.
int EngineMupdfFindReflowAnchor(EngineBase* engine, int chapter, const char* text, int* pageOut, RectF* rectOut);
// Line rectangles (page coordinates) of element #fragmentId in the EPUB content document at
// archive path docPath, from MuPDF's current layout. Returns false when docPath is not a spine
// document. chapterPageOut is the first page of that document (0 if not counted yet).
bool EngineMupdfEpubFragmentRects(EngineBase* engine, const char* docPath, const char* fragmentId, Vec<int>& pagesOut,
                                  Vec<RectF>& rectsOut, int* chapterPageOut);
// MuPDF chapter (spine) index of the content document at archive path docPath, -1 if none.
int EngineMupdfEpubChapterForPath(EngineBase* engine, const char* docPath);
// archive path of a MuPDF EPUB chapter; valid while the engine lives
const char* EngineMupdfEpubPathForChapter(EngineBase* engine, int chapter);
bool EngineIsProgressiveEbookLoading(EngineBase* engine);
int EngineMupdfFastOutlinePageNo(EngineBase* engine, IPageDestination* dest);
int EngineMupdfTocItemPageNoForSync(EngineBase* engine, IPageDestination* dest, int bakedPageNo,
                                    bool allowResolve = true);
int EngineMupdfResolveLinkPageNo(EngineBase* engine, IPageDestination* dest);
bool EngineMupdfIsOutlineDestReachable(EngineBase* engine, IPageDestination* dest);
bool EngineMupdfSnapshotOutlineLink(IPageDestination* dest, char** uriOut, int* reflowChOut, float* xOut, float* yOut);
bool EngineMupdfUpdatePageDest(EngineBase* engine, IPageDestination* dest, int pageNo, float x, float y);
void EngineMupdfNavigateUri(EngineBase* engine, const char* uri, int reflowOutlineChapter, float destX, float destY,
                            ILinkHandler* lh);
bool EngineMupdfTryCompletePendingReflowNav(EngineBase* engine, ILinkHandler* lh);
bool EngineMupdfHasPendingReflowNav(EngineBase* engine);
bool EngineMupdfHasOutline(EngineBase* engine);
// PDF page whose text mostly comes from fonts with undecodable Unicode (glyph
// subsets without ToUnicode). It renders fine but copies as garbage.
bool EngineMupdfPageTextIsUnreliable(EngineBase* engine, int pageNo);
// On such a page, keep the decodable native text and fill only the undecodable
// runs from OCR. Returns false (out empty) when the page needs no merge.
bool EngineMupdfMergeOcrPageText(EngineBase* engine, int pageNo, const PageTextUtf8& ocr, PageTextUtf8* out);
bool EngineMupdfFirstPageLooksFixedLayout(EngineBase* engine);
bool EngineMupdfIsFixedPageReflow(EngineBase* engine);
bool EngineMupdfCanEditPdfToc(EngineBase* engine);
// Stored /PageLabels text, including internal names such as "000076.pdg".
// Empty when this page has no label. Not for toolbar display.
const char* EngineMupdfRawPageLabelTemp(EngineBase* engine, int pageNo);
// PDF page whose stored label equals `label` exactly. 0 if none.
// Does not fall back to atoi (that would treat a missing label as a PDF index).
int EngineMupdfPageForExactLabel(EngineBase* engine, const char* label);
bool EngineMupdfCanEditToc(EngineBase* engine);
bool EngineMupdfIsWordDocument(EngineBase* engine);
bool EngineMupdfCanExtractToc(EngineBase* engine);
void EngineMupdfSetTocTree(EngineBase* engine, TocTree* tree);
bool EngineMupdfPdfHasSignatures(EngineBase* engine);
char* EngineMupdfFormatPdfTocTarget(EngineBase* engine, int pageNo, float x, float y);
bool EngineMupdfEditPdfToc(EngineBase* engine, PdfTocEditAction action, const Vec<int>& path, const char* title,
                           const char* uri, Vec<int>* resultPathOut, char** errorOut);
bool EngineMupdfEditPdfTocMany(EngineBase* engine, PdfTocEditAction action, const Vec<PdfTocPath>& paths,
                               Vec<PdfTocPath>* resultPathsOut, char** errorOut);
bool EngineMupdfMovePdfTocItems(EngineBase* engine, const Vec<PdfTocPath>& srcPaths, const Vec<int>& destPath,
                                PdfTocDropPos pos, Vec<PdfTocPath>* resultPathsOut, char** errorOut);
const char* EngineMupdfGetPassword(EngineBase* engine);
// overwriteTempOut: if overwriting the open file and in-place save fails, a full
// rewrite is written next to dest (or %TEMP% as a .pdf) and that path is returned
// for the caller to replace-and-reload (same pattern as OCR save). Caller frees
// with str::Free.
bool EngineMupdfIsOfficeViewingPdf(EngineBase* engine);
// PDF pages (including Office files viewed through a converted PDF) and XPS/OXPS.
// Those files keep the original extension, so defaultExt alone is not enough.
bool EngineMupdfIsFixedPageDocument(EngineBase* engine);
bool EngineMupdfSaveUpdated(EngineBase* engine, const char* path, const ShowErrorCb& showErrorFunc,
                            char** overwriteTempOut = nullptr);
bool EngineMupdfSaveSearchablePdf(EngineBase* engine, const char* path, char** errOut);
// True when pageNo (1-based) is a scanned page carrying an OCR text layer
// (Info marker from our OCR save, or a large-image page heuristic).
bool EngineMupdfIsScannedTextPage(EngineBase* engine, int pageNo);
// Set this page's PDF /Rotate from GetOcrPageRotate (live doc). Returns true if changed.
bool EngineMupdfEnsurePageOcrRotate(EngineBase* engine, int pageNo);
// Remove this page's PDF /Rotate. Used to repair a previously baked OCR false positive.
bool EngineMupdfClearPageOcrRotate(EngineBase* engine, int pageNo);
// Current PDF /Rotate for this page (0/90/180/270). Non-PDF engines return 0.
int EngineMupdfGetPageRotateCw(EngineBase* engine, int pageNo);
// Set this page's PDF /Rotate to an absolute value (0/90/180/270, e.g. for
// manual page rotation). Returns true if the page was changed.
bool EngineMupdfSetPageRotateCw(EngineBase* engine, int pageNo, int wantCw);
// Turn the page as the user sees it. Quarter turns with no flip update /Rotate.
// Any other angle, or a flip, bakes a matrix into the content and clears /Rotate.
// cwDeg is clockwise degrees. autoCrop keeps only the upright rectangle that
// stays inside the turned page. Returns true if the page changed.
// True only when the file is a PDF this command can rewrite. Ebooks and other
// MuPDF types stay disabled in the menu.
bool EngineMupdfCanAdjustPageView(EngineBase* engine);
// True when the open MuPDF document is a PDF. EPUB and other MuPDF types are false.
bool EngineMupdfIsPdf(EngineBase* engine);
bool EngineMupdfGetPageAdjustmentSource(EngineBase* engine, int pageNo, RectF* box);
bool EngineMupdfAdjustPageView(EngineBase* engine, int pageNo, float cwDeg, bool flipH, bool flipV, bool autoCrop,
                               const RectF* manualCrop = nullptr);
// Auto-deskew decision. Uncertain is treated as NoDeskew by all callers.
enum class DeskewDecision {
    NoDeskew = 0,
    Deskew = 1,
    Uncertain = 2,
};

// Full estimator + safety-gate result. angle is non-zero only when decision is
// Deskew. reason is a static string for diagnostics / benchmarks.
struct DeskewEstimateResult {
    float angle = 0.f;
    float candidate = 0.f;
    float confidence = 0.f;
    float evidenceScore = 0.f;
    float regionalConsistency = 0.f;
    float improvementScore = 0.f;
    DeskewDecision decision = DeskewDecision::NoDeskew;
    const char* reason = "none";
};

// Straighten a slightly tilted scan. Returns the correction in degrees (0 if
// the page is already level / uncertain, or this is not a MuPDF document).
// Marks the document dirty; bake into the file on Save (never auto-saved).
float EngineMupdfDeskewPage(EngineBase* engine, int pageNo);
// Measure skew without writing deskewDeg (gated detector; 0 when uncertain).
float EngineMupdfEstimatePageDeskewDeg(EngineBase* engine, int pageNo);
// Full page estimate for diagnostics / benchmarks (does not write deskewDeg).
DeskewEstimateResult EngineMupdfEstimatePageDeskew(EngineBase* engine, int pageNo);
// Deskew every page that looks like a scan. Returns how many pages got a
// non-zero correction. Marks dirty when any page changes.
// progressCb is invoked on the calling thread before each candidate page
// (pageNo, candidateIndex 1-based, pageCount).
using DeskewProgressCb = void (*)(int pageNo, int step, int pageCount, void* user);
int EngineMupdfDeskewAllScannedPages(EngineBase* engine, DeskewProgressCb progressCb = nullptr, void* user = nullptr);
// Current session deskew for this page (degrees CCW), or 0.
float EngineMupdfGetPageDeskewDeg(EngineBase* engine, int pageNo);
// Apply a known deskew angle without re-detecting. When markDirty is true
// (default), Save will bake the angle into the PDF. OCR display deskew
// passes false so the file stays unchanged.
void EngineMupdfSetPageDeskewDeg(EngineBase* engine, int pageNo, float deg, bool markDirty = true);
// Gated skew estimate from a rendered bitmap (0 when uncertain / rejected).
float EngineMupdfEstimateBitmapSkewDeg(void* hbmp);
// Full bitmap estimate for diagnostics / benchmarks.
DeskewEstimateResult EngineMupdfEstimateBitmapDeskew(void* hbmp);
// Neighbors agree on 90 or 270: snap a 180° opposite page; fill a 0 hole only
// when both neighbors were flagged this session (not a landscape 汇总表).
int OcrResolveNeighborPageRotate(int cur, int left, int right, bool leftFromSession, bool rightFromSession);
// Landscape MediaBox 公文: a rotate-0 hole between matching 90/270 neighbors is sideways.
int OcrFillRotateZeroHole(int cur, int left, int right);
// 汇总表 pages: copy a landscape sibling (rotate 0) rather than baked 270 from 审批表.
int OcrChooseHuizongRotate(const int* rot, const u8* isHuizong, int n);
int OcrNearestPortraitRotate(const int* rot, const u8* skipHuizong, int n, int from, int dir);
bool OcrTextLooksLikeHuizongTable(const char* s);
bool OcrTextLooksLikeOfficialForm(const char* s);
bool OcrTextLooksLikePortraitOfficialBody(const char* s);
// Apply GetOcrPageRotate for every page that needs it. Returns how many pages changed.
int EngineMupdfApplyPendingOcrPageRotates(EngineBase* engine);
// Book path: drop session 90/270 and restore /Rotate 0. Returns how many pages changed.
int EngineMupdfClearOcrPageRotates(EngineBase* engine);
Annotation* EngineMupdfGetAnnotationAtPos(EngineBase*, int pageNo, PointF pos, Annotation*, bool load = true);
ByteSlice EngineMupdfLoadAttachment(EngineBase*, int attachmentNo);
ByteSlice EngineMupdfLoadAnnotAttachment(EngineBase*, int objNum);
TempStr EngineMupdfGetPdfInfo(const char* path);
TempStr EngineMupdfGetPdfOutline(const char* path);
void EngineMupdfInvalidateDarkMode(EngineBase* engine);
void EngineMupdfInvalidateSearchTextCache(EngineBase* engine);
// Drop cached fz_page / stext / display-list for pages far from keepPage.
// Used after a full-document text probe so GDI/memory stay available for paint.
void EngineMupdfTrimPageCaches(EngineBase* engine, int keepPage, int radius);
using EngineMupdfThemeRecountProgressFn = void (*)(int chaptersDone, int chapterTotal, void* user);
void EngineMupdfSetThemeRecountProgressCb(EngineMupdfThemeRecountProgressFn cb, void* user);
using EngineMupdfRelayoutProgressFn = void (*)(int percent, void* user);
void EngineMupdfSetRelayoutProgressCb(EngineMupdfRelayoutProgressFn cb, void* user);
enum class MupdfReflowChangeKind {
    Palette,
    FontFamily,
    FontSize,
    PageGeometry,
};
bool EngineMupdfApplyReflowChange(EngineBase* engine, MupdfReflowChangeKind changeKind);
// Window page for EPUB and KF8. False when the size is already applied or the engine is not reflowable.
bool EngineMupdfHasReadestPage(EngineBase* engine, const EbookReadestPageCss& page);
bool EngineEbookHasReadestPage(EngineBase* engine, const EbookReadestPageCss& page);
bool EngineMupdfApplyReadestPage(EngineBase* engine, const EbookReadestPageCss& page);
// Window page for classic MOBI. Restarts formatting when the slot changes.
bool EngineEbookApplyReadestPage(EngineBase* engine, const EbookReadestPageCss& page);
bool EngineMupdfRelayoutForThemeChange(EngineBase* engine);
bool EngineMupdfTxtUsesRenderPalette(EngineBase* engine);
bool EngineMupdfRelayoutForFontChange(EngineBase* engine);
bool EngineMupdfRelayoutForFontSizeChange(EngineBase* engine);
// Pause/resume the background reflow chapter loader so a UI-critical operation
// (theme change, annotation edit) can access the document without being starved.
// Safe to call when not loading (no-op). Use ReflowLoadingPauseScope for RAII.
void EngineMupdfSetReflowLoadingPaused(EngineBase* engine, bool paused);
// Drop a pending UI docLock request so a background EPUB loader can continue
// after the user leaves a tab that was waiting to apply theme CSS.
void EngineMupdfClearReflowUiWantsDocLock(EngineBase* engine);
// Background EPUB tabs should not keep counting chapters. Call with
// foreground=false on attach-to-background and when leaving a tab; true when
// the tab becomes current so progressive load can start.
void EngineMupdfSetReflowLoadWhenForeground(EngineBase* engine, bool foreground);
// Signal background reflow/counting/warm threads to stop (e.g. on application close).
void EngineMupdfAbortBackgroundWork(EngineBase* engine);
void EngineMupdfAbortAndWaitBackgroundWork(EngineBase* engine);
// Mark recent UI reading activity so background chapter counting yields docLock.
void EngineMupdfTouchReadingActivity(EngineBase* engine);
struct ReflowLoadingPauseScope {
    EngineBase* engine = nullptr;
    explicit ReflowLoadingPauseScope(EngineBase* e) : engine(e) { EngineMupdfSetReflowLoadingPaused(engine, true); }
    ~ReflowLoadingPauseScope() { Release(); }
    // Call before ReloadDocument or any other operation that destroys the engine.
    void Release() {
        if (!engine) {
            return;
        }
        EngineMupdfSetReflowLoadingPaused(engine, false);
        engine = nullptr;
    }
};
bool EngineMupdfReflowTocNeedsUiReload(EngineBase* engine);
void EngineMupdfClearReflowTocNeedsUiReload(EngineBase* engine);
bool EngineSupportsSmartDarkMode(EngineBase* engine);
void EngineMupdfToggleCadEnhance(EngineBase* engine);
void EngineMupdfEnsurePageLinksForHitTest(EngineBase* engine, int pageNo);
void EngineMupdfEnsurePageImagesForHitTest(EngineBase* engine, int pageNo);
// Full-page scans and very large embedded images pan on left-drag. Dragging
// those images out decodes the whole bitmap on the UI thread.
bool EngineMupdfLeftDragOnImagePans(EngineBase* engine, int pageNo, IPageElement* el);
// Full-load the page (links included) and return its elements. Works headless,
// unlike GetElements() which requires fullyLoaded (rendered) pages.
Vec<IPageElement*> EngineMupdfGetPageElementsForExtraction(EngineBase* engine, int pageNo);

/* EnginePs.cpp */

bool IsEnginePsAvailable();
bool IsEnginePsSupportedFileType(Kind);
EngineBase* CreateEnginePsFromFile(const char* fileName);

/* EngineCreate.cpp */

bool IsSupportedFileType(Kind kind, bool enableEngineEbooks);

EngineBase* CreateEngineFromFile(const char* filePath, PasswordUI* pwdUI, bool enableChmEngine);

bool EngineSupportsAnnotations(EngineBase*);
bool EngineGetAnnotations(EngineBase*, Vec<Annotation*>&);
bool EngineHasUnsavedAnnotations(EngineBase*);
Annotation* EngineGetAnnotationAtPos(EngineBase*, int pageNo, PointF pos, Annotation*);

// Page structure edits stay in memory; all page numbers are 1-based.
ByteSlice EngineMupdfCopyPages(EngineBase*, const Vec<int>& pages);
bool EngineMupdfEditPageOrder(EngineBase*, const Vec<int>& order, ByteSlice paste, int insertAt);
bool EngineMupdfUndoPageOrder(EngineBase*);
bool EngineMupdfCanUndoPageOrder(EngineBase*);
// Drop outline items whose internal dest no longer lands on a live page,
// and items with no destination. External links stay. Children of a dropped
// item move up one level. Returns how many items were removed.
int EngineMupdfDropInvalidPdfTocItems(EngineBase* engine);
bool EngineMupdfPdfTocDestIsDead(EngineBase* engine, IPageDestination* dest);
int EngineMupdfCountDeadPdfTocItems(EngineBase* engine);
bool EngineMupdfPdfTocDeadFlags(EngineBase* engine, Vec<u8>& flags);
// Same cleanup on a PDF file that is not the open document (delete/extract pages).
bool EngineMupdfDropInvalidPdfTocInFile(const char* path);

ByteSlice EngineMupdfImportPageData(EngineBase*, ByteSlice data);

u32 EngineMupdfPageStructureVersion(EngineBase*);

void EngineMupdfInvalidatePageStructurePreview(EngineBase*);
