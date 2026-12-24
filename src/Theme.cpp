/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/WinDynCalls.h"
#include "utils/WinUtil.h"

#include "Settings.h"
#include "AppSettings.h"
#include "Commands.h"
#include "DisplayMode.h"
#include "Theme.h"
#include "AppDialogTheme.h"
#include "wingui/ImeCustom.h"
#include "GlobalPrefs.h"
#include "PdfDarkMode.h"
#include "Translations.h"
#include "Toolbar.h"
#include "DarkModeSubclass.h"

#include "utils/Log.h"

// allow only x64 and arm64 for compatibility for older OS
#if !defined(_DARKMODELIB_NOT_USED) && \
    (defined(__x86_64__) || defined(_M_X64) || defined(__arm64__) || defined(__arm64) || defined(_M_ARM64))
bool gUseDarkModeLib = true;
#else
bool gUseDarkModeLib = false;
#endif

bool UseDarkModeLib() {
    return gUseDarkModeLib;
}

static LRESULT CALLBACK WarmTooltipProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, WarmTooltipProc, id);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    bool showing = msg == WM_SHOWWINDOW && wp;
    if (msg == WM_WINDOWPOSCHANGING && lp) {
        showing |= (((WINDOWPOS*)lp)->flags & SWP_SHOWWINDOW) != 0;
    }
    if (ThemeUsesEyeCareChrome() && (showing || msg == WM_THEMECHANGED)) {
        ThemeTooltip(hwnd);
    }
    return result;
}

void ThemeTooltip(HWND hwnd) {
    static bool applying = false;
    if (!hwnd || applying) return;
    applying = true;
    if (ThemeUsesEyeCareChrome())
        SetWindowSubclass(hwnd, WarmTooltipProc, 0x5754, 0);
    else
        RemoveWindowSubclass(hwnd, WarmTooltipProc, 0x5754);
    // Visual styles ignore TTM_SETTIPBKCOLOR. Native classic drawing accepts
    // the palette and retains standard tooltip sizing and behavior.
    if (ThemeUsesEyeCareChrome()) {
        SetWindowTheme(hwnd, L"", L"");
        SendMessageW(hwnd, TTM_SETTIPBKCOLOR, ThemeWindowControlBackgroundColor(), 0);
        SendMessageW(hwnd, TTM_SETTIPTEXTCOLOR, ThemeWindowTextColor(), 0);
    } else if (UseDarkModeLib() && ThemeUsesDarkChrome()) {
        DarkMode::setDarkTooltips(hwnd, static_cast<int>(DarkMode::ToolTipsType::tooltip));
    } else {
        SetWindowTheme(hwnd, nullptr, nullptr);
        SendMessageW(hwnd, TTM_SETTIPBKCOLOR, GetSysColor(COLOR_INFOBK), 0);
        SendMessageW(hwnd, TTM_SETTIPTEXTCOLOR, GetSysColor(COLOR_INFOTEXT), 0);
    }
    applying = false;
}

static BOOL CALLBACK RefreshTooltipTheme(HWND hwnd, LPARAM) {
    WCHAR className[64];
    if (GetClassNameW(hwnd, className, dimof(className)) && lstrcmpiW(className, TOOLTIPS_CLASSW) == 0) {
        ThemeTooltip(hwnd);
    }
    return TRUE;
}
/*
preserve those translations:
_TRN("Set theme 'Light-Warm'")
_TRN("Set theme 'Light-White'")
_TRN("Set theme 'Light-Paper'")
_TRN("Set theme 'Light-Green'")
_TRN("Set theme 'Light-Mist'")
_TRN("Set theme 'Dark-Dracula'")
_TRN("Set theme 'Dark-Black'")
*/

constexpr const char* kThemeLightWarm = "Light-Warm";
constexpr const char* kThemeLightWhite = "Light-White";
constexpr const char* kThemeLightPaper = "Light-Paper";
constexpr const char* kThemeLightGreen = "Light-Green";
constexpr const char* kThemeLightMist = "Light-Mist";
constexpr const char* kThemeDarkDracula = "Dark-Dracula";
constexpr const char* kThemeDarkBlack = "Dark-Black";
static constexpr int kThemeIdxLightWarm = 0;
static constexpr int kThemeIdxLightWhite = 1;
static constexpr int kThemeIdxLightPaper = 2;
static constexpr int kThemeIdxLightGreen = 3;
static constexpr int kThemeIdxLightMist = 4;
static constexpr int kThemeIdxDarkDracula = 5;
static constexpr int kThemeIdxDarkBlack = 6;
static constexpr int kThemeIdxLightCustom = 7;
static constexpr int kFirstImportedDarkTheme = kThemeIdxLightCustom + 1;
static int GetResolvedThemeIndex();

static COLORREF CustomLightTint(int amount, int neutral) {
    COLORREF base = gGlobalPrefs ? (COLORREF)gGlobalPrefs->lightCustomColor : RGB(96, 150, 197);
    auto blend = [=](int channel) { return (neutral * (100 - amount) + channel * amount + 50) / 100; };
    return RGB(blend(GetRValue(base)), blend(GetGValue(base)), blend(GetBValue(base)));
}

constexpr COLORREF kColBlack = 0x000000;
constexpr COLORREF kColWhite = 0xFFFFFF;
constexpr COLORREF kRedColor = RgbToCOLORREF(0xff0000);
// warm eye-care palette for light mode (paper-like, less glare than pure white)
constexpr COLORREF kColEyeCareWindowBg = RgbToCOLORREF(0xebe6da);
constexpr COLORREF kColEyeCareControlBg = RgbToCOLORREF(0xf5f1e8);
// Whitepoint G/B gains from Redshift's corrected color ramp (1200--6500 K).
// Copyright (c) 2013-2014 Jon Lund Steffensen; (c) 2013 Ingo Thies.
// GPL-3.0-or-later, compatible with this file. Red is 1 throughout this range.
// https://github.com/jonls/redshift/blob/master/src/colorramp.c
// The table is already gamma-corrected: do not apply another gamma exponent.
static constexpr float kWarmWhitePoints[][2] = {
    {0.30942099f, 0.00000000f}, // 1200 K
    {0.35357379f, 0.00000000f}, // 1300 K
    {0.39091524f, 0.00000000f}, // 1400 K
    {0.42322816f, 0.00000000f}, // 1500 K
    {0.45159884f, 0.00000000f}, // 1600 K
    {0.47675916f, 0.00000000f}, // 1700 K
    {0.49923747f, 0.00000000f}, // 1800 K
    {0.51943421f, 0.00000000f}, // 1900 K
    {0.54360078f, 0.08679949f}, // 2000 K
    {0.56618736f, 0.14065513f}, // 2100 K
    {0.58734976f, 0.18362641f}, // 2200 K
    {0.60724493f, 0.22137978f}, // 2300 K
    {0.62600248f, 0.25591950f}, // 2400 K
    {0.64373109f, 0.28819679f}, // 2500 K
    {0.66052319f, 0.31873863f}, // 2600 K
    {0.67645822f, 0.34786758f}, // 2700 K
    {0.69160518f, 0.37579588f}, // 2800 K
    {0.70602449f, 0.40267128f}, // 2900 K
    {0.71976951f, 0.42860152f}, // 3000 K
    {0.73288760f, 0.45366838f}, // 3100 K
    {0.74542112f, 0.47793608f}, // 3200 K
    {0.75740814f, 0.50145662f}, // 3300 K
    {0.76888303f, 0.52427322f}, // 3400 K
    {0.77987699f, 0.54642268f}, // 3500 K
    {0.79041843f, 0.56793692f}, // 3600 K
    {0.80053332f, 0.58884417f}, // 3700 K
    {0.81024551f, 0.60916971f}, // 3800 K
    {0.81957693f, 0.62893653f}, // 3900 K
    {0.82854786f, 0.64816570f}, // 4000 K
    {0.83717703f, 0.66687674f}, // 4100 K
    {0.84548188f, 0.68508786f}, // 4200 K
    {0.85347859f, 0.70281616f}, // 4300 K
    {0.86118227f, 0.72007777f}, // 4400 K
    {0.86860704f, 0.73688797f}, // 4500 K
    {0.87576611f, 0.75326132f}, // 4600 K
    {0.88267187f, 0.76921169f}, // 4700 K
    {0.88933596f, 0.78475236f}, // 4800 K
    {0.89576933f, 0.79989606f}, // 4900 K
    {0.90198230f, 0.81465502f}, // 5000 K
    {0.90963069f, 0.82838210f}, // 5100 K
    {0.91710889f, 0.84190889f}, // 5200 K
    {0.92441842f, 0.85523742f}, // 5300 K
    {0.93156127f, 0.86836903f}, // 5400 K
    {0.93853986f, 0.88130458f}, // 5500 K
    {0.94535695f, 0.89404470f}, // 5600 K
    {0.95201559f, 0.90658983f}, // 5700 K
    {0.95851906f, 0.91894041f}, // 5800 K
    {0.96487079f, 0.93109690f}, // 5900 K
    {0.97107439f, 0.94305985f}, // 6000 K
    {0.97713351f, 0.95482993f}, // 6100 K
    {0.98305189f, 0.96640795f}, // 6200 K
    {0.98883326f, 0.97779486f}, // 6300 K
    {0.99448139f, 0.98899179f}, // 6400 K
    {1.00000000f, 1.00000000f}, // 6500 K
};

