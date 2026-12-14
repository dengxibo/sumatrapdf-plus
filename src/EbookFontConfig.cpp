/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "Settings.h"
#include "GlobalPrefs.h"
#include "DisplayMode.h"
#include "FileHistory.h"
#include "SumatraPDF.h"
#include "EbookFontConfig.h"
#include "EbookInstalledFonts.h"
#include "utils/GdiPlusUtil.h"
#include "mui/Mui.h"

extern EBookUI* GetEBookUI();

static char gLatinFontFamily[128] = {};
static char gCjkFontFamily[128] = {};
static char gCjkFontFile[MAX_PATH] = "";
static AutoFreeWStr gLatinFontFamilyW;
static AutoFreeWStr gCjkFontFamilyW;
static bool gEbookFontDefaultsInited = false;

static void RefreshWideNames() {
    gLatinFontFamilyW.SetCopy(ToWStrTemp(gLatinFontFamily));
    gCjkFontFamilyW.SetCopy(ToWStrTemp(gCjkFontFamily));
}

static void EnsureEbookFontDefaults() {
    if (gEbookFontDefaultsInited) {
        return;
    }
    str::BufSet(gLatinFontFamily, sizeof(gLatinFontFamily), kDefaultEbookLatinFontFamily);
    str::BufSet(gCjkFontFamily, sizeof(gCjkFontFamily), kDefaultEbookCjkFontFamily);
    RefreshWideNames();
    gEbookFontDefaultsInited = true;
}

static bool Utf8Contains(const char* haystack, const char* needle) {
    return haystack && needle && strstr(haystack, needle) != nullptr;
}

bool IsBundledLatinFontFamily(const char* family) {
    if (!family || !family[0]) {
        return false;
    }
    return str::StartsWithI(family, "Literata") || str::StartsWithI(family, "Source Serif");
}

bool IsSourceHanScFontFamily(const char* family) {
    if (!family || !family[0]) {
        return false;
    }
    if (str::EqI(family, kDefaultEbookCjkFontFamily)) {
        return true;
    }
    if (str::EqI(family, "\xe6\x80\x9d\xe6\xba\x90\xe5\xae\x8b\xe4\xbd\x93") ||
        str::EqI(family, "\xe6\x80\x9d\xe6\xba\x90\xe5\xae\x8b\xe9\xab\x94")) {
        return true;
    }
    if (str::StartsWithI(family, "Source Han Serif") || str::StartsWithI(family, "Noto Serif CJK")) {
        return true;
    }
    return Utf8Contains(family, "\xe6\x80\x9d\xe6\xba\x90"); // 思源
}

bool IsLxgwWenkaiFontFamily(const char* family) {
    if (!family || !family[0]) {
        return false;
    }
    if (str::StartsWithI(family, "LXGW")) {
        return true;
    }
    return Utf8Contains(family, "\xe9\x9c\x9e\xe9\x82\x97") || // 霞鹜
           Utf8Contains(family, "\xe9\x9c\x9e\xe9\xb\xb") ||   // 霞鶩
           Utf8Contains(family, "\xe6\x96\x87\xe9\x91\x8b");   // 文楷
}

bool IsBundledCjkFontFamily(const char* family) {
    if (!family || !family[0]) {
        return false;
    }
    if (IsSourceHanScFontFamily(family)) {
        return true;
    }
    return IsLxgwWenkaiFontFamily(family);
}

const char* NormalizeEbookLatinFontFamily(const char* family) {
    if (str::EqI(family, "System")) {
        return kDefaultEbookLatinFontFamily;
    }
    if (!family || !family[0]) {
        return kDefaultEbookLatinFontFamily;
    }
    if (str::StartsWithI(family, "Literata")) {
        return kDefaultEbookLatinFontFamily;
    }
    if (str::StartsWithI(family, "Source Serif")) {
        return kBundledEbookLatinFontSourceSerif;
    }
    return family;
}

const char* NormalizeEbookCjkFontFamily(const char* family) {
    if (str::EqI(family, "System")) {
        return kDefaultEbookCjkFontFamily;
    }
    if (!family || !family[0]) {
        return kDefaultEbookCjkFontFamily;
    }
    if (IsSourceHanScFontFamily(family)) {
        return kDefaultEbookCjkFontFamily;
    }
    if (IsLxgwWenkaiFontFamily(family)) {
        return kBundledEbookCjkFontWenkai;
    }
    return family;
}

const char* GetEbookLatinFontMenuLabel(const char* canonicalFamily) {
    const char* family = NormalizeEbookLatinFontFamily(canonicalFamily);
    if (str::EqI(family, kDefaultEbookLatinFontFamily)) {
        return kDefaultEbookLatinFontFamily;
    }
    if (str::EqI(family, kBundledEbookLatinFontSourceSerif)) {
        return kBundledEbookLatinFontSourceSerif;
    }
    return family;
}

const char* GetEbookCjkFontMenuLabel(const char* canonicalFamily) {
    const char* family = NormalizeEbookCjkFontFamily(canonicalFamily);
    if (str::EqI(family, kDefaultEbookCjkFontFamily)) {
        return "\xe6\x80\x9d\xe6\xba\x90\xe5\xae\x8b\xe4\xbd\x93"; // 思源宋体
    }
    if (str::EqI(family, kBundledEbookCjkFontWenkai)) {
        return "\xe9\x9c\x9e\xe9\x82\x97\xe6\x96\x87\xe9\x91\x8b"; // 霞鹜文楷
    }
    return GetInstalledCjkFontMenuLabel(family);
}

