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

// The legacy IMM composition surface is a separate window, not the edit's
// client area. Keep its native text/layout/IME handling and tint only its raster.
static LRESULT CALLBACK WarmImeCompositionProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, WarmImeCompositionProc, id);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (msg != WM_PAINT || !ThemeUsesEyeCareChrome()) return DefSubclassProc(hwnd, msg, wp, lp);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int width = rc.right, height = rc.bottom;
    if (width <= 0 || height <= 0) return DefSubclassProc(hwnd, msg, wp, lp);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HDC memory = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!memory || !bitmap || !bits) {
        if (bitmap) DeleteObject(bitmap);
        if (memory) DeleteDC(memory);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    HGDIOBJ old = SelectObject(memory, bitmap);
    // This system window does not implement WM_PRINTCLIENT. Let it render
    // normally, then recolor its small client surface within the same paint.
    InvalidateRect(hwnd, nullptr, FALSE);
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    HDC dc = GetDC(hwnd);
    if (!dc || !BitBlt(memory, 0, 0, width, height, dc, 0, 0, SRCCOPY)) {
        if (dc) ReleaseDC(hwnd, dc);
        SelectObject(memory, old);
        DeleteObject(bitmap);
        DeleteDC(memory);
        return result;
    }
    GdiFlush();
    COLORREF fill = ThemeWindowControlBackgroundColor();
    DWORD* pixels = (DWORD*)bits;
    for (int i = 0; i < width * height; i++) {
        DWORD pixel = pixels[i];
        int r = (pixel >> 16) & 255, g = (pixel >> 8) & 255, b = pixel & 255;
        int low = std::min(r, std::min(g, b)), high = std::max(r, std::max(g, b));
        if (high - low > 12) continue;
        pixels[i] = (pixel & 0xff000000) | ((DWORD)(r * GetRValue(fill) / 255) << 16) |
                    ((DWORD)(g * GetGValue(fill) / 255) << 8) | (DWORD)(b * GetBValue(fill) / 255);
    }
    BitBlt(dc, 0, 0, width, height, memory, 0, 0, SRCCOPY);
    ReleaseDC(hwnd, dc);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    return result;
}