static COLORREF WarmColor(COLORREF low, COLORREF medium) {
    int strength = gGlobalPrefs ? limitValue(gGlobalPrefs->lightWarmIntensity, 0, 100) : 20;
    if (strength <= 20) {
        // Start halfway from the old light endpoint to the original default yellow.
        auto blend = [strength](int a, int b) {
            a = (a + b + 1) / 2;
            return (a * (20 - strength) + b * strength + 10) / 20;
        };
        return RGB(blend(GetRValue(low), GetRValue(medium)), blend(GetGValue(low), GetGValue(medium)),
                   blend(GetBValue(low), GetBValue(medium)));
    }
    // Start from the original default yellow. Apply a shared whitepoint gain
    // above 20, accelerating toward the red-warm end without a jump at 20.
    float warmth = (strength - 20) / 80.f;
    // Follow the temperature curve toward 4000 K; the endpoint is then
    // calibrated to the photographed warm-paper hue, without its exposure.
    int kelvin = 6500 - (int)(2500.f * warmth * warmth + 0.5f);
    int offset = kelvin - 1200;
    int index = offset / 100;
    int next = std::min(index + 1, (int)dimof(kWarmWhitePoints) - 1);
    float fraction = (offset % 100) / 100.f;
    float green = kWarmWhitePoints[index][0] * (1.f - fraction) + kWarmWhitePoints[next][0] * fraction;
    float blue = kWarmWhitePoints[index][1] * (1.f - fraction) + kWarmWhitePoints[next][1] * fraction;
    // Photo reference: normalize the sampled paper hue to the existing red
    // level, giving RGB(242, 190, 142). Keep the 20 boundary unchanged and
    // introduce the small per-channel calibration progressively toward 100.
    constexpr int endIndex = (4000 - 1200) / 100;
    green += warmth * warmth * (190.f / 235.f - kWarmWhitePoints[endIndex][0]);
    blue += warmth * warmth * (142.f / 204.f - kWarmWhitePoints[endIndex][1]);
    return RGB(GetRValue(medium), (int)(GetGValue(medium) * green + 0.5f), (int)(GetBValue(medium) * blue + 0.5f));
}
static COLORREF WarmSurfaceBrightness(COLORREF color) {
    if (!gGlobalPrefs || GetResolvedThemeIndex() != kThemeIdxLightWarm) return color;
    int brightness = limitValue(gGlobalPrefs->lightWarmBrightness, 65, 100);
    return RGB(MulDiv(GetRValue(color), brightness, 100), MulDiv(GetGValue(color), brightness, 100),
               MulDiv(GetBValue(color), brightness, 100));
}

COLORREF ThemeWarmPageBackgroundColor() {
    if (GetResolvedThemeIndex() == kThemeIdxLightCustom) return CustomLightTint(32, 255);
    // Paper, green, and mist keep their own page tint. Warm still follows the intensity curve.
    if (GetResolvedThemeIndex() == kThemeIdxLightPaper) return RGB(0xf7, 0xf2, 0xe8);
    if (GetResolvedThemeIndex() == kThemeIdxLightGreen) return RGB(0xe9, 0xf2, 0xe4);
    if (GetResolvedThemeIndex() == kThemeIdxLightMist) return RGB(0xf3, 0xf5, 0xf6);
    return WarmSurfaceBrightness(WarmColor(RGB(247, 243, 232), RGB(242, 235, 204)));
}

COLORREF ThemeFrameBorderColor() {
    if (ThemeUsesOriginalPageColors()) {
        // Mid gray reads on both a white desktop and the #f5f5f5 chrome.
        return RGB(0x8a, 0x8a, 0x8a);
    }
    return ThemeChromeBackgroundColor();
}
constexpr COLORREF kColEyeCareText = RgbToCOLORREF(0x333333);
constexpr COLORREF kColReadingText = RgbToCOLORREF(0xe6e1d8);

static const char* themesTxt = R"(Themes [
    [
        Name = Light-Warm
        TextColor = #333333
        BackgroundColor = #ebe6da
        ControlBackgroundColor = #f5f1e8
        LinkColor = #0020a0
        ColorizeControls = false
    ]
    [
        Name = Light-White
        TextColor = #000000
        BackgroundColor = #f5f5f5
        ControlBackgroundColor = #ffffff
        LinkColor = #0020a0
        ColorizeControls = false
    ]
    [
        Name = Light-Paper
        TextColor = #3c3832
        BackgroundColor = #e7e0d4
        ControlBackgroundColor = #f4efe6
        LinkColor = #4a6274
        ColorizeControls = true
    ]
    [
        Name = Light-Green
        TextColor = #2d3a2f
        BackgroundColor = #d5e3d0
        ControlBackgroundColor = #e8f0e4
        LinkColor = #3d6b52
        ColorizeControls = true
    ]
    [
        Name = Light-Mist
        TextColor = #2f3539
        BackgroundColor = #dde2e6
        ControlBackgroundColor = #eef1f3
        LinkColor = #4a6578
        ColorizeControls = true
    ]
    [
        Name = Dark-Dracula
        TextColor = #F8F8F2
        BackgroundColor = #282A36
        ControlBackgroundColor = #303342
        LinkColor = #BD93F9
        ColorizeControls = true
    ]
    [
        Name = Dark-Black
        TextColor = #EDEDED
        BackgroundColor = #000000
        ControlBackgroundColor = #050505
        LinkColor = #7AA2F7
        ColorizeControls = true
    ]
    [
        Name = Light-Custom
        TextColor = #292929
        BackgroundColor = #e3eaf0
        ControlBackgroundColor = #eff3f7
        LinkColor = #315f9c
        ColorizeControls = true
    ]
    [
        Name = Dark from 3.5
        TextColor = #bac9d0
        BackgroundColor = #263238
        ControlBackgroundColor = #263238
        LinkColor = #8aa3b0
        ColorizeControls = true
    ]
    [
        Name = One Dark
        TextColor = #abb2bf
        BackgroundColor = #282c34
        ControlBackgroundColor = #21252b
        LinkColor = #61afef
        ColorizeControls = true
    ]
    [
        Name = Nord
        TextColor = #d8dee9
        BackgroundColor = #2e3440
        ControlBackgroundColor = #3b4252
        LinkColor = #88c0d0
        ColorizeControls = true
    ]
    [
        Name = GitHub Dark
        TextColor = #e6edf3
        BackgroundColor = #0d1117
        ControlBackgroundColor = #161b22
        LinkColor = #2f81f7
        ColorizeControls = true
    ]
    [
        Name = Tokyo Night
        TextColor = #c0caf5
        BackgroundColor = #1a1b26
        ControlBackgroundColor = #16161e
        LinkColor = #7aa2f7
        ColorizeControls = true
    ]
    [
        Name = Ayu
        TextColor = #bfbdb6
        BackgroundColor = #0b0e14
        ControlBackgroundColor = #0d1017
        LinkColor = #59c2ff
        ColorizeControls = true
    ]
]
)";