bool EbookLatinFontFamiliesEquivalent(const char* a, const char* b) {
    return str::EqI(NormalizeEbookLatinFontFamily(a), NormalizeEbookLatinFontFamily(b));
}

bool EbookCjkFontFamiliesEquivalent(const char* a, const char* b) {
    return str::EqI(NormalizeEbookCjkFontFamily(a), NormalizeEbookCjkFontFamily(b));
}

bool UsesCustomInstalledEbookFonts() {
    EnsureEbookFontDefaults();
    return !IsBundledLatinFontFamily(gLatinFontFamily) || !IsBundledCjkFontFamily(gCjkFontFamily);
}

bool UsesNonDefaultEbookReaderFonts() {
    EnsureEbookFontDefaults();
    if (!EbookLatinFontFamiliesEquivalent(gLatinFontFamily, kDefaultEbookLatinFontFamily)) {
        return true;
    }
    if (!EbookCjkFontFamiliesEquivalent(gCjkFontFamily, kDefaultEbookCjkFontFamily)) {
        return true;
    }
    return UsesCustomInstalledEbookFonts();
}

bool EbookOverridesBookFont() {
    return gGlobalPrefs && gGlobalPrefs->eBookUI.overrideBookFont;
}

struct BookFontSize {
    char* path;
    float size;
    EpubParagraphLayout paragraphLayout{};
};
static SRWLOCK gBookFontSizeLock = SRWLOCK_INIT;
static Vec<BookFontSize> gBookFontSizes;

EpubParagraphLayout GetEpubParagraphLayout(const char* path) {
    EpubParagraphLayout layout{};
    AcquireSRWLockShared(&gBookFontSizeLock);
    for (const auto& book : gBookFontSizes) {
        if (str::EqI(book.path, path)) {
            layout = book.paragraphLayout;
            break;
        }
    }
    ReleaseSRWLockShared(&gBookFontSizeLock);
    return layout;
}

void SetEpubParagraphLayout(const char* path, EpubParagraphLayout layout) {
    if (FileState* fs = gFileHistory.FindByPath(path)) {
        fs->epubParagraphSpacing = layout.paragraphSpacing;
        fs->epubLineSpacing = layout.lineSpacing;
        fs->epubFirstLineIndent = layout.firstLineIndent;
        fs->epubTextAlignment = layout.alignment;
        fs->epubParagraphLayoutMode = (int)layout.mode;
    }
    AcquireSRWLockExclusive(&gBookFontSizeLock);
    for (auto& book : gBookFontSizes) {
        if (str::EqI(book.path, path)) {
            book.paragraphLayout = layout;
            ReleaseSRWLockExclusive(&gBookFontSizeLock);
            return;
        }
    }
    gBookFontSizes.Append({str::Dup(path), 0.f, layout});
    ReleaseSRWLockExclusive(&gBookFontSizeLock);
}

EpubParagraphLayout GetEffectiveEbookParagraphLayout(const char* path) {
    auto layout = GetEpubParagraphLayout(path);
    if (layout.mode == EpubParagraphLayoutMode::Original) return {};
    if (const auto* ui = GetEBookUI()) {
        if (!layout.paragraphSpacing) layout.paragraphSpacing = ui->defaultEpubParagraphSpacing;
        if (!layout.lineSpacing) layout.lineSpacing = ui->defaultEpubLineSpacing;
        if (!layout.firstLineIndent) layout.firstLineIndent = ui->defaultEpubFirstLineIndent;
        if (!layout.alignment) layout.alignment = ui->defaultEpubTextAlignment;
    }
    if (layout.paragraphSpacing < 0 || layout.paragraphSpacing > 3) layout.paragraphSpacing = 0;
    if (layout.lineSpacing < 0 || layout.lineSpacing > 3) layout.lineSpacing = 0;
    if (layout.firstLineIndent < 0 || layout.firstLineIndent > 2) layout.firstLineIndent = 0;
    if (layout.alignment < 0 || layout.alignment > 2) layout.alignment = 0;
    if (layout.mode == EpubParagraphLayoutMode::Enhanced && !layout.HasAdjustments()) layout.lineSpacing = 2;
    return layout;
}

TempStr BuildEbookParagraphLayoutCss(const char* path, const char* selector) {
    auto layout = GetEffectiveEbookParagraphLayout(path);
    StrBuilder css;
    if (layout.paragraphSpacing >= 1 && layout.paragraphSpacing <= 3) {
        const char* margins[] = {"0.15em", "0.6em", "1em"};
        css.AppendFmt("%s { margin-top: 0 !important; margin-bottom: %s !important; }\n", selector,
                      margins[layout.paragraphSpacing - 1]);
    }
    if (layout.lineSpacing >= 1 && layout.lineSpacing <= 3) {
        const char* heights[] = {"1.25", "1.55", "1.85"};
        css.AppendFmt("%s { line-height: %s !important; }\n", selector, heights[layout.lineSpacing - 1]);
    }
    if (layout.firstLineIndent == 1 || layout.firstLineIndent == 2) {
        css.AppendFmt("%s { text-indent: %s !important; }\n", selector, layout.firstLineIndent == 1 ? "0" : "2em");
    }
    if (layout.alignment == 1 || layout.alignment == 2) {
        css.AppendFmt("%s { text-align: %s !important; }\n", selector, layout.alignment == 1 ? "left" : "justify");
    }
    return css.IsEmpty() ? nullptr : str::DupTemp(css.Get());
}

