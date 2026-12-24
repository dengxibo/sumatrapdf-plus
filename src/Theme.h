/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
License: GPLv3 */

void SetTheme(const char* name);
void SetCurrentThemeFromSettings();
void SelectNextTheme();
void ToggleLightDarkTheme();
void CreateThemeCommands();
int GetThemeCount();
const char* GetThemeName(int index);
bool IsDarkThemeIndex(int index);

COLORREF ThemeDocumentColors(COLORREF&);
COLORREF ThemePageRenderColors(COLORREF&, bool respectPdfDocColorMode = true);
// Custom page color used to leave saturated pixels unchanged. It now scales the
// whole page with that paper, the same way a custom theme tint does.
bool ThemeCustomPaperKeepsArtwork();
// True when saturated pixels stay as published. Custom paper and Original mode do not.
bool ThemeRecolorKeepsChromatic();
enum class SidebarSeparatorState {
    Normal,
    Hover,
    Active
};
void ThemeSidebarColors(COLORREF& bg, COLORREF& text);
COLORREF ThemeSidebarBackgroundColor();
// explicit separator line for the draggable sidebar splitter; derived from the
// sidebar background so it stays visible even when the canvas background
// equals the sidebar background (e.g. Dark-Black theme)
COLORREF ThemeSidebarSeparatorColor(SidebarSeparatorState state);
COLORREF ThemeMainWindowBackgroundColor();
COLORREF ThemeControlBackgroundColor();
COLORREF ThemeChromeBackgroundColor();
// Outer window edge. Light-White uses a gray stroke so the frame stays visible on a white desktop.
COLORREF ThemeFrameBorderColor();
// Independent floating surfaces; dark menus must not reuse WindowBackground.
struct MenuThemeColors {
    COLORREF surface, border, text, secondaryText, disabledText;
    COLORREF hover, selected, pressed, separator, arrow, check;
};
MenuThemeColors ThemeMenuColors();
COLORREF ThemeThumbnailBackgroundColor();
COLORREF ThemeThumbnailBorderColor();
COLORREF ThemeWindowBackgroundColor();
COLORREF ThemeWarmPageBackgroundColor();
COLORREF ThemeWindowTextColor();
COLORREF ThemeReadingTextColor();
COLORREF ThemeWindowTextDisabledColor();
COLORREF ThemeReadingTextDisabledColor();
COLORREF ThemeWindowControlBackgroundColor();
// slightly recessed background for find/search edit fields
COLORREF ThemeFindEditBackgroundColor();
// recessed background for annotation note edit fields
COLORREF ThemeAnnotationContentsEditBackgroundColor();
// Annotation inspector. Derived from the sidebar tokens so each theme keeps
// its own paper, warm, or dark step without the sidebar hard-coding colors.
COLORREF ThemeInspectorSecondaryTextColor();
COLORREF ThemeInspectorHoverBackgroundColor();
COLORREF ThemeInspectorSelectedBackgroundColor();
COLORREF ThemeInspectorSelectedTextColor();
COLORREF ThemeInspectorSeparatorColor();
COLORREF ThemeWindowLinkColor();
// Selection strokes. Light themes use a muted slate so the box stays quiet.
COLORREF ThemeSelectionFrameColor();
COLORREF ThemeNotificationsBackgroundColor();
COLORREF ThemeNotificationsTextColor();
COLORREF ThemeNotificationsHighlightColor();
COLORREF ThemeNotificationsHighlightTextColor();
COLORREF ThemeNotificationsProgressColor();
bool ThemeColorizeControls();
bool ThemeUsesDarkChrome();
// Explicit light page color, such as #A2ACB1. Default white still follows the theme.
bool ThemeUsesCustomLightPaper();
// True when the rendered page is dark paper with light text.
bool ThemePageUsesDarkPaper();
// Canvas around the pages. A chosen margin color applies on dark themes too.
COLORREF ThemeCanvasBackgroundColor();
COLORREF ThemePageLinkColor();
// monotonically increasing counter, bumped on every resolved theme change;
// lets transient UI (e.g. the AI TOC dialog) detect stale themed assets.
int ThemeEpoch();
bool ThemeUsesBlackChrome();
bool ThemeUsesOriginalPageColors();
bool ThemeUsesEyeCareChrome();
bool IsCurrentThemeDefault();
void UpdateWindowCaptionTheme(HWND hwnd);
COLORREF AccentColor(COLORREF col, int light, int dark = 0);

void ThemeTooltip(HWND hwnd);
void FreeThemes();
bool UseDarkModeLib();

extern int gFirstSetThemeCmdId;
extern int gLastSetThemeCmdId;
extern int gCurrSetThemeCmdId;

extern bool gWarmColorPreview;
