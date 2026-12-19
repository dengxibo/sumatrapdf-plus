/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#pragma once

#include "utils/BaseUtil.h"

class EngineBase;
struct FzPageInfo;
struct DarkModeEngineCache;
struct fz_context;
struct fz_display_list;
struct fz_image;
struct fz_page;

enum class DarkImagePolicy {
    Preserve,
    AdaptiveDocument,
    ThemeRecolor,
};

// Image role for Match-theme (FollowTheme) routing:
// - Photo / Unknown → Preserve (+ optional paper softening): grey paper, keep art colors
//   (picture books / large colorful figures). Prefer this when ambiguous.
// - FullPageScan / LightBackgroundArtwork / IconOrLineArt → AdaptiveDocument:
//   recolor true scans and flat UI panels so text-heavy pages stay readable.
enum class DarkImageKind {
    Photo,
    LightBackgroundArtwork,
    IconOrLineArt,
    FullPageScan,
    Unknown,
};

struct PixelColor {
    float r = 0.f;
    float g = 0.f;
    float b = 0.f;
};

struct DarkImageFeatures {
    bool isColorful = false;
    float colorBucketRatio = 0.f;
    float transparentRatio = 0.f;
    float highLuminanceRatio = 0.f;
    float saturatedPixelRatio = 0.f;
    float chromaticPixelRatio = 0.f;
    float borderUniformity = 0.f;
    float borderLightRatio = 0.f;
    float flatAreaRatio = 0.f;
    float textureScore = 0.f;
    float luminanceVariance = 0.f;
    float pageCoverage = 0.f;
};

struct DarkImageAnalysis {
    DarkImageKind kind = DarkImageKind::Unknown;
    float confidence = 0.f;
    PixelColor estimatedBackground{};
    DarkImageFeatures features{};
};

enum class PdfDarkModeRenderer {
    LegacyBitmapPostProcess = 0,
    ObjectLevelDevice = 1,
};

enum class PdfDocumentColorMode {
    Auto = 0,
    Black = 1,
    Light = 2,
};

// Manual image choice while a dark theme is on and document color mode is Match theme.
// Auto is the existing per-image classifier. Original leaves pixels unchanged.
// Tone reseats lightness onto the theme in OKLab and keeps hue.
// Paper keeps picture colors and replaces white paper with the theme page color.
enum class PdfImageDarkStrategy {
    Auto = 0,
    Original,
    Tone,
    Paper,
};

// Per-render dark mode path (View target only for Smart/Legacy PDF paths).
enum class PageColorMode {
    Normal,
    LegacyInvert,
    SmartDark,
    FollowThemeDirect,
    FollowThemeV2, // Okular text/vector; full-page: photo-rect protect + Okular margins
    PreserveImages,
    ScanDark,
};

struct DarkModeOptions {
    float scanImageCoverageThreshold = 0.75f;
    float minScanDominantCoverage = 0.85f;
    float maxScanAspectSkew = 1.15f;
    int maxTextOpsForScanPage = 10;
    int maxVectorOpsForScanPage = 20;
    // Follow-theme fast path: LaTeX-like pages (many tiny text ops, almost no images).
    int followThemeBitmapRecolorMinTextOps = 60;
    int followThemeBitmapRecolorMaxImageOps = 4;
    float followThemeBitmapRecolorMaxImageCoverage = 0.12f;
    // 0=off, 1=blend near-white Preserve-image pixels toward page background
    float preserveImagePaperSoftening = 0.f;
    float lightFillChromaThreshold = 0.05f;
    float lightFillLuminanceThreshold = 0.45f;
};

// Full-bleed backgrounds / scans at or above this threshold are classified;
// colorful illustrations stay Preserve, true paper scans use AdaptiveDocument.
static constexpr float kMaxPreserveImagePageCoverage = 0.75f;

struct DarkModePalette {
    float textR = 0.f, textG = 0.f, textB = 0.f;
    float bgR = 1.f, bgG = 1.f, bgB = 1.f;
    float linkR = 0.f, linkG = 0.f, linkB = 0.f;
    float diffR = 1.f, diffG = 1.f, diffB = 1.f;
};

struct DarkModeProfile {
    PageColorMode mode = PageColorMode::Normal;
    COLORREF foreground = 0;
    COLORREF pageBackground = 0;
    COLORREF linkColor = 0;
    float strength = 1.f;
    bool debugOverlay = false;
    bool preservePdfImages = false;
    int preservePdfImagesMinSize = 72;
    DarkModePalette palette{};
    DarkModeOptions options{};
    u32 hash = 0;
};