bool UsesEbookOpeningDefaults(const char* path) {
    if (!path) return false;
    const char* extensions[] = {".epub", ".mobi", ".azw",  ".azw1",    ".azw3", ".prc", ".fb2",
                                ".fb2z", ".fbz",  ".zfb2", ".fb2.zip", ".pdb",  ".txt"};
    for (const char* ext : extensions) {
        if (str::EndsWithI(path, ext)) return true;
    }
    return false;
}

DisplayMode GetDefaultEbookDisplayMode(const char* path) {
    if (!UsesEbookOpeningDefaults(path)) return DisplayMode::Automatic;
    if (gGlobalPrefs && !gGlobalPrefs->eBookUI.openEpubInContinuousFacing) {
        return gGlobalPrefs->defaultDisplayModeEnum;
    }
    return DisplayMode::ContinuousFacing;
}

static float GetBookFontSize(const char* path) {
    if (!path) return 0.f;
    AcquireSRWLockShared(&gBookFontSizeLock);
    float size = 0.f;
    for (auto& book : gBookFontSizes) {
        if (str::EqI(book.path, path)) {
            size = book.size;
            break;
        }
    }
    ReleaseSRWLockShared(&gBookFontSizeLock);
    return size;
}
static bool SetBookFontSize(const char* path, float size) {
    if (!path) return false;
    if (FileState* fs = gFileHistory.FindByPath(path)) fs->ebookFontSize = size;
    AcquireSRWLockExclusive(&gBookFontSizeLock);
    bool found = false;
    for (auto& book : gBookFontSizes) {
        if (str::EqI(book.path, path)) {
            book.size = size;
            found = true;
            break;
        }
    }
    if (!found) gBookFontSizes.Append({str::Dup(path), size});
    ReleaseSRWLockExclusive(&gBookFontSizeLock);
    return true;
}

float GetEbookReaderFontSizePx(const char* filePath) {
    float bookSize = GetBookFontSize(filePath);
    if (bookSize >= kEbookFontSizeMinPx && bookSize <= kEbookFontSizeMaxPx) return bookSize;
    auto* ui = GetEBookUI();
    if (UsesEbookOpeningDefaults(filePath)) {
        float size = ui ? ui->defaultFontSize : 0.f;
        return size >= kEbookFontSizeMinPx && size <= kEbookFontSizeMaxPx ? size : kDefaultEbookReaderFontSizePx;
    }
    if (!ui || ui->fontSize < kEbookFontSizeMinPx || ui->fontSize > kEbookFontSizeMaxPx) {
        return 0.f;
    }
    return ui->fontSize;
}

bool UsesNonDefaultEbookFontSize(const char* filePath) {
    return filePath ? GetBookFontSize(filePath) > 0.f : GetEbookReaderFontSizePx() > 0.f;
}

float GetEffectiveEbookFontSizePx(const char* filePath) {
    float cssPx = GetEbookReaderFontSizePx(filePath);
    if (cssPx > 0.f) {
        return cssPx;
    }
    return kEbookFontSizeBuiltinPx;
}

bool CanIncreaseEbookFontSize(const char* filePath) {
    return GetEffectiveEbookFontSizePx(filePath) < kEbookFontSizeMaxPx;
}

bool CanDecreaseEbookFontSize(const char* filePath) {
    return GetEffectiveEbookFontSizePx(filePath) > kEbookFontSizeMinPx;
}

bool AdjustEbookFontSize(int direction, const char* filePath) {
    if (direction == 0) {
        return false;
    }
    if (direction > 0) {
        if (!CanIncreaseEbookFontSize(filePath)) {
            return false;
        }
    } else if (!CanDecreaseEbookFontSize(filePath)) {
        return false;
    }
    float effective = GetEffectiveEbookFontSizePx(filePath);
    float next = effective + (float)direction * kEbookFontSizeStepPx;
    next = limitValue(next, kEbookFontSizeMinPx, kEbookFontSizeMaxPx);
    return SetBookFontSize(filePath, next);
}
bool ResetEbookFontSize(const char* filePath) {
    return GetBookFontSize(filePath) > 0.f && SetBookFontSize(filePath, 0.f);
}