bool gWarmColorPreview = false;
extern void UpdateAfterThemeChange();
extern void UpdateAfterWarmColorPreview();

int gFirstSetThemeCmdId;
int gLastSetThemeCmdId;
int gCurrSetThemeCmdId;

static Vec<Theme*>* gThemes = nullptr;
static int gThemeCount;
static int gCurrThemeIndex = 0;
static Theme* gCurrentTheme = nullptr;
static Theme* gThemeLight = nullptr;
static Theme* gThemeLightWhite = nullptr;
static Theme* gThemeBlack = nullptr;
static Themes* gParsedThemes = nullptr;

bool IsCurrentThemeDefault() {
    return gCurrThemeIndex == 0;
}

bool IsDarkThemeIndex(int index) {
    return index == kThemeIdxDarkDracula || index == kThemeIdxDarkBlack || index >= kFirstImportedDarkTheme;
}

static int FindImportedDarkTheme(const char* name) {
    for (int i = kFirstImportedDarkTheme; i < GetThemeCount(); i++) {
        if (str::EqI(name, GetThemeName(i))) {
            return i;
        }
    }
    return -1;
}

static int DarkThemeIndexFromPrefs() {
    if (gGlobalPrefs &&
        (str::EqI(gGlobalPrefs->lastDarkTheme, "Black") || str::EqI(gGlobalPrefs->lastDarkTheme, "dark-black") ||
         str::EqI(gGlobalPrefs->lastDarkTheme, kThemeDarkBlack))) {
        return kThemeIdxDarkBlack;
    }
    int index = gGlobalPrefs ? FindImportedDarkTheme(gGlobalPrefs->lastDarkTheme) : -1;
    if (index >= 0) {
        return index;
    }
    return kThemeIdxDarkDracula;
}

static void UpdateLastDarkThemePref(int themeIdx) {
    if (!gGlobalPrefs || !IsDarkThemeIndex(themeIdx)) {
        return;
    }
    const char* name = GetThemeName(themeIdx);
    if (!str::EqI(gGlobalPrefs->lastDarkTheme, name)) {
        str::ReplaceWithCopy(&gGlobalPrefs->lastDarkTheme, name);
    }
}

static void MigrateThemePrefName(char** pref) {
    if (!pref || !*pref) {
        return;
    }
    if (str::EqI(*pref, "Light")) {
        str::ReplaceWithCopy(pref, kThemeLightWarm);
    } else if (str::EqI(*pref, "Original")) {
        str::ReplaceWithCopy(pref, kThemeLightWhite);
    } else if (str::EqI(*pref, "Dark") || str::EqI(*pref, "dark-dracula")) {
        str::ReplaceWithCopy(pref, kThemeDarkDracula);
    } else if (str::EqI(*pref, "Black") || str::EqI(*pref, "dark-black")) {
        str::ReplaceWithCopy(pref, kThemeDarkBlack);
    }
}

static int GetPreferredDarkThemeIndex() {
    return DarkThemeIndexFromPrefs();
}

static bool IsBuiltInLightThemeIndex(int themeIdx) {
    return themeIdx == kThemeIdxLightWarm || themeIdx == kThemeIdxLightWhite || themeIdx == kThemeIdxLightPaper ||
           themeIdx == kThemeIdxLightGreen || themeIdx == kThemeIdxLightMist || themeIdx == kThemeIdxLightCustom;
}

static int LightThemeIndexFromPrefs() {
    if (!gGlobalPrefs || !gGlobalPrefs->lastLightTheme) {
        return kThemeIdxLightWarm;
    }
    if (str::EqI(gGlobalPrefs->lastLightTheme, "Light-Custom")) return kThemeIdxLightCustom;
    if (str::EqI(gGlobalPrefs->lastLightTheme, kThemeLightWhite) ||
        str::EqI(gGlobalPrefs->lastLightTheme, "Original") || str::EqI(gGlobalPrefs->lastLightTheme, "Light-White")) {
        return kThemeIdxLightWhite;
    }
    if (str::EqI(gGlobalPrefs->lastLightTheme, kThemeLightPaper)) return kThemeIdxLightPaper;
    if (str::EqI(gGlobalPrefs->lastLightTheme, kThemeLightGreen)) return kThemeIdxLightGreen;
    if (str::EqI(gGlobalPrefs->lastLightTheme, kThemeLightMist)) return kThemeIdxLightMist;
    return kThemeIdxLightWarm;
}

static void UpdateLastLightThemePref(int themeIdx) {
    if (!gGlobalPrefs || !IsBuiltInLightThemeIndex(themeIdx)) {
        return;
    }
    const char* name = GetThemeName(themeIdx);
    if (!str::EqI(gGlobalPrefs->lastLightTheme, name)) {
        str::ReplaceWithCopy(&gGlobalPrefs->lastLightTheme, name);
    }
}

static int GetPreferredLightThemeIndex() {
    return LightThemeIndexFromPrefs();
}

static int GetResolvedThemeIndex() {
    return gCurrThemeIndex;
}

static Theme* GetResolvedTheme() {
    return gCurrentTheme;
}

bool ThemeUsesDarkChrome() {
    return GetResolvedTheme() && IsDarkThemeIndex(GetResolvedThemeIndex());
}

bool ThemeUsesBlackChrome() {
    Theme* theme = GetResolvedTheme();
    return theme && theme == gThemeBlack;
}

bool ThemeUsesOriginalPageColors() {
    Theme* theme = GetResolvedTheme();
    return gThemeLightWhite && theme == gThemeLightWhite;
}

bool ThemeUsesEyeCareChrome() {
    return !ThemeUsesDarkChrome() && !ThemeUsesOriginalPageColors();
}