struct ImageOccurrenceInfo {
    int occurrenceIndex = 0;
    RectF pageBounds{};
    bool isImageMask = false;
    bool hasAlpha = false;
    float pageCoverage = 0.f;
    bool looksLikePhoto = true;
    DarkImagePolicy policy = DarkImagePolicy::Preserve;
    DarkImageAnalysis analysis{};
};

struct DarkModePageAnalysis {
    int pageNumber = 0;
    RectF pageBounds{};
    bool isScannedPage = false;
    Vec<ImageOccurrenceInfo> images;
    u32 optionsHash = 0;
    void* processCache = nullptr;
};

struct DarkModeReplayState {
    int nextImageOccurrence = 0;
};

// PDF dark mode runtime options (not stored in settings file)
bool GetPreservePdfImagesInDarkMode();
void SetPreservePdfImagesInDarkMode(bool preserve);
// Smart/Auto and Light-Warm Smart: legacy post-process may skip embedded image rects on fixed PDFs.
bool PdfSmartModePreservesEmbeddedImages();
// Follow theme on dark themes: keep embedded/page images at original colors.
bool PdfFollowThemePreservesEmbeddedImageColors();
int GetPreservePdfImagesMinSize();
PdfDarkModeRenderer GetPdfDarkModeRenderer();

bool PdfDarkModeUsesObjectLevel();
bool DarkModeProfileUsesObjectLevel(const DarkModeProfile* profile);
bool DarkModeProfileUsesFollowThemeDirect(const DarkModeProfile* profile);
bool DarkModeProfileUsesFollowThemeV2(const DarkModeProfile* profile);
bool DarkModeProfileUsesLegacyPostProcess(const DarkModeProfile* profile);
void BuildViewDarkModeProfile(EngineBase* engine, DarkModeProfile* profile);
// Sidebar page thumbnails follow the app theme and ignore document color mode.
void BuildSidebarThumbDarkModeProfile(EngineBase* engine, DarkModeProfile* profile);
u32 PdfDarkModeComputeProfileHash(const DarkModeProfile* profile);
PdfDocumentColorMode GetPdfDocumentColorMode();
void SetPdfDocumentColorMode(PdfDocumentColorMode mode);
// Auto unless a dark theme is on, document color mode is Match theme, and the user picked another strategy.
PdfImageDarkStrategy GetPdfImageDarkStrategy();
void SetPdfImageDarkStrategy(PdfImageDarkStrategy strategy);
DarkModePalette PdfDarkModeThemePalette();
// OKLab tone map: hue stays, lightness is reseated onto the theme.
fz_image* PdfDarkModeRecolorImage(fz_context* ctx, fz_image* src, const DarkModePalette& palette, int preferMaxDim = 0);
// FollowThemeV2 automatic image treatment, without a page matrix. Null means draw the source unchanged.
fz_image* PdfDarkModeAutoProcessImage(fz_context* ctx, fz_image* src, const DarkModePalette& palette);
// Keep picture colors. White paper becomes the theme page color. A text scan also
// maps gray ink onto the theme text color so the page stays readable. Kept image, or null.
fz_image* PdfDarkModePaperKeepColorsImage(fz_context* ctx, fz_image* src, const DarkModePalette& palette,
                                          DarkModeEngineCache* engineCache, u32 profileHash);
const char* PdfDocumentColorModeDescription(PdfDocumentColorMode mode);
// Reflow EPUB/MOBI (MuPDF): Match-theme mode recolors the rendered page bitmap (including images).
bool ReflowEbookUsesThemeBitmapRecolor();
DarkModeOptions PdfDarkModeCurrentOptions();
u32 PdfDarkModeComputeOptionsHash();
DarkModePalette PdfDarkModeBuildPalette();

void PdfDarkModeFreeAnalysis(fz_context* ctx, DarkModePageAnalysis* analysis);

enum class FollowThemeScanProbe : u8 {
    Unknown = 0,
    Mixed = 1,
    PureScan = 2,
    // Few images; micro-span text (typical LaTeX). Whole-tile legacy recolor, not per-op wrap.
    BitmapRecolor = 3,
};