void ApplyEbookFontSettingsFromPrefs() {
    EnsureEbookFontDefaults();
    AcquireSRWLockExclusive(&gBookFontSizeLock);
    for (auto& book : gBookFontSizes) free(book.path);
    gBookFontSizes.Reset();
    if (gFileHistory.states) {
        for (auto* fs : *gFileHistory.states) {
            if (UsesEbookOpeningDefaults(fs->filePath)) {
                // Keep the override from the remembered view when merging the old view-specific settings.
                if (fs->ebookFontSize == 0.f) {
                    DisplayMode openingMode = GetDefaultEbookDisplayMode(fs->filePath);
                    DisplayMode mode = DisplayModeFromString(fs->displayMode, openingMode);
                    if (mode == DisplayMode::Automatic) mode = openingMode;
                    bool facing = IsFacing(mode) || IsBookView(mode);
                    float preferred = facing ? fs->ebookFacingFontSize : fs->ebookSinglePageFontSize;
                    float other = facing ? fs->ebookSinglePageFontSize : fs->ebookFacingFontSize;
                    float size = preferred > 0.f ? preferred : other;
                    if (size > 0.f) fs->ebookFontSize = limitValue(size, kEbookFontSizeMinPx, kEbookFontSizeMaxPx);
                }
                fs->ebookSinglePageFontSize = 0.f;
                fs->ebookFacingFontSize = 0.f;
            }
            EpubParagraphLayout layout{fs->epubParagraphSpacing, fs->epubLineSpacing, fs->epubFirstLineIndent,
                                       fs->epubTextAlignment, (EpubParagraphLayoutMode)fs->epubParagraphLayoutMode};
            if (fs->ebookFontSize > 0.f || layout.HasAdjustments() || layout.mode != EpubParagraphLayoutMode::Inherit) {
                gBookFontSizes.Append({str::Dup(fs->filePath), fs->ebookFontSize, layout});
            }
        }
    }
    ReleaseSRWLockExclusive(&gBookFontSizeLock);
    auto* ui = GetEBookUI();
    const char* latin = ui && ui->fontFamily ? ui->fontFamily : kDefaultEbookLatinFontFamily;
    const char* cjk = ui && ui->cjkFontFamily ? ui->cjkFontFamily : kDefaultEbookCjkFontFamily;
    str::BufSet(gLatinFontFamily, sizeof(gLatinFontFamily), NormalizeEbookLatinFontFamily(latin));
    str::BufSet(gCjkFontFamily, sizeof(gCjkFontFamily), NormalizeEbookCjkFontFamily(cjk));
    if (ui && ui->cjkFontFile && ui->cjkFontFile[0] && IsBundledCjkFontFamily(gCjkFontFamily)) {
        str::BufSet(gCjkFontFile, sizeof(gCjkFontFile), ui->cjkFontFile);
    } else {
        gCjkFontFile[0] = '\0';
    }
    RefreshWideNames();
    ConfigureBundledReaderLatinFont(gLatinFontFamily);
    ConfigureBundledReaderCjkFont(gCjkFontFamily, gCjkFontFile[0] ? gCjkFontFile : nullptr);
    sumatra_set_ebook_font_config(gCjkFontFamily, gCjkFontFile);
    mui::ClearCachedFonts();
    ResetBundledReaderFonts();
}

const char* GetEbookLatinFontFamily() {
    EnsureEbookFontDefaults();
    return gLatinFontFamily;
}

const char* GetEbookCjkFontFamily() {
    EnsureEbookFontDefaults();
    return gCjkFontFamily;
}

const char* GetEbookCjkFontFile() {
    return gCjkFontFile[0] ? gCjkFontFile : nullptr;
}

const WCHAR* GetEbookLatinFontFamilyW() {
    EnsureEbookFontDefaults();
    return gLatinFontFamilyW;
}

const WCHAR* GetEbookCjkFontFamilyW() {
    EnsureEbookFontDefaults();
    return gCjkFontFamilyW;
}

static bool NamesMatchIW(const WCHAR* a, const WCHAR* b) {
    return a && b && str::EqI(a, b);
}

bool IsEbookCjkFontRequest(const char* fontName) {
    if (!fontName) {
        return false;
    }
    return EbookCjkFontFamiliesEquivalent(fontName, gCjkFontFamily);
}

bool IsEbookCjkFontRequestW(const WCHAR* fontName) {
    if (!fontName) {
        return false;
    }
    if (NamesMatchIW(fontName, gCjkFontFamilyW)) {
        return true;
    }
    TempStr utf8 = ToUtf8Temp(fontName);
    return utf8 && EbookCjkFontFamiliesEquivalent(utf8, gCjkFontFamily);
}

static TempStr CssFontFamilyToken(const char* family) {
    if (!family || !family[0]) {
        return nullptr;
    }
    if (str::Find(family, " ")) {
        return str::FormatTemp("\"%s\"", family);
    }
    return (TempStr)family;
}

TempStr BuildEbookReaderFontCss(EbookTypographyKind typographyKind) {
    TempStr latin = CssFontFamilyToken(gLatinFontFamily);
    TempStr cjk = CssFontFamilyToken(gCjkFontFamily);
    if (typographyKind == EbookTypographyKind::Cjk) {
        return str::FormatTemp(
            R"(/* Default body face only; book CSS (e.g. STKai / MKai PRC) keeps priority on styled elements. */
html, body {
  font-family: %s, "思源宋体", "Source Han Serif", "Noto Serif CJK SC", %s, Georgia, "NSimSun", "SimSun", "宋体", serif !important;
}
)",
            cjk, latin);
    }
    return str::FormatTemp(
        R"(/* Default body face only; book CSS (e.g. STKai for 书虫) keeps priority on styled elements. */
html, body {
  font-family: %s, Georgia, Charter, "Palatino Linotype", "Times New Roman", serif !important;
}
)",
        latin);
}

TempStr BuildEbookPreserveFontCss(EbookTypographyKind typographyKind) {
    TempStr latin = CssFontFamilyToken(gLatinFontFamily);
    TempStr cjk = CssFontFamilyToken(gCjkFontFamily);
    // Readest leaves Override Book Font off by default. A rule on html, with
    // no !important, is only the inherited fallback. Publisher font-family on
    // body, headings, spans and classes is a specified value and wins.
    if (typographyKind == EbookTypographyKind::Cjk) {
        return str::FormatTemp(
            R"(html {
  font-family: %s, "思源宋体", "Source Han Serif", "Noto Serif CJK SC", %s, Georgia, "NSimSun", "SimSun", "宋体", serif;
}
)",
            cjk, latin);
    }
    if (typographyKind == EbookTypographyKind::Bilingual) {
        return str::FormatTemp(
            R"(html {
  font-family: %s, Georgia, Charter, "Palatino Linotype", "Times New Roman", %s, "思源宋体", "Source Han Serif", "Noto Serif CJK SC", serif;
}
)",
            latin, cjk);
    }
    return str::FormatTemp(
        R"(html {
  font-family: %s, Georgia, Charter, "Palatino Linotype", "Times New Roman", serif;
}
)",
        latin);
}

