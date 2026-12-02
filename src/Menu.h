/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

struct BuildMenuCtx;
struct MenuOwnerDrawInfo;

struct MenuDef {
    const char* title = nullptr;
    UINT_PTR idOrSubmenu = 0;
};

constexpr const char* kMenuSeparator = "-----";

void FreeAllMenuDrawInfos();
void FreeMenuOwnerDrawInfo(MenuOwnerDrawInfo*);
void MarkMenuOwnerDraw(HMENU, bool isMenuBar = false, bool recurseSubmenus = true);
// Icon drawn in the check gutter. Not stored as hbmpItem, because that makes
// Windows size the row to the bitmap and clip the label.
bool SetMenuOwnerDrawIcon(HMENU menu, int pos, HBITMAP bmp);
// Kept as a no-op. Warm menus stay system-drawn; InstallWarmMenuColorHook tints them.
void ApplyEyeCarePopupMenuTheme();
void InstallWarmMenuColorHook();
void InstallDarkMenuBarTheme(HWND hwnd);
bool ShouldOwnerDrawMenus();
void FreeMenuOwnerDrawInfoData(HMENU, bool recurseSubmenus = true);
void MenuCustomDrawMesureItem(HWND, MEASUREITEMSTRUCT*);
void MenuCustomDrawItem(HWND, DRAWITEMSTRUCT*);
HFONT GetMenuFont();

HMENU BuildMenuFromDef(MenuDef* menuDefs, HMENU menu, BuildMenuCtx* ctx);
void RemoveBadMenuSeparators(HMENU menu);
HMENU BuildMenu(MainWindow* win);
HMENU BuildMenubarPopupMenu(MainWindow* win);
void OnWindowContextMenu(MainWindow* win, int x, int y);
void OnAboutContextMenu(MainWindow* win, int x, int y);
int CmdIdFromVirtualZoom(float virtualZoom);
void UpdateAppMenu(MainWindow* win, HMENU m);
void MenuRefreshStateForWindow(MainWindow* win);
void ToggleMenuBar(MainWindow* win, bool showTemporarily);
float ZoomMenuItemToZoom(int menuItemId);
std::pair<bool, bool> GetCommandIdState(BuildMenuCtx* ctx, UINT_PTR cmdId);
BuildMenuCtx* NewBuildMenuCtx(WindowTab* tab, Point pt);
void DeleteBuildMenuCtx(BuildMenuCtx*);

// Install/uninstall during WM_ENTERMENULOOP / WM_EXITMENULOOP.
void MenuWheelScrollHookInstall();
void MenuWheelScrollHookUninstall();
bool MenuWheelScrollIsActive();
bool MenuWheelScrollHandleWheel(WPARAM wp);