struct FollowThemePageProbeStats {
    int textOps = 0;
    int imageOps = 0;
    int vectorOps = 0;
    float maxImageCoverage = 0.f;
    float stackedImageCoverage = 0.f;
    bool hasDarkPaperAndLightText = false;
};

inline bool FollowThemePageStatsAllowBitmapRecolor(const FollowThemePageProbeStats& st, const DarkModeOptions& opts) {
    return st.imageOps <= opts.followThemeBitmapRecolorMaxImageOps &&
           st.maxImageCoverage <= opts.followThemeBitmapRecolorMaxImageCoverage;
}

inline bool FollowThemePageStatsMatchBitmapRecolor(const FollowThemePageProbeStats& st, const DarkModeOptions& opts) {
    return st.textOps >= opts.followThemeBitmapRecolorMinTextOps && FollowThemePageStatsAllowBitmapRecolor(st, opts);
}

// LaTeX books: only keep Mixed (per-image preserve) when a page has a large figure; dense text pages
// with a few small XObjects should still use whole-tile recolor for contrast and speed.
inline FollowThemeScanProbe PdfDarkModeLaTeXRefineFollowThemeProbe(FollowThemeScanProbe probe,
                                                                   const FollowThemePageProbeStats& st,
                                                                   const DarkModeOptions& opts) {
    if (probe != FollowThemeScanProbe::Mixed) {
        return probe;
    }
    if (st.textOps >= opts.followThemeBitmapRecolorMinTextOps && st.maxImageCoverage < 0.18f) {
        return FollowThemeScanProbe::BitmapRecolor;
    }
    return probe;
}

FollowThemeScanProbe PdfDarkModeProbeFollowThemeScanPage(fz_context* ctx, fz_page* page, const RectF& pageBounds,
                                                         FollowThemePageProbeStats* stats = nullptr);
FollowThemeScanProbe PdfDarkModeProbeFollowThemeScanList(fz_context* ctx, fz_display_list* list,
                                                         const RectF& pageBounds,
                                                         FollowThemePageProbeStats* stats = nullptr);

struct pdf_document;
bool PdfDarkModePdfMetadataSuggestsBitmapRecolorDoc(fz_context* ctx, pdf_document* doc);
bool PdfDarkModePdfMetadataSuggestsLayoutPhotoDoc(fz_context* ctx, pdf_document* doc);
bool PdfDarkModePdfMetadataSuggestsPaperCaptureDoc(fz_context* ctx, pdf_document* doc);
// DuXiu / Pdg2Pic / SuperStar etc.: full-page image scans → whole-tile bitmap recolor.
bool PdfDarkModePdfMetadataSuggestsFullPageScanDoc(fz_context* ctx, pdf_document* doc);
// Print-to-PDF / Acrobat Elements / PScript scans (multi-layer image pages, no text layer).
bool PdfDarkModePdfMetadataSuggestsPrintToPdfScanDoc(fz_context* ctx, pdf_document* doc);
// RAZ / Adobe Image Conversion / PDFdo.com: one full-bleed raster per page with art.
bool PdfDarkModePdfMetadataSuggestsImageConversionPictureBook(fz_context* ctx, pdf_document* doc);

void PdfDarkModeInvalidatePage(fz_context* ctx, FzPageInfo* pageInfo);

bool PdfDarkModeImageHasPreservablePhotoRects(fz_context* ctx, fz_image* image);
// Whole-tile recolor must not run on a photograph. Gray photos with a little
// color were missed by the thumbnail and then painted as 红头.
bool PdfDarkModeImageShouldStayOriginal(fz_context* ctx, fz_image* image);
// Full-decode portrait probe: B&W face on paper (RAZ) vs colored illustration on notebook scan.
bool PdfDarkModeImageDecodeLooksLikeGrayscalePortrait(fz_context* ctx, fz_image* image);

void ApplyAdaptiveDocumentDarkMode(float r, float g, float b, const DarkModePalette& palette, float* outR, float* outG,
                                   float* outB);

bool PdfDarkModeIsDecorativeStripImage(const RectF& imgRect, const RectF& pageBounds);
bool PdfDarkModeIsSubstantialFollowThemeArtwork(const RectF& imgRect, float pageArea);
bool PdfDarkModeIsPhotoFrameStripImage(const RectF& imgRect, const RectF& pageBounds, const Vec<RectF>* artworkBounds);
DarkImagePolicy PdfDarkModePolicyForFollowThemeImage(const RectF& imgBounds, bool isImageMask, const RectF& pageBounds,
                                                     const Vec<RectF>* artworkBounds = nullptr,
                                                     fz_context* ctx = nullptr, fz_image* image = nullptr,
                                                     DarkModeEngineCache* engineCache = nullptr);

