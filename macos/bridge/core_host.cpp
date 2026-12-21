#include "utils/BaseUtil.h"
#include "utils/WinUtil.h"

#include "Settings.h"
#include "GlobalPrefs.h"
#include "PdfDarkMode.h"
#include "Theme.h"
#include "core_host.h"

class EngineBase;

namespace {

int gThemeEpoch = 0;

struct ThemePalette {
    const char* name;
    COLORREF background;
    COLORREF surface;
    COLORREF border;
    COLORREF text;
    COLORREF secondaryText;
    COLORREF accent;
    COLORREF pageBackground;
    COLORREF pageText;
    bool dark;
};

constexpr COLORREF kColorWhite = 0x00FFFFFF;
constexpr COLORREF kColorBlack = 0x00000000;

const ThemePalette kLightWarm = {
    "Light-Warm",          RGB(0xeb, 0xe6, 0xda), RGB(0xf5, 0xf1, 0xe8), RGB(0xd8, 0xd2, 0xc4), RGB(0x33, 0x33, 0x33),
    RGB(0x6b, 0x62, 0x55), RGB(0x00, 0x20, 0xa0), RGB(0xf7, 0xf3, 0xe8), RGB(0x33, 0x33, 0x33), false};
const ThemePalette kLightWhite = {
    "Light-White",         kColorWhite,           RGB(0xf5, 0xf5, 0xf5), RGB(0xe0, 0xe0, 0xe0), RGB(0x00, 0x00, 0x00),
    RGB(0x6b, 0x72, 0x80), RGB(0x00, 0x20, 0xa0), kColorWhite,           RGB(0x00, 0x00, 0x00), false};
const ThemePalette kDarkDracula = {
    "Dark-Dracula",        RGB(0x28, 0x2a, 0x36), RGB(0x30, 0x33, 0x42), RGB(0x44, 0x47, 0x5a), RGB(0xf8, 0xf8, 0xf2),
    RGB(0xa4, 0xa8, 0xbf), RGB(0xbd, 0x93, 0xf9), RGB(0x28, 0x2a, 0x36), RGB(0xf8, 0xf8, 0xf2), true};
const ThemePalette kDarkBlack = {
    "Dark-Black",          RGB(0x00, 0x00, 0x00), RGB(0x11, 0x11, 0x11), RGB(0x2c, 0x2c, 0x2c), RGB(0xed, 0xed, 0xed),
    RGB(0xa0, 0xa0, 0xa0), RGB(0x7a, 0xa2, 0xf7), RGB(0x00, 0x00, 0x00), RGB(0xed, 0xed, 0xed), true};
const ThemePalette kLightCustom = {
    "Light-Custom",        RGB(0xe3, 0xea, 0xf0), RGB(0xef, 0xf3, 0xf7), RGB(0xc9, 0xd4, 0xdf), RGB(0x29, 0x29, 0x29),
    RGB(0x55, 0x62, 0x70), RGB(0x31, 0x5f, 0x9c), RGB(0xe3, 0xea, 0xf0), RGB(0x29, 0x29, 0x29), false};

const ThemePalette& ResolvePaletteFromName(const char* name) {
    if (!name || !name[0]) {
        return kLightWarm;
    }
    if (str::FindI(name, "black") || str::FindI(name, "oled")) {
        return kDarkBlack;
    }
    if (str::FindI(name, "light-custom")) {
        return kLightCustom;
    }
    if (str::FindI(name, "dracula") || str::FindI(name, "dark")) {
        return kDarkDracula;
    }
    if (str::FindI(name, "white") || str::FindI(name, "original")) {
        return kLightWhite;
    }
    return kLightWarm;
}

const ThemePalette& ResolvePalette() {
    const char* name = (gGlobalPrefs && gGlobalPrefs->theme) ? gGlobalPrefs->theme : "";
    return ResolvePaletteFromName(name);
}

} // namespace

int32_t CoreHostThemeSet(const char* name) {
    if (!gGlobalPrefs) {
        return CORE_ERR_INTERNAL;
    }
    const ThemePalette& palette = ResolvePaletteFromName(name);
    str::ReplaceWithCopy(&gGlobalPrefs->theme, palette.name);
    if (palette.dark) {
        str::ReplaceWithCopy(&gGlobalPrefs->lastDarkTheme, palette.name);
    } else {
        str::ReplaceWithCopy(&gGlobalPrefs->lastLightTheme, palette.name);
    }
    gThemeEpoch++;
    return CORE_OK;
}

void CoreHostThemeInfo(CoreThemeInfo* out) {
    if (!out) {
        return;
    }
    ZeroMemory(out, sizeof(*out));
    const ThemePalette& p = ResolvePalette();
    snprintf(out->name, sizeof(out->name), "%s", p.name);
    out->isDark = p.dark ? 1 : 0;
    auto toRgb = [](COLORREF c) -> uint32_t {
        return ((uint32_t)GetRValue(c) << 16) | ((uint32_t)GetGValue(c) << 8) | GetBValue(c);
    };
    COLORREF pageBg = kColorWhite;
    COLORREF pageText = ThemePageRenderColors(pageBg, true);
    out->background = toRgb(p.background);
    out->surface = toRgb(p.surface);
    out->border = toRgb(p.border);
    out->text = toRgb(p.text);
    out->secondaryText = toRgb(p.secondaryText);
    out->accent = toRgb(p.accent);
    out->pageBackground = toRgb(pageBg);
    out->pageText = toRgb(pageText);
}