bool ThemeUsesCustomLightPaper() {
    if (!gGlobalPrefs || GetPdfDocumentColorMode() == PdfDocumentColorMode::Light) {
        return false;
    }
    COLORREF text = kColBlack;
    COLORREF bg = kColWhite;
    ParsedColor* parsed = GetPrefsColor(gGlobalPrefs->fixedPageUI.textColor);
    if (parsed && parsed->parsedOk) {
        text = parsed->col;
    }
    parsed = GetPrefsColor(gGlobalPrefs->fixedPageUI.backgroundColor);
    if (parsed && parsed->parsedOk) {
        bg = parsed->col;
    }
    if ((bg & 0x00FFFFFF) == (kColWhite & 0x00FFFFFF)) {
        return false;
    }
    // Light text on dark paper is the existing light-on-dark palette.
    return GetLightness(bg) >= 0.55f && GetLightness(bg) > GetLightness(text);
}

bool ThemePageUsesDarkPaper() {
    if (GetPdfDocumentColorMode() == PdfDocumentColorMode::Light) {
        return false;
    }
    if (ThemeUsesCustomLightPaper()) {
        return false;
    }
    return ThemeUsesDarkChrome();
}

COLORREF ThemePageLinkColor() {
    return ThemePageUsesDarkPaper() ? ThemeWindowLinkColor() : 0;
}

void UpdateWindowCaptionTheme(HWND hwnd) {
    if (!hwnd) {
        return;
    }
    // DarkModeLib's setDarkTitleBarEx defaults DWMWA_BORDER_COLOR to system
    // DEFAULT (a bright hairline). Matching chrome background removes that glare
    // but also erases the dialog silhouette against a dark main window. Use the
    // same muted link-tint as Options group edges for dark chrome instead.
    if (ThemeUsesEyeCareChrome()) {
        if (UseDarkModeLib()) {
            DarkMode::setDarkTitleBarEx(hwnd, false);
        }
        dwm::SetWindowCaptionColors(hwnd, ThemeChromeBackgroundColor(), ThemeWindowTextColor());
        dwm::SetWindowBorderColor(hwnd, AccentColor(ThemeChromeBackgroundColor(), 48));
        return;
    }
    dwm::ResetWindowCaptionColors(hwnd);
    if (UseDarkModeLib()) {
        DarkMode::setDarkTitleBarEx(hwnd, ThemeUsesDarkChrome());
    }
    if (ThemeUsesDarkChrome()) {
        dwm::SetWindowBorderColor(hwnd, AccentColor(ThemeWindowLinkColor(), -20));
    } else if (ThemeUsesOriginalPageColors()) {
        dwm::SetWindowBorderColor(hwnd, ThemeFrameBorderColor());
    } else {
        dwm::SetWindowBorderColor(hwnd, (COLORREF)DWMWA_COLOR_DEFAULT);
    }
}

bool IsDarkThemeSelected() {
    return ThemeUsesDarkChrome();
}

void FreeThemes() {
    delete gThemes; // no need to free members, they are owned by gParsedThemes
    gThemes = nullptr;
    FreeParsedThemes(gParsedThemes);
    gParsedThemes = nullptr;
}

void CreateThemeCommands() {
    FreeThemes();

    gThemes = new Vec<Theme*>();
    gParsedThemes = ParseThemes(themesTxt);
    for (Theme* theme : *gParsedThemes->themes) {
        gThemes->Append(theme);
    }

    gThemeCount = gThemes->Size();
    if (gCurrThemeIndex >= gThemeCount) {
        gCurrThemeIndex = 0;
    }
    gCurrentTheme = gThemes->At(gCurrThemeIndex);
    InitAppMessageBoxTheme();
    gThemeLight = gThemes->At(kThemeIdxLightWarm);
    gThemeLightWhite = gThemes->At(kThemeIdxLightWhite);
    gThemeBlack = gThemes->At(kThemeIdxDarkBlack);

    CustomCommand* cmd;
    for (int i = 0; i < gThemeCount; i++) {
        Theme* theme = gThemes->At(i);
        const char* themeName = theme->name;
        auto args = NewStringArg(kCmdArgTheme, themeName);
        cmd = CreateCustomCommand(themeName, CmdSetTheme, args);
        cmd->name = str::Dup(str::FormatTemp("Set theme '%s'", themeName));
        if (i == 0) {
            gFirstSetThemeCmdId = cmd->id;
        } else if (i == gThemeCount - 1) {
            gLastSetThemeCmdId = cmd->id;
        }
    }
    gCurrSetThemeCmdId = gFirstSetThemeCmdId + gCurrThemeIndex;
}

int GetThemeCount() {
    return gThemes ? gThemes->Size() : 0;
}

const char* GetThemeName(int index) {
    if (!gThemes || index < 0 || index >= gThemes->Size()) {
        return nullptr;
    }
    return gThemes->At(index)->name;
}

// bumped whenever the resolved theme changes; see ThemeEpoch() in Theme.h
static int gThemeEpoch = 0;

int ThemeEpoch() {
    return gThemeEpoch;
}

MenuThemeColors ThemeMenuColors() {
    if (ThemeUsesEyeCareChrome()) {
        COLORREF surface = ThemeChromeBackgroundColor();
        COLORREF text = ThemeWindowTextColor();
        return {surface,
                AccentColor(surface, 24),
                text,
                ThemeWindowTextDisabledColor(),
                ThemeWindowTextDisabledColor(),
                AccentColor(surface, 14),
                AccentColor(surface, 18),
                AccentColor(surface, 24),
                AccentColor(surface, 24),
                text,
                text};
    }
    if (ThemeUsesBlackChrome()) {
        return {RGB(23, 23, 23),    RGB(51, 51, 51),    RGB(242, 242, 242), RGB(184, 184, 184),
                RGB(111, 111, 111), RGB(36, 36, 36),    RGB(44, 44, 44),    RGB(52, 52, 52),
                RGB(48, 48, 48),    RGB(200, 200, 200), RGB(224, 224, 224)};
    }
    if (GetResolvedThemeIndex() >= kFirstImportedDarkTheme) {
        COLORREF surface = ThemeWindowControlBackgroundColor();
        COLORREF text = ThemeWindowTextColor();
        return {surface,
                AccentColor(surface, 32),
                text,
                AdjustLightness2(text, -30),
                ThemeWindowTextDisabledColor(),
                AccentColor(surface, 18),
                AccentColor(surface, 30),
                AccentColor(surface, 38),
                AccentColor(surface, 26),
                text,
                ThemeWindowLinkColor()};
    }
    return {RGB(52, 55, 70),    RGB(66, 68, 80),    RGB(248, 248, 242), RGB(200, 202, 211),
            RGB(122, 128, 152), RGB(59, 62, 77),    RGB(68, 71, 90),    RGB(75, 78, 98),
            RGB(70, 73, 87),    RGB(215, 216, 222), RGB(189, 147, 249)};
}