TempStr BuildEbookFallbackFontCss() {
    return BuildEbookForceFontCss(EbookTypographyKind::Bilingual);
}

static const char* kEbookForceFontSelectors =
    ".calibre,\n"
    ".calibre1, .calibre2, .calibre3, .calibre4, .calibre5, .calibre6, .calibre7, .calibre8, .calibre9, .calibre10,\n"
    ".calibre11, .calibre12, .calibre13, .calibre14, .calibre15, .calibre16, .calibre17, .calibre18, .calibre19, "
    ".calibre20,\n"
    ".calibre_1, .calibre_2, .calibre_3, .calibre_4, .calibre_5, .calibre_6, .calibre_7, .calibre_8, .calibre_9, "
    ".calibre_10,\n"
    ".calibre_11, .calibre_12, .calibre_13, .calibre_14, .calibre_15, .calibre_16, .calibre_17, .calibre_18, "
    ".calibre_19, .calibre_20,\n"
    "html, body, p, span, blockquote, h1, h2, h3, h4, h5, h6, li, td, th, div,\n"
    "section, article, main, header, footer";

TempStr BuildEbookOverrideFontCss(EbookTypographyKind typographyKind) {
    TempStr latin = CssFontFamilyToken(gLatinFontFamily);
    TempStr cjk = CssFontFamilyToken(gCjkFontFamily);
    const char* stack = nullptr;
    if (typographyKind == EbookTypographyKind::Cjk) {
        stack = str::FormatTemp(
            "%s, \"思源宋体\", \"Source Han Serif\", \"Noto Serif CJK SC\", %s, Georgia, \"NSimSun\", \"SimSun\", "
            "\"宋体\", serif",
            cjk, latin);
    } else if (typographyKind == EbookTypographyKind::Bilingual) {
        stack = str::FormatTemp(
            "%s, Georgia, Charter, \"Palatino Linotype\", \"Times New Roman\", %s, \"思源宋体\", \"Source Han Serif\", "
            "\"Noto Serif CJK SC\", serif",
            latin, cjk);
    } else {
        stack = str::FormatTemp("%s, Georgia, Charter, \"Palatino Linotype\", \"Times New Roman\", serif", latin);
    }
    // Body text only. Headings and note blocks keep the face the book named.
    // Class selectors are their own rules so a calibre paragraph beats a bare p,
    // and an h1.calibre heading is not selected.
    StrBuilder css(12 * 1024);
    auto rule = [&](const char* selectors) {
        css.AppendFmt(
            "%s {\n"
            "  font-family: %s !important;\n"
            "}\n",
            selectors, stack);
    };
    rule("p, li, td, th, pre.sumatra-txt-paragraph");
    StrBuilder sel(1024);
    int count = 0;
    auto flush = [&]() {
        if (!sel.Size()) {
            return;
        }
        rule(sel.Get());
        sel.Reset();
        count = 0;
    };
    auto add = [&](const char* tag, const char* cls) {
        if (count == 12) {
            flush();
        }
        if (count) {
            sel.Append(",\n");
        }
        sel.AppendFmt("%s.%s", tag, cls);
        count++;
    };
    auto addClass = [&](const char* cls) {
        for (const char* tag : {"p", "li", "td", "th"}) {
            add(tag, cls);
        }
    };
    addClass("calibre");
    for (int i = 1; i <= 20; i++) {
        char cls[32];
        snprintf(cls, sizeof(cls), "calibre%d", i);
        addClass(cls);
    }
    for (int i = 1; i <= 20; i++) {
        char cls[32];
        snprintf(cls, sizeof(cls), "calibre_%d", i);
        addClass(cls);
    }
    flush();
    return str::DupTemp(css.Get());
}

// Bilingual EPUB (bookworm/cnepub): Latin default on body elements; Han via fallback +
// fz_purge_fallback_font_cache on font change. CJK in CSS only on cnepub classes
// (bodyContent_N, kindle-cn-*, publisher overrides). Do NOT use html[lang=zh] or broad
// p { CJK }: English chapters also declare zh lang (H21 logs).
static const char* kEbookForceCjkCnepubSelectors =
    "p.kindle-cn-hei,\n"
    "p.kindle-cn-hei0,\n"
    "p.kindle-cn-para-center,\n"
    "p.kindle-cn-para-center1,\n"
    "p.kindle-cn-copyright-text,\n"
    "p.kindle-cn-signature,\n"
    "p.kindle-cn-heading-1,\n"
    "span.kindle-cn-hei,\n"
    "span.font3";

static TempStr BuildBodyContentCjkCss(const char* cjk) {
    StrBuilder css(16 * 1024);
    // MuPDF rejects an excessively long comma-separated selector list. Keep
    // each rule small while covering cnepub classes well above 100.
    constexpr int kSelectorsPerRule = 16;
    for (int first = 0; first <= 320; first += kSelectorsPerRule) {
        int last = std::min(first + kSelectorsPerRule - 1, 320);
        for (int i = first; i <= last; i++) {
            if (i > first) {
                css.Append(",\n");
            }
            css.AppendFmt("p.bodyContent_%d", i);
        }
        css.AppendFmt(
            " {\n"
            "  font-family: %s, \"Source Han Serif\", \"Noto Serif CJK SC\", \"NSimSun\", \"SimSun\", "
            "serif !important;\n"
            "  line-height: 1.45 !important;\n"
            "}\n",
            cjk);
    }
    return str::DupTemp(css.Get());
}