// OKLab perceptual remap for SmartDark text/vector colors (Phase 2).
void MapRgbToDarkThemeOklab(float r, float g, float b, const DarkModePalette& palette, float* outRgb);
// A light marker (yellow highlight bar) drawn under text. Park it darker than the
// theme text so the inverted glyphs stay readable, and keep the hue visible.
void MapRgbLightMarkerToDarkTheme(float r, float g, float b, const DarkModePalette& palette, float* outRgb);
// Highlight shoulder only: compress the bright end, keep hue, do not invert. The Tone
// strategy does not use this; it reseats lightness onto the theme in OKLab.
void MapRgbPhotoDarkAdapt(float r, float g, float b, const DarkModePalette& palette, float* outRgb);
// Tone on a whole picture, then blend some of the original face back in.
// The live path uses the semantic mix: face about 60%, eyes and mouth 100%.
// PdfDarkModeToneThemeVariant writes one of the comparison grades 0..6 (A..G).
bool PdfDarkModeToneThemeRgbSamples(unsigned char* samples, int w, int h, int n, int stride,
                                    const DarkModePalette& palette);
// 0 dark only, 1..4 uniform 50/65/80/100, 5 semantic (face 60, eyes/mouth 100), 6 mild original face.
bool PdfDarkModeToneThemeVariant(unsigned char* samples, int w, int h, int n, int stride,
                                 const DarkModePalette& palette, int variant);
// Same adapt on an sRGB buffer. Lightness is split into structure and texture; only structure is darkened.
// n is bytes per pixel (3 or 4). Returns false if the buffer cannot be filtered; pixels are left unchanged.
bool PdfDarkModePhotoAdaptRgbSamples(unsigned char* samples, int w, int h, int n, int stride);

// Perceptual distance in OKLab (Phase 4 background matching).
float PdfDarkModeOklabDistance(float r1, float g1, float b1, float r2, float g2, float b2);

// Phase 4: edge-connected light background removal for LightBackgroundArtwork.
bool PdfDarkModeShouldBlendLightBackground(const DarkImageAnalysis& analysis);

// Phase 5: full-page scan remapping (Smart path only).
void PdfDarkModeRemapScanPixel(float r, float g, float b, const DarkImageAnalysis& analysis,
                               const DarkModePalette& palette, float* outR, float* outG, float* outB);

bool PdfDarkModeImageLooksLikePhoto(fz_context* ctx, fz_image* image);
bool PdfDarkModeImageLooksLikeDarkArtwork(fz_context* ctx, fz_image* image, float pageCoverage);

// Page-sized images normally recolor with the page (scans / full-bleed backgrounds).
// Cover illustrations that fill the page should still be preserved.
bool PdfDarkModePageDominantImageRecolors(fz_context* ctx, fz_image* image, float pageCoverage);

RectF PdfDarkModeClampImagePageRect(const RectF& imgPage, int imageW, int imageH);

// Cap bbox when embedded image dimensions are unknown (common with content-stream tiles).
RectF PdfDarkModeCapUnknownImagePageRect(const RectF& imgPage, float pageHeight);

// Gate for Legacy skip-rect preserve: combines bbox size, pixel stats, and artwork heuristics.
bool PdfDarkModeShouldPreserveEmbeddedImageRect(fz_context* ctx, fz_image* image, float pageCoverage, int devW,
                                                int devH);

// Stricter pixel gate used by PdfDarkModeShouldPreserveEmbeddedImageRect.
bool PdfDarkModeImageShouldPreserveInLegacy(fz_context* ctx, fz_image* image, float pageCoverage = 0.f, int devW = 0,
                                            int devH = 0);

bool PdfDarkModeImageIsConfirmedArtwork(fz_context* ctx, fz_image* image, float pageCoverage, int devW, int devH);

// Phase 3: fz_image pixel analysis (page-independent; safe for tile-free classification).
DarkImageAnalysis PdfDarkModeAnalyzeImage(fz_context* ctx, fz_image* image, float pageCoverage,
                                          bool pageIsScannedHint = false);