void SetThemeByIndex(int themeIdx) {
    ReportIf((themeIdx < 0) || (themeIdx >= gThemeCount));
    if (themeIdx >= gThemeCount) {
        themeIdx = 0;
    }
    int prevThemeIdx = gCurrThemeIndex;
    gCurrThemeIndex = themeIdx;
    gCurrSetThemeCmdId = gFirstSetThemeCmdId + themeIdx;
    gCurrentTheme = gThemes->At(gCurrThemeIndex);
    InitAppMessageBoxTheme();
    UpdateLastDarkThemePref(themeIdx);
    UpdateLastLightThemePref(themeIdx);
    int resolvedThemeIdx = GetResolvedThemeIndex();
    bool themeChanged = prevThemeIdx != themeIdx;
    static int appliedWarmIntensity = -1;
    int warmIntensity = limitValue(gGlobalPrefs->lightWarmIntensity, 0, 100);
    themeChanged |= resolvedThemeIdx == kThemeIdxLightWarm && warmIntensity != appliedWarmIntensity;
    appliedWarmIntensity = warmIntensity;
    static int appliedWarmBrightness = -1;
    int warmBrightness = limitValue(gGlobalPrefs->lightWarmBrightness, 65, 100);
    themeChanged |= resolvedThemeIdx == kThemeIdxLightWarm && warmBrightness != appliedWarmBrightness;
    appliedWarmBrightness = warmBrightness;
    static int appliedCustomColor = -1;
    themeChanged |= resolvedThemeIdx == kThemeIdxLightCustom && appliedCustomColor != gGlobalPrefs->lightCustomColor;
    appliedCustomColor = gGlobalPrefs->lightCustomColor;
    if (themeChanged) {
        gThemeEpoch++;
    }
    InitCustomImeRendering();
    EnumThreadWindows(GetCurrentThreadId(), RefreshTooltipTheme, 0);
    str::ReplaceWithCopy(&gGlobalPrefs->theme, gCurrentTheme->name);
    if (UseDarkModeLib()) {
        const auto mode = ThemeUsesDarkChrome() ? DarkMode::DarkModeType::dark : DarkMode::DarkModeType::classic;
        DarkMode::setDarkModeConfigEx((UINT)mode);
        DarkMode::setDefaultColors(false);

        DarkMode::setBackgroundColor(ThemeWindowBackgroundColor());
        COLORREF chromeBg = ThemeChromeBackgroundColor();
        COLORREF ctrlBg =
            ThemeUsesDarkChrome() && !ThemeUsesBlackChrome() ? ThemeWindowControlBackgroundColor() : chromeBg;
        DarkMode::setCtrlBackgroundColor(ctrlBg);
        COLORREF hotBg = AccentColor(ctrlBg, 20);
        COLORREF edgeCol = ThemeUsesDarkChrome() ? AccentColor(ThemeWindowLinkColor(), -20) : AccentColor(ctrlBg, 40);
        DarkMode::setHotBackgroundColor(hotBg);
        DarkMode::setTextColor(ThemeWindowTextColor());
        DarkMode::setDisabledTextColor(ThemeWindowTextDisabledColor());
        DarkMode::setDlgBackgroundColor(chromeBg);
        DarkMode::setLinkTextColor(ThemeWindowLinkColor());
        DarkMode::setEdgeColor(edgeCol);
        // Keep dialog / popup DWM borders from falling back to a bright system edge.
        COLORREF dialogBorder = (COLORREF)DWMWA_COLOR_DEFAULT;
        if (ThemeUsesDarkChrome() || ThemeUsesEyeCareChrome()) {
            dialogBorder = ThemeChromeBackgroundColor();
        } else if (ThemeUsesOriginalPageColors()) {
            dialogBorder = ThemeFrameBorderColor();
        }
        DarkMode::setBorderColorConfig(dialogBorder);
        DarkMode::updateThemeBrushesAndPens();

        DarkMode::setViewTextColor(ThemeUsesDarkChrome() ? ThemeReadingTextColor() : ThemeWindowTextColor());
        if (ThemeUsesDarkChrome()) {
            COLORREF viewBg;
            ThemePageRenderColors(viewBg);
            DarkMode::setViewBackgroundColor(viewBg);
        } else {
            // Cream / off-white for native Edit/Combo (Warm). Without this they stay
            // pure COLOR_WINDOW white and glare against the rest of the chrome.
            DarkMode::setViewBackgroundColor(ctrlBg);
            DarkMode::setSysColor(COLOR_WINDOW, ctrlBg);
            DarkMode::setSysColor(COLOR_WINDOWTEXT, ThemeWindowTextColor());
        }
        DarkMode::calculateTreeViewStyle();

        if (themeChanged) {
            if (gWarmColorPreview)
                UpdateAfterWarmColorPreview();
            else
                UpdateAfterThemeChange();
        }

        DarkMode::setPrevTreeViewStyle();
    } else {
        if (themeChanged) {
            if (gWarmColorPreview)
                UpdateAfterWarmColorPreview();
            else
                UpdateAfterThemeChange();
        }
    }
};

void SelectNextTheme() {
    int newIdx = (gCurrThemeIndex + 1) % gThemeCount;
    SetThemeByIndex(newIdx);
}

void ToggleLightDarkTheme() {
    int newIdx;
    if (ThemeUsesDarkChrome()) {
        newIdx = GetPreferredLightThemeIndex();
    } else {
        UpdateLastLightThemePref(gCurrThemeIndex);
        newIdx = GetPreferredDarkThemeIndex();
    }
    SetThemeByIndex(newIdx);
}

// not case sensitive
static int GetThemeByName(const char* name) {
    if (!name) {
        return -1;
    }
    int importedIndex = FindImportedDarkTheme(name);
    if (importedIndex >= 0) {
        return importedIndex;
    }
    if (str::EqI(name, "Light-Custom")) {
        return kThemeIdxLightCustom;
    }
    if (str::EqI(name, kThemeLightWarm) || str::EqI(name, "Light")) {
        return kThemeIdxLightWarm;
    }
    if (str::EqI(name, kThemeLightWhite) || str::EqI(name, "Original")) {
        return kThemeIdxLightWhite;
    }
    if (str::EqI(name, kThemeLightPaper)) {
        return kThemeIdxLightPaper;
    }
    if (str::EqI(name, kThemeLightGreen)) {
        return kThemeIdxLightGreen;
    }
    if (str::EqI(name, kThemeLightMist)) {
        return kThemeIdxLightMist;
    }
    if (str::EqI(name, "Dark") || str::EqI(name, "dark-dracula") || str::EqI(name, kThemeDarkDracula)) {
        return kThemeIdxDarkDracula;
    }
    if (str::EqI(name, "Black") || str::EqI(name, "dark-black") || str::EqI(name, kThemeDarkBlack)) {
        return kThemeIdxDarkBlack;
    }
    if (str::FindI(name, "system")) {
        return DarkMode::isDarkModeReg() ? GetPreferredDarkThemeIndex() : kThemeIdxLightWarm;
    }
    if (str::FindI(name, "light-white") || str::FindI(name, "white")) {
        return kThemeIdxLightWhite;
    }
    if (str::FindI(name, "light-paper") || str::FindI(name, "paper")) {
        return kThemeIdxLightPaper;
    }
    if (str::FindI(name, "light-green") || str::FindI(name, "green")) {
        return kThemeIdxLightGreen;
    }
    if (str::FindI(name, "light-mist") || str::FindI(name, "mist")) {
        return kThemeIdxLightMist;
    }
    if (str::FindI(name, "light-warm") || str::FindI(name, "warm")) {
        return kThemeIdxLightWarm;
    }
    if (str::FindI(name, "dark-black") || str::FindI(name, "black") || str::FindI(name, "oled")) {
        return kThemeIdxDarkBlack;
    }
    if (str::FindI(name, "dracula") || str::FindI(name, "dark-dracula")) {
        return kThemeIdxDarkDracula;
    }
    if (str::FindI(name, "dark")) {
        return kThemeIdxDarkDracula;
    }
    if (str::FindI(name, "light")) {
        return kThemeIdxLightWarm;
    }
    if (str::IsEmpty(name)) {
        return -1;
    }
    return kThemeIdxDarkDracula;
}