static TempStr BuildCalibreClassLatinSelectors() {
    static char storage[8 * 1024];
    static bool inited = false;
    if (inited) {
        return storage;
    }
    static const char* kTags[] = {"p", "span", "blockquote", "h1", "h2", "h3", "h4", "h5", "h6", "li"};
    char* dst = storage;
    char* end = storage + sizeof(storage);
    bool first = true;
    auto appendClass = [&](const char* cls) {
        for (const char* tag : kTags) {
            int n = snprintf(dst, (size_t)(end - dst), "%s%s.%s", first ? "" : ",\n", tag, cls);
            if (n <= 0 || dst + n >= end) {
                return false;
            }
            dst += n;
            first = false;
        }
        return true;
    };
    if (!appendClass("calibre")) {
        goto Done;
    }
    for (int n = 1; n <= 20; n++) {
        char cls[32];
        snprintf(cls, sizeof(cls), "calibre%d", n);
        if (!appendClass(cls)) {
            goto Done;
        }
    }
    for (int n = 1; n <= 20; n++) {
        char cls[32];
        snprintf(cls, sizeof(cls), "calibre_%d", n);
        if (!appendClass(cls)) {
            goto Done;
        }
    }
Done:
    *dst = '\0';
    inited = true;
    return storage;
}

static const char* kEbookForceLatinCalibreSelectors =
    ".calibre,\n"
    ".calibre1, .calibre2, .calibre3, .calibre4, .calibre5, .calibre6, .calibre7, .calibre8, .calibre9, .calibre10,\n"
    ".calibre11, .calibre12, .calibre13, .calibre14, .calibre15, .calibre16, .calibre17, .calibre18, .calibre19, "
    ".calibre20,\n"
    ".calibre_1, .calibre_2, .calibre_3, .calibre_4, .calibre_5, .calibre_6, .calibre_7, .calibre_8, .calibre_9, "
    ".calibre_10,\n"
    ".calibre_11, .calibre_12, .calibre_13, .calibre_14, .calibre_15, .calibre_16, .calibre_17, .calibre_18, "
    ".calibre_19, .calibre_20";

static const char* kEbookForceLatinEnSelectors =
    "html[lang=\"en\"] body,\n"
    "html[lang=\"en\"] p,\n"
    "html[lang=\"en\"] span,\n"
    "html[lang=\"en\"] blockquote,\n"
    "html[lang=\"en\"] h1, html[lang=\"en\"] h2, html[lang=\"en\"] h3, html[lang=\"en\"] h4,\n"
    "html[lang=\"en\"] h5, html[lang=\"en\"] h6,\n"
    "html[lang=\"en\"] li, html[lang=\"en\"] td, html[lang=\"en\"] th, html[lang=\"en\"] div,\n"
    "html[lang=\"en\"] section, html[lang=\"en\"] article, html[lang=\"en\"] main,\n"
    "html[lang=\"en\"] header, html[lang=\"en\"] footer,\n"
    "html[lang=\"en-us\"] body,\n"
    "html[lang=\"en-us\"] p,\n"
    "html[lang=\"en-us\"] span,\n"
    "html[lang=\"en-US\"] body,\n"
    "html[lang=\"en-US\"] p,\n"
    "html[lang=\"en-US\"] span,\n"
    "html[lang=\"en-GB\"] body,\n"
    "html[lang=\"en-GB\"] p,\n"
    "html[lang=\"en-GB\"] span";

static const char* kEbookForceLatinZhCnInlineSelectors =
    "html[lang=\"zh-CN\"] span.kindle-cn-italic,\n"
    "html[lang=\"zh-CN\"] span.kindle-cn-eng-yinbiao,\n"
    "html[lang=\"zh-cn\"] span.kindle-cn-italic,\n"
    "html[lang=\"zh-cn\"] span.kindle-cn-eng-yinbiao,\n"
    "html[lang=\"zh\"] span.kindle-cn-italic,\n"
    "html[lang=\"zh\"] span.kindle-cn-eng-yinbiao";

static TempStr BuildCalibreDescendantLatinSelectors() {
    static char storage[16 * 1024];
    static bool inited = false;
    if (inited) {
        return storage;
    }
    static const char* kTags[] = {"p", "span", "blockquote", "h1", "h2", "h3", "h4", "h5", "h6", "li"};
    char* dst = storage;
    char* end = storage + sizeof(storage);
    bool first = true;
    auto appendRule = [&](const char* parent, const char* tag) {
        int n = snprintf(dst, (size_t)(end - dst), "%s%s %s", first ? "" : ",\n", parent, tag);
        if (n <= 0 || dst + n >= end) {
            return false;
        }
        dst += n;
        first = false;
        return true;
    };
    for (int n = 0; n <= 20; n++) {
        char parent[32];
        if (n == 0) {
            snprintf(parent, sizeof(parent), ".calibre");
        } else {
            snprintf(parent, sizeof(parent), ".calibre%d", n);
        }
        for (const char* tag : kTags) {
            if (!appendRule(parent, tag)) {
                goto Done;
            }
        }
    }
    for (int n = 1; n <= 20; n++) {
        char parent[32];
        snprintf(parent, sizeof(parent), ".calibre_%d", n);
        for (const char* tag : kTags) {
            if (!appendRule(parent, tag)) {
                goto Done;
            }
        }
    }
Done:
    *dst = '\0';
    inited = true;
    return storage;
}

