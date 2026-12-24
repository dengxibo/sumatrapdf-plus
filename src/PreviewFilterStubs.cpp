/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

#include "utils/BaseUtil.h"

#include "AppTools.h"
#include "Annotation.h"
#include "EbookFontConfig.h"
#include "EbookTypography.h"
#include "OcrTextMerge.h"
#include "OfficeConvert.h"
#include "PdfDarkMode.h"
#include "PdfPaperPlateDevice.h"
#include "Theme.h"

class EngineBase;
struct RenderedBitmap;

struct GlobalPrefs;

// Minimal stubs for PdfFilter/PdfPreview builds that compile EngineMupdf.cpp and
// EpubMeta.cpp without the full SumatraPDF settings / app-data stack.

GlobalPrefs* gGlobalPrefs = nullptr;

// Shell extensions must not launch Word COM. Classic .doc conversion stays in
// the main app (OfficeConvert.cpp); filter/preview just refuse those files.
char* ConvertOleOfficeToDocx(const char* srcPath, char* errOut, int errOutLen) {
    (void)srcPath;
    if (errOut && errOutLen > 0) {
        str::BufSet(errOut, errOutLen, "Office conversion is not available here.");
    }
    return nullptr;
}

bool IsCachedOleOfficeDocx(const char* path) {
    (void)path;
    return false;
}

void ForgetCachedOleOfficeDocx(const char* srcPath) {
    (void)srcPath;
}

TempStr GetPathInAppDataDirTemp(const char* fileName) {
    (void)fileName;
    return nullptr;
}

bool EbookOverridesBookFont() {
    return false;
}

bool EbookLayoutSizeIsUserOverride() {
    return false;
}

EbookReadestPageCss EbookReadestPageCurrent() {
    return {};
}

void EbookReadestPageRemember(const EbookReadestPageCss&) {}

bool EbookReadestPageFromViewport(int, int, int, int, int, EbookReadestPageCss* out, bool) {
    if (out) {
        *out = {};
    }
    return false;
}

int EbookReadestColumnCount(int, int) {
    return 1;
}

bool UsesNonDefaultEbookReaderFonts() {
    return false;
}

bool UsesNonDefaultEbookFontSize(const char*) {
    return false;
}

EbookTypographyKind GetEbookTypographyKind() {
    return EbookTypographyKind::Latin;
}

void SetEbookTypographyKind(EbookTypographyKind kind) {
    (void)kind;
}

void SetEbookReaderStyleMobi(bool readerStyle) {
    (void)readerStyle;
}

TempStr BuildEbookReaderFontCss(EbookTypographyKind typographyKind) {
    (void)typographyKind;
    return nullptr;
}

TempStr BuildEbookPreserveFontCss(EbookTypographyKind typographyKind) {
    (void)typographyKind;
    return nullptr;
}

TempStr BuildEbookOverrideFontCss(EbookTypographyKind typographyKind) {
    (void)typographyKind;
    return nullptr;
}

TempStr BuildEbookFallbackFontCss() {
    return nullptr;
}

TempStr BuildEbookForceFontCss(EbookTypographyKind typographyKind) {
    (void)typographyKind;
    return nullptr;
}

TempStr BuildEbookForceFontSizeCss(int displayDpi, const char*, bool) {
    (void)displayDpi;
    return nullptr;
}

EbookTypographyKind DetectMobiReaderTypography(const ByteSlice& html) {
    (void)html;
    return EbookTypographyKind::Latin;
}

bool EbookReaderStyleMobi() {
    return false;
}

bool EbookUsesCjkTypography() {
    return false;
}

const char* GetEbookLatinFontFamily() {
    return kDefaultEbookLatinFontFamily;
}

const char* GetEbookCjkFontFamily() {
    return kDefaultEbookCjkFontFamily;
}

const WCHAR* GetEbookLatinFontFamilyW() {
    return nullptr;
}

const WCHAR* GetEbookCjkFontFamilyW() {
    return nullptr;
}

float GetEbookReaderFontSizePx(const char*) {
    return kEbookFontSizeBuiltinPx;
}

bool IsEbookCjkFontRequestW(const WCHAR* fontName) {
    (void)fontName;
    return false;
}

bool IsBundledCjkFontFamily(const char* family) {
    (void)family;
    return false;
}

Annotation::~Annotation() {}

const char* SkipEbookLeadingIndent(const char* text, const char* end) {
    (void)end;
    return text;
}

EpubParagraphLayout GetEffectiveEbookParagraphLayout(const char* path) {
    (void)path;
    return {};
}

TempStr BuildEbookParagraphLayoutCss(const char* path, const char* selector) {
    (void)path;
    (void)selector;
    return nullptr;
}

bool OcrJoinNeedsSpace(const char* left, const char* right) {
    (void)left;
    (void)right;
    return false;
}

EngineBase* CreateEngineKf8FromFile(const char* path, int dpi) {
    (void)path;
    (void)dpi;
    return nullptr;
}

void EngineMupdfCollectEpubNotes(EngineBase* engine, const char* path) {
    (void)engine;
    (void)path;
}

bool ThemeCustomPaperKeepsArtwork() {
    return false;
}

COLORREF ThemeWarmPageBackgroundColor() {
    return RGB(0xF7, 0xF1, 0xE3);
}

fz_device* PdfPaperPlateWrapDevice(fz_context* ctx, fz_device* inner) {
    (void)ctx;
    return inner;
}

void ApplyRenderThemePostColors(EngineBase* engine, RenderedBitmap* bmp, int pageNo, float zoom, const RectF* pageRect,
                                const DarkModeProfile* profile, int rotation) {
    (void)engine;
    (void)bmp;
    (void)pageNo;
    (void)zoom;
    (void)pageRect;
    (void)profile;
    (void)rotation;
}

void ApplyRenderThemePostColors(EngineBase* engine, RenderedBitmap* bmp, int pageNo, float zoom, const RectF* pageRect,
                                const DarkModeProfile* profile) {
    ApplyRenderThemePostColors(engine, bmp, pageNo, zoom, pageRect, profile, 0);
}