// this is the default aggressive yellow that we suppress
constexpr COLORREF kMainWinBgColDefault = (RGB(0xff, 0xf2, 0) - 0x80000000);

static bool IsDefaultMainWinColor(ParsedColor* col) {
    return col->parsedOk && col->col == kMainWinBgColDefault;
}

static bool ThemeMarginColorIsCustom() {
    if (!gGlobalPrefs) {
        return false;
    }
    const char* s = gGlobalPrefs->mainWindowBackground;
    if (!s || !s[0] || str::EqI(s, "#80fff200")) {
        return false;
    }
    ParsedColor parsed;
    ParseColor(parsed, s);
    return parsed.parsedOk && !IsDefaultMainWinColor(&parsed);
}

// Paper colors apply only while the document follows the theme.
static bool DocumentPaperFollowsTheme() {
    return GetPdfDocumentColorMode() != PdfDocumentColorMode::Light;
}

COLORREF ThemeCanvasBackgroundColor() {
    if (DocumentPaperFollowsTheme() && ThemeUsesDarkChrome() && ThemeMarginColorIsCustom()) {
        ParsedColor* parsed = GetPrefsColor(gGlobalPrefs->mainWindowBackground);
        if (parsed && parsed->parsedOk) {
            return parsed->col;
        }
    }
    return ThemeMainWindowBackgroundColor();
}

void SetTheme(const char* name) {
    int idx = GetThemeByName(name);
    if (idx < 0) {
        // invalid or empty name, reset to light theme
        str::ReplaceWithCopy(&gGlobalPrefs->theme, gThemeLight->name);
        idx = 0;
    }
    SetThemeByIndex(idx);
}

// call after loading settings
void SetCurrentThemeFromSettings() {
    MigrateThemePrefName(&gGlobalPrefs->theme);
    MigrateThemePrefName(&gGlobalPrefs->lastDarkTheme);
    MigrateThemePrefName(&gGlobalPrefs->lastLightTheme);
    SetTheme(gGlobalPrefs->theme);
    if (IsBuiltInLightThemeIndex(gCurrThemeIndex)) {
        UpdateLastLightThemePref(gCurrThemeIndex);
    }
    ParsedColor* bgParsed = GetPrefsColor(gGlobalPrefs->mainWindowBackground);
    bool isDefault = IsDefaultMainWinColor(bgParsed);
    if (isDefault) {
        gThemeLight->colorizeControls = false;
        gThemeLight->controlBackgroundColorParsed.col = kColEyeCareControlBg;
    } else {
        gThemeLight->colorizeControls = true;
        gThemeLight->controlBackgroundColorParsed.col = bgParsed->col;
    }
}

COLORREF AccentColor(COLORREF col, int light, int dark) {
    if (dark == 0) {
        dark = light;
    }
    if (IsLightColor(col)) {
        return AdjustLightness2(col, -light);
    }
    return AdjustLightness2(col, dark);
}

#define GetThemeCol(name, def) GetParsedCOLORREF(name, name##Parsed, def)

// canvas/window background color around the document pages
// not affected by FixedPageUI.TextColor/BackgroundColor (those affect page rendering)
COLORREF ThemeDocumentColors(COLORREF& bg) {
    PdfDocumentColorMode docMode = GetPdfDocumentColorMode();
    if (docMode == PdfDocumentColorMode::Light) {
        // Original document colors ignore both paper settings.
        bg = ThemeCanvasBackgroundColor();
        if (ThemeUsesDarkChrome()) {
            // Dark-Black: subtle near-black workspace (#0D0D0D) matching the
            // ChatGPT-style dark UI; Dracula keeps AccentColor(bg, 8) which
            // produces the existing #2F313F sidebar / canvas hierarchy.
            int delta = (GetResolvedThemeIndex() == kThemeIdxDarkBlack) ? 13 : 8;
            bg = AccentColor(bg, delta);
        }
        return ThemeUsesDarkChrome() ? ThemeReadingTextColor() : ThemeWindowTextColor();
    }
    if (ThemeUsesDarkChrome()) {
        COLORREF pageBg = 0;
        COLORREF text = ThemePageRenderColors(pageBg, true);
        // A light page on dark chrome sits on the canvas color, not on the paper.
        if (ThemeUsesCustomLightPaper() || ThemeMarginColorIsCustom()) {
            bg = ThemeCanvasBackgroundColor();
        } else {
            bg = pageBg;
        }
        return text;
    }

    bg = ThemeMainWindowBackgroundColor();
    if (docMode == PdfDocumentColorMode::Black) {
        return ThemePageRenderColors(bg, true);
    }
    return ThemeWindowTextColor();
}

// colors for page bitmap recoloring (render cache)
// TextColor substitutes black, BackgroundColor substitutes white in rendered pages
COLORREF ThemePageRenderColors(COLORREF& bg, bool respectPdfDocColorMode) {
    COLORREF text = kColBlack;
    bg = kColWhite;

    PdfDocumentColorMode docMode = respectPdfDocColorMode ? GetPdfDocumentColorMode() : PdfDocumentColorMode::Black;
    bool invertColors = false;
    if (respectPdfDocColorMode) {
        switch (docMode) {
            case PdfDocumentColorMode::Light:
                invertColors = false;
                break;
            case PdfDocumentColorMode::Black:
                invertColors = true;
                break;
            case PdfDocumentColorMode::Auto:
            default:
                invertColors = ThemePageUsesDarkPaper();
                break;
        }
    } else {
        invertColors = gGlobalPrefs->fixedPageUI.invertColors || ThemePageUsesDarkPaper();
    }

    ParsedColor* parsedCol;
    parsedCol = GetPrefsColor(gGlobalPrefs->fixedPageUI.textColor);
    if (parsedCol->parsedOk) {
        text = parsedCol->col;
    }

    parsedCol = GetPrefsColor(gGlobalPrefs->fixedPageUI.backgroundColor);
    if (parsedCol->parsedOk) {
        bg = parsedCol->col;
    }

    if (!invertColors) {
        bool allowEyeCare =
            !ThemeUsesDarkChrome() && !ThemeUsesOriginalPageColors() && text == kColBlack && bg == kColWhite;
        if (allowEyeCare && (!respectPdfDocColorMode || docMode == PdfDocumentColorMode::Auto ||
                             docMode == PdfDocumentColorMode::Black)) {
            int idx = GetResolvedThemeIndex();
            bool namedPaper = idx == kThemeIdxLightPaper || idx == kThemeIdxLightGreen || idx == kThemeIdxLightMist;
            text = namedPaper
                       ? ThemeWindowTextColor()
                       : (ThemeUsesEyeCareChrome() ? WarmColor(kColEyeCareText, kColEyeCareText) : kColEyeCareText);
            bg = ThemeWarmPageBackgroundColor();
        }
        return text;
    }

    // Advanced settings can name an explicit light-on-dark palette. A chosen
    // light paper stays light on dark chrome too, so the page matches the
    // light-theme paper while the title bar and sidebar stay dark.
    bool userDidChange = text != kColBlack || bg != kColWhite;
    if (userDidChange && GetLightness(text) > GetLightness(bg)) {
        return text;
    }
    if (ThemeUsesCustomLightPaper()) {
        return text;
    }

    // default colors
    if (!ThemePageUsesDarkPaper()) {
        int idx = GetResolvedThemeIndex();
        bool namedPaper = idx == kThemeIdxLightPaper || idx == kThemeIdxLightGreen || idx == kThemeIdxLightMist;
        text = namedPaper ? ThemeWindowTextColor()
                          : (ThemeUsesEyeCareChrome() ? WarmColor(kColEyeCareText, kColEyeCareText) : kColEyeCareText);
        bg = ThemeWarmPageBackgroundColor();
        return text;
    }

    // Default dark document colors follow the theme exactly. In particular,
    // Dracula pages must use #282A36 instead of a lightened variant; otherwise
    // scanned-page backgrounds form a visibly different rectangle inside the
    // reading area. An explicit light-on-dark FixedPageUI palette still wins above.
    text = ThemeReadingTextColor();
    bg = ThemeMainWindowBackgroundColor();
    return text;
}