// Legacy cnepub class names (lowercase bodycontent) on some publishers.
static const char* kEbookForceCjkOverrideSelectors =
    "p.noindent-bodycontent-1-fangsong,\n"
    "p.bodycontent-1-fangsong,\n"
    "p.bodycontent-2-fangsong,\n"
    "p.bodycontent-1-fangsong-top,\n"
    "p.noindent-bodycontent-1-fangsong-top,\n"
    "p.bodycontent-1-top,\n"
    "p.noindent-bodycontent-1-top,\n"
    "p.bodycontent-1-fangsong-top1,\n"
    "p.bodycontent-2-fangsong-top,\n"
    "p.hang-bodycontent-1-fangsong,\n"
    "p.noindent-bodycontent,\n"
    "p.bodycontent,\n"
    "p.songti,\n"
    "span.songti";

static TempStr BuildEbookForceCjkOverrideCss() {
    TempStr cjk = CssFontFamilyToken(gCjkFontFamily);
    return str::FormatTemp(
        R"(%s {
  font-family: %s, "思源宋体", "Source Han Serif", "Noto Serif CJK SC", "NSimSun", "SimSun", "宋体" !important;
})",
        kEbookForceCjkOverrideSelectors, cjk);
}

static TempStr BuildEbookForceBilingualFontCss(TempStr latin, TempStr cjk) {
    TempStr latinCss = str::FormatTemp(
        R"(%s {
  font-family: %s, Georgia, Charter, "Palatino Linotype", "Times New Roman" !important;
  line-height: 1.45 !important;
}
p {
  margin: 0.35em 0;
}
)",
        kEbookForceFontSelectors, latin);
    TempStr cjkCnepubCss = str::FormatTemp(
        R"(%s {
  font-family: %s, "思源宋体", "Source Han Serif", "Noto Serif CJK SC", "NSimSun", "SimSun", "宋体" !important;
  line-height: 1.45 !important;
}
)",
        kEbookForceCjkCnepubSelectors, cjk);
    TempStr cjkBodyContentCss = BuildBodyContentCjkCss(cjk);
    TempStr cjkOverride = BuildEbookForceCjkOverrideCss();
    TempStr latinCalibreClassCss = str::FormatTemp(
        R"(%s {
  font-family: %s, Georgia, Charter, "Palatino Linotype", "Times New Roman" !important;
  line-height: 1.45 !important;
}
)",
        BuildCalibreClassLatinSelectors(), latin);
    TempStr latinEnCss = str::FormatTemp(
        R"(%s {
  font-family: %s, Georgia, Charter, "Palatino Linotype", "Times New Roman" !important;
  line-height: 1.45 !important;
}
)",
        kEbookForceLatinEnSelectors, latin);
    TempStr latinCalibreCss = str::FormatTemp(
        R"(%s {
  font-family: %s, Georgia, Charter, "Palatino Linotype", "Times New Roman" !important;
  line-height: 1.45 !important;
}
)",
        kEbookForceLatinCalibreSelectors, latin);
    TempStr latinCalibreDescCss = str::FormatTemp(
        R"(%s {
  font-family: %s, Georgia, Charter, "Palatino Linotype", "Times New Roman" !important;
  line-height: 1.45 !important;
}
)",
        BuildCalibreDescendantLatinSelectors(), latin);
    TempStr latinInlineCss = str::FormatTemp(
        R"(%s {
  font-family: %s, Georgia, Charter, "Palatino Linotype", "Times New Roman" !important;
}
)",
        kEbookForceLatinZhCnInlineSelectors, latin);
    TempStr css = str::JoinTemp(latinCss, "\n", cjkCnepubCss);
    css = str::JoinTemp(css, "\n", cjkBodyContentCss);
    css = str::JoinTemp(css, "\n", cjkOverride);
    css = str::JoinTemp(css, "\n", latinCalibreClassCss);
    css = str::JoinTemp(css, "\n", latinEnCss);
    css = str::JoinTemp(css, "\n", latinCalibreCss);
    css = str::JoinTemp(css, "\n", latinCalibreDescCss);
    return str::JoinTemp(css, "\n", latinInlineCss);
}

TempStr BuildEbookForceFontSizeCss(int displayDpi, const char* filePath, bool preserveRelativeSizes) {
    float cssPx = GetEbookReaderFontSizePx(filePath);
    if (cssPx <= 0.f) {
        return nullptr;
    }
    ReportIf(displayDpi < 70);
    if (preserveRelativeSizes) {
        // 1rem is the layout em, which is this reader size in CSS px. Publisher
        // px/pt font sizes are rewritten against that em (16px and 12pt = 1rem).
        (void)displayDpi;
        return str::DupTemp(
            R"(/* readest-font */
html, body {
  font-size: 1rem !important;
}
font[size="1"] { font-size: 0.5rem !important; }
font[size="2"] { font-size: 0.75rem !important; }
font[size="3"] { font-size: 1rem !important; }
font[size="4"] { font-size: 1.2rem !important; }
font[size="5"] { font-size: 1.5rem !important; }
font[size="6"] { font-size: 2rem !important; }
font[size="7"] { font-size: 3rem !important; }
)");
    }
    // MuPDF layout coordinates are dpi-scaled (see EngineMupdf::DpiScale). CSS pt/px
    // values are layout units, not physical points, so match fz_layout_document.
    float layoutPx = EbookCssPxToDevicePx(cssPx, displayDpi);
    return str::FormatTemp(
        R"(%s {
  font-size: %.1fpx !important;
}
)",
        kEbookForceFontSelectors, layoutPx);
}

