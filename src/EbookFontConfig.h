/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#pragma once

#include "EbookTypography.h"

enum class DisplayMode;

constexpr const char* kDefaultEbookLatinFontFamily = "Literata";
constexpr const char* kDefaultEbookCjkFontFamily = "Source Han Serif SC";
constexpr const char* kBundledEbookLatinFontSourceSerif = "Source Serif 4";
constexpr const char* kBundledEbookCjkFontWenkai = "LXGW WenKai";

#ifdef __cplusplus
extern "C" {
#endif
void sumatra_set_ebook_font_config(const char* cjk_family, const char* cjk_file);
#ifdef __cplusplus
}
#endif

// Read GlobalPrefs::eBookUI and push config to MuPDF + GDI+ paths.
void ApplyEbookFontSettingsFromPrefs();

const char* GetEbookLatinFontFamily();
const char* GetEbookCjkFontFamily();
const char* GetEbookCjkFontFile();

const WCHAR* GetEbookLatinFontFamilyW();
const WCHAR* GetEbookCjkFontFamilyW();

bool IsEbookCjkFontRequest(const char* fontName);
bool IsEbookCjkFontRequestW(const WCHAR* fontName);

bool IsBundledLatinFontFamily(const char* family);
bool IsBundledCjkFontFamily(const char* family);
bool IsSourceHanScFontFamily(const char* family);
bool IsLxgwWenkaiFontFamily(const char* family);

const char* NormalizeEbookLatinFontFamily(const char* family);
const char* NormalizeEbookCjkFontFamily(const char* family);
const char* GetEbookLatinFontMenuLabel(const char* canonicalFamily);
const char* GetEbookCjkFontMenuLabel(const char* canonicalFamily);
bool EbookLatinFontFamiliesEquivalent(const char* a, const char* b);
bool EbookCjkFontFamiliesEquivalent(const char* a, const char* b);

bool UsesCustomInstalledEbookFonts();
bool UsesNonDefaultEbookReaderFonts();

// Reader limits keep font sizes useful for reading.
constexpr float kEbookFontSizeMinPt = 8.f;
constexpr float kEbookFontSizeMaxPt = 32.f;
constexpr float kEbookFontSizeBuiltinPt = 11.f;
constexpr float kDefaultEbookReaderFontSizePt = 14.f;
constexpr float kEbookFontSizeStepPt = 2.f;

bool UsesEbookOpeningDefaults(const char* filePath);
DisplayMode GetDefaultEbookDisplayMode(const char* filePath);

float GetEbookReaderFontSizePt(const char* filePath = nullptr);
float GetEffectiveEbookFontSizePt(const char* filePath = nullptr);
bool UsesNonDefaultEbookFontSize(const char* filePath = nullptr);
bool CanIncreaseEbookFontSize(const char* filePath = nullptr);
bool CanDecreaseEbookFontSize(const char* filePath = nullptr);
// direction: +1 larger, -1 smaller. Returns false if already at limit.
bool AdjustEbookFontSize(int direction, const char* filePath);
// Clears the book override and restores the reading options default.
bool ResetEbookFontSize(const char* filePath = nullptr);

enum class EpubParagraphLayoutMode {
    Inherit,
    Enhanced,
    Original
};

struct EpubParagraphLayout {
    int paragraphSpacing = 0;
    int lineSpacing = 0;
    int firstLineIndent = 0;
    int alignment = 0;
    EpubParagraphLayoutMode mode = EpubParagraphLayoutMode::Inherit;
    bool HasAdjustments() const { return paragraphSpacing || lineSpacing || firstLineIndent || alignment; }
};
EpubParagraphLayout GetEpubParagraphLayout(const char* path);
void SetEpubParagraphLayout(const char* path, EpubParagraphLayout layout);
EpubParagraphLayout GetEffectiveEbookParagraphLayout(const char* path);
TempStr BuildEbookParagraphLayoutCss(const char* path, const char* selector);

// CSS fragments for MuPDF user stylesheet.
TempStr BuildEbookReaderFontCss(EbookTypographyKind typographyKind);
TempStr BuildEbookFallbackFontCss();
TempStr BuildEbookForceFontCss(EbookTypographyKind typographyKind);
// displayDpi: same DPI used for fz_layout_document page size (EngineMupdf::displayDPI).
TempStr BuildEbookForceFontSizeCss(int displayDpi, const char* filePath = nullptr, bool preserveRelativeSizes = false);