bool ThemeRecolorKeepsChromatic() {
    // Original mode and a custom page color both scale every pixel with the paper.
    // Image strategies (automatic / smart invert / keep original) apply only while
    // matching a dark theme.
    if (GetPdfDocumentColorMode() == PdfDocumentColorMode::Light) {
        return false;
    }
    return ThemeCustomPaperKeepsArtwork();
}

bool ThemeCustomPaperKeepsArtwork() {
    // BackgroundColor is an exact paper color, then the whole page — green type,
    // edges, and pictures — is scaled together. Leaving saturated pixels alone
    // made green type stay at its white-paper color and pick up a gray fringe.
    return false;
}

void ThemeSidebarColors(COLORREF& bg, COLORREF& text) {
    if (ThemeUsesDarkChrome()) {
        bg = ThemeMainWindowBackgroundColor();
        // Dark-Black: TOC bg #111111 (delta 17 on #000000) - slightly lighter
        // than the #0D0D0D document area to keep the sidebar/canvas hierarchy
        // visible without forming a heavy band. Dracula keeps delta 8 (#2F313F).
        int delta = (GetResolvedThemeIndex() == kThemeIdxDarkBlack) ? 17 : 8;
        bg = AccentColor(bg, delta);
        text = ThemeReadingTextColor();
        return;
    }
    bg = ThemeControlBackgroundColor();
    text = ThemeWindowTextColor();
}

COLORREF ThemeSidebarBackgroundColor() {
    COLORREF bg, text;
    ThemeSidebarColors(bg, text);
    return bg;
}

// explicit separator for the draggable sidebar splitter (TOC/favorites vs.
// document area). derived from the sidebar background so it remains visible
// even when the canvas background equals the sidebar (e.g. Dark-Black theme).
// AccentColor() darkens the line on light themes and lightens it on dark
// themes, so each theme gets a subtle but findable boundary.
COLORREF ThemeSidebarSeparatorColor(SidebarSeparatorState state) {
    // Dracula: use the official "Current Line" palette color (#44475A) as the
    // resting splitter, brighter on hover/active. Keeps Dracula's identity and
    // stays visible against the #2F313F sidebar without imposing a neutral gray.
    if (GetResolvedThemeIndex() == kThemeIdxDarkDracula) {
        switch (state) {
            case SidebarSeparatorState::Normal:
                return RGB(0x44, 0x47, 0x5A);
            case SidebarSeparatorState::Hover:
                return RGB(0x56, 0x5A, 0x70);
            case SidebarSeparatorState::Active:
                return RGB(0x68, 0x6C, 0x86);
        }
    }
    // Dark-Black: explicit neutral-gray splitter visible against the
    // #111111 sidebar / #0D0D0D canvas. Pure AccentColor deltas (22/32/48)
    // are too close to the sidebar to read clearly at 1px; pinning to the
    // user-requested values (#2B2B2B / #3A3A3A / #4A4A4A) keeps the line
    // findable without brightening the whole chrome.
    if (ThemeUsesBlackChrome()) {
        switch (state) {
            case SidebarSeparatorState::Normal:
                return RGB(0x2B, 0x2B, 0x2B);
            case SidebarSeparatorState::Hover:
                return RGB(0x3A, 0x3A, 0x3A);
            case SidebarSeparatorState::Active:
                return RGB(0x4A, 0x4A, 0x4A);
        }
    }
    // Light themes (Light-Warm / Light-White / System): the resting line needs
    // a clearly visible step from the sidebar background. A 1px line with the
    // old delta 16 is imperceptible (esp. with no scrollbar next to it), so
    // darken decisively: ~#c5c1b8 on the #f5f1e8 sidebar, ~#c9c9c9 on white.
    // hover/drag keep the same brightening progression.
    int delta = 44;
    if (state == SidebarSeparatorState::Hover) {
        delta = 64;
    } else if (state == SidebarSeparatorState::Active) {
        delta = 88;
    }
    return AccentColor(ThemeSidebarBackgroundColor(), delta);
}

COLORREF ThemeControlBackgroundColor() {
    return ThemeWindowControlBackgroundColor();
}

// Toolbar, tabs and caption follow the application theme.
COLORREF ThemeChromeBackgroundColor() {
    if (ThemeUsesDarkChrome()) {
        return ThemeMainWindowBackgroundColor();
    }
    return ThemeControlBackgroundColor();
}

COLORREF ThemeThumbnailBackgroundColor() {
    if (ThemeUsesDarkChrome()) {
        return AccentColor(ThemeControlBackgroundColor(), 18);
    }
    // white card on the gray page background
    return ThemeControlBackgroundColor();
}

COLORREF ThemeThumbnailBorderColor() {
    if (ThemeUsesDarkChrome()) {
        return AccentColor(ThemeThumbnailBackgroundColor(), 35);
    }
    // border slightly darker than the page background
    return AccentColor(ThemeMainWindowBackgroundColor(), -25);
}

COLORREF ThemeMainWindowBackgroundColor() {
    COLORREF bgColor = ThemeWindowBackgroundColor();
    if (!ThemeUsesDarkChrome() && DocumentPaperFollowsTheme()) {
        // Light themes use a chosen margin color for the window and the canvas.
        ParsedColor* bgParsed = GetPrefsColor(gGlobalPrefs->mainWindowBackground);
        if (!IsDefaultMainWinColor(bgParsed)) {
            bgColor = bgParsed->col;
        }
    }
    return bgColor;
}

COLORREF ThemeWindowBackgroundColor() {
    if (GetResolvedThemeIndex() == kThemeIdxLightCustom) return CustomLightTint(38, 246);
    Theme* theme = GetResolvedTheme();
    if (theme == gThemeLight) {
        return WarmSurfaceBrightness(WarmColor(kColEyeCareWindowBg, RGB(235, 230, 201)));
    }
    auto col = GetThemeCol(theme->backgroundColor, kRedColor);
    return col;
}

COLORREF ThemeWindowTextColor() {
    Theme* theme = GetResolvedTheme();
    auto col = GetThemeCol(theme->textColor, kRedColor);
    if (theme == gThemeLight && col == kColEyeCareText) return WarmColor(kColEyeCareText, kColEyeCareText);
    return col;
}

COLORREF ThemeReadingTextColor() {
    if (!ThemeUsesDarkChrome() || GetResolvedThemeIndex() >= kFirstImportedDarkTheme) {
        return ThemeWindowTextColor();
    }
    // Dark-Black uses a neutral gray-white (#ECECEC) to match the
    // ChatGPT-style near-black UI without the warm tint of kColReadingText.
    // Dracula keeps the warm off-white (#E6E1D8) for its existing palette.
    if (ThemeUsesBlackChrome()) {
        return RGB(0xEC, 0xEC, 0xEC);
    }
    return kColReadingText;
}