bool ThemeUsesDarkChrome() {
    return ResolvePalette().dark;
}

bool ThemeUsesBlackChrome() {
    return str::Eq(ResolvePalette().name, "Dark-Black");
}

bool ThemeUsesEyeCareChrome() {
    const ThemePalette& p = ResolvePalette();
    return !p.dark && !str::Eq(p.name, "Light-White");
}

bool ThemeUsesOriginalPageColors() {
    return str::Eq(ResolvePalette().name, "Light-White");
}

bool ThemeUsesCustomLightPaper() {
    return false;
}

bool ThemePageUsesDarkPaper() {
    if (GetPdfDocumentColorMode() == PdfDocumentColorMode::Light) {
        return false;
    }
    return ThemeUsesDarkChrome();
}

bool IsCurrentThemeDefault() {
    return str::Eq(ResolvePalette().name, "Light-Warm");
}

bool ThemeCustomPaperKeepsArtwork() {
    return false;
}

bool ThemeRecolorKeepsChromatic() {
    return false;
}

COLORREF ThemeMainWindowBackgroundColor() {
    return ResolvePalette().background;
}

COLORREF ThemeControlBackgroundColor() {
    return ResolvePalette().surface;
}

COLORREF ThemeChromeBackgroundColor() {
    return ResolvePalette().background;
}

COLORREF ThemeWarmPageBackgroundColor() {
    return ResolvePaletteFromName("Light-Warm").pageBackground;
}

COLORREF ThemeWindowBackgroundColor() {
    return ResolvePalette().background;
}

COLORREF ThemeWindowTextColor() {
    return ResolvePalette().text;
}

COLORREF ThemeReadingTextColor() {
    return ResolvePalette().dark ? RGB(0xe6, 0xe1, 0xd8) : ResolvePalette().text;
}

COLORREF ThemeWindowTextDisabledColor() {
    return ResolvePalette().secondaryText;
}

COLORREF ThemeWindowControlBackgroundColor() {
    return ResolvePalette().surface;
}

COLORREF ThemeFindEditBackgroundColor() {
    return ResolvePalette().surface;
}

COLORREF ThemeWindowLinkColor() {
    return ResolvePalette().accent;
}

COLORREF ThemePageLinkColor() {
    return ThemePageUsesDarkPaper() ? ThemeWindowLinkColor() : 0;
}

COLORREF ThemeCanvasBackgroundColor() {
    return ResolvePalette().background;
}

COLORREF ThemeThumbnailBackgroundColor() {
    return ResolvePalette().surface;
}

COLORREF ThemeThumbnailBorderColor() {
    return ResolvePalette().border;
}

COLORREF ThemeSidebarBackgroundColor() {
    return ResolvePalette().surface;
}

void ThemeSidebarColors(COLORREF& bg, COLORREF& text) {
    const ThemePalette& p = ResolvePalette();
    bg = p.surface;
    text = p.text;
}

COLORREF ThemeSidebarSeparatorColor(SidebarSeparatorState) {
    return ResolvePalette().border;
}

COLORREF ThemeSelectionFrameColor() {
    return ResolvePalette().accent;
}

COLORREF ThemeDocumentColors(COLORREF& bg) {
    PdfDocumentColorMode docMode = GetPdfDocumentColorMode();
    const ThemePalette& p = ResolvePalette();
    if (docMode == PdfDocumentColorMode::Light) {
        bg = p.background;
        return p.text;
    }
    if (p.dark) {
        COLORREF pageBg = 0;
        ThemePageRenderColors(pageBg, true);
        bg = pageBg;
        return ThemeReadingTextColor();
    }
    bg = p.background;
    return p.text;
}

int ThemeEpoch() {
    return gThemeEpoch;
}

COLORREF ThemePageRenderColors(COLORREF& bg, bool respectPdfDocColorMode) {
    PdfDocumentColorMode docMode = respectPdfDocColorMode ? GetPdfDocumentColorMode() : PdfDocumentColorMode::Black;
    const ThemePalette& p = ResolvePalette();
    bool invert = false;
    if (respectPdfDocColorMode) {
        if (docMode == PdfDocumentColorMode::Black) {
            invert = true;
        } else if (docMode == PdfDocumentColorMode::Auto) {
            invert = p.dark;
        }
    } else {
        invert = p.dark;
    }
    if (!invert) {
        if (p.dark) {
            bg = kColorWhite;
            return kColorBlack;
        }
        bg = p.pageBackground;
        return p.pageText;
    }
    if (p.dark) {
        bg = p.pageBackground;
        return p.pageText;
    }
    bg = kColorBlack;
    return RGB(0xe6, 0xe1, 0xd8);
}

MenuThemeColors ThemeMenuColors() {
    const ThemePalette& p = ResolvePalette();
    return {p.surface, p.border,     p.text,   p.secondaryText, p.secondaryText, p.border,
            p.surface, p.background, p.border, p.text,          p.accent};
}

void NotifyEbookPagesLoadingProgress(const char* filePath, bool) {
    CoreHostEmitEvent(CORE_EVENT_EBOOK_PAGES_LOADING, filePath, nullptr);
}

void NotifyPdfFollowThemeProbeComplete(const char* filePath) {
    CoreHostEmitEvent(CORE_EVENT_FOLLOW_THEME_PROBE, filePath, nullptr);
}

void NotifyEngineDisplayReady(EngineBase* engine) {
    CoreHostEmitEvent(CORE_EVENT_ENGINE_DISPLAY_READY, nullptr, engine);
}
