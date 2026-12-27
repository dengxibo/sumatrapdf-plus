/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#pragma once

// Shared chrome for long-lived / themed dialogs: fonts, brushes, CTLCOLOR,
// DarkModeLib apply, and live RefreshAll when the toolbar moon toggles theme.

struct AppDialogFonts {
    HFONT body = nullptr;
    HFONT semibold = nullptr;

    void CreateForHwnd(HWND hwnd);
    // `dpi` is the window DPI to build fonts for. Prefer this over CreateForHwnd
    // during WM_DPICHANGED: GetDpiForWindow can still report the previous monitor.
    void CreateForDpi(int dpi);
    void Destroy();
};

struct AppDialogBrushes {
    HBRUSH background = nullptr;
    HBRUSH control = nullptr;

    void Create();
    void Destroy();
    void Recreate();
};

using AppDialogThemeRefreshFn = void (*)(HWND hwnd, void* ctx);

void RegisterAppDialogForTheme(HWND hwnd, AppDialogThemeRefreshFn fn, void* ctx);
void UnregisterAppDialogForTheme(HWND hwnd);
void RefreshAllAppDialogsTheme();

// DarkModeLib child theming + caption colors (safe when DarkModeLib is off).
void AppDialogApplyChrome(HWND hwnd);
// Shared annotation-sidebar panel layer and application font for native dialogs.
COLORREF AppDialogPanelBackgroundColor();
void AppDialogUseStandardControls(HWND hwnd, bool registerForTheme = true);
// Rebuild the dialog fonts for `dpi` and send them to the children. Call this
// from WM_DPICHANGED: the fonts created at open stay at the previous monitor.
void AppDialogRefreshFontsForDpi(HWND hwnd, int dpi);

// Warm chrome replaces paper-white Win11 push buttons and drop-down lists.
// Safe on other themes: it removes the custom paint when eye-care chrome is off.
void AppDialogSyncWarmPushButtons(HWND hwnd);
void AppDialogUseRoundedButtons(HWND hwnd);
void AppDialogStyleEdit(HWND hwnd, bool verticallyCenter = true);
COLORREF AppDialogEditBackgroundColor();
void AppDialogPaintEditFrame(HWND hwnd, HDC dc, const RECT& rc, COLORREF page, bool enabled, bool focused);
// Keep a CBS_DROPDOWN edit inside the rounded face so it does not cover the left stroke.
void AppDialogInsetComboEdit(HWND combo);
// Vertically center single-line labels on the edit, combo, slider, or button beside them.
void AppDialogAlignFieldLabels(HWND dialog);
void AppDialogComboClosedFaceRect(HWND combo, RECT* rect);

// Theme only the vertical scrollbar (Ask AI / InlineTranslate pattern). Keeps a
// blank or custom list face for Warm cream CTLCOLOR while adapting White /
// Warm / Dracula / Dark bars via Explorer::ScrollBar / DarkMode_Explorer::ScrollBar.

// For WM_CTLCOLOR*: sets text/bk colors and returns the brush to use, or null.
HBRUSH AppDialogCtlColorBrush(UINT msg, WPARAM wp, LPARAM lp, HBRUSH bgBrush, HBRUSH ctrlBrush = nullptr,
                              HWND editHwnd = nullptr);
bool AppDialogHandleEraseBkgnd(WPARAM wp, HWND hwnd, HBRUSH bgBrush);

void AppDialogApplyFontToChildren(HWND hwnd, HFONT font);

void InitAppMessageBoxTheme();

// Keep native button IDs, defaults, modality and TaskDialog callbacks intact.
int AppMessageBoxW(HWND owner, const WCHAR* text, const WCHAR* caption, UINT flags);
struct _TASKDIALOGCONFIG;
// Warning prompts with 1-3 explicit buttons, optional Close and hyperlink notifications.
HRESULT AppWarningDialog(const _TASKDIALOGCONFIG* config, int* button);
HRESULT AppTaskDialogIndirect(const _TASKDIALOGCONFIG* config, int* button, int* radio, BOOL* verification);

// A dark system file dialog with an owner shows its list, edits and buttons
// white for ~100 ms before they turn dark. While alive, top-level dialogs
// created on this thread paint all their children as soon as they are shown.
struct ScopedFileDialogFlashGuard {
    HHOOK hook = nullptr;
    ScopedFileDialogFlashGuard();
    ~ScopedFileDialogFlashGuard();
};
struct tagOFNW;
BOOL AppGetOpenFileNameW(tagOFNW* ofn);
BOOL AppGetSaveFileNameW(tagOFNW* ofn);

// Shared action-button metrics: font-aware height and text-dependent width.
Size AppDialogButtonSize(HWND button, int dpi);
void AppDialogLayoutRightButtons(HWND hwnd, const int* ids, int count, int offsetY = 0);

// System message-box icon (32px at 96 DPI). `stockIcon` is IDI_WARNING,
// IDI_INFORMATION, IDI_ERROR, or IDI_QUESTION. The icon is shared; do not destroy it.
int AppDialogMessageIconPx(int dpi);
int AppDialogMessageIconGap(int dpi);
void AppDialogPlaceMessageIcon(HWND hwnd, const WCHAR* stockIcon, int x, int y, int px);
// One-shot: keep the text column's width, and make room for the icon in the leading margin.
void AppDialogInsertMessageIcon(HWND hwnd, const WCHAR* stockIcon);

void AppDialogRefreshPalette(HWND hwnd);