COLORREF ThemeWindowTextDisabledColor() {
    // blend text color halfway toward background so disabled text
    // is visible but clearly muted on both light and dark themes
    COLORREF txt = ThemeWindowTextColor();
    COLORREF bg = ThemeMainWindowBackgroundColor();
    u8 r = (u8)((GetRValue(txt) + GetRValue(bg)) / 2);
    u8 g = (u8)((GetGValue(txt) + GetGValue(bg)) / 2);
    u8 b = (u8)((GetBValue(txt) + GetBValue(bg)) / 2);
    return RGB(r, g, b);
}

COLORREF ThemeReadingTextDisabledColor() {
    COLORREF txt = ThemeReadingTextColor();
    COLORREF bg;
    ThemeDocumentColors(bg);
    u8 r = (u8)((GetRValue(txt) + GetRValue(bg)) / 2);
    u8 g = (u8)((GetGValue(txt) + GetGValue(bg)) / 2);
    u8 b = (u8)((GetBValue(txt) + GetBValue(bg)) / 2);
    return RGB(r, g, b);
}

COLORREF ThemeWindowControlBackgroundColor() {
    if (GetResolvedThemeIndex() == kThemeIdxLightCustom) return CustomLightTint(33, 252);
    Theme* theme = GetResolvedTheme();
    bool marginFollowsTheme =
        DocumentPaperFollowsTheme() && !IsDefaultMainWinColor(GetPrefsColor(gGlobalPrefs->mainWindowBackground));
    if (theme == gThemeLight && !marginFollowsTheme) {
        return WarmSurfaceBrightness(WarmColor(kColEyeCareControlBg, RGB(245, 239, 212)));
    }
    auto col = GetThemeCol(theme->controlBackgroundColor, kRedColor);
    return col;
}

COLORREF ThemeFindEditBackgroundColor() {
    int contrast = ThemeUsesDarkChrome() ? 18 : 4;
    return AccentColor(ThemeWindowControlBackgroundColor(), contrast);
}

COLORREF ThemeAnnotationContentsEditBackgroundColor() {
    if (GetResolvedThemeIndex() == kThemeIdxDarkDracula) {
        return ThemeWindowControlBackgroundColor();
    }
    if (ThemeUsesDarkChrome()) {
        // Same fill DarkModeLib uses for Options edits (setCtrlBackgroundColor /
        // ThemeChromeBackgroundColor), not a deeper pure-black recess.
        return ThemeChromeBackgroundColor();
    }
    return AccentColor(ThemeWindowControlBackgroundColor(), 8);
}

COLORREF ThemeInspectorSecondaryTextColor() {
    COLORREF text = ThemeWindowTextColor();
    // Light text is dimmed. Dark text is lifted toward gray. Either way it
    // sits one step under the primary inspector title.
    if (ThemeUsesDarkChrome()) {
        return AccentColor(text, 28);
    }
    return AccentColor(text, 36);
}

COLORREF ThemeInspectorHoverBackgroundColor() {
    // Dark chrome: Options dialog page color (BackgroundColor), not the
    // lightened sidebar chrome (#2F313F) or the deeper control card.
    COLORREF bg = ThemeUsesDarkChrome() ? ThemeWindowBackgroundColor() : ThemeWindowControlBackgroundColor();
    if (ThemeUsesDarkChrome()) {
        return AccentColor(bg, 0, 8);
    }
    return AccentColor(bg, 6);
}

COLORREF ThemeInspectorSelectedBackgroundColor() {
    COLORREF bg = ThemeUsesDarkChrome() ? ThemeWindowBackgroundColor() : ThemeWindowControlBackgroundColor();
    if (ThemeUsesBlackChrome()) {
        return AccentColor(bg, 0, 18);
    }
    if (ThemeUsesDarkChrome()) {
        return AccentColor(bg, 0, 14);
    }
    return AccentColor(bg, 12);
}

COLORREF ThemeInspectorSelectedTextColor() {
    return ThemeWindowTextColor();
}

COLORREF ThemeInspectorSeparatorColor() {
    COLORREF bg = ThemeUsesDarkChrome() ? ThemeWindowBackgroundColor() : ThemeWindowControlBackgroundColor();
    if (ThemeUsesBlackChrome()) {
        return AccentColor(bg, 0, 16);
    }
    if (ThemeUsesDarkChrome()) {
        // Match Options dialog edge (link-tint), not a near-white hairline.
        return AccentColor(ThemeWindowLinkColor(), -20);
    }
    // Light-Warm darkens toward a warm gray. Light-White does the same on white.
    return AccentColor(bg, 18);
}

COLORREF ThemeWindowLinkColor() {
    if (GetResolvedThemeIndex() == kThemeIdxLightCustom) return CustomLightTint(32, 38);
    Theme* theme = GetResolvedTheme();
    auto col = GetThemeCol(theme->linkColor, kRedColor);
    return col;
}

COLORREF ThemeSelectionFrameColor() {
    if (ThemeUsesDarkChrome()) {
        return ThemeWindowLinkColor();
    }
    // #0020a0 is fully saturated and reads as a loud indigo stroke on paper.
    return RGB(0x5A, 0x7C, 0x9E);
}

COLORREF ThemeNotificationsBackgroundColor() {
    auto col = ThemeWindowBackgroundColor();
    return AdjustLightness2(col, 10);
}

COLORREF ThemeNotificationsTextColor() {
    return ThemeWindowTextColor();
}

COLORREF ThemeNotificationsHighlightColor() {
    if (GetResolvedTheme()->colorizeControls) {
        auto col = ThemeWindowBackgroundColor();
        return AccentColor(col, 20);
    }
    return RgbToCOLORREF(0xFFEE70); // yellowish
}

COLORREF ThemeNotificationsHighlightTextColor() {
    if (GetResolvedTheme()->colorizeControls) {
        auto col = ThemeWindowTextColor();
        return AccentColor(col, 20);
    }
    return RgbToCOLORREF(0x8d0801); // reddish
}

COLORREF ThemeNotificationsProgressColor() {
    return ThemeWindowLinkColor();
}

bool ThemeColorizeControls() {
    // A chosen margin color colorizes Warm controls only while the document follows the theme.
    if (GetResolvedTheme() == gThemeLight && !DocumentPaperFollowsTheme() &&
        !IsDefaultMainWinColor(GetPrefsColor(gGlobalPrefs->mainWindowBackground))) {
        return !IsMenuFontSizeDefault();
    }
    if (GetResolvedTheme()->colorizeControls) {
        return true;
    }
    return !IsMenuFontSizeDefault();
}

#if 0
void dumpThemes() {
    logf("Themes [\n");
    for (ThemeOld* theme : gThemes) {
        auto w = *theme;
        logf("    [\n");
        logf("        Name = %s\n", w.name);
        logf("        TextColor = %s\n", SerializeColorTemp(w.textColor));
        logf("        BackgroundColor = %s\n", SerializeColorTemp(w.backgroundColor));
        logf("        ControlBackgroundColor = %s\n", SerializeColorTemp(w.controlBackgroundColor));
        logf("        LinkColor = %s\n", SerializeColorTemp(w.linkColor));
        logf("        ColorizeControls = %s\n", w.colorizeControls ? "true" : "false");
        logf("    ]\n");
    }
    logf("]\n");
}
#endif