TempStr BuildEbookForceFontCss(EbookTypographyKind typographyKind) {
    TempStr latin = CssFontFamilyToken(gLatinFontFamily);
    TempStr cjk = CssFontFamilyToken(gCjkFontFamily);
    const char* selectors = kEbookForceFontSelectors;
    if (typographyKind == EbookTypographyKind::Bilingual) {
        return BuildEbookForceBilingualFontCss(latin, cjk);
    }
    if (typographyKind == EbookTypographyKind::Latin) {
        // Latin books: user Latin face only in CSS. Han glyphs are filled in via
        // load_windows_fallback_font (sumatra_set_ebook_font_config). Do not list the reader CJK
        // font here: fonts like WenKai include Latin glyphs and MuPDF would draw English in Kai
        // for mixed or misclassified paragraphs.
        TempStr latinCss = str::FormatTemp(
            R"(%s {
  font-family: %s, Georgia, Charter, "Palatino Linotype", "Times New Roman" !important;
  line-height: 1.45 !important;
}
p {
  margin: 0.35em 0;
}
)",
            selectors, latin);
        TempStr cjkOverride = BuildEbookForceCjkOverrideCss();
        return str::JoinTemp(latinCss, "\n", cjkOverride);
    }
    // Pure CJK books: CJK face first so the primary font loads for body text.
    return str::FormatTemp(
        R"(%s {
  font-family: %s, %s, "思源宋体", "Source Han Serif", "Noto Serif CJK SC", Georgia, "NSimSun", "SimSun", "宋体", serif !important;
  line-height: 1.45 !important;
}
p {
  margin: 0.35em 0;
}
)",
        selectors, cjk, latin);
}

static SRWLOCK gReadestPageLock = SRWLOCK_INIT;
static EbookReadestPageCss gReadestPage;

EbookReadestPageCss EbookReadestPageCurrent() {
    AcquireSRWLockShared(&gReadestPageLock);
    EbookReadestPageCss page = gReadestPage;
    ReleaseSRWLockShared(&gReadestPageLock);
    return page;
}

void EbookReadestPageRemember(const EbookReadestPageCss& page) {
    AcquireSRWLockExclusive(&gReadestPageLock);
    gReadestPage = page;
    ReleaseSRWLockExclusive(&gReadestPageLock);
}

bool EbookLayoutSizeIsUserOverride() {
    EBookUI* ui = GetEBookUI();
    if (!ui) {
        return false;
    }
    // 560×680 is the previous built-in page, not a choice the user saved.
    if (ui->layoutDx > 100 && ui->layoutDx != 560) {
        return true;
    }
    if (ui->layoutDy > 100 && ui->layoutDy != 680) {
        return true;
    }
    return false;
}

int EbookReadestColumnCount(int viewportDx, int dpi) {
    if (viewportDx <= 0 || dpi < 36) {
        return 1;
    }
    float cssW = (float)viewportDx * 96.f / (float)dpi;
    return cssW > 720.f ? 2 : 1;
}

bool EbookReadestPageFromViewport(int viewportDx, int viewportDy, int columns, int gapPx, int dpi,
                                  EbookReadestPageCss* out, bool fitWidth) {
    if (!out) {
        return false;
    }
    *out = {};
    if (viewportDx < 40 || viewportDy < 40 || dpi < 36) {
        return false;
    }
    if (columns < 1) {
        columns = 1;
    }
    if (columns > 2) {
        columns = 2;
    }
    float cssW = (float)viewportDx * 96.f / (float)dpi;
    float cssH = (float)viewportDy * 96.f / (float)dpi;
    float gap = (float)(gapPx > 0 ? gapPx : 0) * 96.f / (float)dpi;
    float gaps = gap * (float)(columns - 1);
    if (gaps > cssW * 0.5f) {
        gaps = 0;
    }
    float slotW = (cssW - gaps) / (float)columns;
    if (slotW < 80.f || cssH < 80.f) {
        return false;
    }
    constexpr float kTop = 44.f;
    constexpr float kSide = 16.f;
    constexpr float kMaxMeasure = 720.f;
    float ml = kSide;
    float mr = kSide;
    float mt = kTop;
    float mb = kTop;
    float content = slotW - ml - mr;
    // Fit Width expands the text itself, retaining only the normal side padding.
    if (!fitWidth && content > kMaxMeasure) {
        float extra = content - kMaxMeasure;
        ml += extra * 0.5f;
        mr += extra * 0.5f;
    }
    auto fitAxis = [](float& a, float& b, float span, float minContent) {
        float room = span - minContent;
        if (room < 1.f) {
            return false;
        }
        if (a + b > room) {
            float scale = room / (a + b);
            a *= scale;
            b *= scale;
        }
        return true;
    };
    if (!fitAxis(ml, mr, slotW, 80.f) || !fitAxis(mt, mb, cssH, 80.f)) {
        return false;
    }
    out->active = true;
    out->width = slotW;
    out->height = cssH;
    out->marginLeft = ml;
    out->marginRight = mr;
    out->marginTop = mt;
    out->marginBottom = mb;
    return true;
}
