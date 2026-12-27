/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

struct MainWindow;
enum class TbIcon;

void CreateToolbar(MainWindow*);
void ReCreateToolbar(MainWindow* win);
// Update monitor metrics without destroying the page/search controls.
void RefreshToolbarForDpi(MainWindow* win);
void ToolbarUpdateStateForWindow(MainWindow*, bool setButtonsVisibility, bool pageChangeOnly = false);
void UpdateToolbarButtonsToolTipsForWindow(MainWindow*);
void UpdateToolbarFindText(MainWindow*);
// Reserve the search field first; move lower-priority tools into the overflow menu.
int LayoutToolbarOverflow(MainWindow*, int buttonsRightLimit, int compactRightLimit);
bool TestToolbarOverflowMenu(MainWindow*);
void UpdateToolbarPageText(MainWindow*, int pageCount, bool updateOnly = false);
void UpdateToolbarCurrentPageText(MainWindow* win, int pageNo);
// Page box accepts letters only while it is showing a PDF page label.
void SyncToolbarPageEditStyle(MainWindow* win);
void UpdateFindbox(MainWindow*);
void SetToolbarButtonEnableState(MainWindow*, int cmdId, bool isEnabled);
void SetToolbarButtonCheckedState(MainWindow*, int cmdId, bool isChecked);
enum class FullscreenToolbarMode {
    Always,
    AutoHide,
    Never
};

// Frame timer while the fullscreen toolbar overlay is visible.
constexpr UINT_PTR kFullscreenToolbarTimerId = 0x105;

FullscreenToolbarMode GetFullscreenToolbarMode();
void FullscreenToolbarOnMouse(HWND hwnd);
void FullscreenToolbarOnTimer(MainWindow* win);
void ApplyFullscreenToolbarMode(MainWindow* win);
void FullscreenToolbarHideOverlay(MainWindow* win);
void SyncFullscreenToolbarOverlay(MainWindow* win);
// Screen Y below the fullscreen menu bar and toolbar overlay, or 0.
int FullscreenToolbarClipBottom(HWND hwndFrame);
bool ShouldShowToolbar(MainWindow*);
void ShowOrHideToolbar(MainWindow*);
void UpdateAnnotToolToolbarButtons(MainWindow* win);
void UpdateToolbarState(MainWindow*);
void UpdateToolbarViewState(MainWindow*);
void UpdateToolbarAfterThemeChange(MainWindow*);
HIMAGELIST BuildStdToolbarImageList(int dx);
void DrawSvgIcon(HDC hdc, const Rect& dest, TbIcon icon, COLORREF fgCol, COLORREF bgCol);
// Rasterize one SVG (currentColor becomes color) and blend it. alpha is 0..255.
void DrawSvgIconData(HDC hdc, const Rect& dest, const char* svg, COLORREF color, BYTE alpha);
HBITMAP CreateSvgIconAlphaBitmap(int size, TbIcon icon, COLORREF color);
Rect GetToolbarButtonScreenRect(MainWindow*, int cmdId);
void UpdateDoubleClickWordLookupToolbarButton(MainWindow*);
void UpdateAutoOcrToolbarButton(MainWindow*);
void UpdateDisplayFilterToolbarTip(MainWindow*);
void UpdateFullscreenToolbarButton(MainWindow*);
void UpdatePdfDocumentColorModeToolbarButton(MainWindow*);
bool NeedsDocumentColorModeUI(MainWindow* win);
bool NeedsPdfDocumentColorModeUI(MainWindow* win);

// Custom-draw a flat toolbar button (suppresses default white checked chrome).
// bgCol is the toolbar background; returns flags for NM_CUSTOMDRAW ITEMPREPAINT.
LRESULT PrepaintFlatToolbarItem(NMTBCUSTOMDRAW* custDraw, COLORREF bgCol);

void CreateMenuBarRebar(MainWindow*);
bool TestMenuBarFontInvalidation();
void DestroyMenuBarRebar(MainWindow*);
void ShowMenuBarRebar(MainWindow*);
void RebuildMenuBarButtons(MainWindow*);
bool IsShowingMenuBarRebar(MainWindow*);
bool HandleMenuBarCommand(MainWindow*, int cmdId);
bool ActivateMenuBarByAccel(MainWindow*, WCHAR accel);
void UpdateCustomMenuBarMenuSelect(MainWindow*, WPARAM, LPARAM);