static BOOL CALLBACK ThemeImeCompositionWindow(HWND hwnd, LPARAM) {
    WCHAR cls[80];
    if (GetClassNameW(hwnd, cls, dimof(cls)) && lstrcmpiW(cls, L"MSCTFIME Composition") == 0) {
        SetWindowSubclass(hwnd, WarmImeCompositionProc, 0x5749, 0);
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    return TRUE;
}

static LRESULT CALLBACK WarmImeMessageHook(int code, WPARAM wp, LPARAM lp) {
    if (code >= 0 && ThemeUsesEyeCareChrome()) {
        auto message = (CWPRETSTRUCT*)lp;
        if (message->message == WM_IME_STARTCOMPOSITION || message->message == WM_IME_COMPOSITION) {
            EnumThreadWindows(GetCurrentThreadId(), ThemeImeCompositionWindow, 0);
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

static void InstallWarmImeTheme() {
    static HHOOK hook = nullptr;
    if (!hook) hook = SetWindowsHookExW(WH_CALLWNDPROCRET, WarmImeMessageHook, nullptr, GetCurrentThreadId());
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
_TRN("Follow system theme")
_TRN("Set theme 'Dark-Dracula'")
_TRN("Set theme 'Dark-Black'")
*/

static const char* SetThemeMenuLabel(int themeIdx) {
    switch (themeIdx) {
        case 0:
            return _TRA("Set theme 'Light-Warm'");
        case 1:
            return _TRA("Set theme 'Light-White'");
        case 2:
            return _TRA("Set theme 'Dark-Dracula'");
        case 3:
            return _TRA("Set theme 'Dark-Black'");
        case 4:
            return _TRA("Follow system theme");
        default:
            return _TRA("Set theme 'Light-Warm'");
    }
}

constexpr const char* kThemeLightWarm = "Light-Warm";
constexpr const char* kThemeLightWhite = "Light-White";
constexpr const char* kThemeDarkDracula = "Dark-Dracula";
constexpr const char* kThemeDarkBlack = "Dark-Black";
static constexpr int kThemeIdxLightWarm = 0;
static constexpr int kThemeIdxLightWhite = 1;
static constexpr int kThemeIdxDarkDracula = 2;
static constexpr int kThemeIdxDarkBlack = 3;
static constexpr int kThemeIdxSystem = 4;

constexpr COLORREF kColBlack = 0x000000;
constexpr COLORREF kColWhite = 0xFFFFFF;
constexpr COLORREF kRedColor = RgbToCOLORREF(0xff0000);
// warm eye-care palette for light mode (paper-like, less glare than pure white)
constexpr COLORREF kColEyeCareWindowBg = RgbToCOLORREF(0xebe6da);
constexpr COLORREF kColEyeCareControlBg = RgbToCOLORREF(0xf5f1e8);
static COLORREF WarmColor(COLORREF low, COLORREF medium, COLORREF high) {
    int strength = gGlobalPrefs ? limitValue(gGlobalPrefs->lightWarmIntensity, 0, 100) : 50;
    COLORREF from = strength <= 50 ? low : medium;
    COLORREF to = strength <= 50 ? medium : high;
    int fraction = strength <= 50 ? strength : strength - 50;
    auto blend = [fraction](int a, int b) { return (a * (50 - fraction) + b * fraction + 25) / 50; };
    return RGB(blend(GetRValue(from), GetRValue(to)), blend(GetGValue(from), GetGValue(to)),
               blend(GetBValue(from), GetBValue(to)));
}

COLORREF ThemeWarmPageBackgroundColor() {
    return WarmColor(RGB(247, 243, 232), RGB(242, 235, 204), RGB(233, 221, 166));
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
        Name = Dark-Dracula
        TextColor = #F8F8F2
        BackgroundColor = #282A36
        ControlBackgroundColor = #21222C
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
        Name = System
        TextColor = #333333
        BackgroundColor = #ebe6da
        ControlBackgroundColor = #f5f1e8
        LinkColor = #0020a0
        ColorizeControls = false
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
static Theme* gThemeDark = nullptr;
static Theme* gThemeBlack = nullptr;
static Themes* gParsedThemes = nullptr;
static bool gLastSystemDark = false;

bool IsCurrentThemeDefault() {
    return gCurrThemeIndex == 0;
}

static bool IsSystemTheme() {
    return gCurrThemeIndex == kThemeIdxSystem;
}

static int DarkThemeIndexFromPrefs() {
    if (gGlobalPrefs &&
        (str::EqI(gGlobalPrefs->lastDarkTheme, "Black") || str::EqI(gGlobalPrefs->lastDarkTheme, "dark-black") ||
         str::EqI(gGlobalPrefs->lastDarkTheme, kThemeDarkBlack))) {
        return kThemeIdxDarkBlack;
    }
    return kThemeIdxDarkDracula;
}

static void UpdateLastDarkThemePref(int themeIdx) {
    if (!gGlobalPrefs || (themeIdx != kThemeIdxDarkDracula && themeIdx != kThemeIdxDarkBlack)) {
        return;
    }
    const char* name = themeIdx == kThemeIdxDarkBlack ? kThemeDarkBlack : kThemeDarkDracula;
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

static int LightThemeIndexFromPrefs() {
    if (gGlobalPrefs &&
        (str::EqI(gGlobalPrefs->lastLightTheme, kThemeLightWhite) ||
         str::EqI(gGlobalPrefs->lastLightTheme, "Original") || str::EqI(gGlobalPrefs->lastLightTheme, "Light-White"))) {
        return kThemeIdxLightWhite;
    }
    return kThemeIdxLightWarm;
}

static void UpdateLastLightThemePref(int themeIdx) {
    if (!gGlobalPrefs || (themeIdx != kThemeIdxLightWarm && themeIdx != kThemeIdxLightWhite)) {
        return;
    }
    const char* name = themeIdx == kThemeIdxLightWhite ? kThemeLightWhite : kThemeLightWarm;
    if (!str::EqI(gGlobalPrefs->lastLightTheme, name)) {
        str::ReplaceWithCopy(&gGlobalPrefs->lastLightTheme, name);
    }
}

static int GetPreferredLightThemeIndex() {
    return LightThemeIndexFromPrefs();
}

static Theme* GetPreferredDarkTheme() {
    if (gThemes && gThemeCount > kThemeIdxDarkBlack) {
        return gThemes->At(GetPreferredDarkThemeIndex());
    }
    return gThemeDark;
}

static int GetResolvedThemeIndex() {
    if (IsSystemTheme()) {
        return DarkMode::isDarkModeReg() ? GetPreferredDarkThemeIndex() : kThemeIdxLightWarm;
    }
    return gCurrThemeIndex;
}

static Theme* GetResolvedTheme() {
    if (IsSystemTheme()) {
        if (gThemeLight && gThemeDark) {
            return DarkMode::isDarkModeReg() ? GetPreferredDarkTheme() : gThemeLight;
        }
    }
    return gCurrentTheme;
}

bool ThemeUsesDarkChrome() {
    Theme* theme = GetResolvedTheme();
    return theme && (theme == gThemeDark || theme == gThemeBlack);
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
    gThemeDark = gThemes->At(kThemeIdxDarkDracula);
    gThemeBlack = gThemes->At(kThemeIdxDarkBlack);

    CustomCommand* cmd;
    for (int i = 0; i < gThemeCount; i++) {
        Theme* theme = gThemes->At(i);
        const char* themeName = theme->name;
        auto args = NewStringArg(kCmdArgTheme, themeName);
        cmd = CreateCustomCommand(themeName, CmdSetTheme, args);
        cmd->name = str::Dup(SetThemeMenuLabel(i));
        if (i == 0) {
            gFirstSetThemeCmdId = cmd->id;
        } else if (i == gThemeCount - 1) {
            gLastSetThemeCmdId = cmd->id;
        }
    }
    gCurrSetThemeCmdId = gFirstSetThemeCmdId + gCurrThemeIndex;
    gLastSystemDark = DarkMode::isDarkModeReg();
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

void UpdateThemeCommandLabels() {
    if (gFirstSetThemeCmdId <= 0 || gLastSetThemeCmdId < gFirstSetThemeCmdId) {
        return;
    }
    for (int cmdId = gFirstSetThemeCmdId; cmdId <= gLastSetThemeCmdId; cmdId++) {
        CustomCommand* cmd = FindCustomCommand(cmdId);
        if (!cmd) {
            continue;
        }
        int themeIdx = cmdId - gFirstSetThemeCmdId;
        str::Free(cmd->name);
        cmd->name = str::Dup(SetThemeMenuLabel(themeIdx));
    }
}

// bumped whenever the resolved theme changes; see ThemeEpoch() in Theme.h
static int gThemeEpoch = 0;

int ThemeEpoch() {
    return gThemeEpoch;
}

MenuThemeColors ThemeMenuColors() {
    if (ThemeUsesBlackChrome()) {
        return {RGB(23, 23, 23),    RGB(51, 51, 51),    RGB(242, 242, 242), RGB(184, 184, 184),
                RGB(111, 111, 111), RGB(36, 36, 36),    RGB(44, 44, 44),    RGB(52, 52, 52),
                RGB(48, 48, 48),    RGB(200, 200, 200), RGB(224, 224, 224)};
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
    int prevResolvedThemeIdx = GetResolvedThemeIndex();
    bool selectingSystem = (themeIdx == kThemeIdxSystem);
    bool systemDark = selectingSystem ? DarkMode::isDarkModeReg() : false;
    gCurrThemeIndex = themeIdx;
    gCurrSetThemeCmdId = gFirstSetThemeCmdId + themeIdx;
    gCurrentTheme = gThemes->At(gCurrThemeIndex);
    InitAppMessageBoxTheme();
    UpdateLastDarkThemePref(themeIdx);
    UpdateLastLightThemePref(themeIdx);
    gLastSystemDark = systemDark;
    int resolvedThemeIdx = GetResolvedThemeIndex();
    bool themeChanged = (prevResolvedThemeIdx != resolvedThemeIdx) || (prevThemeIdx != themeIdx);
    static int appliedWarmIntensity = -1;
    int warmIntensity = limitValue(gGlobalPrefs->lightWarmIntensity, 0, 100);
    themeChanged |= resolvedThemeIdx == kThemeIdxLightWarm && warmIntensity != appliedWarmIntensity;
    appliedWarmIntensity = warmIntensity;
    if (themeChanged) {
        gThemeEpoch++;
    }
    InstallWarmImeTheme();
    EnumThreadWindows(GetCurrentThreadId(), RefreshTooltipTheme, 0);
    str::ReplaceWithCopy(&gGlobalPrefs->theme, gCurrentTheme->name);
    if (UseDarkModeLib()) {
        if (IsSystemTheme()) {
            DarkMode::setDarkModeConfig();
        } else {
            const UINT mode = static_cast<UINT>(ThemeUsesDarkChrome() ? DarkMode::DarkModeType::dark
                                                                      : DarkMode::DarkModeType::classic);
            DarkMode::setDarkModeConfigEx(mode);
        }
        DarkMode::setDefaultColors(false);

        DarkMode::setBackgroundColor(ThemeWindowBackgroundColor());
        COLORREF chromeBg = ThemeChromeBackgroundColor();
        DarkMode::setCtrlBackgroundColor(chromeBg);
        COLORREF ctrlBg = chromeBg;
        COLORREF hotBg = AccentColor(ctrlBg, 20);
        COLORREF edgeCol = ThemeUsesDarkChrome() ? AccentColor(ThemeWindowLinkColor(), -20) : AccentColor(ctrlBg, 40);
        DarkMode::setHotBackgroundColor(hotBg);
        DarkMode::setTextColor(ThemeWindowTextColor());
        DarkMode::setDisabledTextColor(ThemeWindowTextDisabledColor());
        DarkMode::setDlgBackgroundColor(ctrlBg);
        DarkMode::setLinkTextColor(ThemeWindowLinkColor());
        DarkMode::setEdgeColor(edgeCol);
        // Keep dialog / popup DWM borders from falling back to a bright system edge.
        DarkMode::setBorderColorConfig((ThemeUsesDarkChrome() || ThemeUsesEyeCareChrome())
                                           ? ThemeChromeBackgroundColor()
                                           : (COLORREF)DWMWA_COLOR_DEFAULT);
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
    if (IsSystemTheme()) {
        newIdx = ThemeUsesDarkChrome() ? GetPreferredLightThemeIndex() : GetPreferredDarkThemeIndex();
    } else if (ThemeUsesDarkChrome()) {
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
    if (str::EqI(name, kThemeLightWarm) || str::EqI(name, "Light")) {
        return kThemeIdxLightWarm;
    }
    if (str::EqI(name, kThemeLightWhite) || str::EqI(name, "Original")) {
        return kThemeIdxLightWhite;
    }
    if (str::EqI(name, "System")) {
        return kThemeIdxSystem;
    }
    if (str::EqI(name, "Dark") || str::EqI(name, "dark-dracula") || str::EqI(name, kThemeDarkDracula)) {
        return kThemeIdxDarkDracula;
    }
    if (str::EqI(name, "Black") || str::EqI(name, "dark-black") || str::EqI(name, kThemeDarkBlack)) {
        return kThemeIdxDarkBlack;
    }
    if (str::FindI(name, "system")) {
        return kThemeIdxSystem;
    }
    if (str::FindI(name, "light-white") || str::FindI(name, "white")) {
        return kThemeIdxLightWhite;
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
    if (gCurrThemeIndex == kThemeIdxDarkDracula || gCurrThemeIndex == kThemeIdxDarkBlack) {
        UpdateLastDarkThemePref(gCurrThemeIndex);
    }
    if (gCurrThemeIndex == kThemeIdxLightWarm || gCurrThemeIndex == kThemeIdxLightWhite) {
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
        bg = ThemeMainWindowBackgroundColor();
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
        return ThemePageRenderColors(bg, true);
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
                invertColors = ThemeUsesDarkChrome();
                break;
        }
    } else {
        invertColors = gGlobalPrefs->fixedPageUI.invertColors || ThemeUsesDarkChrome();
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
            text = kColEyeCareText;
            bg = ThemeWarmPageBackgroundColor();
        }
        return text;
    }

    // if user did change those colors in advanced settings, respect them
    bool userDidChange = text != kColBlack || bg != kColWhite;
    if (userDidChange) {
        // Accept an explicitly configured light-on-dark palette as written.
        if (GetLightness(text) < GetLightness(bg)) {
            std::swap(text, bg);
        }
        return text;
    }

    // default colors
    if (!ThemeUsesDarkChrome()) {
        text = kColEyeCareText;
        bg = ThemeWarmPageBackgroundColor();
        return text;
    }

    // Default dark document colors follow the theme exactly. In particular,
    // Dracula pages must use #282A36 instead of a lightened variant; otherwise
    // scanned-page backgrounds form a visibly different rectangle inside the
    // reading area. Explicit FixedPageUI colors still take precedence above.
    text = ThemeReadingTextColor();
    bg = ThemeMainWindowBackgroundColor();
    return text;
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
    if (!ThemeUsesDarkChrome()) {
        // Special behavior for light theme.
        ParsedColor* bgParsed = GetPrefsColor(gGlobalPrefs->mainWindowBackground);
        if (!IsDefaultMainWinColor(bgParsed)) {
            bgColor = bgParsed->col;
        }
    }
    return bgColor;
}

COLORREF ThemeWindowBackgroundColor() {
    Theme* theme = GetResolvedTheme();
    if (theme == gThemeLight) {
        return WarmColor(kColEyeCareWindowBg, RGB(235, 230, 201), RGB(221, 209, 154));
    }
    auto col = GetThemeCol(theme->backgroundColor, kRedColor);
    return col;
}

COLORREF ThemeWindowTextColor() {
    Theme* theme = GetResolvedTheme();
    auto col = GetThemeCol(theme->textColor, kRedColor);
    return col;
}

COLORREF ThemeReadingTextColor() {
    if (!ThemeUsesDarkChrome()) {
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
    Theme* theme = GetResolvedTheme();
    if (theme == gThemeLight && IsDefaultMainWinColor(GetPrefsColor(gGlobalPrefs->mainWindowBackground))) {
        return WarmColor(kColEyeCareControlBg, RGB(245, 239, 212), RGB(239, 227, 172));
    }
    auto col = GetThemeCol(theme->controlBackgroundColor, kRedColor);
    return col;
}

COLORREF ThemeFindEditBackgroundColor() {
    int contrast = ThemeUsesDarkChrome() ? 18 : 4;
    return AccentColor(ThemeWindowControlBackgroundColor(), contrast);
}

COLORREF ThemeAnnotationContentsEditBackgroundColor() {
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