DarkImageKind PdfDarkModeClassifyImageFeatures(const DarkImageFeatures& features, float pageCoverage,
                                               bool pageIsScannedHint, float* outConfidence);

bool PdfDarkModeFeaturesLookLikePhoto(const DarkImageFeatures& f);
bool PdfDarkModeFeaturesLookLikeGrayscalePhoto(const DarkImageFeatures& f);
bool PdfDarkModeFeaturesLookLikeBwLineArtScan(const DarkImageFeatures& f);
bool PdfDarkModeFeaturesLookLikeSoftCreamIllustration(const DarkImageFeatures& f);
// Pastel callout / "Do You Know?" panels: mostly light paper, not a photo.
bool PdfDarkModeFeaturesLookLikeLightDocumentPanel(const DarkImageFeatures& f);
bool PdfDarkModeFeaturesLookLikeNotebookIllustrationPage(const DarkImageFeatures& f);
bool PdfDarkModeFeaturesLookLikeGovernmentPaperScan(const DarkImageFeatures& f);
bool PdfDarkModeFeaturesLookLikeOfficePaperForDarkBinarize(const DarkImageFeatures& f);
// Noisy JPEG text scans (medical/office): steep ink/paper binarize, not linear invert.
bool PdfDarkModeFeaturesLookLikeFullPageTextScanForBinarize(const DarkImageFeatures& f);
bool PdfDarkModeFullResStatsAllowGovernmentPaperBinarize(const DarkImageAnalysis* imgAnalysis, float paperRatio,
                                                         float satRatio, float chromaRatio, float lumVar);
bool PdfDarkModeVetoGovernmentPaperBinarize(const DarkImageAnalysis* imgAnalysis, float paperRatio, float satRatio,
                                            float chromaRatio, float lumVar);
// Full-res stats: paper page with a localized color photo (RAZ Wildlife Rescue p.8).
// Thumbnail line-art must not force a whole-page government-paper remap.
bool PdfDarkModeFullResStatsLookLikeInsetPhotoOnPaper(float paperRatio, float satRatio, float chromaRatio,
                                                      float lumVar);
// Full-res color art (RAZ red callout / portrait) whose thumbnail looks like line-art.
// Must not take government-paper binarize. 连环画 cream pages stay sat~0.16.
bool PdfDarkModeFullResStatsLookLikeColorIllustrationNotLineArt(float satRatio, float chromaRatio);
// Cream/yellow 连环画 (runtime 红楼梦 p.7 / p.56): modest sat, chroma >> sat,
// decorative non-white border, no red callout. RAZ white-margin + red boxes stay out.
bool PdfDarkModeFullResStatsLookLikeAgedYellowLineArtPage(float paperRatio, float satRatio, float chromaRatio,
                                                          float lumVar, float borderPaperRatio, float redInkRatio);
// Grayscale RAZ historical photos (Dust Bowl p.16): sat/chroma are 0 so the color
// gate above fails. Require found photo-island rects so 连环画 ink fields stay out.
bool PdfDarkModeFullResStatsLookLikeInsetGrayPhotoIslands(float paperRatio, float satRatio, float chromaRatio,
                                                          float lumVar, int nPhotoRects, float largestRectCoverage);
// Full-res 公文 / office scans that miss the line-art thumbnail (JPEG grain, red seal).
// High paper + low variance, not RAZ photo pages (those keep higher lumVar or sat).
bool PdfDarkModeFullResStatsLookLikeOfficeScanForGovPaper(float paperRatio, float satRatio, float chromaRatio,
                                                          float lumVar, float redInkRatio = 0.f);
bool PdfDarkModeFeaturesLookLikeFadedOfficeScanNotCream(const DarkImageFeatures& f);
bool PdfDarkModeShouldPreserveImageFeatures(const DarkImageFeatures& f, float pageCoverage);

DarkImagePolicy PdfDarkModePolicyForImageKind(DarkImageKind kind, bool isImageMask);
// Match-theme guard: map Preserve → AdaptiveDocument for white scan pages (not designed art).
DarkImagePolicy PdfDarkModeClampFollowThemePolicy(DarkImagePolicy policy, float pageCoverage,
                                                  const DarkImageAnalysis& analysis);

void PdfDarkModeCompressPhotoHighlights(float r, float g, float b, float* outR, float* outG, float* outB);

const char* PdfDarkModeKindDebugLabel(DarkImageKind kind);
