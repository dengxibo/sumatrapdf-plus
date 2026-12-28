/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

extern "C" {
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
}

#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"
#include "utils/FileUtil.h"
#include "utils/TgaReader.h"
#include "utils/Timer.h"
#include "utils/Dpi.h"

#include "wingui/UIModels.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"
#include "wingui/ComboBoxCustom.h"
#include "wingui/ImeCustom.h"
#include "wingui/TreeViewCustom.h"
#include "wingui/LabelWithCloseWnd.h"

#include "Settings.h"
#include "AppSettings.h"
#include "AppDialogTheme.h"
#include "DocProperties.h"
#include "DocController.h"
#include "ChmModel.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "FzImgReader.h"
#include "GlobalPrefs.h"
#include "Flags.h"
#include "Theme.h"
#include "PdfDarkMode.h"
#include "ProgressUpdateUI.h"
#include "TextSelection.h"
#include "Selection.h"
#include "TextSearch.h"
#include "Annotation.h"
#include "EditAnnotations.h"
#include "EbookAnnotations.h"
#include "EbookTypography.h"
#include "InlineTranslate.h"
#include "ReadAloudBar.h"
#include "ReadAloudHighlight.h"
#include "ImageSaveCropResize.h"
#include "MainWindow.h"
#include "SumatraPDF.h"
#include "SumatraDialogs.h"
#include "resource.h"
#include "Toolbar.h"
#include "FindBar.h"
#include "SearchAndDDE.h"
#include "Translations.h"
#include "Commands.h"
#include "ExtractPdfToc.h"
#include "OcrOnnx.h"
#include "OcrService.h"
#include "PrintedTocModel.h"
#include "TocCalib.h"
#include "TocStructureScan.h"
#include "TableOfContents.h"
#include "SidebarThumbs.h"
#include "WindowTab.h"
#include "DisplayModel.h"
#include "DisplayMode.h"
#include "CommandAvailability.h"
#include "Canvas.h"
#include "EbookFontConfig.h"
#include "FileHistory.h"
#include "WindowCompare.h"

#include "utils/Log.h"

#include <psapi.h>
#include <oleacc.h>
#include <msctf.h>

static bool TestDialogListScrollbars() {
    HWND owner = CreateWindowExW(0, L"STATIC", L"Dropdown regression", WS_OVERLAPPEDWINDOW, 0, 0, 500, 400, nullptr,
                                 nullptr, GetModuleHandleW(nullptr), nullptr);
    ShowWindow(owner, SW_SHOWNOACTIVATE);
    bool ok = owner != nullptr;
    const DWORD types[] = {CBS_DROPDOWNLIST, CBS_DROPDOWN};
    for (DWORD type : types) {
        HWND combo = CreateWindowExW(0, RegisterCustomComboBox(), L"", WS_CHILD | WS_VISIBLE | type, 20, 20, 280, 200,
                                     owner, nullptr, GetModuleHandleW(nullptr), nullptr);
        for (int i = 0; i < 80; i++) SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)L"Choice item");
        SendMessageW(combo, CB_SETCURSEL, 0, 0);
        InstallCustomComboDropdown(combo);
        SetFocus(owner);
        COMBOBOXINFO button{sizeof(button)};
        GetAppComboBoxInfo(combo, &button);
        SendMessageW(combo, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(button.rcButton.left + 1, button.rcButton.top + 1));
        SendMessageW(combo, WM_LBUTTONUP, 0, MAKELPARAM(button.rcButton.left + 1, button.rcButton.top + 1));
        HWND popup = GetCustomComboPopup(combo);
        HWND focus = GetFocus();
        bool arrowFocus = popup && (focus == popup || focus == combo || IsChild(combo, focus));
        COMBOBOXINFO info{sizeof(info)};
        GetAppComboBoxInfo(combo, &info);
        WCHAR cls[64]{};
        GetClassNameW(popup, cls, dimof(cls));
        bool own = popup && str::Eq(cls, L"SumatraList") && (info.hwndList == GetCustomComboPopup(combo)) &&
                   !(GetWindowLongPtrW(popup, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL));
        SendMessageW(popup, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), 0);
        bool wheel = SendMessageW(popup, LB_GETTOPINDEX, 0, 0) > 0;
        SendMessageW(popup, WM_VSCROLL, SB_TOP, 0);
        int row = (int)SendMessageW(popup, LB_GETITEMHEIGHT, 0, 0);
        SendMessageW(popup, WM_LBUTTONDOWN, 0, MAKELPARAM(10, row * 2 + 1));
        SendMessageW(popup, WM_LBUTTONUP, 0, MAKELPARAM(10, row * 2 + 1));
        bool commit = SendMessageW(combo, CB_GETCURSEL, 0, 0) == 2 && !GetCustomComboPopup(combo);
        SendMessageW(combo, CB_SHOWDROPDOWN, TRUE, 0);
        popup = GetCustomComboPopup(combo);
        SendMessageW(popup, WM_KEYDOWN, VK_DOWN, 0);
        SendMessageW(popup, WM_KEYDOWN, VK_ESCAPE, 0);
        bool cancel = SendMessageW(combo, CB_GETCURSEL, 0, 0) == 2 && !GetCustomComboPopup(combo);
        bool editKey = true;
        if (type == CBS_DROPDOWN) {
            SendMessageW(info.hwndItem, WM_KEYDOWN, VK_F4, 0);
            SendMessageW(info.hwndItem, WM_KEYUP, VK_F4, 0);
            editKey = GetCustomComboPopup(combo) && GetCustomComboPopup(combo) == info.hwndList;
            SendMessageW(combo, CB_SHOWDROPDOWN, FALSE, 0);
        }
        SendMessageW(combo, CB_SHOWDROPDOWN, TRUE, 0);
        popup = GetCustomComboPopup(combo);
        SendMessageW(combo, WM_SETREDRAW, FALSE, 0);
        for (int i = 0; i < 50; i++) SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)L"Filtered choice");
        SendMessageW(combo, WM_SETREDRAW, TRUE, 0);
        bool refresh = SendMessageW(popup, LB_GETCOUNT, 0, 0) == 130;
        bool passed = arrowFocus && editKey && own && wheel && commit && cancel && refresh;
        printf("Custom dropdown %lu: own=%d wheel=%d commit=%d cancel=%d refresh=%d %s\n", type, own, wheel, commit,
               cancel, refresh, passed ? "PASS" : "FAIL");
        fflush(stdout);
        ok = passed && ok;
        DestroyWindow(combo);
    }
    DestroyWindow(owner);
    return ok;
}
static LRESULT CALLBACK CustomScrollbarControlTestHost(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR,
                                                       DWORD_PTR data) {
    if (msg == WM_VSCROLL && lp) {
        SCROLLINFO info{sizeof(info), SIF_ALL};
        GetScrollInfo((HWND)lp, SB_CTL, &info);
        if (LOWORD(wp) == SB_THUMBTRACK || LOWORD(wp) == SB_THUMBPOSITION) {
            if (info.nTrackPos > 65535) *(bool*)data = true;
            info.fMask = SIF_POS;
            info.nPos = info.nTrackPos;
            SetScrollInfo((HWND)lp, SB_CTL, &info, TRUE);
        }
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static bool TestWarmWarnings() {
    trans::SetCurrentLangByCode("cn");
    if (!str::Eq(_TRA("Fit a Single Page"), "适合高度")) return false;
    SetTheme("Light-Warm");
    if (!ThemeUsesEyeCareChrome()) return false;
    TASKDIALOG_BUTTON buttons[] = {{IDRETRY, L"Retry"}, {100, L"Save As..."}, {IDCANCEL, L"Cancel"}};
    TASKDIALOGCONFIG cfg{};
    cfg.cbSize = sizeof(cfg);
    cfg.pszWindowTitle = L"Warning layout test";
    cfg.pszMainIcon = TD_WARNING_ICON;
    cfg.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
    cfg.pButtons = buttons;
    cfg.cButtons = dimof(buttons);
    cfg.nDefaultButton = IDRETRY;
    cfg.pszMainInstruction = L"Cannot save";
    cfg.pszContent = L"Close the file or save a copy.";
    static int action, ticks;
    static bool checked;
    static bool clicked;
    StrBuilder longText;
    for (int i = 0; i < 500; i++) longText.Append("Long error message.\r\n");
    TASKDIALOG_BUTTON yesNo[] = {{IDYES, L"Yes"}, {IDNO, L"No"}};
    for (int id : {100, IDCANCEL, IDCLOSE, IDNO}) {
        action = id;
        ticks = 0;
        checked = clicked = false;
        if (id == IDCANCEL) cfg.pszContent = ToWStrTemp(longText.Get());
        if (id == IDCLOSE) {
            cfg.pszMainInstruction = nullptr;
            cfg.pszContent = L"Visit <a href=\"https://example.org/\">website</a>";
            cfg.dwFlags |= TDF_ENABLE_HYPERLINKS;
            cfg.cButtons = 1;
            cfg.dwCommonButtons = TDCBF_CLOSE_BUTTON;
            cfg.pfCallback = [](HWND, UINT msg, WPARAM, LPARAM, LONG_PTR) -> HRESULT {
                if (msg == TDN_HYPERLINK_CLICKED) clicked = true;
                return S_OK;
            };
        }
        if (id == IDNO) {
            SetTheme("Light-Custom");
            cfg.pszContent = L"Replace searchable text?";
            cfg.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
            cfg.dwCommonButtons = 0;
            cfg.pButtons = yesNo;
            cfg.cButtons = dimof(yesNo);
            cfg.nDefaultButton = IDNO;
            cfg.pfCallback = nullptr;
        }
        UINT_PTR timer = SetTimer(nullptr, 0, 80, [](HWND, UINT, UINT_PTR, DWORD) {
            if (++ticks > 50) ExitProcess(10);
            HWND dlg = GetActiveWindow();
            if (!dlg || !str::Eq(HwndGetTextTemp(dlg), "Warning layout test")) return;
            HWND button = GetDlgItem(dlg, action);
            int expectedFocus = action == IDNO ? IDNO : IDRETRY;
            HWND icon = nullptr, heading = nullptr, body = nullptr;
            for (HWND child = GetWindow(dlg, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
                WCHAR cls[32]{};
                GetClassNameW(child, cls, dimof(cls));
                if (str::EqI(cls, L"Static")) {
                    if ((GetWindowLongPtrW(child, GWL_STYLE) & SS_TYPEMASK) == SS_ICON)
                        icon = child;
                    else if (str::Eq(HwndGetTextTemp(child), "Cannot save"))
                        heading = child;
                    else
                        body = child;
                } else if (str::EqI(cls, L"Edit") || str::EqI(cls, L"SysLink")) {
                    body = child;
                }
            }
            checked = button && GetFocus() == GetDlgItem(dlg, expectedFocus) &&
                      GetPropW(dlg, L"SumatraStandardDialogControls");
            if (button) {
                Rect r = ChildPosWithinParent(button);
                checked &= r.x >= 0 && r.Right() <= ClientRect(dlg).dx && r.Bottom() <= ClientRect(dlg).dy;
                if (body && icon) {
                    Rect text = ChildPosWithinParent(body), glyph = ChildPosWithinParent(icon);
                    int top = heading ? ChildPosWithinParent(heading).y : text.y;
                    HDC bodyDC = GetDC(body);
                    HGDIOBJ prev = SelectObject(bodyDC, GetWindowFont(body));
                    TEXTMETRICW tm{};
                    GetTextMetricsW(bodyDC, &tm);
                    SelectObject(bodyDC, prev);
                    ReleaseDC(body, bodyDC);
                    int bottom = text.y + std::min(text.dy, (int)tm.tmHeight * (heading ? 1 : 2));
                    checked &= abs(glyph.y + glyph.Bottom() - top - bottom) <= 1;
                    checked &= text.x - glyph.Right() == DpiScale(dlg, 14);
                    checked &= r.y - std::max(text.Bottom(), glyph.Bottom()) == DpiScale(dlg, 20);
                } else {
                    checked = false;
                }
            }
            HDC dc = GetDC(dlg);
            HDC memory = CreateCompatibleDC(dc);
            HBITMAP bitmap = CreateCompatibleBitmap(dc, 8, 8);
            HGDIOBJ old = SelectObject(memory, bitmap);
            SendMessageW(dlg, WM_ERASEBKGND, (WPARAM)memory, 0);
            logf("warning test action=%d focus=%d controls=%d layout=%d color=%x expected=%x\n", action,
                 GetDlgCtrlID(GetFocus()), !!GetPropW(dlg, L"SumatraStandardDialogControls"), checked,
                 GetPixel(memory, 4, 4), AppDialogPanelBackgroundColor());
            checked &= GetPixel(memory, 4, 4) == AppDialogPanelBackgroundColor();
            SelectObject(memory, old);
            DeleteObject(bitmap);
            DeleteDC(memory);
            ReleaseDC(dlg, dc);
            if (action == IDCANCEL) checked &= FindWindowExW(dlg, nullptr, L"Edit", nullptr) != nullptr;
            if (action == IDCLOSE) {
                NMLINK link{};
                link.hdr.hwndFrom = FindWindowExW(dlg, nullptr, L"SysLink", nullptr);
                link.hdr.code = NM_RETURN;
                checked &= link.hdr.hwndFrom != nullptr;
                SendMessageW(dlg, WM_NOTIFY, 0, (LPARAM)&link);
            }
            if (button && action != IDCANCEL)
                SendMessageW(button, BM_CLICK, 0, 0);
            else
                SendMessageW(dlg, WM_CLOSE, 0, 0);
        });
        if (!timer) return false;
        int pressed = 0;
        HRESULT hr = AppWarningDialog(&cfg, &pressed);
        KillTimer(nullptr, timer);
        if (hr != S_OK || !checked || pressed != id || (id == IDCLOSE && !clicked)) ExitProcess(100 + id);
    }
    return true;
}

static bool TestCustomLists() {
    Wnd parent;
    CreateCustomArgs windowArgs;
    windowArgs.pos = {0, 0, 500, 400};
    parent.CreateCustom(windowArgs);
    bool ok = parent.hwnd != nullptr;
    {
        ListBox list;
        ListBox::CreateArgs args;
        args.parent = parent.hwnd;
        list.Create(args);
        list.SetBounds({0, 0, 300, 160});
        SendMessageW(list.hwnd, LB_SETITEMHEIGHT, 0, 20);
        auto check = [&](bool passed, const char* label) {
            printf("Custom list %s: %s\n", label, passed ? "PASS" : "FAIL");
            fflush(stdout);
            ok = passed && ok;
        };
        WCHAR cls[64]{};
        GetClassNameW(list.hwnd, cls, dimof(cls));
        check(str::Eq(cls, L"SumatraList") && !(GetWindowLongPtrW(list.hwnd, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL)),
              "uses its own class and never creates native scrollbars");
        ULONGLONG started = GetTickCount64();
        SendMessageW(list.hwnd, WM_SETREDRAW, FALSE, 0);
        for (int i = 0; i < 5000; i++) SendMessageW(list.hwnd, LB_ADDSTRING, 0, (LPARAM)L"Result item");
        SendMessageW(list.hwnd, WM_SETREDRAW, TRUE, 0);
        printf("Custom list 5000-item batch: %llu ms\n", GetTickCount64() - started);
        check(list.GetCount() == 5000, "streamed results");
        int selections = 0, doubles = 0;
        list.onSelectionChanged = MkFunc0(+[](int* count) { ++*count; }, &selections);
        list.onDoubleClick = MkFunc0(+[](int* count) { ++*count; }, &doubles);
        SendMessageW(list.hwnd, LB_SETCURSEL, 2, 0);
        check(list.GetCurrentSelection() == 2 && selections == 0, "programmatic selection is silent");
        SendMessageW(list.hwnd, WM_LBUTTONDOWN, 0, MAKELPARAM(10, 81));
        check(list.GetCurrentSelection() == 4 && selections == 1, "mouse selection notifies");
        SendMessageW(list.hwnd, WM_LBUTTONDBLCLK, 0, MAKELPARAM(10, 81));
        check(doubles == 1, "double click");
        SendMessageW(list.hwnd, WM_KEYDOWN, VK_END, 0);
        check(list.GetCurrentSelection() == 4999 && SendMessageW(list.hwnd, LB_GETTOPINDEX, 0, 0) > 4900,
              "keyboard navigation reveals selection");
        SendMessageW(list.hwnd, WM_VSCROLL, SB_TOP, 0);
        SendMessageW(list.hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), 0);
        check(SendMessageW(list.hwnd, LB_GETTOPINDEX, 0, 0) > 0, "wheel scrolling");
        SendMessageW(list.hwnd, WM_VSCROLL, SB_BOTTOM, 0);
        int bottom = (int)SendMessageW(list.hwnd, LB_GETTOPINDEX, 0, 0);
        check(bottom == 5000 - ClientRect(list.hwnd).dy / 20, "scroll range");
        SendMessageW(list.hwnd, LB_SETTOPINDEX, 70000, 0);
        check(SendMessageW(list.hwnd, LB_GETTOPINDEX, 0, 0) == bottom, "clamps scrolling");
        SendMessageW(list.hwnd, LB_SETITEMDATA, 10, 12345);
        check(SendMessageW(list.hwnd, LB_GETITEMDATA, 10, 0) == 12345, "row data");
        SendMessageW(list.hwnd, LB_DELETESTRING, 0, 0);
        check(list.GetCount() == 4999 && list.GetCurrentSelection() == 4998, "deletion adjusts selection");
        HDC dc = GetDC(list.hwnd);
        HDC memory = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, 300, 160);
        HGDIOBJ old = SelectObject(memory, bitmap);
        SendMessageW(list.hwnd, WM_PRINTCLIENT, (WPARAM)memory, PRF_CLIENT);
        check(GetPixel(memory, 290, 150) != RGB(255, 255, 255), "buffered paint uses the theme");
        char* savedTheme = str::Dup(gGlobalPrefs->theme);
        const char* themes[] = {"Light-Warm", "Light-White", "Dark-Dracula", "Dark-Black", "Light-Custom"};
        for (const char* theme : themes) {
            SetTheme(theme);
            SendMessageW(list.hwnd, WM_PRINTCLIENT, (WPARAM)memory, PRF_CLIENT);
            check(GetPixel(memory, 290, 150) == ThemeSidebarBackgroundColor(), theme);
        }
        SetTheme(savedTheme ? savedTheme : "Light-Warm");
        free(savedTheme);
        SelectObject(memory, old);
        DeleteObject(bitmap);
        DeleteDC(memory);
        ReleaseDC(list.hwnd, dc);
        IAccessible* accessible = nullptr;
        HRESULT accResult =
            AccessibleObjectFromWindow(list.hwnd, (DWORD)OBJID_CLIENT, IID_IAccessible, (void**)&accessible);
        LONG children = 0;
        if (accessible) accessible->get_accChildCount(&children);
        check(SUCCEEDED(accResult) && children == 4999, "accessibility exposes rows");
        if (accessible) {
            VARIANT child{};
            child.vt = VT_I4;
            child.lVal = 10;
            accessible->accSelect(SELFLAG_TAKESELECTION, child);
            check(list.GetCurrentSelection() == 9, "accessibility selection");
            accessible->Release();
        }
        SendMessageW(list.hwnd, LB_RESETCONTENT, 0, 0);
        check(list.GetCount() == 0 && list.GetCurrentSelection() == -1 &&
                  SendMessageW(list.hwnd, LB_GETTOPINDEX, 0, 0) == 0,
              "filter/reset clears state");
    }
    bool fullTrack = false;
    SetWindowSubclass(parent.hwnd, CustomScrollbarControlTestHost, 2, (DWORD_PTR)&fullTrack);
    HWND control = CreateWindowExW(0, RegisterCustomScrollbar(), L"", WS_CHILD | WS_VISIBLE | SBS_VERT, 310, 0, 16, 200,
                                   parent.hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    SCROLLINFO range{sizeof(range), SIF_RANGE | SIF_PAGE | SIF_POS};
    range.nMax = 200000;
    range.nPage = 100;
    range.nPos = 80000;
    SetScrollInfo(control, SB_CTL, &range, TRUE);
    SCROLLINFO read{sizeof(read), SIF_ALL};
    bool controlRange = GetScrollInfo(control, SB_CTL, &read) && read.nPos == 80000 && read.nMax == 200000;
    SetScrollPos(control, SB_CTL, 0, TRUE);
    SendMessageW(control, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(8, 2));
    SendMessageW(control, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(8, 170));
    SendMessageW(control, WM_LBUTTONUP, 0, MAKELPARAM(8, 170));
    printf("Custom standalone scrollbar: range=%d 32-bit-drag=%d %s\n", controlRange, fullTrack,
           controlRange && fullTrack ? "PASS" : "FAIL");
    ok = controlRange && fullTrack && ok;
    DestroyWindow(control);
    RemoveWindowSubclass(parent.hwnd, CustomScrollbarControlTestHost, 2);
    HWND input = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL, 0, 0, 300, 80,
                                 parent.hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(input, WM_SETFONT, (WPARAM)GetDefaultGuiFont(), 0);
    StrBuilder longText;
    for (int i = 0; i < 30; i++) longText.Append("Editable line\r\n");
    HwndSetText(input, longText.Get());
    UpdateTextScrollbar(input);
    SendMessageW(input, EM_SETSEL, 3, 8);
    SendMessageW(input, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), 0);
    DWORD selStart = 0, selEnd = 0;
    SendMessageW(input, EM_GETSEL, (WPARAM)&selStart, (LPARAM)&selEnd);
    bool inputScroll = TextScrollbarNeedsScrolling(input) && SendMessageW(input, EM_GETFIRSTVISIBLELINE, 0, 0) > 0 &&
                       selStart == 3 && selEnd == 8 && !(GetWindowLongPtrW(input, GWL_STYLE) & WS_VSCROLL);
    SetWindowPos(input, nullptr, 0, 0, 300, 1000, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    bool inputFits = !TextScrollbarNeedsScrolling(input);
    printf("Custom text scrollbar: scroll=%d selection-preserved=%d fits=%d %s\n", inputScroll,
           selStart == 3 && selEnd == 8, inputFits, inputScroll && inputFits ? "PASS" : "FAIL");
    ok = inputScroll && inputFits && ok;
    DestroyWindow(input);
    DestroyWindow(parent.hwnd);
    const int dialogs[] = {IDD_DIALOG_AI_MODEL_PICK, IDD_DIALOG_CHANGE_LANGUAGE, IDD_DIALOG_SETTINGS};
    for (int id : dialogs) {
        INT_PTR result = CreateAppDialogBox(
            id, nullptr,
            [](HWND dialog, UINT msg, WPARAM, LPARAM) -> INT_PTR {
                if (msg != WM_INITDIALOG) return FALSE;
                HWND list = GetDlgItem(dialog, IDC_AI_MODEL_LIST);
                if (!list) list = GetDlgItem(dialog, IDC_CHANGE_LANG_LANG_LIST);
                if (!list) list = GetDlgItem(dialog, IDC_SETTINGS_CATEGORY);
                WCHAR cls[64]{};
                GetClassNameW(list, cls, dimof(cls));
                bool passed = list && str::Eq(cls, L"SumatraList") &&
                              !(GetWindowLongPtrW(list, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL));
                const WCHAR* label = L"界面设置 Reading";
                SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)label);
                WCHAR text[64]{};
                int length = (int)SendMessageW(list, LB_GETTEXT, 0, (LPARAM)text);
                passed = passed && length == (int)wcslen(label) && wcscmp(text, label) == 0;
                EndDialog(dialog, passed ? IDOK : IDCANCEL);
                return TRUE;
            },
            0);
        printf("Custom list resource dialog %d: %s\n", id, result == IDOK ? "PASS" : "FAIL");
        ok = result == IDOK && ok;
    }
    fflush(stdout);
    return ok;
}

static bool TestCanvasScrollbarModeChanges(const Flags& flags) {
    if (flags.fileNames.IsEmpty()) return false;
    LoadArgs args(flags.fileNames[0], nullptr);
    args.syncLoad = true;
    args.showWin = true;
    args.noSavePrefs = true;
    MainWindow* win = LoadDocument(&args);
    if (!win || !win->AsFixed()) return false;
    SetWindowPos(win->hwndFrame, nullptr, 0, 0, 1000, 700, SWP_NOZORDER | SWP_NOACTIVATE);
    win->UpdateCanvasSize();
    DisplayModel* dm = win->AsFixed();
    dm->SetDisplayMode(DisplayMode::Continuous);
    dm->SetZoomVirtual(300, nullptr);
    bool ok = true;
    const char* modes[] = {"hidden", "windows", "hidden", "smart", "windows", "overlay", "windows"};
    for (const char* mode : modes) {
        str::ReplaceWithCopy(&gGlobalPrefs->scrollbars, mode);
        UpdateFixedPageScrollbarsVisibility();
        RECT rc{};
        GetClientRect(win->hwndFrame, &rc);
        SendMessageW(win->hwndFrame, WM_SIZE, SIZE_RESTORED, MAKELPARAM(rc.right, rc.bottom));
        bool expected = !str::Eq(mode, "hidden");
        bool h = win->overlayScrollH && IsOverlayScrollbarVisible(win->overlayScrollH) &&
                 IsWindowVisible(win->overlayScrollH->hwnd);
        bool v = win->overlayScrollV && IsOverlayScrollbarVisible(win->overlayScrollV) &&
                 IsWindowVisible(win->overlayScrollV->hwnd);
        Size canvas = dm->GetCanvasSize();
        Rect view = dm->GetViewPort();
        bool passed = h == expected && v == expected;
        printf("Canvas mode %s: view=%dx%d canvas=%dx%d horizontal=%d vertical=%d %s\n", mode, view.dx, view.dy,
               canvas.dx, canvas.dy, h, v, passed ? "PASS" : "FAIL");
        ok = passed && ok;
    }
    Size standardView = dm->GetViewPort().Size();
    str::ReplaceWithCopy(&gGlobalPrefs->scrollbars, "smart");
    UpdateFixedPageScrollbarsVisibility();
    Rect beforeIdle = dm->GetViewPort();
    SendMessageW(win->overlayScrollV->hwnd, WM_TIMER, OverlayScrollbar::kTimerAutoHide, 0);
    SendMessageW(win->overlayScrollH->hwnd, WM_TIMER, OverlayScrollbar::kTimerAutoHide, 0);
    bool idleStable = !IsOverlayScrollbarVisible(win->overlayScrollV) &&
                      !IsOverlayScrollbarVisible(win->overlayScrollH) &&
                      IsOverlayScrollbarActive(win->overlayScrollV) && dm->GetViewPort() == beforeIdle &&
                      beforeIdle.Size() == standardView;
    printf("Canvas auto-hide idle: stable viewport=%d %s\n", idleStable, idleStable ? "PASS" : "FAIL");
    ok = idleStable && ok;
    SendMessageW(win->hwndCanvas, WM_VSCROLL, SB_PAGEDOWN, 0);
    bool revealed = IsOverlayScrollbarVisible(win->overlayScrollV);
    printf("Canvas auto-hide scroll: revealed=%d %s\n", revealed, revealed ? "PASS" : "FAIL");
    ok = revealed && ok;
    const DisplayMode views[] = {DisplayMode::SinglePage, DisplayMode::Facing, DisplayMode::BookView};
    gGlobalPrefs->scrollbarInSinglePage = false;
    str::ReplaceWithCopy(&gGlobalPrefs->scrollbars, "windows");
    for (DisplayMode mode : views) {
        dm->SetDisplayMode(mode);
        dm->SetZoomVirtual(kZoomFitPage, nullptr);
        UpdateFixedPageScrollbarsVisibility();
        auto* vertical = win->overlayScrollV;
        bool shown = vertical && IsOverlayScrollbarVisible(vertical) && IsWindowVisible(vertical->hwnd);
        bool pageRange = vertical && vertical->nPage == 1 && vertical->nMax == dm->PageCount() - 1;
        bool horizontalHidden = !IsOverlayScrollbarVisible(win->overlayScrollH);
        SendMessageW(win->hwndCanvas, WM_VSCROLL, SB_BOTTOM, 0);
        bool bottom = dm->CurrentPageNo() >= dm->PageCount() - 1;
        SendMessageW(win->hwndCanvas, WM_VSCROLL, SB_TOP, 0);
        bool top = dm->CurrentPageNo() == 1;
        int target = dm->PageCount() / 2;
        vertical->isDragging = true;
        vertical->nTrackPos = target - 1;
        SendMessageW(win->hwndCanvas, WM_VSCROLL, SB_THUMBTRACK, 0);
        vertical->isDragging = false;
        bool tracked = abs(dm->CurrentPageNo() - target) <= 1;
        bool passed = shown && pageRange && horizontalHidden && bottom && top && tracked;
        printf("Canvas fit-page %s: shown=%d page-range=%d horizontal-hidden=%d bottom=%d top=%d track=%d %s\n",
               DisplayModeToString(mode), shown, pageRange, horizontalHidden, bottom, top, tracked,
               passed ? "PASS" : "FAIL");
        ok = passed && ok;
    }
    // A visible child scrollbar clips WM_PAINT to the document viewport.
    // Completion must not wait forever for the scrollbar's pixels to paint.
    WindowTab* tab = win->CurrentTab();
    tab->fontReloadProgressPending = true;
    tab->fontReloadProgress = 0;
    InvalidateRect(win->hwndCanvas, nullptr, FALSE);
    ULONGLONG deadline = GetTickCount64() + 10000;
    while (tab->fontReloadProgressPending && GetTickCount64() < deadline) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
    bool finished = !tab->fontReloadProgressPending;
    printf("Canvas font progress with child scrollbar: %s\n", finished ? "PASS" : "FAIL");
    ok = finished && ok;
    fflush(stdout);
    return ok;
}

static void PrintBitmapLuminanceStats(RenderedBitmap* bmp, Vec<Rect>* skipRects) {
    Size size = bmp->GetSize();
    int stepX = std::max(1, size.dx / 64);
    int stepY = std::max(1, size.dy / 64);
    BitmapPixels* px = GetBitmapPixels(bmp->GetBitmap());
    if (!px) {
        printf("  luminance stats unavailable\n");
        return;
    }
    u64 sumAll = 0, sumText = 0;
    int nAll = 0, nText = 0;
    auto inSkip = [&](int x, int y) -> bool {
        if (!skipRects) {
            return false;
        }
        for (Rect& sr : *skipRects) {
            if (sr.Contains(x, y)) {
                return true;
            }
        }
        return false;
    };
    for (int y = 0; y < size.dy; y += stepY) {
        for (int x = 0; x < size.dx; x += stepX) {
            COLORREF c = GetPixel(px, x, y);
            byte r, g, b;
            UnpackColor(c, r, g, b);
            int lum = (int)r + g + b;
            sumAll += lum;
            nAll++;
            if (!inSkip(x, y)) {
                sumText += lum;
                nText++;
            }
        }
    }
    auto sampleRgb = [&](int x, int y, int* or_, int* og, int* ob) {
        COLORREF c = GetPixel(px, x, y);
        byte r, g, b;
        UnpackColor(c, r, g, b);
        *or_ = r;
        *og = g;
        *ob = b;
    };
    int midX = size.dx / 2;
    int midY = size.dy / 2;
    int tlR, tlG, tlB, trR, trG, trB, blR, blG, blB, brR, brG, brB, cR, cG, cB;
    sampleRgb(0, 0, &tlR, &tlG, &tlB);
    sampleRgb(size.dx - 1, 0, &trR, &trG, &trB);
    sampleRgb(0, size.dy - 1, &blR, &blG, &blB);
    sampleRgb(size.dx - 1, size.dy - 1, &brR, &brG, &brB);
    sampleRgb(midX, midY, &cR, &cG, &cB);
    FinalizeBitmapPixels(px);
    double avgAll = nAll ? (double)sumAll / (3.0 * nAll) : 0.0;
    double avgText = nText ? (double)sumText / (3.0 * nText) : 0.0;
    char line[512];
    snprintf(line, dimof(line), "  corners TL=(%d,%d,%d) TR=(%d,%d,%d) BL=(%d,%d,%d) BR=(%d,%d,%d) center=(%d,%d,%d)\n",
             tlR, tlG, tlB, trR, trG, trB, blR, blG, blB, brR, brG, brB, cR, cG, cB);
    printf("%s", line);
    snprintf(line, dimof(line), "  luminance avg(all)=%.1f avg(non-skip)=%.1f skipRects=%d size=%dx%d\n", avgAll,
             avgText, skipRects ? skipRects->Size() : 0, size.dx, size.dy);
    printf("%s", line);
}

static const char* PageColorModeLabel(PageColorMode mode) {
    switch (mode) {
        case PageColorMode::Normal:
            return "Normal";
        case PageColorMode::LegacyInvert:
            return "LegacyInvert";
        case PageColorMode::SmartDark:
            return "SmartDark";
        case PageColorMode::FollowThemeDirect:
            return "FollowThemeDirect";
        case PageColorMode::FollowThemeV2:
            return "FollowThemeV2";
        case PageColorMode::PreserveImages:
            return "PreserveImages";
        case PageColorMode::ScanDark:
            return "ScanDark";
        default:
            return "?";
    }
}

static const char* FollowThemePageProbeLabel(int probe) {
    switch (probe) {
        case (int)FollowThemeScanProbe::Unknown:
            return "unset";
        case (int)FollowThemeScanProbe::Mixed:
            return "Mixed";
        case (int)FollowThemeScanProbe::PureScan:
            return "PureScan";
        case (int)FollowThemeScanProbe::BitmapRecolor:
            return "BitmapRecolor";
        default:
            return "?";
    }
}

// Exercise the same GDI overlay used by EPUB annotations, with known glyph
// coverage instead of a font-dependent screenshot. Include clipped rectangles,
// both dark palettes, original document colors, opacity, and every AA level.
static void TestTextMarkupOverlay() {
    int failures = 0;
    const char* savedLang = trans::GetCurrentLangCode();
    for (int i = 1; i < trans::GetLangsCount(); i++) {
        const char* lang = trans::GetLangCodeByIdx(i);
        trans::SetCurrentLangByCode(lang);
        for (const char* label : {"Wave height: %.2f pt", "Thickness: %.2f pt", "Highlight height: %d%%"}) {
            const char* translated = trans::GetTranslation(label);
            if (str::Eq(translated, label) || !str::Find(translated, str::Find(label, "%d%%") ? "%d%%" : "%.2f")) {
                printf("Missing slider label for %s: %s\n", lang, label);
                failures++;
            }
        }
    }
    trans::SetCurrentLangByCode(savedLang);

    const char* themes[] = {"Dark-Black", "Dark-Dracula", "Light-White", "Light-Warm"};
    const COLORREF markers[] = {RGB(255, 255, 0), RGB(0, 255, 0), RGB(255, 128, 64)};
    for (const char* theme : themes) {
        SetTheme(theme);
        for (PdfDocumentColorMode mode : {PdfDocumentColorMode::Auto, PdfDocumentColorMode::Light}) {
            SetPdfDocumentColorMode(mode);
            COLORREF background;
            COLORREF text = ThemePageRenderColors(background, true);
            u8 tr, tg, tb, br, bg, bb;
            UnpackColor(text, tr, tg, tb);
            UnpackColor(background, br, bg, bb);
            bool lightText = tr + tg + tb > br + bg + bb;
            for (COLORREF marker : markers) {
                u8 mr, mg, mb;
                UnpackColor(marker, mr, mg, mb);
                for (int opacity : {0, 50, 100}) {
                    HBITMAP bitmap = CreateMemoryBitmap(Size(258, 3));
                    HDC dc = CreateCompatibleDC(nullptr);
                    HGDIOBJ previous = SelectObject(dc, bitmap);
                    COLORREF sentinel = RGB(7, 23, 41);
                    SetPixelV(dc, 0, 1, sentinel);
                    SetPixelV(dc, 1, 0, sentinel);
                    for (int coverage = 0; coverage <= 255; coverage++) {
                        int r = (br * (255 - coverage) + tr * coverage + 127) / 255;
                        int g = (bg * (255 - coverage) + tg * coverage + 127) / 255;
                        int b = (bb * (255 - coverage) + tb * coverage + 127) / 255;
                        SetPixelV(dc, coverage + 1, 1, RGB(r, g, b));
                    }
                    Vec<Rect> rects;
                    rects.Append(Rect(-20, -20, 400, 40));
                    PaintTextMarkupOverlay(dc, Rect(1, 1, 256, 1), AnnotationType::Highlight, marker, rects, opacity);
                    for (int coverage = 0; coverage <= 255; coverage++) {
                        COLORREF actual = GetPixel(dc, coverage + 1, 1);
                        int paper[] = {br, bg, bb};
                        int ink[] = {tr, tg, tb};
                        int color[] = {mr, mg, mb};
                        int result[] = {GetRValue(actual), GetGValue(actual), GetBValue(actual)};
                        for (int k = 0; k < 3; k++) {
                            int source = (paper[k] * (255 - coverage) + ink[k] * coverage + 127) / 255;
                            int marked =
                                lightText ? (color[k] * (255 - coverage) + 127) / 255 : (color[k] * source + 127) / 255;
                            int expected = source + (marked - source) * opacity / 100;
                            if (abs(result[k] - expected) > 2) {
                                failures++;
                            }
                        }
                    }
                    if (GetPixel(dc, 0, 1) != sentinel || GetPixel(dc, 1, 0) != sentinel) {
                        failures++;
                    }
                    SelectObject(dc, previous);
                    DeleteObject(bitmap);
                    DeleteDC(dc);
                }
            }
        }
    }
    // Corners stay clear while the top edge and side centers remain flat.
    SetTheme("Dark-Black");
    SetPdfDocumentColorMode(PdfDocumentColorMode::Auto);
    HBITMAP shapeBitmap = CreateMemoryBitmap(Size(200, 60));
    HDC shapeDc = CreateCompatibleDC(nullptr);
    HGDIOBJ previous = SelectObject(shapeDc, shapeBitmap);
    PatBlt(shapeDc, 0, 0, 200, 60, BLACKNESS);
    Vec<Rect> shapeRects;
    shapeRects.Append(Rect(10, 10, 180, 40));
    PaintTextMarkupOverlay(shapeDc, Rect(0, 0, 200, 60), AnnotationType::Highlight, RGB(255, 255, 0), shapeRects);
    if (GetPixel(shapeDc, 10, 10) != RGB(0, 0, 0) || GetPixel(shapeDc, 189, 49) != RGB(0, 0, 0) ||
        GetPixel(shapeDc, 100, 10) != RGB(255, 255, 0) || GetPixel(shapeDc, 10, 30) != RGB(255, 255, 0)) {
        failures++;
    }
    SelectObject(shapeDc, previous);
    DeleteObject(shapeBitmap);
    DeleteDC(shapeDc);
    SetTheme("Light-White");
    SetPdfDocumentColorMode(PdfDocumentColorMode::Light);
    for (int height : {12, 24, 48}) {
        HBITMAP bitmap = CreateMemoryBitmap(Size(220, 100));
        HDC dc = CreateCompatibleDC(nullptr);
        HGDIOBJ old = SelectObject(dc, bitmap);
        PatBlt(dc, 0, 0, 220, 100, WHITENESS);
        Vec<Rect> rects;
        rects.Append(Rect(10, 10, 180, height));
        PaintTextMarkupOverlay(dc, Rect(0, 0, 220, 100), AnnotationType::Underline, RGB(255, 0, 0), rects, 100, true);
        int below = 0;
        for (int y = 0; y < 100; y++) {
            COLORREF pixel = GetPixel(dc, 100, y);
            if (pixel == RGB(255, 255, 255)) continue;
            if (y < 10 + height)
                failures++;
            else
                below++;
        }
        if (!below) failures++;
        for (AnnotationType type : {AnnotationType::StrikeOut, AnnotationType::Squiggly}) {
            PatBlt(dc, 0, 0, 220, 100, WHITENESS);
            PaintTextMarkupOverlay(dc, Rect(0, 0, 220, 100), type, RGB(255, 0, 0), rects, 100, true);
            int first = 100;
            int last = -1;
            for (int y = 0; y < 100; y++) {
                for (int x = 20; x < 180; x++) {
                    if (GetPixel(dc, x, y) == RGB(255, 255, 255)) continue;
                    first = std::min(first, y);
                    last = std::max(last, y);
                }
            }
            if (last < 0) failures++;
            if (type == AnnotationType::StrikeOut && fabsf((first + last) * 0.5f - (10 + height * 0.5f)) > 1.f)
                failures++;
            if (type == AnnotationType::Squiggly && first <= 10 + height) failures++;
        }
        // Valleys sit one wavelength apart. A wavelength is four peak-to-trough
        // heights, and the crest is one height above the valley.
        for (int wave : {1, 3, 6})
            for (int scale : {1, 2}) {
                int step = wave * scale;
                int waveLen = step * (int)kSquigglyWavelengths;
                PatBlt(dc, 0, 0, 220, 100, WHITENESS);
                PaintTextMarkupOverlay(dc, Rect(0, 0, 220, 100), AnnotationType::Squiggly, RGB(255, 0, 0), rects, 100,
                                       true, 1.f, (float)scale, (float)wave);
                int valleyX = 10 + waveLen;
                int peakX = 10 + waveLen / 2;
                int bottom = -1;
                for (int y = 99; y >= 0; y--) {
                    if (GetGValue(GetPixel(dc, valleyX, y)) < 200) {
                        bottom = y;
                        break;
                    }
                }
                if (bottom < 0 || GetGValue(GetPixel(dc, 10 + 2 * waveLen, bottom)) >= 200 ||
                    GetGValue(GetPixel(dc, peakX, bottom)) < 200 ||
                    GetGValue(GetPixel(dc, peakX, bottom - step)) >= 200)
                    failures++;
            }
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
    printf("Text markup overlay: %d failures\n", failures);
    fflush(stdout);
    ExitProcess(failures ? 1 : 0);
}

static bool TestRegionExport(const Flags& flags) {
    FILE* report = fopen(getenv("SUMATRA_TEST_REGION_EXPORT"), "w");
    if (!report) return false;
    defer {
        fclose(report);
    };
    SetTheme("Dark-Dracula");
    bool ok = !flags.fileNames.IsEmpty();
    for (const char* fileName : flags.fileNames) {
        EngineBase* engine = CreateEngineFromFile(fileName, nullptr, true);
        if (!engine || engine->PageCount() < 1) {
            fprintf(report, "%s: FAIL (load)\n", fileName);
            SafeEngineRelease(&engine);
            ok = false;
            continue;
        }
        RectF page = engine->PageMediabox(1);
        RectF clip(page.x + page.dx / 4, page.y + page.dy / 4, page.dx / 2, page.dy / 2);
        bool valid = !clip.IsEmpty();
        for (int rotation : {0, 90, 180, 270}) {
            for (float zoom : {0.5f, 1.f, 2.f}) {
                RenderPageArgs args(1, zoom, rotation, &clip, RenderTarget::Export);
                RenderedBitmap* bmp = engine->RenderPage(args);
                Size expected = engine->Transform(clip, 1, zoom, rotation).Round().Size();
                valid = valid && bmp && abs(bmp->GetSize().dx - expected.dx) <= 2 &&
                        abs(bmp->GetSize().dy - expected.dy) <= 2;
                delete bmp;
            }
        }
        fprintf(report, "%s (%s): clipped export, four rotations, three zoom levels: %s\n", fileName, engine->kind,
                valid ? "PASS" : "FAIL");
        SafeEngineRelease(&engine);
        ok = valid && ok;
    }
    fprintf(report, "Overall: %s\n", ok ? "PASS" : "FAIL");
    return ok;
}

static bool TestRectangleToolbarIcons(HWND toolbar, FILE* report) {
    int outline = (int)SendMessageW(toolbar, TB_COMMANDTOINDEX, CmdCreateAnnotSquareOutline, 0);
    int area = (int)SendMessageW(toolbar, TB_COMMANDTOINDEX, CmdCreateAnnotSquare, 0);
    TBBUTTON outlineButton{}, areaButton{};
    if (outline < 0 || area != outline + 1 || !SendMessageW(toolbar, TB_GETBUTTON, outline, (LPARAM)&outlineButton) ||
        !SendMessageW(toolbar, TB_GETBUTTON, area, (LPARAM)&areaButton)) {
        return false;
    }
    HIMAGELIST normal = (HIMAGELIST)SendMessageW(toolbar, TB_GETIMAGELIST, 0, 0);
    HIMAGELIST disabled = (HIMAGELIST)SendMessageW(toolbar, TB_GETDISABLEDIMAGELIST, 0, 0);
    int width = 0, height = 0;
    if (!normal || !disabled || !ImageList_GetIconSize(normal, &width, &height)) return false;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = CreateMemoryBitmap(Size(width, height));
    if (!dc || !bitmap) {
        if (dc) DeleteDC(dc);
        DeleteObject(bitmap);
        return false;
    }
    HGDIOBJ previous = SelectObject(dc, bitmap);
    COLORREF bg = ThemeChromeBackgroundColor();
    HBRUSH brush = CreateSolidBrush(bg);
    defer {
        DeleteObject(brush);
        SelectObject(dc, previous);
        DeleteObject(bitmap);
        DeleteDC(dc);
    };
    auto contrast = [&](HIMAGELIST icons, int index, bool interior = false) {
        RECT rect{0, 0, width, height};
        FillRect(dc, &rect, brush);
        if (!ImageList_Draw(icons, index, dc, 0, 0, ILD_TRANSPARENT)) return 0;
        int total = 0;
        int insetX = interior ? width / 4 : 0;
        int insetY = interior ? height / 4 : 0;
        for (int y = insetY; y < height - insetY; ++y) {
            for (int x = insetX; x < width - insetX; ++x) {
                COLORREF pixel = GetPixel(dc, x, y);
                total += abs(GetRValue(pixel) - GetRValue(bg)) + abs(GetGValue(pixel) - GetGValue(bg)) +
                         abs(GetBValue(pixel) - GetBValue(bg));
            }
        }
        return total;
    };
    int normalOutline = contrast(normal, outlineButton.iBitmap);
    int normalArea = contrast(normal, areaButton.iBitmap);
    int disabledOutline = contrast(disabled, outlineButton.iBitmap);
    int disabledArea = contrast(disabled, areaButton.iBitmap);
    bool distinct = contrast(normal, areaButton.iBitmap, true) > contrast(normal, outlineButton.iBitmap, true) &&
                    contrast(disabled, areaButton.iBitmap, true) > contrast(disabled, outlineButton.iBitmap, true);
    fprintf(report, "Rectangle contrast outline/area: normal %d/%d, disabled %d/%d, distinct=%d\n", normalOutline,
            normalArea, disabledOutline, disabledArea, distinct);
    bool balanced =
        !ThemeUsesDarkChrome() || (normalArea * 10 <= normalOutline * 11 && disabledArea * 10 <= disabledOutline * 11);
    return distinct && balanced && disabledOutline > 0 && disabledArea > 0 && normalOutline > disabledOutline &&
           normalArea > disabledArea;
}

static bool TestResponsiveToolbar(const Flags& flags) {
    const char* reportPath = getenv("SUMATRA_TEST_TOOLBAR_OVERFLOW");
    FILE* report = fopen(reportPath, "w");
    if (!report || flags.fileNames.IsEmpty()) return false;
    defer {
        fclose(report);
    };
    gGlobalPrefs->showToolbar = true;
    for (int i = 0; i < 2; i++) {
        auto* shortcut = new Shortcut{};
        shortcut->cmd = str::Dup("CmdZoomIn");
        shortcut->cmdId = CmdZoomIn;
        shortcut->toolbarText = str::Dup(i == 0 ? "Custom toolbar command with a long translated caption"
                                                : "Second custom command with the same command ID");
        gGlobalPrefs->shortcuts->Append(shortcut);
    }
    LoadArgs args(flags.fileNames[0], nullptr);
    args.syncLoad = true;
    args.showWin = false;
    args.noSavePrefs = true;
    MainWindow* win = LoadDocument(&args);
    if (!win || !win->AsFixed()) return false;
    PdfDocumentColorMode savedColorMode = GetPdfDocumentColorMode();
    auto checkDocumentColorButton = [&](PdfDocumentColorMode mode, bool checked) {
        SetPdfDocumentColorMode(mode);
        UpdatePdfDocumentColorModeToolbarButton(win);
        TBBUTTONINFOW info{};
        info.cbSize = sizeof(info);
        info.dwMask = TBIF_IMAGE | TBIF_STATE;
        if (SendMessageW(win->hwndToolbar, TB_GETBUTTONINFOW, CmdSetPdfDocumentColorModeBlack, (LPARAM)&info) < 0) {
            return false;
        }
        return info.iImage == (int)TbIcon::DocColorOriginal && ((info.fsState & TBSTATE_CHECKED) != 0) == checked;
    };
    bool followThemeOk = checkDocumentColorButton(PdfDocumentColorMode::Auto, true);
    bool originalOk = checkDocumentColorButton(PdfDocumentColorMode::Light, false);
    bool ok = followThemeOk && originalOk;
    fprintf(report, "Document color button: follow theme pressed, original released: %s\n", ok ? "PASS" : "FAIL");
    SetPdfDocumentColorMode(savedColorMode);
    UpdatePdfDocumentColorModeToolbarButton(win);
    HWND findEdit = ToolbarFindEdit(win);
    bool findClickOk = false;
    if (findEdit) {
        const char* query = "replace me";
        HwndSetText(findEdit, query);
        SetFocus(win->hwndFrame);
        SendMessageW(findEdit, EM_SETSEL, 0, 0);
        auto click = [&](int x) {
            LPARAM point = MAKELPARAM(x, ClientRect(findEdit).dy / 2);
            SendMessageW(findEdit, WM_LBUTTONDOWN, MK_LBUTTON, point);
            SendMessageW(findEdit, WM_LBUTTONUP, 0, point);
        };
        click(DpiScale(findEdit, 10));
        DWORD start = 0, end = 0;
        SendMessageW(findEdit, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
        bool selectedAll = start == 0 && end == 10;
        LRESULT middle = SendMessageW(findEdit, EM_POSFROMCHAR, 4, 0);
        if (middle != -1) {
            click(GET_X_LPARAM(middle));
            SendMessageW(findEdit, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
            if (selectedAll && start == end && start > 0 && start < 10) {
                SendMessageW(findEdit, WM_CHAR, 'x', 0);
                findClickOk =
                    str::Eq(HwndGetTextTemp(findEdit), str::FormatTemp("%.*sx%s", (int)start, query, query + start));
            }
        }
        HwndSetText(findEdit, "");
    }
    fprintf(report, "Toolbar find first click selects all, second click inserts: %s\n", findClickOk ? "PASS" : "FAIL");
    fflush(report);
    ok = ok && findClickOk;
    bool dismissFindOk = false;
    if (findEdit) {
        HwndSetText(findEdit, "zlib");
        win->findMatches.Append(FindMatch{});
        SendMessageW(findEdit, WM_KEYDOWN, VK_ESCAPE, 0);
        LONG dismissedEpoch = win->findCountEpoch;
        RequestFindCount(win);
        bool dismissed = str::Eq(HwndGetTextTemp(findEdit), "zlib") && !IsFindUIVisible(win) &&
                         win->findMatches.IsEmpty() && win->findCountEpoch == dismissedEpoch;
        SendMessageW(findEdit, WM_CHAR, '\r', 0);
        bool enterResumed = IsFindUIVisible(win);
        SendMessageW(findEdit, WM_KEYDOWN, VK_ESCAPE, 0);
        FindPrev(win);
        bool arrowResumed = IsFindUIVisible(win);
        dismissFindOk = dismissed && enterResumed && arrowResumed && str::Eq(HwndGetTextTemp(findEdit), "zlib");
        HwndSetText(findEdit, "");
    }
    fprintf(report, "Toolbar find Escape keeps query, Enter and arrows resume: %s\n", dismissFindOk ? "PASS" : "FAIL");
    fflush(report);
    ok = ok && dismissFindOk;
    const char* themes[] = {"Light-Warm", "Light-White", "Dark-Dracula", "Dark-Black"};
    const char* langs[] = {"cn", "tw", "en", "de", "ar"};
    int widths[] = {3200, 1280, 960, 640, 500, 640, 960, 3200};
    for (const char* theme : themes) {
        SetTheme(theme);
        for (int iconSize : {18, 36}) {
            gGlobalPrefs->toolbarSize = iconSize;
            ReCreateToolbar(win);
            ToolbarUpdateStateForWindow(win, true);
            bool iconsOk = TestRectangleToolbarIcons(win->hwndToolbar, report);
            fprintf(report, "theme=%s icon=%d rectangle order and enabled/disabled glyphs: %s\n", theme, iconSize,
                    iconsOk ? "PASS" : "FAIL");
            ok = ok && iconsOk;
        }
    }
    fflush(report);
    for (const char* theme : themes) {
        SetTheme(theme);
        for (const char* lang : langs) {
            SetCurrentLanguageAndRefreshUI(lang);
            for (int iconSize : {18, 36}) {
                gGlobalPrefs->toolbarSize = iconSize;
                ReCreateToolbar(win);
                ToolbarUpdateStateForWindow(win, true);
                HWND edit = ToolbarFindEdit(win);
                ToolbarFindSetText(win, "search 中文 text", true);
                SendMessageW(edit, EM_SETSEL, 2, 6);
                bool valid = edit != nullptr;
                for (int width : widths) {
                    // Exercise the requested widths even on a smaller monitor. The
                    // default WM_WINDOWPOSCHANGING clamps to the desktop tracking limits.
                    SetWindowPos(win->hwndFrame, nullptr, 0, 0, width, 850,
                                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
                    RelayoutWindow(win);
                    ToolbarFindLayout(win);
                    DWORD start = 0, end = 0;
                    SendMessageW(edit, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
                    bool queryOk = ToolbarFindEdit(win) == edit && start == 2 && end == 6 &&
                                   str::Eq(HwndGetTextTemp(edit), "search 中文 text");
                    RECT field{}, client{}, query{};
                    GetWindowRect(win->hwndToolbarFind, &field);
                    MapWindowPoints(HWND_DESKTOP, win->hwndToolbar, (POINT*)&field, 2);
                    GetClientRect(win->hwndToolbar, &client);
                    GetWindowRect(edit, &query);
                    bool fieldOk = (GetWindowLongW(win->hwndToolbarFind, GWL_STYLE) & WS_VISIBLE) && field.left >= 0 &&
                                   field.right <= client.right && field.bottom <= client.bottom &&
                                   query.right - query.left >= 60;
                    int count = (int)SendMessageW(win->hwndToolbar, TB_BUTTONCOUNT, 0, 0);
                    bool buttonsOk = true;
                    int lastRight = 0;
                    for (int idx = 0; idx < count; idx++) {
                        TBBUTTON button{};
                        RECT r{};
                        SendMessageW(win->hwndToolbar, TB_GETBUTTON, idx, (LPARAM)&button);
                        if (!(button.fsState & TBSTATE_HIDDEN) &&
                            SendMessageW(win->hwndToolbar, TB_GETITEMRECT, idx, (LPARAM)&r)) {
                            buttonsOk = buttonsOk && r.right <= field.left;
                            lastRight = std::max(lastRight, (int)r.right);
                        }
                    }
                    bool menuOk = width != 500 || (!win->toolbarOverflow.IsEmpty() && TestToolbarOverflowMenu(win));
                    bool restoreOk = width != 3200 || iconSize != 18 || win->toolbarOverflow.IsEmpty();
                    valid = valid && queryOk && fieldOk && buttonsOk && menuOk && restoreOk;
                    if (!(queryOk && fieldOk && buttonsOk && menuOk && restoreOk))
                        fprintf(report,
                                "width=%d query=%d field=%d buttons=%d menu=%d restore=%d rect=%ld,%ld,%ld,%ld "
                                "client=%ld,%ld editWidth=%ld buttonsRight=%d overflow=%d\n",
                                width, queryOk, fieldOk, buttonsOk, menuOk, restoreOk, field.left, field.top,
                                field.right, field.bottom, client.right, client.bottom, query.right - query.left,
                                lastRight, win->toolbarOverflow.Size());
                }
                fprintf(report,
                        "theme=%s lang=%s icon=%d resize round trip, query/selection, bounds, overflow states: %s\n",
                        theme, lang, iconSize, valid ? "PASS" : "FAIL");
                fflush(report);
                ok = ok && valid;
            }
        }
    }
    bool dpiOk = true;
    for (int dpi : {96, 120, 144, 192, 96}) {
        RECT suggested{100, 100, 1060, 950};
        SendMessageW(win->hwndFrame, WM_DPICHANGED, MAKELONG(dpi, dpi), (LPARAM)&suggested);
        RelayoutWindow(win);
        ToolbarFindLayout(win);
        HWND edit = ToolbarFindEdit(win);
        RECT r{}, client{};
        GetWindowRect(win->hwndToolbarFind, &r);
        MapWindowPoints(HWND_DESKTOP, win->hwndToolbar, (POINT*)&r, 2);
        GetClientRect(win->hwndToolbar, &client);
        dpiOk = dpiOk && edit && str::Eq(HwndGetTextTemp(edit), "search 中文 text") && r.left >= 0 &&
                r.right <= client.right && (GetWindowLongW(win->hwndToolbarFind, GWL_STYLE) & WS_VISIBLE) &&
                TestToolbarOverflowMenu(win);
    }
    ok = ok && dpiOk;
    fprintf(report, "WM_DPICHANGED 96/120/144/192/96 simulation: %s\n", dpiOk ? "PASS" : "FAIL");
    gGlobalPrefs->showAnnotToolbarButtons = false;
    SetWindowPos(win->hwndFrame, nullptr, 0, 0, 500, 850, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    ToolbarUpdateStateForWindow(win, true);
    bool hiddenPreferenceOk = true;
    for (int idx : win->toolbarOverflow) {
        TBBUTTON b{};
        SendMessageW(win->hwndToolbar, TB_GETBUTTON, idx, (LPARAM)&b);
        hiddenPreferenceOk = hiddenPreferenceOk &&
                             !((b.idCommand >= CmdCreateAnnotFirst && b.idCommand <= CmdCreateAnnotLast) ||
                               b.idCommand == CmdCreateAnnotSquareOutline || b.idCommand == CmdAddHandwrittenSignature);
    }
    ok = ok && hiddenPreferenceOk;
    fprintf(report, "Hidden annotation preference, long custom captions and duplicate command IDs: %s\n",
            hiddenPreferenceOk ? "PASS" : "FAIL");
    // The -render harness exits directly; it has no normal session shutdown loop.
    fprintf(report, "Overall: %s\n", ok ? "PASS" : "FAIL");
    return ok;
}

static void AnnotationTestSaveError(const char* message) {
    printf("Annotation save: %s\n", message);
}

static bool TestPdfAnnotationGeometry(const Flags& flags) {
    const char* dir = getenv("SUMATRA_TEST_PDF_ANNOTATIONS");
    if (flags.fileNames.IsEmpty() || !dir || !dir::Exists(dir)) return false;
    FILE* report = fopen(path::JoinTemp(dir, "results.txt"), "w");
    if (!report) return false;
    defer {
        fclose(report);
    };
    auto check = [&](bool condition, const char* label) {
        fprintf(report, "%s: %s\n", label, condition ? "PASS" : "FAIL");
        fflush(report);
        return condition;
    };
    EngineBase* engine = CreateEngineFromFile(flags.fileNames[0], nullptr, true);
    if (!engine) return check(false, "open");
    defer {
        SafeEngineRelease(&engine);
    };
    int pageNo = flags.pageNumber;
    if (pageNo < 1 || pageNo > engine->PageCount()) return check(false, "page");
    // PageHasUsableText only checks the cache; populate native text first so
    // the digital-PDF control does not inadvertently get forced through OCR.
    engine->GetTextForPage(pageNo);
    if (!engine->PageHasUsableText(pageNo) || getenv("SUMATRA_TEST_ANNOTATIONS_FORCE_OCR")) {
        if (!OcrRecognizeEnginePage(engine, pageNo, true, OcrOperation::CurrentPage)) return check(false, "OCR");
    }
    int len = 0;
    const WCHAR* pageText = engine->GetTextForPage(pageNo, &len);
    if (!check(len > 10, "text available")) return false;
    TextSelection selection(engine);
    int start = std::min(150, len / 3);
    if (const char* value = getenv("SUMATRA_TEST_ANNOTATIONS_START")) {
        start = limitValue(atoi(value), 0, len - 1);
    }
    if (const char* value = getenv("SUMATRA_TEST_ANNOTATIONS_TEXT")) {
        const WCHAR* match = wcsstr(pageText, strconv::StrCPToWStrTemp(value, CP_UTF8));
        if (!check(match != nullptr, "requested text found")) return false;
        start = std::max(0, (int)(match - pageText) - 2);
    }
    selection.SelectGlyphRange(pageNo, start, std::min(len, start + 160));
    Vec<SelectionOnPage>* selected = SelectionOnPage::FromTextSelect(&selection.result);
    if (!selected) return check(false, "select glyph range");
    defer {
        delete selected;
    };
    Vec<RectF> raw;
    for (auto& item : *selected) raw.Append(item.rect);
    const char* markupType = getenv("SUMATRA_TEST_PDF_MARKUP_TYPE");
    AnnotationType testType = AnnotationType::Highlight;
    if (str::EqI(markupType, "underline")) testType = AnnotationType::Underline;
    if (str::EqI(markupType, "squiggly")) testType = AnnotationType::Squiggly;
    if (str::EqI(markupType, "strikeout")) testType = AnnotationType::StrikeOut;
    Vec<RectF> finalRects = raw;
    fprintf(report, "layout vertical=%d ocr=%d cached=%d\n", PageHasVerticalGlyphLayout(engine, pageNo),
            EngineMupdfPageUsesOcrText(engine, pageNo), engine->HasCachedOcrText(pageNo));
    if (testType == AnnotationType::Highlight) {
        PreparePdfHighlightRects(finalRects, engine, pageNo, PageHasVerticalGlyphLayout(engine, pageNo));
    }
    if (!EngineMupdfPageUsesOcrText(engine, pageNo) && !PageHasVerticalGlyphLayout(engine, pageNo)) {
        PreparePdfNativeLineRects(finalRects, testType, engine, pageNo);
    }
    if ((testType == AnnotationType::Underline || testType == AnnotationType::Squiggly) &&
        EngineMupdfPageUsesOcrText(engine, pageNo)) {
        PreparePdfOcrUnderlineRects(finalRects, engine, pageNo, PageHasVerticalGlyphLayout(engine, pageNo),
                                    testType == AnnotationType::Squiggly);
    }
    RectF clip;
    for (RectF r : finalRects) clip = clip.IsEmpty() ? r : clip.Union(r);
    clip.Inflate(12, 12);
    clip = clip.Intersect(engine->PageMediabox(pageNo));
    auto dumpRects = [&](const char* stage, const Vec<RectF>& rects) {
        for (int n = 0; n < rects.Size(); n++) {
            RectF r = rects.at(n);
            fprintf(report, "%s %d %.6f %.6f %.6f %.6f\n", stage, n, r.x, r.y, r.dx, r.dy);
        }
    };
    dumpRects("raw", raw);
    dumpRects("selection", finalRects);
    SetTheme("Light-White");
    SetPdfDocumentColorMode(PdfDocumentColorMode::Light);
    auto saveBitmap = [&](const char* name, HBITMAP bitmap) {
        ByteSlice data = SerializeBitmap(bitmap);
        bool saved = data.size() > 0 && file::WriteFile(path::JoinTemp(dir, name), data);
        data.Free();
        return saved;
    };
    RenderPageArgs plainArgs(pageNo, 1.f, 0, &clip, RenderTarget::Export);
    RenderedBitmap* plain = engine->RenderPage(plainArgs);
    if (!plain) return check(false, "unmarked render");
    bool ok = saveBitmap("unmarked.png", plain->GetBitmap());
    delete plain;
    AnnotCreateArgs create;
    create.annotType = testType;
    ParseColor(create.col, testType == AnnotationType::Highlight ? "#ffff00" : "#ff0000");
    Annotation* highlight = EngineMupdfCreateAnnotation(engine, pageNo, {}, &create);
    if (!highlight) return check(false, "create highlight");
    // Fine-grained OCR runs can exceed the old fixed 512-quad stack buffer.
    Vec<RectF> largeSelection;
    for (int n = 0; n < 600; n++) largeSelection.Append(finalRects.at(0));
    SetQuadPointsAsRect(highlight, largeSelection);
    ok = check(GetQuadPointsAsRect(highlight).Size() == 600, "600-quad selection retained") && ok;
    SetQuadPointsAsRect(highlight, finalRects, true);
    Vec<RectF> createdRects = GetQuadPointsAsRect(highlight);
    int highlightId = EngineMupdfAnnotationId(highlight);
    dumpRects("quads", GetQuadPointsAsRect(highlight));
    auto saveError = MkFunc1Void(AnnotationTestSaveError);
    TempStr savedPath = path::JoinTemp(dir, "marked.pdf");
    ok = EngineMupdfSaveUpdated(engine, savedPath, saveError) && ok;
    EngineBase* reopened = CreateEngineFromFile(savedPath, nullptr, true);
    if (!reopened) return check(false, "reopen");
    defer {
        SafeEngineRelease(&reopened);
    };
    Annotation* saved = EngineMupdfFindAnnotation(reopened, pageNo, highlightId);
    if (!saved) return check(false, "find saved highlight");
    Vec<RectF> savedRects = GetQuadPointsAsRect(saved);
    dumpRects("reopened", savedRects);
    ok = check(savedRects.Size() == finalRects.Size(), "quad count") && ok;
    for (int n = 0; n < std::min(savedRects.Size(), finalRects.Size()); n++) {
        RectF a = createdRects.at(n), b = savedRects.at(n);
        ok = check(fabsf(a.x - b.x) < .001f && fabsf(a.y - b.y) < .001f && fabsf(a.dx - b.dx) < .001f &&
                       fabsf(a.dy - b.dy) < .001f,
                   "quad round trip") &&
             ok;
    }
    for (int mode = 0; mode < 4; mode++) {
        SetTheme(mode == 0 ? "Light-White" : "Dark-Black");
        SetPdfDocumentColorMode(mode == 0 || mode == 1 ? PdfDocumentColorMode::Light
                                : mode == 2            ? PdfDocumentColorMode::Black
                                                       : PdfDocumentColorMode::Auto);
        SetPdfImageDarkStrategy(PdfImageDarkStrategy::Tone);
        EngineMupdfEnsureFollowThemeProbeDone(reopened);
        for (int rotation : {0, 90, 180, 270}) {
            for (float zoom : {1.f, 1.75f, 4.f}) {
                DarkModeProfile profile;
                BuildViewDarkModeProfile(reopened, &profile);
                fprintf(report, "profile mode%d: %s\n", mode, PageColorModeLabel(profile.mode));
                RenderPageArgs args(pageNo, zoom, rotation, &clip, RenderTarget::View);
                if (mode != 0) args.darkProfile = &profile;
                RenderedBitmap* bitmap = reopened->RenderPage(args);
                bool valid = bitmap != nullptr;
                for (int n = 0; n < savedRects.Size(); n++) {
                    Rect a = engine->Transform(createdRects.at(n), pageNo, zoom, rotation).Round();
                    Rect b = reopened->Transform(savedRects.at(n), pageNo, zoom, rotation).Round();
                    valid = valid && abs(a.x - b.x) <= 1 && abs(a.y - b.y) <= 1 && abs(a.dx - b.dx) <= 1 &&
                            abs(a.dy - b.dy) <= 1;
                }
                if (bitmap) {
                    if (DarkModeProfileUsesLegacyPostProcess(&profile)) {
                        UpdateBitmapColors(bitmap->GetBitmap(), profile.foreground, profile.pageBackground,
                                           profile.linkColor, nullptr);
                    }
                    TempStr name = str::FormatTemp("mode%d-rot%d-zoom%d.png", mode, rotation, (int)(zoom * 100));
                    valid = saveBitmap(name, bitmap->GetBitmap()) && valid;
                    delete bitmap;
                }
                ok = check(valid, str::FormatTemp("mode%d rotation%d zoom%.2f", mode, rotation, zoom)) && ok;
            }
        }
    }
    struct PropertyCase {
        int id;
        float width;
        int opacity;
    };
    Vec<PropertyCase> properties;
    for (AnnotationType type :
         {AnnotationType::Square, AnnotationType::Circle, AnnotationType::Line, AnnotationType::Ink}) {
        for (float width : {0.f, .25f, .5f, .75f, 1.f, 12.f}) {
            for (int percent : {0, 25, 50, 100}) {
                create.annotType = type;
                RectF bounds(20, 20, 80, 40);
                Annotation* shape = nullptr;
                if (type == AnnotationType::Ink) {
                    PointF points[] = {{20, 20}, {60, 60}, {100, 20}};
                    int count = dimof(points);
                    shape = EngineMupdfCreateAnnotationInkStrokes(reopened, pageNo, points, &count, 1, &create, width);
                } else {
                    shape = EngineMupdfCreateAnnotationInRect(reopened, pageNo, bounds, &create);
                }
                if (!shape) {
                    ok = check(false, "create property fixture") && ok;
                    continue;
                }
                SetBorderWidthFloat(shape, width);
                if (AnnotationSupportsOpacity(type)) {
                    SetInteriorColor(shape, 0xffffff00);
                    SetOpacity(shape, (percent * 255 + 50) / 100);
                    SetColor(shape, 0xff00ff00);
                    SetColor(shape, 0xffffff00);
                }
                RememberPdfDrawStyle(shape);
                AnnotDrawStyle style;
                bool valid = FindAnnotDrawStyle(type, &style) && fabsf(style.border - BorderWidthF(shape)) < .001f;
                if (AnnotationSupportsOpacity(type)) valid = valid && style.opacityPercent == percent;
                // Mutate then restore through the production remembered-style path.
                SetBorderWidthFloat(shape, 3.f);
                if (AnnotationSupportsOpacity(type)) SetOpacity(shape, 255);
                ApplyRememberedPdfDrawStyle(shape);
                valid = valid && fabsf(BorderWidthF(shape) - style.border) < .001f;
                int alpha = AnnotationSupportsOpacity(type) ? (percent * 255 + 50) / 100 : 255;
                valid = valid && (!AnnotationSupportsOpacity(type) || Opacity(shape) == alpha);
                ok = check(valid, "property style round trip") && ok;
                properties.Append({EngineMupdfAnnotationId(shape), BorderWidthF(shape), alpha});
            }
        }
    }
    TempStr propertiesPath = path::JoinTemp(dir, "properties.pdf");
    ok = EngineMupdfSaveUpdated(reopened, propertiesPath, saveError) && ok;
    EngineBase* propEngine = CreateEngineFromFile(propertiesPath, nullptr, true);
    if (!propEngine) return check(false, "reopen properties");
    defer {
        SafeEngineRelease(&propEngine);
    };
    for (auto& item : properties) {
        Annotation* shape = EngineMupdfFindAnnotation(propEngine, pageNo, item.id);
        bool valid = shape && fabsf(BorderWidthF(shape) - item.width) < .001f && Opacity(shape) == item.opacity;
        ok = check(valid, "property PDF round trip") && ok;
    }
    AnnotCreateArgs areaArgs{AnnotationType::Square};
    AnnotCreateArgs outlineArgs{AnnotationType::SquareOutline};
    RectF rectangle(40, 40, 70, 35);
    Annotation* area = EngineMupdfCreateAnnotationInRect(propEngine, pageNo, rectangle, &areaArgs);
    Annotation* outline = EngineMupdfCreateAnnotationInRect(propEngine, pageNo, rectangle, &outlineArgs);
    if (!area || !outline) return check(false, "create rectangle tools");
    SetColor(area, 0xffffff00);
    SetBorderWidthFloat(area, 1.5f);
    SetOpacity(area, 64);
    SetInteriorColor(area, 0xffffff00);
    RememberPdfDrawStyle(area);
    SetColor(outline, 0xff00ff00);
    SetBorderWidthFloat(outline, 3.f);
    SetOpacity(outline, 204);
    bool transparent = !SetInteriorColor(outline, 0xffffff00) && !InteriorColor(outline);
    RememberPdfDrawStyle(outline);
    auto hasStyle = [](Annotation* annot, PdfColor color, float width, int opacity, PdfColor interior) {
        return GetColor(annot) == color && fabsf(BorderWidthF(annot) - width) < .001f && Opacity(annot) == opacity &&
               InteriorColor(annot) == interior;
    };
    ApplyRememberedPdfDrawStyle(area);
    ApplyRememberedPdfDrawStyle(outline);
    bool independent =
        transparent && hasStyle(area, 0xffffff00, 1.5f, 64, 0xffffff00) && hasStyle(outline, 0xff00ff00, 3.f, 204, 0);
    const char* styles = gGlobalPrefs->annotations.lastDrawStyle;
    independent = independent && str::Find(styles, "Square,") && str::Find(styles, "SquareOutline,");
    ok = check(independent, "rectangle tool styles are independent") && ok;

    int areaId = EngineMupdfAnnotationId(area);
    int outlineId = EngineMupdfAnnotationId(outline);
    TempStr rectanglesPath = path::JoinTemp(dir, "rectangles.pdf");
    if (!EngineMupdfSaveUpdated(propEngine, rectanglesPath, saveError)) return check(false, "save rectangles");
    EngineBase* rectangleEngine = CreateEngineFromFile(rectanglesPath, nullptr, true);
    if (!rectangleEngine) return check(false, "reopen rectangles");
    defer {
        SafeEngineRelease(&rectangleEngine);
    };
    area = EngineMupdfFindAnnotation(rectangleEngine, pageNo, areaId);
    outline = EngineMupdfFindAnnotation(rectangleEngine, pageNo, outlineId);
    bool roundTrip = area && outline && !IsPdfRectangleOutline(area) && IsPdfRectangleOutline(outline) &&
                     hasStyle(area, 0xffffff00, 1.5f, 64, 0xffffff00) && hasStyle(outline, 0xff00ff00, 3.f, 204, 0);
    ok = check(roundTrip, "rectangle tool identity and appearance after reopening") && ok;
    check(ok, "Overall");
    return ok;
}

static bool TestEbookRectangleTools(MainWindow* win, const char* dir) {
    WindowTab* tab = win->CurrentTab();
    DisplayModel* dm = tab->AsFixed();
    EngineBase* engine = dm->GetEngine();
    int len = 0;
    Rect* glyphs = nullptr;
    engine->GetTextForPage(1, &len, &glyphs);
    int first = 0;
    while (glyphs && first < len && glyphs[first].IsEmpty()) ++first;
    if (!glyphs || first == len) return false;
    Rect glyph = glyphs[first];
    Point start = dm->CvtToScreen(1, PointF(glyph.x + glyph.dx / 2.f, glyph.y + glyph.dy / 2.f));
    Point end{start.x + 100, start.y + 30};
    EbookAnnotation* area = EbookAnnotationsCreateDragShape(tab, dm, start, end, AnnotationType::Square);
    EbookAnnotation* outline = EbookAnnotationsCreateDragShape(tab, dm, start, end, AnnotationType::SquareOutline);
    if (!area || !outline) return false;

    bool ok = EbookAnnotationSetColor(tab, area, RGB(255, 0, 0)) && EbookAnnotationSetBorderWidth(tab, area, 2) &&
              EbookAnnotationSetOpacity(tab, area, 25) &&
              EbookAnnotationSetInteriorColor(tab, area, false, RGB(255, 255, 0));
    RememberEbookDrawStyle(area);
    ok = EbookAnnotationSetColor(tab, outline, RGB(0, 128, 0)) && EbookAnnotationSetBorderWidth(tab, outline, 3) &&
         EbookAnnotationSetOpacity(tab, outline, 80) && ok;
    RememberEbookDrawStyle(outline);

    AnnotDrawStyle areaStyle;
    AnnotDrawStyle outlineStyle;
    ok = FindAnnotDrawStyle(AnnotationType::Square, &areaStyle) &&
         FindAnnotDrawStyle(AnnotationType::SquareOutline, &outlineStyle) && areaStyle.color == RGB(255, 0, 0) &&
         areaStyle.border == 2 && areaStyle.opacityPercent == 25 && outlineStyle.color == RGB(0, 128, 0) &&
         outlineStyle.border == 3 && outlineStyle.opacityPercent == 80 && ok;

    dm->textSelection->SelectGlyphRange(1, first, std::min(len, first + 8));
    tab->selectionOnPage = SelectionOnPage::FromTextSelect(&dm->textSelection->result);
    win->showSelection = true;
    RememberHighlightHeight(75);
    auto mark = EbookAnnotationsCreateFromSelection(tab, AnnotationType::Highlight, RGB(255, 255, 0));
    DeleteOldSelectionInfo(win, true);
    if (!mark || EbookHighlightHeight(mark) != 75) return false;
    AutoFreeStr originalText = str::Dup(EbookAnnotationGetText(mark));
    ok = SetEbookHighlightHeight(tab, mark, 50, true) && EbookHighlightHeight(mark) == 50 &&
         SetEbookHighlightHeight(tab, mark, 145) && ok;
    RememberHighlightHeight(100);
    ok = EbookAnnotationsRetrySave(tab) && ok;
    EbookAnnotationsFree(tab->ebookAnnotations);
    tab->ebookAnnotations = nullptr;
    Vec<EbookAnnotation*> items;
    EbookAnnotationsGetAll(tab, items);
    bool foundArea = false;
    bool foundHeight = false;
    bool foundOutline = false;
    for (EbookAnnotation* annotation : items) {
        if (EbookAnnotationGetType(annotation) == AnnotationType::Highlight &&
            EbookHighlightHeight(annotation) == 145 && str::Eq(EbookAnnotationGetText(annotation), originalText.Get()))
            foundHeight = true;
        if (EbookAnnotationGetType(annotation) != AnnotationType::Square) continue;
        COLORREF fill = 0;
        if (IsEbookRectangleOutline(annotation)) {
            foundOutline |= EbookAnnotationGetColor(annotation) == RGB(0, 128, 0) &&
                            EbookAnnotationGetBorderWidth(annotation) == 3 &&
                            EbookAnnotationGetOpacity(annotation) == 80 &&
                            !EbookAnnotationGetInteriorColor(annotation, &fill);
        } else {
            foundArea |= EbookAnnotationGetColor(annotation) == RGB(255, 0, 0) &&
                         EbookAnnotationGetBorderWidth(annotation) == 2 &&
                         EbookAnnotationGetOpacity(annotation) == 25 &&
                         EbookAnnotationGetInteriorColor(annotation, &fill) && fill == RGB(255, 255, 0);
        }
    }
    ok = ok && foundArea && foundOutline && foundHeight;
    file::WriteFile(path::JoinTemp(dir, "results.txt"),
                    ok ? "EPUB rectangles, highlight height and text after reload: PASS\n"
                       : "EPUB rectangles, highlight height and text after reload: FAIL\n");
    return ok;
}

static bool TestEpubUnderline(const Flags& flags, const char* folder) {
    if (flags.fileNames.IsEmpty()) return false;
    EngineBase* engine = CreateEngineFromFile(flags.fileNames[0], nullptr, true);
    if (!engine) return false;
    defer {
        SafeEngineRelease(&engine);
    };
    int pageNo = 1;
    int len = 0;
    const WCHAR* text = nullptr;
    const WCHAR* match = nullptr;
    const char* testText = getenv("SUMATRA_TEST_EPUB_MARKUP_TEXT");
    const WCHAR* needle = testText ? strconv::StrCPToWStrTemp(testText, CP_UTF8) : L"在帝国发生";
    for (; pageNo <= engine->PageCount(); pageNo++) {
        text = engine->GetTextForPage(pageNo, &len);
        if (text) match = wcsstr(text, needle);
        if (match) break;
    }
    if (!match) return false;
    TextSelection selection(engine);
    int start = (int)(match - text);
    selection.SelectGlyphRange(pageNo, start, std::min(len, start + 160));
    Vec<SelectionOnPage>* selected = SelectionOnPage::FromTextSelect(&selection.result);
    if (!selected) return false;
    defer {
        delete selected;
    };
    Vec<RectF> rects;
    for (auto& item : *selected) rects.Append(item.rect);
    NormalizeNearbyHighlightHeights(rects);
    RectF clip;
    for (RectF r : rects) clip = clip.IsEmpty() ? r : clip.Union(r);
    clip.Inflate(16, 16);
    clip = clip.Intersect(engine->PageMediabox(pageNo));
    constexpr float zoom = 3.f;
    AnnotationType markup = AnnotationType::Underline;
    const char* markupType = getenv("SUMATRA_TEST_EPUB_MARKUP_TYPE");
    if (str::EqI(markupType, "strikeout")) markup = AnnotationType::StrikeOut;
    if (str::EqI(markupType, "squiggly")) markup = AnnotationType::Squiggly;
    if (str::EqI(markupType, "highlight")) markup = AnnotationType::Highlight;
    Rect origin = engine->Transform(clip, pageNo, zoom, 0).Round();
    for (int stage = 0; stage < 3; stage++) {
        RenderPageArgs args(pageNo, zoom, 0, &clip, RenderTarget::Export);
        RenderedBitmap* bitmap = engine->RenderPage(args);
        if (!bitmap) return false;
        if (stage) {
            Vec<Rect> screenRects;
            for (RectF r : rects) {
                Rect screen = engine->Transform(r, pageNo, zoom, 0).Round();
                screen.x -= origin.x;
                screen.y -= origin.y;
                screenRects.Append(screen);
            }
            HDC dc = CreateCompatibleDC(nullptr);
            HGDIOBJ old = SelectObject(dc, bitmap->GetBitmap());
            Size size = bitmap->GetSize();
            PaintTextMarkupOverlay(dc, Rect(0, 0, size.dx, size.dy), markup, RGB(255, 0, 0), screenRects, 100,
                                   stage == 2);
            SelectObject(dc, old);
            DeleteDC(dc);
        }
        ByteSlice bytes = SerializeBitmap(bitmap->GetBitmap());
        bool ok = file::WriteFile(path::JoinTemp(folder, stage == 0   ? "original.png"
                                                         : stage == 1 ? "before.png"
                                                                      : "after.png"),
                                  bytes);
        bytes.Free();
        delete bitmap;
        if (!ok) return false;
    }
    return true;
}

static bool TestFreeTextBorderColor(const Flags& flags, const char* folder) {
    if (flags.fileNames.IsEmpty()) return false;
    EngineBase* engine = CreateEngineFromFile(flags.fileNames[0], nullptr, true);
    if (!engine) return false;
    defer {
        SafeEngineRelease(&engine);
    };
    SetTheme("Light-White");
    SetPdfDocumentColorMode(PdfDocumentColorMode::Light);
    AnnotCreateArgs create;
    create.annotType = AnnotationType::FreeText;
    ParseColor(create.col, "#000000");
    RectF bounds(40, 40, 160, 80);
    Annotation* annot = EngineMupdfCreateAnnotationInRect(engine, 1, bounds, &create);
    if (!annot) return false;
    SetContents(annot, "Border color");
    SetColor(annot, 0);
    SetBorderWidth(annot, 4);
    auto checkBorder = [&](EngineBase* source, const char* name, bool green) {
        RenderPageArgs args(1, 3.f, 0, &bounds, RenderTarget::Export);
        RenderedBitmap* bitmap = source->RenderPage(args);
        if (!bitmap) return false;
        defer {
            delete bitmap;
        };
        ByteSlice data = SerializeBitmap(bitmap->GetBitmap());
        bool saved = file::WriteFile(path::JoinTemp(folder, name), data);
        data.Free();
        HDC dc = CreateCompatibleDC(nullptr);
        HGDIOBJ old = SelectObject(dc, bitmap->GetBitmap());
        int matching = 0;
        // The top border is 12 device pixels wide. Check the actual PDF
        // appearance, not the custom property read by the native edit control.
        for (int y = 1; y < 11; y++) {
            for (int x = 30; x < 450; x++) {
                COLORREF c = GetPixel(dc, x, y);
                if (green ? (GetGValue(c) > 100 && GetRValue(c) < 60 && GetBValue(c) < 60)
                          : (GetRValue(c) > 200 && GetGValue(c) > 70 && GetGValue(c) < 200 && GetBValue(c) < 60))
                    matching++;
            }
        }
        SelectObject(dc, old);
        DeleteDC(dc);
        return saved && matching > 2000;
    };
    SetFreeTextBorderColor(annot, 0xffffa500);
    bool ok = checkBorder(engine, "orange.png", false);
    // No other style/content setter may trigger appearance regeneration here.
    SetFreeTextBorderColor(annot, 0xff008000);
    ok = checkBorder(engine, "green.png", true) && ok;
    TempStr savedPath = path::JoinTemp(folder, "border.pdf");
    ok = EngineMupdfSaveUpdated(engine, savedPath, MkFunc1Void(AnnotationTestSaveError)) && ok;
    EngineBase* reopened = CreateEngineFromFile(savedPath, nullptr, true);
    if (!reopened) return false;
    defer {
        SafeEngineRelease(&reopened);
    };
    ok = checkBorder(reopened, "reopened.png", true) && ok;
    file::WriteFile(path::JoinTemp(folder, "result.txt"), ok ? "PASS\n" : "FAIL\n");
    return ok;
}

static void CollectLocateTestBranches(TocItem* item, Vec<TocItem*>& branches) {
    for (; item; item = item->next) {
        if (item->child) {
            branches.Append(item);
            CollectLocateTestBranches(item->child, branches);
        }
    }
}

static bool TestLocateCurrentChapter(const Flags& flags, const char* reportPath) {
    if (flags.fileNames.IsEmpty()) {
        return false;
    }
    FILE* report = fopen(reportPath, "w");
    if (!report) {
        return false;
    }
    defer {
        fclose(report);
    };
    LoadArgs args(flags.fileNames[0], nullptr);
    args.syncLoad = true;
    args.showWin = false;
    args.noSavePrefs = true;
    MainWindow* win = LoadDocument(&args);
    if (!win || !win->ctrl || !win->ctrl->AsFixed()) {
        fprintf(report, "load-failed win=%d ctrl=%d\n", win != nullptr, win && win->ctrl);
        return false;
    }
    SetWindowPos(win->hwndFrame, nullptr, 0, 0, 1100, 800, SWP_NOZORDER | SWP_NOACTIVATE);
    DisplayModel* dm = win->ctrl->AsFixed();
    EngineBase* engine = dm->GetEngine();
    EngineMupdfSetReflowLoadWhenForeground(engine, true);
    bool allPassed = true;
    if (EngineIsProgressiveEbookLoading(engine)) {
        ScrollState before = dm->GetScrollState();
        int history = dm->navHistory.Size();
        size_t historyIdx = dm->navHistoryIdx;
        DWORD t = GetTickCount();
        bool located = LocateCurrentTocItem(win);
        ScrollState after = dm->GetScrollState();
        bool passed = before.page == after.page && fabs(before.y - after.y) < 2 && history == dm->navHistory.Size() &&
                      historyIdx == dm->navHistoryIdx;
        fprintf(report, "progressive located=%d ms=%lu still-loading=%d passed=%d\n", located, GetTickCount() - t,
                EngineIsProgressiveEbookLoading(engine), passed);
        allPassed &= passed;
    }
    DWORD start = GetTickCount();
    while (EngineIsProgressiveEbookLoading(engine) && GetTickCount() - start < 120000) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
    TocTree* initialToc = win->ctrl->GetToc();
    if (!initialToc || !initialToc->root || !initialToc->root->child) {
        bool passed = !CanLocateCurrentTocItem(win) && !LocateCurrentTocItem(win);
        fprintf(report, "no-toc passed=%d\n", passed);
        return passed;
    }
    ShowSidebarPage(win, SidebarView::Bookmarks);
    LoadTocTree(win);
    WindowTab* tab = win->CurrentTab();
    if (!tab->currToc || !win->tocTreeView) {
        fprintf(report, "toc-load-failed loaded=%d visible=%d doc=%d toc=%d tree=%d\n", win->tocLoaded, win->tocVisible,
                win->IsDocLoaded(), tab->currToc != nullptr, win->tocTreeView != nullptr);
        return false;
    }
    auto sameScroll = [](const ScrollState& a, const ScrollState& b) {
        return a.page == b.page && fabs(a.y - b.y) < 2 && (a.x < 0 || b.x < 0 || fabs(a.x - b.x) < 2);
    };
    int sample = std::min(10, engine->PageCount());
    dm->GoToPage(1, false);
    if (!TocItemBestMatchForPage(tab->currToc->root->child, win->ctrl->CurrentPageNo(), engine)) {
        win->tocFilterEdit->SetText("keep-this-filter");
        TocFilterChanged(win);
        ScrollState before = dm->GetScrollState();
        bool passed = !LocateCurrentTocItem(win) && sameScroll(before, dm->GetScrollState()) &&
                      str::Eq(win->tocFilterEdit->GetTextTemp(), "keep-this-filter");
        fprintf(report, "before-first-entry passed=%d\n", passed);
        allPassed &= passed;
    }
    DisplayMode modes[] = {DisplayMode::Continuous, DisplayMode::SinglePage, DisplayMode::Facing};
    for (DisplayMode mode : modes) {
        win->ctrl->SetDisplayMode(mode);
        for (int scenario = 0; scenario < 6; scenario++) {
            ShowSidebarPage(win, SidebarView::Bookmarks);
            win->tocFilterEdit->SetText("");
            TocFilterChanged(win);
            dm->EnsureReflowLayoutForPage(sample);
            dm->GoToPage(sample, true);
            dm->SetScrollState(ScrollState(sample, -1, 150));
            int page = win->ctrl->CurrentPageNo();
            TocItem* target = TocItemBestMatchForPage(tab->currToc->root->child, page, engine);
            if (!target) {
                fprintf(report, "no-match mode=%d page=%d\n", (int)mode, page);
                return false;
            }
            win->tocTreeView->CollapseAll();
            Vec<TocItem*> branches;
            Vec<bool> branchStates;
            CollectLocateTestBranches(tab->currToc->root->child, branches);
            auto onTargetPath = [&](TocItem* branch) {
                for (TocItem* p = target->parent; p; p = p->parent) {
                    if (p == branch) return true;
                }
                return false;
            };
            for (TocItem* branch : branches) {
                if (!onTargetPath(branch)) {
                    TreeView_Expand(win->tocTreeView->hwnd, win->tocTreeView->GetHandleByTreeItem((TreeItem)branch),
                                    TVE_EXPAND);
                    break;
                }
            }
            for (TocItem* branch : branches) {
                branchStates.Append(win->tocTreeView->IsExpanded((TreeItem)branch));
            }
            UpdateTocExpansionState(tab->tocState, win->tocTreeView, tab->currToc);
            if (scenario == 1) {
                win->tocFilterEdit->SetText("zzzz-no-matching-bookmark");
                TocFilterChanged(win);
            } else if (scenario == 2) {
                SetSidebarVisibility(win, false, false);
            } else if (scenario == 3) {
                ShowSidebarPage(win, SidebarView::Thumbnails);
            } else if (scenario == 4) {
                ShowSidebarPage(win, SidebarView::Favorites);
            }
            ScrollState before = dm->GetScrollState();
            int history = dm->navHistory.Size();
            size_t historyIdx = dm->navHistoryIdx;
            bool located = LocateCurrentTocItem(win);
            bool selected = win->tocTreeView->GetSelection() == (TreeItem)target;
            if (str::EndsWithI(flags.fileNames[0], "samepage.pdf")) {
                selected &= str::Eq(target->title, "Earlier same-page heading");
            }
            bool expanded = true;
            bool othersKept = true;
            for (int i = 0; i < branches.Size(); i++) {
                if (!onTargetPath(branches.At(i))) {
                    othersKept &= win->tocTreeView->IsExpanded((TreeItem)branches.At(i)) == branchStates.At(i);
                }
            }
            HWND hwndTree = win->tocTreeView->hwnd;
            HTREEITEM h = win->tocTreeView->GetHandleByTreeItem((TreeItem)target);
            for (HTREEITEM p = TreeView_GetParent(hwndTree, h); p; p = TreeView_GetParent(hwndTree, p)) {
                expanded &= (TreeView_GetItemState(hwndTree, p, TVIS_EXPANDED) & TVIS_EXPANDED) != 0;
            }
            RECT rc{};
            RECT client{};
            GetClientRect(hwndTree, &client);
            bool visible = TreeView_GetItemRect(hwndTree, h, &rc, FALSE) && rc.bottom > 0 && rc.top < client.bottom;
            ScrollState after = dm->GetScrollState();
            bool passed = located && selected && expanded && visible && othersKept && sameScroll(before, after) &&
                          history == dm->navHistory.Size() && historyIdx == dm->navHistoryIdx &&
                          CurrentSidebarView(win) == SidebarView::Bookmarks && win->tocVisible &&
                          str::IsEmpty(win->tocFilterEdit->GetTextTemp());
            // Repeated invocation must not add history or move the viewport.
            passed &= LocateCurrentTocItem(win) && sameScroll(after, dm->GetScrollState()) &&
                      history == dm->navHistory.Size() && historyIdx == dm->navHistoryIdx;
            fprintf(
                report,
                "mode=%d scenario=%d located=%d selected=%d expanded=%d visible=%d scroll=%d history=%d passed=%d\n",
                (int)mode, scenario, located, selected, expanded, visible, sameScroll(before, after),
                history == dm->navHistory.Size() && historyIdx == dm->navHistoryIdx, passed);
            allPassed &= passed;
        }
    }
    win->tocDragArmed = true;
    bool guarded = !CanLocateCurrentTocItem(win) && !LocateCurrentTocItem(win);
    win->tocDragArmed = false;
    allPassed &= guarded;
    fprintf(report, "drag-guard passed=%d\n", guarded);
    LabelWithCloseWnd* label = win->tocLabelWithClose;
    int widths[] = {120, 180, 320, 640};
    for (int width : widths) {
        SetWindowPos(label->hwnd, nullptr, 0, 0, width, label->GetIdealSize().dy, SWP_NOZORDER | SWP_NOACTIVATE);
        label->Layout();
        Rect r = label->locateActionPos;
        bool passed = r.IsEmpty() || (r.x >= 0 && r.x + r.dx <= width);
        for (int i = 0; i < label->nViewButtons; i++) {
            Rect v = label->viewBtnPos[i];
            passed &= r.IsEmpty() || r.x + r.dx <= v.x || r.x >= v.x + v.dx;
        }
        if (width == 640) {
            passed &= !r.IsEmpty();
        }
        fprintf(report, "header width=%d locate=%d,%d passed=%d\n", width, r.x, r.dx, passed);
        allPassed &= passed;
    }
    SetSidebarColumnDx(win, 300);
    RelayoutTocContainer(win);
    RECT split{}, header{}, filter{};
    GetWindowRect(win->sidebarSplitter->hwnd, &split);
    GetWindowRect(label->hwnd, &header);
    GetWindowRect(win->tocFilterEdit->hwnd, &filter);
    POINT line = {split.left, (split.top + split.bottom) / 2};
    int reach = DpiScale(win->hwndFrame, 2);
    POINT nearby = {split.right + reach - 1, line.y};
    POINT outside = {split.right + reach, line.y};
    POINT closeEdge = {split.left - 1, (header.top + header.bottom) / 2};
    POINT filterEdge = {split.left - 1, (filter.top + filter.bottom) / 2};
    bool splitterPassed = IsSidebarSplitterHit(win, win->sidebarSplitter->hwnd, line) &&
                          IsSidebarSplitterHit(win, win->hwndCanvas, nearby) &&
                          !IsSidebarSplitterHit(win, win->hwndCanvas, outside) &&
                          !IsSidebarSplitterHit(win, label->hwnd, closeEdge) &&
                          !IsSidebarSplitterHit(win, win->tocFilterEdit->hwnd, filterEdge);
    HWND tree = win->tocTreeView->hwnd;
    RECT treeRect{}, treeClient{};
    GetWindowRect(tree, &treeRect);
    SetWindowPos(tree, nullptr, 0, 0, treeRect.right - treeRect.left, DpiScale(tree, 8),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    GetWindowRect(tree, &treeRect);
    GetClientRect(tree, &treeClient);
    MapWindowPoints(tree, HWND_DESKTOP, (POINT*)&treeClient, 2);
    POINT scrollEdge = {treeRect.right - 1, (treeRect.top + treeRect.bottom) / 2};
    bool hasScrollbar = treeClient.right < treeRect.right;
    bool scrollbarPassed = !hasScrollbar || !IsSidebarSplitterHit(win, tree, scrollEdge);
    fprintf(report, "splitter narrow-strip=%d scrollbar-present=%d scrollbar-priority=%d\n", splitterPassed,
            hasScrollbar, scrollbarPassed);
    allPassed &= splitterPassed && scrollbarPassed;
    RelayoutTocContainer(win);
    if (EngineMupdfCanEditToc(engine)) {
        bool started = StartTocCalibFromExisting(win);
        bool passed = started && !CanLocateCurrentTocItem(win) && !LocateCurrentTocItem(win) &&
                      !label->locateActionEnabled && !label->thirdActionPos.IsEmpty();
        fprintf(report, "calibration-guard passed=%d\n", passed);
        allPassed &= passed;
    }
    fprintf(report, "Overall: %s\n", allPassed ? "PASS" : "FAIL");
    return allPassed;
}

static bool TestOcrImageLinks(const Flags& flags, const char* reportPath) {
    if (flags.fileNames.IsEmpty()) return false;
    FILE* report = fopen(reportPath, "w");
    if (!report) return false;
    defer {
        fclose(report);
    };
    LoadArgs args(flags.fileNames[0], nullptr);
    args.syncLoad = true;
    args.showWin = false;
    args.noSavePrefs = true;
    MainWindow* win = LoadDocument(&args);
    if (!win || !win->AsFixed()) return false;
    SetWindowPos(win->hwndFrame, nullptr, 0, 0, 1100, 800, SWP_NOZORDER | SWP_NOACTIVATE);
    DisplayModel* dm = win->AsFixed();
    EngineBase* engine = dm->GetEngine();
    win->ctrl->SetDisplayMode(DisplayMode::SinglePage);
    EngineMupdfSetReflowLoadWhenForeground(engine, true);
    dm->EnsureReflowLayoutForPage(1);
    dm->GoToPage(1, false);
    EngineMupdfEnsurePageLinksForHitTest(engine, 1);
    EngineMupdfEnsurePageImagesForHitTest(engine, 1);
    RectF image{}, textLink{};
    for (IPageElement* el : engine->GetElements(1)) {
        if (el->Is(kindPageElementImage)) image = el->GetRect();
    }
    for (IPageElement* el : engine->GetElements(1)) {
        RectF rect = el->GetRect();
        if (el->Is(kindPageElementDest) && rect.dx < image.dx / 2) textLink = rect;
    }
    if (image.IsEmpty() || textLink.IsEmpty()) {
        fprintf(report, "missing-fixture-elements image=%d text-link=%d\n", !image.IsEmpty(), !textLink.IsEmpty());
        return false;
    }
    bool passed = true;
    for (int scenario = 0; scenario < 9; scenario++) {
        dm->GoToPage(1, false);
        DeleteOldSelectionInfo(win, true);
        PageText text{};
        text.text = str::Dup(L"OCR LINK");
        text.len = 8;
        text.coords = AllocArray<Rect>(text.len);
        int gx = (int)(image.x + image.dx / 4);
        int gy = (int)(image.y + image.dy / 2);
        for (int n = 0; n < 3; n++) text.coords[n] = Rect(gx + n * 12, gy, 11, 16);
        for (int n = 4; n < 8; n++) {
            text.coords[n] = Rect((int)textLink.x + (n - 4) * 5, (int)textLink.y, 5, (int)textLink.dy);
        }
        engine->SetCachedPageText(1, text, {});
        if (scenario == 4) engine->ClearOcrTried(1);
        Point start = dm->CvtToScreen(1, PointF((float)gx + 4, (float)gy + 8));
        Point end = dm->CvtToScreen(1, PointF((float)gx + 30, (float)gy + 8));
        if (scenario == 7 || scenario == 8) {
            end = dm->CvtToScreen(1, PointF(image.x + image.dx * .8f, image.y + image.dy * .8f));
        }
        if (scenario == 3) start = dm->CvtToScreen(1, PointF(image.x + image.dx * .8f, image.y + image.dy * .8f));
        if (scenario == 5) start = dm->CvtToScreen(1, PointF(textLink.x + 3, textLink.y + textLink.dy / 2));
        int history = dm->navHistory.Size();
        size_t historyIdx = dm->navHistoryIdx;
        SendMessageW(win->hwndCanvas, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(start.x, start.y));
        bool selected = win->mouseAction == MouseAction::SelectingText;
        bool stayedOnDown = win->ctrl->CurrentPageNo() == 1;
        if (scenario == 1 || scenario == 2 || scenario == 7) {
            SendMessageW(win->hwndCanvas, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(end.x, end.y));
            if (scenario == 2) SendMessageW(win->hwndCanvas, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(start.x, start.y));
        }
        if (scenario == 6) CancelDrag(win);
        Point up = scenario == 1 || scenario == 7 || scenario == 8 ? end : start;
        SendMessageW(win->hwndCanvas, WM_LBUTTONUP, 0, MAKELPARAM(up.x, up.y));
        bool expectLink = scenario == 3 || scenario == 4 || scenario == 5;
        bool navigated = win->ctrl->CurrentPageNo() != 1;
        bool historyUnchanged = dm->navHistory.Size() == history && dm->navHistoryIdx == historyIdx;
        bool ok = stayedOnDown && navigated == expectLink && (expectLink || historyUnchanged) &&
                  (expectLink || selected) && (scenario != 1 || win->showSelection) && !win->ocrImageLinkSelection;
        fprintf(report, "scenario=%d down-stayed=%d selecting=%d navigated=%d history-unchanged=%d passed=%d\n",
                scenario, stayedOnDown, selected, navigated, historyUnchanged, ok);
        passed &= ok;
    }
    fprintf(report, "Overall: %s\n", passed ? "PASS" : "FAIL");
    return passed;
}

static bool TestEbookFontModes(const Flags& flags, const char* reportPath) {
    FILE* report = fopen(reportPath, "w");
    if (!report) return false;
    defer {
        fclose(report);
    };
    bool ok = true;
    auto check = [&](bool condition, const char* label) {
        fprintf(report, "%s: %s\n", label, condition ? "PASS" : "FAIL");
        ok = condition && ok;
    };
    const char* book = "C:\\ebook-font-mode-test.mobi";
    FileState* fs = gFileHistory.MarkFileLoaded(book);
    check(GetDefaultEbookDisplayMode(book) == DisplayMode::ContinuousFacing, "new ebook defaults to facing");
    EbookReadestPageCss readestPage;
    check(EbookReadestColumnCount(720, 96) == 1 && EbookReadestColumnCount(721, 96) == 2,
          "readest columns split just past 720 css px");
    EbookTypographyKind savedKind = GetEbookTypographyKind();
    SetEbookTypographyKind(EbookTypographyKind::Cjk);
    check(EbookReadestPageFromViewport(800, 1000, 1, 0, 96, &readestPage) && readestPage.width == 600.f &&
              readestPage.height == 820.f && readestPage.marginLeft == 16.f && readestPage.marginTop == 44.f,
          "chinese ebook page is a 600 by 820 sheet");
    check(EbookReadestPageFromViewport(1440, 900, 2, 0, 96, &readestPage) && readestPage.width == 600.f &&
              readestPage.height == 820.f && readestPage.marginLeft == 16.f,
          "a wide window does not lengthen the sheet");
    SetEbookTypographyKind(EbookTypographyKind::Latin);
    check(EbookReadestPageFromViewport(1440, 900, 1, 0, 144, &readestPage) && readestPage.width == 540.f &&
              readestPage.height == 760.f && readestPage.marginLeft == 16.f,
          "latin ebook page stays 540 by 760 css px");
    SetEbookTypographyKind(savedKind);
    float configuredSize = gGlobalPrefs->eBookUI.defaultFontSize;
    gGlobalPrefs->eBookUI.defaultFontSize = 0;
    for (const char* path : {"default.epub", "default.azw", "default.azw3", "default.mobi"}) {
        float px = GetEbookReaderFontSizePx(path);
        check(px == 16.f && EbookCssPxToGdiPoints(px) == 12.f && EbookCssPxToDevicePx(px, 96) == 16.f &&
                  EbookCssPxToDevicePx(px, 120) == 20.f && EbookCssPxToDevicePx(px, 144) == 24.f &&
                  EbookCssPxToDevicePx(px, 192) == 32.f,
              str::FormatTemp("%s uses 16 CSS px across DPI settings", path));
    }
    gGlobalPrefs->eBookUI.defaultFontSize = configuredSize;
    float defaultSize = configuredSize > 0.f ? configuredSize : kDefaultEbookReaderFontSizePx;
    check(GetEffectiveEbookFontSizePx(book) == defaultSize,
          str::FormatTemp("new ebook uses the shared default %.1f px", defaultSize));
    bool facingOverride = gGlobalPrefs->eBookUI.openEpubInContinuousFacing;
    DisplayMode defaultMode = gGlobalPrefs->defaultDisplayModeEnum;
    gGlobalPrefs->defaultDisplayModeEnum = DisplayMode::SinglePage;
    const char* books[] = {"book.epub", "book.MOBI", "book.azw",  "book.azw1",    "book.azw3", "book.prc", "book.fb2",
                           "book.fb2z", "book.fbz",  "book.zfb2", "book.fb2.zip", "book.pdb",  "book.txt"};
    for (const char* path : books) {
        gGlobalPrefs->eBookUI.openEpubInContinuousFacing = true;
        check(GetDefaultEbookDisplayMode(path) == DisplayMode::ContinuousFacing,
              str::FormatTemp("%s opens in continuous facing with the option on", path));
        gGlobalPrefs->eBookUI.openEpubInContinuousFacing = false;
        check(GetDefaultEbookDisplayMode(path) == DisplayMode::SinglePage &&
                  GetEffectiveEbookFontSizePx(path) == defaultSize,
              str::FormatTemp("%s follows the global layout and keeps the shared size with the option off", path));
    }
    gGlobalPrefs->defaultDisplayModeEnum = defaultMode;
    gGlobalPrefs->eBookUI.openEpubInContinuousFacing = facingOverride;
    int direction = defaultSize < kEbookFontSizeMaxPx ? 1 : -1;
    float adjustedSize =
        limitValue(defaultSize + direction * kEbookFontSizeStepPx, kEbookFontSizeMinPx, kEbookFontSizeMaxPx);
    check(AdjustEbookFontSize(direction, book) && fs->ebookFontSize == adjustedSize, "MOBI stores a shared size");
    str::ReplaceWithCopy(&fs->displayMode, "continuous");
    ApplyEbookFontSettingsFromPrefs();
    check(GetEffectiveEbookFontSizePx(book) == adjustedSize,
          "MOBI retains the shared size when reopened in single view");
    for (int n = 0; n < 30; n++) AdjustEbookFontSize(-1, book);
    check(GetEffectiveEbookFontSizePx(book) == 8.f && !CanDecreaseEbookFontSize(book),
          "minimum 8 px, including partial step");
    for (int n = 0; n < 30; n++) AdjustEbookFontSize(1, book);
    check(GetEffectiveEbookFontSizePx(book) == 32.f && !CanIncreaseEbookFontSize(book), "maximum 32 px");

    const char* sharedBooks[] = {"C:\\ebook-shared-size-test.epub", "C:\\ebook-shared-size-test.mobi",
                                 "C:\\ebook-shared-size-test.AZW", "C:\\ebook-shared-size-test.azw3"};
    for (const char* path : sharedBooks) {
        FileState* state = gFileHistory.MarkFileLoaded(path);
        state->ebookFontSize = 0.f;
        state->ebookFacingFontSize = 18.f;
        state->ebookSinglePageFontSize = 14.f;
        state->epubLineSpacing = 2;
        str::ReplaceWithCopy(&state->displayMode, "single page");
        ApplyEbookFontSettingsFromPrefs();
        check(
            state->ebookFontSize == 14.f && state->ebookFacingFontSize == 0.f && state->ebookSinglePageFontSize == 0.f,
            str::FormatTemp("%s migrates the remembered size", path));
        str::ReplaceWithCopy(&state->displayMode, "continuous facing");
        ApplyEbookFontSettingsFromPrefs();
        check(GetEffectiveEbookFontSizePx(path) == 14.f && GetEpubParagraphLayout(path).lineSpacing == 2,
              str::FormatTemp("%s retains its migrated size and paragraph layout after a view change", path));
        check(ResetEbookFontSize(path), str::FormatTemp("%s resets the shared override", path));
        ApplyEbookFontSettingsFromPrefs();
        check(GetEffectiveEbookFontSizePx(path) == defaultSize,
              str::FormatTemp("%s reset survives reloading preferences", path));
    }
    SaveSettings();
    SetTheme("Light-Warm");
    for (const char* path : flags.fileNames) {
        for (auto mode : {PdfDocumentColorMode::Auto, PdfDocumentColorMode::Black, PdfDocumentColorMode::Light}) {
            SetPdfDocumentColorMode(mode);
            EngineBase* engine = CreateEngineFromFile(path, nullptr, true);
            COLORREF expected = RGB(255, 255, 255);
            if (mode != PdfDocumentColorMode::Light) expected = ThemeWarmPageBackgroundColor();
            COLORREF pixel = CLR_INVALID;
            if (engine && engine->PageCount() > 0) {
                DarkModeProfile profile;
                BuildViewDarkModeProfile(engine, &profile);
                RenderPageArgs args(1, 1.f, 0);
                if (profile.mode != PageColorMode::Normal) args.darkProfile = &profile;
                RenderedBitmap* bitmap = engine->RenderPage(args);
                if (bitmap) {
                    // Reflowable MuPDF pages receive their warm tint in the render cache.
                    if (args.darkProfile && DarkModeProfileUsesLegacyPostProcess(&profile)) {
                        UpdateBitmapColors(bitmap->GetBitmap(), profile.foreground, profile.pageBackground,
                                           profile.linkColor);
                    }
                    HDC dc = CreateCompatibleDC(nullptr);
                    HGDIOBJ old = SelectObject(dc, bitmap->GetBitmap());
                    Size size = bitmap->GetSize();
                    pixel = GetPixel(dc, size.dx - 3, size.dy - 3);
                    SelectObject(dc, old);
                    DeleteDC(dc);
                    delete bitmap;
                }
            }
            check(pixel == expected,
                  str::FormatTemp("%s mode %d paper 0x%06x expected 0x%06x (%s)", path, (int)mode, (unsigned)pixel,
                                  (unsigned)expected, engine ? engine->kind : "no engine"));
            SafeEngineRelease(&engine);
        }
    }
    return ok;
}

// Born-digital PDFs whose fonts have glyphs but no usable Unicode (no ToUnicode,
// glyph-id CIDs / 8-bit CJK subsets) must go through Auto OCR like scans do.
// A "control" file has a correct ToUnicode and must keep its own text.
static bool TestGlyphOnlyAutoOcr(const Flags& flags, const char* reportPath) {
    FILE* report = fopen(reportPath, "wb");
    if (!report) return false;
    // Probe mode: just report which of the first pages of arbitrary PDFs are
    // classified unreliable, to catch false positives on ordinary documents.
    const char* probeEnv = getenv("SUMATRA_TEST_GLYPH_ONLY_PROBE");
    bool probe = probeEnv != nullptr;
    int probePages = probe ? std::max(atoi(probeEnv), 5) : 0;
    const char* pageEnv = getenv("SUMATRA_TEST_GLYPH_ONLY_PAGE");
    int pageNo = pageEnv ? std::max(atoi(pageEnv), 1) : 1;
    bool ok = true;
    for (const char* path : flags.fileNames) {
        EngineBase* engine = CreateEngineFromFile(path, nullptr, true);
        if (!engine) {
            fprintf(report, "FAIL %s: cannot open\n", path);
            ok = false;
            continue;
        }
        if (probe) {
            int n = std::min(engine->PageCount(), probePages);
            fprintf(report, "%s:", path);
            for (int p = 1; p <= n; p++) {
                fprintf(report, " %d", EngineMupdfPageTextIsUnreliable(engine, p) ? 1 : 0);
            }
            fprintf(report, "\n");
            SafeEngineRelease(&engine);
            continue;
        }
        bool control = str::ContainsI(path, "control");
        bool unreliable = EngineMupdfPageTextIsUnreliable(engine, pageNo);
        bool looksScanned = OcrPageLooksScanned(engine, pageNo);
        bool ocrRan = false;
        if (looksScanned && OcrModelsAvailable()) {
            ocrRan = OcrRecognizeEnginePage(engine, pageNo, false, OcrOperation::Auto);
        }
        int len = 0;
        const WCHAR* text = engine->GetTextForPage(pageNo, &len);
        if (const char* savePath = getenv("SUMATRA_TEST_GLYPH_ONLY_SAVE"); savePath && ocrRan) {
            char* err = nullptr;
            bool saved = EngineMupdfSaveSearchablePdf(engine, savePath, &err);
            fprintf(report, "  saved=%d err=%s\n", saved, err ? err : "");
            str::Free(err);
        }
        const WCHAR* expect = _wgetenv(L"SUMATRA_TEST_GLYPH_ONLY_EXPECT");
        bool readable = text && str::Find(text, expect ? expect : L"程序") != nullptr;
        bool passed = control ? (!unreliable && !looksScanned && readable)
                              : (unreliable && looksScanned && (!OcrModelsAvailable() || (ocrRan && readable)));
        ok &= passed;
        fprintf(report, "%s %s: unreliable=%d looksScanned=%d models=%d ocrRan=%d readable=%d\n",
                passed ? "PASS" : "FAIL", path, unreliable, looksScanned, OcrModelsAvailable(), ocrRan, readable);
        if (!OcrModelsAvailable()) {
            fprintf(report, "  vcRuntime=%d error=%s\n", (int)OcrVcRuntimeProblemDetected(),
                    OcrLastError() ? OcrLastError() : "");
        }
        if (const char* dumpPath = getenv("SUMATRA_TEST_GLYPH_ONLY_DUMP"); dumpPath && text) {
            TempStr all = ToUtf8Temp(text, len);
            file::WriteFile(dumpPath, ByteSlice(all));
        }
        if (text) {
            TempStr sample = ToUtf8Temp(text, std::min(len, 60));
            fprintf(report, "  text: %s\n", sample ? sample : "");
        }
        SafeEngineRelease(&engine);
    }
    fclose(report);
    return ok;
}

static bool TestChmWarmTheme(const Flags& flags, const char* reportPath) {
    if (flags.fileNames.Size() != 1) return false;
    auto* chm = ChmModel::Create(flags.fileNames[0]);
    if (!chm) return false;
    defer {
        delete chm;
    };
    if (chm->pages.Size() == 0) return false;
    FILE* report = fopen(reportPath, "w");
    if (!report) return false;
    defer {
        fclose(report);
    };

    SetPdfDocumentColorMode(PdfDocumentColorMode::Auto);
    SetTheme("Light-Warm");
    bool ok = true;
    COLORREF previous = CLR_INVALID;
    for (int warmth : {20, 100}) {
        // Theme CSS is cached per URL. A new model picks up the new paper color.
        delete chm;
        chm = ChmModel::Create(flags.fileNames[0]);
        if (!chm || chm->pages.Size() == 0) {
            fprintf(report, "Warmth %d: FAIL reopen\n", warmth);
            return false;
        }
        gGlobalPrefs->lightWarmIntensity = warmth;
        gGlobalPrefs->lightWarmBrightness = warmth == 20 ? 100 : 85;
        COLORREF bg = ThemeWarmPageBackgroundColor();
        TempStr expected = str::FormatTemp("background-color: %s !important", SerializeColorTemp(bg));
        ByteSlice data = chm->GetDataForUrl(chm->pages.At(0));
        TempStr html = str::FormatTemp("%.*s", (int)data.size(), (const char*)data.data());
        bool pass = bg != previous && str::Find(html, "sumatrapdf-chm-light") && str::Find(html, expected) &&
                    str::Find(html, "sumatrapdf-chm-light-surfaces") && str::Find(html, ".footerNavBar") &&
                    str::Find(html, "scrollbar-color:");
        fprintf(report, "Warmth %d, %s: %s\n", warmth, expected, pass ? "PASS" : "FAIL");
        ok &= pass;
        previous = bg;
    }
    SetPdfDocumentColorMode(PdfDocumentColorMode::Light);
    ByteSlice original = chm->GetDataForUrl(chm->pages.At(0));
    TempStr html = str::FormatTemp("%.*s", (int)original.size(), (const char*)original.data());
    bool pass = !original.empty() && !str::Find(html, "sumatrapdf-chm-light");
    fprintf(report, "Original document colors: %s\n", pass ? "PASS" : "FAIL");
    return ok && pass;
}

static bool TestKf8Viewport(const Flags& flags, const char* reportPath) {
    if (flags.fileNames.Size() != 1) return false;
    FILE* report = fopen(reportPath, "w");
    if (!report) return false;
    defer {
        fclose(report);
    };
    LoadArgs args(flags.fileNames[0], nullptr);
    args.syncLoad = true;
    args.showWin = false;
    args.noSavePrefs = true;
    auto win = LoadDocument(&args);
    if (!win || !win->AsFixed()) return false;
    auto resize = [&](int w, int h) {
        // Hidden maximized frames may ignore a requested outer window size.
        SetWindowPos(win->hwndCanvas, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
        win->UpdateCanvasSize();
    };
    resize(1100, 800);
    auto dm = win->AsFixed();
    auto engine = dm->GetEngine();
    if (!EngineMupdfUsesEpubLayout(engine)) return false;
    EngineMupdfSetReflowLoadWhenForeground(engine, true);
    auto until = GetTickCount64() + 60000;
    while (EngineIsProgressiveEbookLoading(engine) && GetTickCount64() < until) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(10);
    }
    if (EngineIsProgressiveEbookLoading(engine) || engine->PageCount() < 6) return false;
    const int sample = engine->PageCount() / 2;
    bool ok = true;
    const DisplayMode modes[] = {DisplayMode::Continuous, DisplayMode::SinglePage, DisplayMode::Facing};
    for (auto mode : modes) {
        dm->SetDisplayMode(mode);
        dm->EnsureReflowLayoutForPage(sample);
        dm->GoToPage(sample, false);
        const int before = dm->CurrentPageNo();
        for (auto size : {Size(840, 680), Size(1400, 900), Size(1100, 800)}) {
            auto previous = dm->totalViewPortSize;
            resize(size.dx, size.dy);
            int after = dm->CurrentPageNo();
            bool valid = dm->totalViewPortSize.dx != previous.dx && dm->totalViewPortSize.dx > 0 &&
                         dm->totalViewPortSize.dy > 0 && before == after && dm->ValidPageNo(after);
            fprintf(report, "viewport=%dx%d page=%d -> %d ok=%d\n", dm->totalViewPortSize.dx, dm->totalViewPortSize.dy,
                    before, after, valid);
            ok &= valid;
        }
    }
    const int before = dm->CurrentPageNo();
    const int pages = engine->PageCount();
    for (auto name : {"Dark-Black", "Light-Warm", "Light-White"}) {
        SetTheme(name);
        UpdateDocumentColors(true, true);
        int after = dm->CurrentPageNo();
        bool valid = after == before && engine->PageCount() == pages;
        fprintf(report, "theme=%s page=%d -> %d pages=%d ok=%d\n", name, before, after, engine->PageCount(), valid);
        ok &= valid;
    }
    return ok;
}

static bool TestEpubFit(const Flags& flags, const char* reportPath) {
    if (flags.fileNames.Size() != 1) return false;
    FILE* report = fopen(reportPath, "w");
    if (!report) return false;
    defer {
        fclose(report);
    };
    LoadArgs args(flags.fileNames[0], nullptr);
    args.syncLoad = true;
    args.noSavePrefs = true;
    args.showWin = false;
    fprintf(report, "loading %s\n", flags.fileNames[0]);
    fflush(report);
    MainWindow* win = LoadDocument(&args);
    if (!win || !win->AsFixed()) return false;
    DisplayModel* dm = win->AsFixed();
    EngineMupdfSetReflowLoadWhenForeground(dm->GetEngine(), true);
    fprintf(report, "loaded\n");
    fflush(report);
    auto settle = [&]() {
        auto end = GetTickCount64() + 60000;
        int quiet = 0;
        while (GetTickCount64() < end && quiet < 20) {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
            dm = win->AsFixed();
            WindowTab* current = win->CurrentTab();
            quiet = !dm || !current || current->asyncLoadPending || current->holdPaintForFontReload ||
                            EngineIsProgressiveEbookLoading(dm->GetEngine())
                        ? 0
                        : quiet + 1;
            Sleep(10);
        }
        if (!dm) return false;
        fprintf(report, "sidebar=%d mode=%d zoom=%g viewport=%dx%d canvas=%dx%d pages=%d\n", win->tocVisible,
                (int)dm->GetDisplayMode(), dm->GetZoomVirtual(), dm->viewPort.dx, dm->viewPort.dy, dm->canvasSize.dx,
                dm->canvasSize.dy, dm->PageCount());
        fflush(report);
        fprintf(report, "page=%d viewY=%d ready=%d anchor=%s\n", dm->CurrentPageNo(), dm->viewPort.y,
                dm->pagesInfoCount,
                win->CurrentTab()->lastFontReloadAnchor ? win->CurrentTab()->lastFontReloadAnchor : "-");
        return quiet == 20 && dm->viewPort.dx > 0 && dm->ValidPageNo(dm->CurrentPageNo());
    };
    SetWindowPos(win->hwndFrame, nullptr, 0, 0, 1350, 850, SWP_NOZORDER | SWP_NOACTIVATE);
    if (getenv("SUMATRA_TEST_REFLOW_POSITION")) {
        if (!settle() || dm->PageCount() < 16) return false;
        WindowTab* tab = win->CurrentTab();
        int page = std::min(41, dm->PageCount() / 2);
        dm->GoToPage(page, false);
        if (!settle()) return false;
        StrBuilder spoken;
        tab->readAloudHighlight = new ReadAloudHighlightMap{};
        if (!ReadAloudHighlightBuildFromDocument(dm, page, 0, page + 1, tab->readAloudHighlight, spoken) ||
            spoken.size() < 200)
            return false;
        tab->readAloudText = str::Dup(spoken.Get());
        tab->readAloudStartPage = page;
        tab->readAloudBuiltEndPage = page + 1;
        int at = 100;
        while ((spoken.Get()[at] & 0xc0) == 0x80) at++;
        tab->readAloudResumePos = at;
        AutoFreeStr firstLine;
        int cmds[] = {CmdSinglePageView, CmdEbookFontSizeIncrease, 0, CmdFacingView, CmdEbookFontSizeReset};
        for (int cmd : cmds) {
            if (cmd) {
                SendMessageW(win->hwndFrame, WM_COMMAND, cmd, 0);
            } else {
                extern void UpdateAfterEbookFontChange();
                str::ReplaceWithCopy(&gGlobalPrefs->eBookUI.cjkFontFamily, "KaiTi");
                gGlobalPrefs->eBookUI.overrideBookFont = true;
                ApplyEbookFontSettingsFromPrefs();
                UpdateAfterEbookFontChange();
            }
            if (cmd == CmdEbookFontSizeIncrease || cmd == CmdEbookFontSizeReset) Sleep(400);
            if (!settle()) return false;
            int pos = tab->readAloudResumePos;
            auto map = tab->readAloudHighlight;
            if (!map || pos < 0 || pos >= map->len || tab->readAloudLayoutStale) return false;
            auto loc = map->locs[pos];
            if (!tab->lastFontReloadAnchor) return false;
            if (!firstLine) firstLine.SetCopy(tab->lastFontReloadAnchor);
            if (!str::Eq(firstLine, tab->lastFontReloadAnchor)) return false;
            fprintf(report, "command=%d current=%d speech=%d at=%d,%d expected=%.15s actual=%.15s\n", cmd,
                    dm->CurrentPageNo(), loc.pageNo, loc.x, loc.y, spoken.Get() + at, tab->readAloudText + pos);
            if (!dm->ValidPageNo(loc.pageNo) || abs(dm->CurrentPageNo() - loc.pageNo) > 3 ||
                strncmp(spoken.Get() + at, tab->readAloudText + pos, 3) != 0)
                return false;
            PageTextUtf8 pageText = dm->GetEngine()->ExtractPageTextUtf8(loc.pageNo);
            bool matched = false;
            for (int j = 0; pageText.coords && j + 3 <= pageText.len; j++) {
                Rect r = pageText.coords[j];
                if (r.x == loc.x && r.y == loc.y && r.dx == loc.dx && r.dy == loc.dy &&
                    memcmp(pageText.text + j, spoken.Get() + at, 3) == 0) {
                    matched = true;
                    break;
                }
            }
            FreePageTextUtf8(&pageText);
            if (!matched) return false;
            extern bool TestReadAloudPlayingAnchor(WindowTab*, const char*, int);
            if (!TestReadAloudPlayingAnchor(tab, spoken.Get(), at)) return false;
        }
        return true;
    }
    SetSidebarVisibility(win, true, false);
    if (!settle() || !win->tocVisible) return false;
    int narrow = dm->totalViewPortSize.dx;
    SendMessageW(win->hwndFrame, WM_COMMAND, CmdToggleBookmarks, 0);
    if (!settle() || win->tocVisible || dm->totalViewPortSize.dx <= narrow) return false;
    int heights[2]{};
    int counts[2]{};
    for (int i = 0; i < 4; i++) {
        bool width = i % 2 == 0;
        int cmd = width ? CmdZoomFitWidthAndContinuous : CmdZoomFitPageAndSinglePage;
        SendMessageW(win->hwndFrame, WM_COMMAND, cmd, 0);
        if (!settle() || win->tocVisible ||
            dm->GetDisplayMode() != (width ? DisplayMode::Continuous : DisplayMode::SinglePage) ||
            dm->GetZoomVirtual() != (width ? kZoomFitWidth : kZoomFitPage) || dm->canvasSize.dx > dm->viewPort.dx + 1 ||
            (!width && dm->canvasSize.dy > dm->viewPort.dy + 1))
            return false;
        int slot = i % 2;
        if (width) {
            auto page = EbookReadestPageCurrent();
            if (!page.active || page.marginLeft > 16.01f || page.marginRight > 16.01f) return false;
            EngineBase* engine = dm->GetEngine();
            float coverage = 0;
            for (int n = 10; n <= std::min(30, dm->PageCount()); n++) {
                float w = (float)engine->PageMediabox(n).dx;
                if (w <= 0) continue;
                PageText data = engine->ExtractPageText(n);
                int left = (int)w, right = 0;
                for (int j = 0; data.coords && j < data.len; j++) {
                    Rect r = data.coords[j];
                    if (r.IsEmpty()) continue;
                    left = std::min(left, r.x);
                    right = std::max(right, r.x + r.dx);
                }
                FreePageText(&data);
                coverage = std::max(coverage, (right - left) / w);
            }
            fprintf(report, "text span %.1f%% of page width\n", coverage * 100);
            if (dm->PageCount() >= 30 && coverage < 0.85f) return false;
        }
        if (i >= 2 && (heights[slot] != dm->canvasSize.dy || counts[slot] != dm->PageCount())) return false;
        heights[slot] = dm->canvasSize.dy;
        counts[slot] = dm->PageCount();
    }
    return true;
}

static bool TestReadAloudPageCross(const Flags& flags, const char* reportPath) {
    if (flags.fileNames.Size() != 1) return false;
    FILE* report = fopen(reportPath, "w");
    if (!report) return false;
    defer {
        fclose(report);
    };
    LoadArgs args(flags.fileNames[0], nullptr);
    args.syncLoad = true;
    args.noSavePrefs = true;
    args.showWin = false;
    fprintf(report, "loading %s\n", flags.fileNames[0]);
    fflush(report);
    MainWindow* win = LoadDocument(&args);
    if (!win || !win->AsFixed()) return false;
    DisplayModel* dm = win->AsFixed();
    EngineMupdfSetReflowLoadWhenForeground(dm->GetEngine(), true);
    auto settle = [&]() {
        auto end = GetTickCount64() + 60000;
        int quiet = 0;
        while (GetTickCount64() < end && quiet < 20) {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
            dm = win->AsFixed();
            WindowTab* current = win->CurrentTab();
            quiet = !dm || !current || current->asyncLoadPending || current->holdPaintForFontReload ||
                            EngineIsProgressiveEbookLoading(dm->GetEngine())
                        ? 0
                        : quiet + 1;
            Sleep(10);
        }
        return dm && quiet == 20 && dm->PageCount() > 0;
    };
    SetWindowPos(win->hwndFrame, nullptr, 0, 0, 1350, 850, SWP_NOZORDER | SWP_NOACTIVATE);
    if (!settle()) {
        fprintf(report, "settle failed pages=%d\n", dm ? dm->PageCount() : -1);
        return false;
    }
    EngineBase* engine = dm->GetEngine();
    int pages = dm->PageCount();
    fprintf(report, "pages=%d current=%d\n", pages, dm->CurrentPageNo());
    if (pages < 14) {
        fprintf(report, "not enough pages\n");
        return false;
    }

    // Do not extract later pages first: read-aloud must load them itself.
    engine->ClearTextCache();
    StrBuilder cleaned;
    ReadAloudHighlightMap map{};
    bool built = ReadAloudHighlightBuildFromDocument(dm, 3, 0, 14, &map, cleaned);
    bool hasKanlai = str::Find(cleaned.Get(), "看来");
    bool hasJinxing = str::Find(cleaned.Get(), "进行");
    bool hasShangdi = str::Find(cleaned.Get(), "上帝");
    bool hasBaibanshuo = str::Find(cleaned.Get(), "白板说");
    fprintf(report, "build ok=%d cleaned=%d map=%d 看来=%d 进行=%d 上帝=%d 白板说=%d\n", built ? 1 : 0, cleaned.Size(),
            map.len, hasKanlai ? 1 : 0, hasJinxing ? 1 : 0, hasShangdi ? 1 : 0, hasBaibanshuo ? 1 : 0);
    bool ok = built && map.len == cleaned.Size() && hasKanlai && hasJinxing && hasShangdi && hasBaibanshuo;
    ReadAloudHighlightFree(&map);

    engine->ClearTextCache();
    StrBuilder page4;
    ReadAloudHighlightMap map4{};
    bool built4 = ReadAloudHighlightBuildFromDocument(dm, 4, 0, 4, &map4, page4);
    char* acc = str::Dup(page4.Get());
    ReadAloudHighlightMap accMap = map4;
    map4.locs = nullptr;
    map4.len = 0;
    map4.cap = 0;
    bool appendOk = built4 && ReadAloudHighlightAppendDocumentPages(dm, 5, 5, &accMap, &acc);
    bool appendJoin = acc && str::Find(acc, "看来");
    fprintf(report, "append ok=%d join看来=%d acc=%d map=%d\n", appendOk ? 1 : 0, appendJoin ? 1 : 0,
            acc ? str::Leni(acc) : 0, accMap.len);
    ok = ok && appendOk && appendJoin && acc && accMap.len == str::Leni(acc);
    ReadAloudHighlightFree(&accMap);
    str::Free(acc);
    fprintf(report, "%s\n", ok ? "PASS" : "FAIL");
    return ok;
}

static bool TestProgressiveEbookTabLayout(const Flags& flags, const char* reportPath) {
    FILE* report = fopen(reportPath, "w");
    if (!report) return false;
    defer {
        fclose(report);
    };
    if (flags.fileNames.Size() != 2) {
        fprintf(report, "Expected two documents, got %d\n", flags.fileNames.Size());
        return false;
    }
    LoadArgs ebookArgs(flags.fileNames[0], nullptr);
    ebookArgs.syncLoad = true;
    ebookArgs.showWin = false;
    ebookArgs.noSavePrefs = true;
    MainWindow* win = LoadDocument(&ebookArgs);
    if (!win || !win->AsFixed()) {
        fprintf(report, "Could not open the ebook\n");
        return false;
    }
    WindowTab* ebook = win->CurrentTab();
    DisplayModel* dm = win->AsFixed();
    bool wasLoading = EngineIsProgressiveEbookLoading(dm->GetEngine());
    LoadArgs chmArgs(flags.fileNames[1], win);
    chmArgs.syncLoad = true;
    chmArgs.showWin = false;
    chmArgs.noSavePrefs = true;
    MainWindow* chmWin = LoadDocument(&chmArgs);
    if (chmWin != win || win->CurrentTab() == ebook || !win->IsDocLoaded()) {
        fprintf(report, "Could not open the CHM in a second tab\n");
        return false;
    }
    WindowTab* chm = win->CurrentTab();
    fprintf(report, "Native CHM view: %s\n", win->AsChm() ? "yes" : "no");

    int switches = 0;
    for (; switches < 24; switches++) {
        SelectTabInWindow(ebook);
        if (win->CurrentTab() != ebook || !win->AsFixed() || !win->AsFixed()->ValidPageNo(win->ctrl->CurrentPageNo()))
            break;
        SelectTabInWindow(chm);
        if (win->CurrentTab() != chm || !win->IsDocLoaded()) break;
    }
    fprintf(report, "Progressive loading at open: %s\nCompleted switch pairs: %d\n", wasLoading ? "yes" : "no",
            switches);
    fflush(report);
    if (!wasLoading || switches != 24 || !win->AsChm()) return false;
    int tabCount = win->TabCount();
    CloseCurrentTab(win, false);
    bool closed =
        IsMainWindowValid(win) && win->TabCount() == tabCount - 1 && win->CurrentTab() == ebook && win->AsFixed();
    fprintf(report, "Close native CHM and return to ebook: %s\n", closed ? "PASS" : "FAIL");
    return closed;
}

static void DumpTxtStructureToc(FILE* report, EngineBase* engine, TocItem* item, int depth, int* total) {
    for (; item; item = item->next) {
        auto dest = item->GetPageDestination();
        int page = item->pageNo;
        if (engine->kind != kindEngineMobi) {
            page = EngineMupdfResolveLinkPageNo(engine, dest);
        } else if (page <= 0) {
            page = EngineEbookPageNoForTocFilePos(engine, EngineEbookParseTocLinkFilePos(engine, dest));
        }
        fprintf(report, "%d\t%d\t%s\n", depth, page, item->title ? item->title : "");
        if (page < 1 || page > engine->PageCount()) {
            ExitProcess(4);
        }
        ++*total;
        if (item->child) {
            DumpTxtStructureToc(report, engine, item->child, depth + 1, total);
        }
    }
}

static bool TestTextNoteIconAppearances(const char* reportPath) {
    FILE* report = fopen(reportPath, "w");
    if (!report) {
        return false;
    }
    bool ok = true;
    auto check = [&](bool condition, const char* label) {
        fprintf(report, "%s: %s\n", label, condition ? "PASS" : "FAIL");
        fflush(report);
        if (!condition) {
            ok = false;
        }
    };
    fz_context* ctx = fz_new_context_windows();
    pdf_document* doc = nullptr;
    pdf_obj* pageObj = nullptr;
    pdf_page* page = nullptr;
    fz_var(doc);
    fz_var(pageObj);
    fz_var(page);
    fz_try(ctx) {
        doc = pdf_create_document(ctx);
        pageObj = pdf_add_page(ctx, doc, {0, 0, 300, 200}, 0, nullptr, nullptr);
        pdf_insert_page(ctx, doc, -1, pageObj);
        page = pdf_load_page(ctx, doc, 0);
        const char* names[] = {"Comment", "Caret", "Help", "Insert", "Key", "NewParagraph", "Note", "Paragraph"};
        float red[3] = {1, 0, 0};
        for (int i = 0; i < (int)dimof(names); i++) {
            pdf_annot* annot = pdf_create_annot(ctx, page, PDF_ANNOT_TEXT);
            float x = 10.f + (float)(i % 4) * 40.f;
            float y = 20.f + (float)(i / 4) * 50.f;
            pdf_set_annot_rect(ctx, annot, {x, y, x + 22.f, y + 22.f});
            pdf_set_annot_icon_name(ctx, annot, names[i]);
            pdf_set_annot_color(ctx, annot, 3, red);
            if (i == 0) {
                pdf_set_annot_opacity(ctx, annot, 0.5f);
            }
            pdf_update_annot(ctx, annot);
            pdf_obj* ap = pdf_dict_getp(ctx, pdf_annot_obj(ctx, annot), "AP/N");
            fz_buffer* contents = ap ? pdf_load_stream(ctx, ap) : nullptr;
            const char* text = contents ? (const char*)fz_string_from_buffer(ctx, contents) : "";
            bool hasPath = text && (strstr(text, " m") || strstr(text, "\nm"));
            // "15.3" is the old plate corner radius. Match it as its own number:
            // flattened arcs contain values such as 15.38, which are not that plate.
            bool oldPlate = text && (strstr(text, "15.3 ") || strstr(text, "15.3\n") || strstr(text, " re"));
            bool colored = text && (strstr(text, "1 0 0 RG") || strstr(text, "1 0 0 rg"));
            bool painted = false;
            if (text && str::Eq(names[i], "Insert")) {
                painted = strstr(text, "\nf") || strstr(text, " f");
            } else if (text) {
                painted = strstr(text, "\nS") || strstr(text, " S");
            }
            const char* stored = pdf_annot_icon_name(ctx, annot);
            bool iconOk = ap && hasPath && !oldPlate && colored && painted && stored && str::Eq(stored, names[i]) &&
                          pdf_annot_type(ctx, annot) == PDF_ANNOT_TEXT;
            if (!iconOk) {
                fprintf(report, "  path=%d plate=%d color=%d paint=%d name=%s type=%d\n  stream:\n%s\n", hasPath,
                        oldPlate, colored, painted, stored ? stored : "(null)", (int)pdf_annot_type(ctx, annot),
                        text ? text : "");
            }
            check(iconOk, names[i]);
            if (i == 0 && ap) {
                pdf_obj* res = pdf_dict_get(ctx, ap, PDF_NAME(Resources));
                pdf_obj* ca = pdf_dict_getp(ctx, res, "ExtGState/H/CA");
                check(ca && fabsf(pdf_to_real(ctx, ca) - 0.5f) < 0.01f, "Comment opacity once");
            }
            fz_pixmap* pix = pdf_new_pixmap_from_annot(ctx, annot, fz_scale(4, 4), fz_device_rgb(ctx), nullptr, 1);
            bool clearCorner = false;
            bool hasInk = false;
            if (pix && pix->n == 4 && pix->w > 2 && pix->h > 2) {
                u8* corner = pix->samples;
                clearCorner = corner[3] == 0;
                for (int p = 0; p < pix->w * pix->h; p++) {
                    if (pix->samples[p * 4 + 3] > 0) {
                        hasInk = true;
                        break;
                    }
                }
            }
            char label[64];
            snprintf(label, sizeof(label), "%s transparent", names[i]);
            check(clearCorner && hasInk, label);
            fz_drop_pixmap(ctx, pix);
            fz_drop_buffer(ctx, contents);
        }
        pdf_annot* caret = pdf_create_annot(ctx, page, PDF_ANNOT_CARET);
        pdf_set_annot_rect(ctx, caret, {200, 20, 222, 42});
        pdf_set_annot_color(ctx, caret, 3, red);
        pdf_update_annot(ctx, caret);
        pdf_obj* caretAp = pdf_dict_getp(ctx, pdf_annot_obj(ctx, caret), "AP/N");
        fz_buffer* caretBuf = caretAp ? pdf_load_stream(ctx, caretAp) : nullptr;
        const char* caretText = caretBuf ? (const char*)fz_string_from_buffer(ctx, caretBuf) : "";
        check(pdf_annot_type(ctx, caret) == PDF_ANNOT_CARET, "caret subtype");
        bool caretOk = caretText && strstr(caretText, " m") && (strstr(caretText, "\nS") || strstr(caretText, " S")) &&
                       !strstr(caretText, "15.3 ") && !strstr(caretText, "15.3\n") && !strstr(caretText, " re");
        if (!caretOk) {
            fprintf(report, "  caret stream:\n%s\n", caretText ? caretText : "");
        }
        check(caretOk, "caret appearance");
        fz_drop_buffer(ctx, caretBuf);
        char pngPath[1024];
        snprintf(pngPath, sizeof(pngPath), "%s.page.png", reportPath);
        fz_pixmap* pagePix = fz_new_pixmap_from_page(ctx, (fz_page*)page, fz_scale(4, 4), fz_device_rgb(ctx), 0);
        fz_save_pixmap_as_png(ctx, pagePix, pngPath);
        fz_drop_pixmap(ctx, pagePix);
    }
    fz_always(ctx) {
        pdf_drop_page(ctx, page);
        pdf_drop_obj(ctx, pageObj);
        pdf_drop_document(ctx, doc);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        check(false, "exception");
    }
    fz_drop_context_windows(ctx);
    fprintf(report, "SUMMARY %s\n", ok ? "PASS" : "FAIL");
    fclose(report);
    return ok;
}

void TestRenderPage(const Flags& i) {
    if (const char* reportPath = getenv("SUMATRA_TEST_TEXT_ICONS")) {
        bool ok = TestTextNoteIconAppearances(reportPath);
        ExitProcess(ok ? 0 : 1);
    }
    if (const char* reportPath = getenv("SUMATRA_TEST_WINDOW_COMPARE")) {
        FILE* report = fopen(reportPath, "w");
        if (!report) {
            ExitProcess(1);
        }
        bool ok = WindowCompareRunTests(report);
        fclose(report);
        ExitProcess(ok ? 0 : 1);
    }
    if (const char* reportPath = getenv("SUMATRA_TEST_TXT_STRUCTURE")) {
        FILE* report = fopen(reportPath, "w");
        if (!report) {
            ExitProcess(1);
        }
        if (i.fileNames.Size() != 1) {
            fclose(report);
            ExitProcess(1);
        }
        auto* engine = CreateEngineFromFile(i.fileNames[0], nullptr, true);
        if (!engine) {
            fclose(report);
            ExitProcess(2);
        }
        EngineMupdfSetReflowLoadWhenForeground(engine, true);
        auto end = GetTickCount64() + 30000;
        while (EngineIsProgressiveEbookLoading(engine) && GetTickCount64() < end) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
            Sleep(10);
        }
        if (EngineIsProgressiveEbookLoading(engine)) {
            fclose(report);
            ExitProcess(3);
        }
        auto* toc = engine->GetToc();
        int total = 0;
        DumpTxtStructureToc(report, engine, toc && toc->root ? toc->root->child : nullptr, 0, &total);
        fprintf(report, "total %d\n", total);
        fclose(report);
        ExitProcess(0);
    }
    if (const char* path = getenv("SUMATRA_TEST_WORD_LOOKUP_LAYOUT")) {
        extern bool TestWordLookupSenseLayout(FILE*);
        FILE* report = fopen(path, "w");
        if (!report) ExitProcess(1);
        bool ok = TestWordLookupSenseLayout(report);
        fclose(report);
        ExitProcess(ok ? 0 : 1);
    }
    if (const char* report = getenv("SUMATRA_TEST_EPUB_FIT")) {
        ExitProcess(TestEpubFit(i, report) ? 0 : 1);
    }
    if (const char* report = getenv("SUMATRA_TEST_READALOUD_PAGECROSS")) {
        ExitProcess(TestReadAloudPageCross(i, report) ? 0 : 1);
    }
    if (const char* report = getenv("SUMATRA_TEST_KF8_VIEWPORT")) {
        ExitProcess(TestKf8Viewport(i, report) ? 0 : 1);
    }
    if (const char* report = getenv("SUMATRA_TEST_PROGRESSIVE_EBOOK_TAB_LAYOUT")) {
        ExitProcess(TestProgressiveEbookTabLayout(i, report) ? 0 : 1);
    }
    if (const char* report = getenv("SUMATRA_TEST_CHM_WARM_THEME")) {
        ExitProcess(TestChmWarmTheme(i, report) ? 0 : 1);
    }
    if (const char* report = getenv("SUMATRA_TEST_GLYPH_ONLY_OCR")) {
        ExitProcess(TestGlyphOnlyAutoOcr(i, report) ? 0 : 1);
    }
    if (const char* report = getenv("SUMATRA_TEST_EBOOK_FONT_MODES")) {
        ExitProcess(TestEbookFontModes(i, report) ? 0 : 1);
    }
    if (const char* report = getenv("SUMATRA_TEST_OCR_IMAGE_LINKS")) {
        ExitProcess(TestOcrImageLinks(i, report) ? 0 : 1);
    }
    if (const char* report = getenv("SUMATRA_TEST_TOC_LOCATE")) {
        ExitProcess(TestLocateCurrentChapter(i, report) ? 0 : 1);
    }
    if (const char* folder = getenv("SUMATRA_TEST_FREETEXT_BORDER")) {
        ExitProcess(TestFreeTextBorderColor(i, folder) ? 0 : 1);
    }
    if (const char* folder = getenv("SUMATRA_TEST_EPUB_UNDERLINE")) {
        ExitProcess(TestEpubUnderline(i, folder) ? 0 : 1);
    }
    if (const char* outputPath = getenv("SUMATRA_TEST_GLYPH_COORDS")) {
        if (i.fileNames.IsEmpty()) ExitProcess(1);
        EngineBase* engine = CreateEngineFromFile(i.fileNames[0], nullptr, true);
        if (!engine) ExitProcess(1);
        int len = 0;
        Rect* coords = nullptr;
        const WCHAR* text = engine->GetTextForPage(1, &len, &coords);
        FILE* report = fopen(outputPath, "w");
        if (!report || !text || !coords) ExitProcess(1);
        TextSelection selection(engine);
        for (int n = 0; n < len; n++) {
            Rect r = coords[n];
            fprintf(report, "%d %04x %d %d %d %d\n", n, (unsigned)text[n], r.x, r.y, r.dx, r.dy);
        }
        PageTextUtf8 utf8 = engine->ExtractPageTextUtf8(1);
        for (int n = 0; n < utf8.len; n++) {
            Rect r = utf8.coords[n];
            fprintf(report, "U %d %02x %d %d %d %d\n", n, (unsigned char)utf8.text[n], r.x, r.y, r.dx, r.dy);
        }
        FreePageTextUtf8(&utf8);
        int failures = 0;
        if (const char* pointsPath = getenv("SUMATRA_TEST_GLYPH_POINTS")) {
            FILE* points = fopen(pointsPath, "r");
            if (!points) ExitProcess(1);
            unsigned expected;
            float x, y;
            while (fscanf(points, "%x %f %f", &expected, &x, &y) == 3) {
                int glyph = selection.GlyphIndexAt(1, x, y);
                unsigned actual = glyph >= 0 && glyph < len ? text[glyph] : 0;
                failures += actual != expected;
                fprintf(report, "P %04x %04x %.3f %.3f\n", expected, actual, x, y);
            }
            fclose(points);
        }
        fclose(report);
        SafeEngineRelease(&engine);
        ExitProcess(failures ? 1 : 0);
    }
    if (i.showConsole) {
        RedirectIOToConsole();
    }
    if (const char* outputDir = getenv("SUMATRA_TEST_ANNOTATION_UI")) {
        if (i.fileNames.IsEmpty()) ExitProcess(1);
        LoadArgs args(i.fileNames[0], nullptr);
        args.syncLoad = true;
        args.showWin = false;
        args.noSavePrefs = true;
        MainWindow* win = LoadDocument(&args);
        if (!win || !win->CurrentTab() || !win->AsFixed()) ExitProcess(1);
        bool ok = EbookAnnotationsSupported(win->CurrentTab()) ? TestEbookRectangleTools(win, outputDir)
                                                               : TestPdfAnnotationAppearance(win, outputDir);
        ExitProcess(ok ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_PDF_ANNOTATIONS")) {
        ExitProcess(TestPdfAnnotationGeometry(i) ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_TEXT_MARKUP")) {
        TestTextMarkupOverlay();
        return;
    }
    if (getenv("SUMATRA_TEST_MENU_FONTS")) {
        bool ok = TestMenuBarFontInvalidation();
        printf("Menu fonts after settings reload: %s\n", ok ? "PASS" : "FAIL");
        fflush(stdout);
        ExitProcess(ok ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_CUSTOM_TOC")) {
        ExitProcess(TestCustomTreeView() ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_CANVAS_SCROLLBARS")) {
        ExitProcess(TestCanvasScrollbars() ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_DIALOG_LISTS")) {
        ExitProcess(TestDialogListScrollbars() ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_CUSTOM_IME")) {
        ExitProcess(TestCustomImeComposition() ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_IME_UI")) {
        if (getenv("SUMATRA_TEST_IME_WUBI")) {
            // Test-process-only activation of the already-installed profile.
            ActivateKeyboardLayout(LoadKeyboardLayoutW(L"00000804", KLF_NOTELLSHELL), 0);
            ITfInputProcessorProfileMgr* profiles = nullptr;
            HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                          IID_ITfInputProcessorProfileMgr, (void**)&profiles);
            if (SUCCEEDED(hr)) {
                CLSID service{};
                GUID profile{};
                CLSIDFromString(L"{6A498709-E00B-4C45-A018-8F9E4081AE40}", &service);
                CLSIDFromString(L"{82590C13-F4DD-44F4-BA1D-8667246FDF8E}", &profile);
                hr = profiles->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, 0x0804, service, profile, nullptr,
                                               TF_IPPMF_FORPROCESS);
                profiles->Release();
            }
            printf("CustomIme Wubi test profile activation=%08lx\n", hr);
            fflush(stdout);
        }
        Dialog_ChangeLanguge(nullptr, "en");
        ExitProcess(0);
    }
    if (getenv("SUMATRA_TEST_CUSTOM_LISTS")) {
        ExitProcess(TestCustomLists() ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_CUSTOM_LIST_UI")) {
        Dialog_Settings(nullptr, gGlobalPrefs);
        ExitProcess(0);
    }
    if (getenv("SUMATRA_TEST_SHORTCUT_OPTIONS")) {
        ExitProcess(TestShortcutOptions() ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_READING_LAYOUT")) {
        ExitProcess(TestReadingPageLayout() ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_LIGHT_THEMES")) {
        char* saved = str::Dup(gGlobalPrefs->theme);
        char* savedMode = str::Dup(gGlobalPrefs->documentColorMode);
        str::ReplaceWithCopy(&gGlobalPrefs->documentColorMode, "theme");
        bool ok = GetThemeCount() >= 8 && str::Eq(GetThemeName(2), "Light-Paper") &&
                  str::Eq(GetThemeName(3), "Light-Green") && str::Eq(GetThemeName(4), "Light-Mist") &&
                  str::Eq(GetThemeName(5), "Light-Custom") && str::Eq(GetThemeName(6), "Dark-Dracula") &&
                  !IsDarkThemeIndex(2) && !IsDarkThemeIndex(3) && !IsDarkThemeIndex(4) && !IsDarkThemeIndex(5) &&
                  IsDarkThemeIndex(6);
        SetTheme("Light-White");
        ok = ThemeUsesOriginalPageColors() && ThemeFrameBorderColor() == RGB(0x8a, 0x8a, 0x8a) && ok;
        COLORREF pageBg = 0;
        SetTheme("Light-Paper");
        ThemePageRenderColors(pageBg);
        ok = !ThemeUsesOriginalPageColors() && ThemeUsesEyeCareChrome() && pageBg == RGB(0xf7, 0xf2, 0xe8) && ok;
        SetTheme("Light-Green");
        ThemePageRenderColors(pageBg);
        ok = pageBg == RGB(0xe9, 0xf2, 0xe4) && ThemeWindowTextColor() == RGB(0x2d, 0x3a, 0x2f) && ok;
        SetTheme("Light-Mist");
        ThemePageRenderColors(pageBg);
        ok = pageBg == RGB(0xf3, 0xf5, 0xf6) && ThemeWindowTextColor() == RGB(0x2f, 0x35, 0x39) && ok;
        SetTheme(saved ? saved : "Light-Warm");
        str::ReplaceWithCopy(&gGlobalPrefs->documentColorMode, savedMode);
        free(saved);
        free(savedMode);
        ExitProcess(ok ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_WARM_WARNINGS")) ExitProcess(TestWarmWarnings() ? 0 : 1);
    if (getenv("SUMATRA_TEST_MESSAGE_BOX")) {
        InitAppMessageBoxTheme();
        ExitProcess(
            AppMessageBoxW(nullptr, L"文本生成: 通过\n图片识别: 通过", L"AI 目录", MB_OK | MB_ICONINFORMATION) == IDOK
                ? 0
                : 1);
    }
    if (getenv("SUMATRA_TEST_CANVAS_MODES")) {
        ExitProcess(TestCanvasScrollbarModeChanges(i) ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_AI_CHAT")) {
        bool ok = TestAskAiChatLayout();
        ok = TestReadAloudBarDpiFonts() && ok;
        printf("AI chat layout: %s\n", ok ? "PASS" : "FAIL");
        fflush(stdout);
        ExitProcess(ok ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_IMAGE_EDIT")) {
        bool ok = TestImageEditWindow();
        printf("Image export/crop: %s\n", ok ? "PASS" : "FAIL");
        fflush(stdout);
        ExitProcess(ok ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_REGION_EXPORT")) {
        ExitProcess(TestRegionExport(i) ? 0 : 1);
    }
    if (getenv("SUMATRA_TEST_TOOLBAR_OVERFLOW")) {
        ExitProcess(TestResponsiveToolbar(i) ? 0 : 1);
    }

    FILE* bench = fopen("c:\\src\\sumatrapdf\\out\\dbg64\\render_bench.txt", "w");
    if (!bench) {
        bench = fopen("c:\\src\\sumatrapdf\\_toc_bench\\render_bench.txt", "w");
    }
    if (!bench) {
        logfa("TestRenderPage: failed to open bench file\n");
    }
    auto diag = [&](const char* line) {
        printf("%s", line);
        logfa("%s", line);
        if (bench) {
            fputs(line, bench);
            fflush(bench);
        }
    };

    if (i.pageNumber < 1) {
        diag("pageNumber invalid (use -render N file.pdf)\n");
        if (bench) {
            fclose(bench);
        }
        return;
    }
    auto files = i.fileNames;
    if (files.Size() == 0) {
        diag("no file provided\n");
        if (bench) {
            fclose(bench);
        }
        return;
    }

    // Prefer setting the theme index without full UI refresh (no main windows in -render).
    // For border visual dumps, force a light theme so black table borders are visible.
    if (getenv("SUMATRA_DUMP_RENDER_BMP") || getenv("SUMATRA_DUMP_RENDER_TGA")) {
        SetTheme("Light");
    } else if (getenv("SUMATRA_DUMP_DARK_BMP")) {
        const char* dumpTheme = getenv("SUMATRA_DUMP_DARK_THEME");
        SetTheme(dumpTheme && dumpTheme[0] ? dumpTheme : "Dark-Dracula");
        SetPdfDocumentColorMode(PdfDocumentColorMode::Auto);
        // Default Tone (soft-mask diagrams). SUMATRA_DUMP_IMAGE_DARK=auto|original for cutout checks.
        PdfImageDarkStrategy dumpImg = PdfImageDarkStrategy::Tone;
        if (const char* imgDark = getenv("SUMATRA_DUMP_IMAGE_DARK")) {
            if (str::EqI(imgDark, "auto")) {
                dumpImg = PdfImageDarkStrategy::Auto;
            } else if (str::EqI(imgDark, "original")) {
                dumpImg = PdfImageDarkStrategy::Original;
            }
        }
        SetPdfImageDarkStrategy(dumpImg);
    } else {
        SetTheme("Dark-Black");
    }
    if (!getenv("SUMATRA_DUMP_DARK_BMP")) {
        SetPdfDocumentColorMode(PdfDocumentColorMode::Auto);
    }
    (void)PdfDarkModeBuildPalette();

    float zoom = 1.f; // RenderPage expects scale (1 = 100%), not virtual zoom percent
    if (i.startZoom != kInvalidZoom) {
        // CLI -zoom is virtual percent (e.g. 50 or 50%); convert to render scale.
        zoom = i.startZoom >= 1.f ? (i.startZoom / 100.f) : i.startZoom;
        if (zoom < 0.05f) {
            zoom = 0.05f;
        }
        if (zoom > 4.f) {
            zoom = 4.f;
        }
    }
    for (auto fileName : files) {
        diag(str::FormatTemp("rendering page %d for '%s', zoom: %.2f\n", i.pageNumber, fileName, zoom));
        bool testKf8 = getenv("SUMATRA_TEST_KF8_EPUB") != nullptr;
        if (auto strategy = getenv("SUMATRA_TEST_EBOOK_IMAGES")) {
            SetTheme("Dark-Black");
            SetPdfDocumentColorMode(PdfDocumentColorMode::Auto);
            str::ReplaceWithCopy(&gGlobalPrefs->documentImageDarkStrategy, strategy);
        }
        if (testKf8) {
            if (auto theme = getenv("SUMATRA_TEST_KF8_THEME")) SetTheme(theme);
            if (auto size = getenv("SUMATRA_TEST_KF8_SIZE")) {
                gGlobalPrefs->eBookUI.defaultFontSize = (float)atoi(size);
                gGlobalPrefs->eBookUI.fontSize = (float)atoi(size);
            }
        }
        auto engine = testKf8 ? TestKf8Epub(fileName, bench) : CreateEngineFromFile(fileName, nullptr, true);
        if (engine == nullptr) {
            diag("failed to create engine\n");
            continue;
        }
        EngineMupdfEnsureFollowThemeProbeDone(engine);
        int pageNo = i.pageNumber;
        if (testKf8) {
            auto tmp = GetTempFilePathTemp("kf8");
            bool saved = tmp && engine->SaveFileAs(tmp);
            auto original = file::ReadFile(fileName);
            auto copy = saved ? file::ReadFile(tmp) : ByteSlice();
            bool same = !original.empty() && original.size() == copy.size() &&
                        !memcmp(original.data(), copy.data(), copy.size());
            original.Free();
            copy.Free();
            if (tmp) file::Delete(tmp);
            auto clone = engine->Clone();
            bool reopened = clone && str::Eq(clone->FilePath(), fileName) && clone->PageCount() > 0;
            SafeEngineRelease(&clone);
            diag(str::FormatTemp("  KF8 save identical=%d clone=%d\n", same, reopened));
        }
        if (str::EndsWithI(fileName, ".azw3") || str::EndsWithI(fileName, ".mobi")) {
            diag(str::FormatTemp("  %s engine=%s ext=%s\n", str::EndsWithI(fileName, ".mobi") ? "MOBI" : "AZW3",
                                 engine->kind, engine->defaultExt));
            if (engine->kind == kindEngineMupdf) EngineMupdfSetReflowLoadWhenForeground(engine, true);
        }
        auto deadline = GetTickCount64() + 30000;
        while (pageNo > engine->PageCount() && EngineIsProgressiveEbookLoading(engine) && GetTickCount64() < deadline) {
            Sleep(10);
        }
        if (pageNo < 1 || pageNo > engine->PageCount()) {
            diag(str::FormatTemp("invalid page number %d (document has %d pages)\n", pageNo, engine->PageCount()));
            SafeEngineRelease(&engine);
            continue;
        }
        if (str::EndsWithI(fileName, ".epub") && getenv("SUMATRA_TEST_EPUB_NOTES") && engine->kind == kindEngineMupdf) {
            EngineMupdfSetReflowLoadWhenForeground(engine, true);
            while (EngineIsProgressiveEbookLoading(engine) && GetTickCount64() < deadline) {
                Sleep(10);
            }
            int previews = 0, returns = 0;
            for (int p = 1; p <= engine->PageCount(); p++) {
                auto links = EngineMupdfGetPageElementsForExtraction(engine, p);
                for (auto el : links) {
                    auto dest = el->AsLink();
                    if (!dest) {
                        continue;
                    }
                    auto note = EngineMupdfNotePreview(engine, dest);
                    if (!note || !*note) {
                        continue;
                    }
                    previews++;
                    int target = EngineMupdfResolveLinkPageNo(engine, el->AsLink());
                    if (target <= 0 || target > engine->PageCount()) {
                        continue;
                    }
                    for (auto back : EngineMupdfGetPageElementsForExtraction(engine, target)) {
                        if (!back->AsLink()) {
                            continue;
                        }
                        // The citation itself is also on this page when the note
                        // fits beside it. Only a link that is not another note
                        // counts as the return to the citation.
                        if (EngineMupdfNotePreview(engine, back->AsLink())) {
                            continue;
                        }
                        if (EngineMupdfResolveLinkPageNo(engine, back->AsLink()) == p) {
                            returns++;
                            break;
                        }
                    }
                }
            }
            diag(str::FormatTemp("  EPUB previews=%d returns=%d\n", previews, returns));
            if (str::Find(fileName, "epub-notes-test") && (previews != 2 || returns != 2)) {
                diag("  EPUB notes FAIL\n");
            }
        }
        if (str::EndsWithI(fileName, ".epub") && getenv("SUMATRA_TEST_EPUB_WIDOW") && engine->kind == kindEngineMupdf) {
            EngineMupdfSetReflowLoadWhenForeground(engine, true);
            while (EngineIsProgressiveEbookLoading(engine) && GetTickCount64() < deadline) {
                Sleep(10);
            }
            int widows = 0;
            int pages = engine->PageCount();
            for (int p = 1; p <= pages; p++) {
                auto data = engine->ExtractPageText(p);
                WCHAR first[160];
                int n = 0;
                float lineY = -1;
                for (int j = 0; data.coords && j < data.len; j++) {
                    if (str::IsWs(data.text[j]) || data.coords[j].dy <= 0) {
                        continue;
                    }
                    if (lineY < 0) {
                        lineY = data.coords[j].y;
                    }
                    if (data.coords[j].y > lineY + data.coords[j].dy / 2) {
                        break;
                    }
                    if (n + 1 < dimof(first)) {
                        first[n++] = data.text[j];
                    }
                }
                first[n] = 0;
                bool paraEnd = str::Find(first, L"PARAEND") != nullptr;
                bool paraStart = str::Find(first, L"PARASTART") != nullptr;
                if (p > 1 && paraEnd && !paraStart) {
                    widows++;
                }
                FreePageText(&data);
            }
            diag(str::FormatTemp("  EPUB widows=%d pages=%d\n", widows, pages));
            if (str::Find(fileName, "epub-widow-test") && (pages < 2 || widows != 0)) {
                diag("  EPUB widow FAIL\n");
            }
        }
        if (engine->kind == kindEngineMobi && getenv("SUMATRA_TEST_MOBI_NOTES")) {
            while (EngineIsProgressiveEbookLoading(engine) && GetTickCount64() < deadline) Sleep(10);
            if (EngineIsProgressiveEbookLoading(engine)) {
                diag("  MOBI note scan timeout\n");
            } else {
                int previews = 0, returns = 0;
                for (auto el : engine->GetElements(pageNo)) {
                    if (!el->Is(kindPageElementDest) || !EngineMobiNotePreview(engine, el->AsLink())) continue;
                    previews++;
                    int pos = EngineEbookParseTocLinkFilePos(engine, el->AsLink());
                    int target = EngineEbookPageNoForTocFilePos(engine, pos);
                    if (target <= 0 || target > engine->PageCount() || target == pageNo) continue;
                    for (auto back : engine->GetElements(target)) {
                        if (!back->Is(kindPageElementDest)) continue;
                        int ref = EngineEbookParseTocLinkFilePos(engine, back->AsLink());
                        if (ref >= 0 && EngineEbookPageNoForTocFilePos(engine, ref) == pageNo) {
                            returns++;
                            break;
                        }
                    }
                }
                diag(str::FormatTemp("  MOBI previews=%d returns=%d\n", previews, returns));
                if (getenv("SUMATRA_TEST_MOBI_TEXT")) {
                    for (int page = 1; page <= engine->PageCount(); page++) {
                        auto extracted = engine->ExtractPageTextUtf8(page);
                        diag(str::FormatTemp("  MOBI text begin %d\n", page));
                        if (extracted.text) diag(extracted.text);
                        diag("\n  MOBI text end\n");
                        FreePageTextUtf8(&extracted);
                    }
                }
            }
        }
        RenderPageArgs args(pageNo, zoom, 0);
        i64 tLight0 = GetTickCount64();
        auto bmpLight = engine->RenderPage(args);
        i64 lightMs = (i64)(GetTickCount64() - tLight0);
        diag(str::FormatTemp("  light RenderPage ms=%lld bmp=%d", lightMs, bmpLight ? 1 : 0));
        if (bmpLight) {
            Size sz = bmpLight->GetSize();
            diag(str::FormatTemp(" size=%dx%d\n", sz.dx, sz.dy));
            const char* dumpPath = getenv("SUMATRA_DUMP_RENDER_BMP");
            if (!dumpPath || !dumpPath[0]) {
                dumpPath = getenv("SUMATRA_DUMP_RENDER_TGA");
            }
            if (dumpPath && dumpPath[0]) {
                ByteSlice img = SerializeBitmap(bmpLight->GetBitmap());
                if (!img.data() || img.size() == 0) {
                    if (img.data()) {
                        img.Free();
                    }
                    img = tga::SerializeBitmap(bmpLight->GetBitmap());
                }
                if (img.data() && img.size() > 0) {
                    bool ok = file::WriteFile(dumpPath, img);
                    diag(str::FormatTemp("  dumped image %s ok=%d bytes=%zu\n", dumpPath, ok ? 1 : 0, img.size()));
                    img.Free();
                } else {
                    diag("  dump image serialize failed\n");
                }
            }
            if (getenv("SUMATRA_RENDER_EXIT_AFTER_DUMP")) {
                diag("  SUMATRA_RENDER_EXIT_AFTER_DUMP set; exiting\n");
                SafeEngineRelease(&engine);
                return;
            }
        } else {
            diag("\n");
        }
        delete bmpLight;

        DarkModeProfile darkProfile;
        BuildViewDarkModeProfile(engine, &darkProfile);
        diag(str::FormatTemp("  docClass=%d pageProbe=%s(%d) mode=%s soft=%.2f\n",
                             EngineMupdfGetFollowThemeDocClass(engine),
                             FollowThemePageProbeLabel(EngineMupdfGetFollowThemePageProbe(engine, pageNo)),
                             EngineMupdfGetFollowThemePageProbe(engine, pageNo), PageColorModeLabel(darkProfile.mode),
                             darkProfile.options.preserveImagePaperSoftening));
        if (darkProfile.mode != PageColorMode::Normal) {
            args.darkProfile = &darkProfile;
        }
        i64 t0 = GetTickCount64();
        auto bmp = engine->RenderPage(args);
        i64 renderMs = (i64)(GetTickCount64() - t0);
        if (bmp) {
            Size sz = bmp->GetSize();
            diag(str::FormatTemp("  dark RenderPage ms=%lld size=%dx%d\n", renderMs, sz.dx, sz.dy));
        } else {
            diag(str::FormatTemp("  dark RenderPage ms=%lld\n", renderMs));
        }
        i64 tWarm0 = GetTickCount64();
        auto bmpWarm = engine->RenderPage(args);
        i64 warmMs = (i64)(GetTickCount64() - tWarm0);
        diag(str::FormatTemp("  dark RenderPage again ms=%lld\n", warmMs));
        delete bmpWarm;
        if (bmp == nullptr) {
            diag("failed to render page\n");
        } else if (DarkModeProfileUsesLegacyPostProcess(args.darkProfile)) {
            COLORREF bgCol = args.darkProfile ? args.darkProfile->pageBackground : 0;
            COLORREF textCol = args.darkProfile ? args.darkProfile->foreground : ThemePageRenderColors(bgCol, true);
            COLORREF linkCol = args.darkProfile ? args.darkProfile->linkColor : ThemeWindowLinkColor();
            Vec<Rect> skipRects;
            Vec<Rect>* skipRectsPtr = nullptr;
            bool preserve = args.darkProfile ? (args.darkProfile->mode == PageColorMode::PreserveImages)
                                             : GetPreservePdfImagesInDarkMode();
            if (preserve) {
                Size bmpSize = bmp->GetSize();
                RectF pageRect = engine->PageMediabox(pageNo);
                engine->GetBitmapRecolorSkipRects(pageNo, zoom, 0, pageRect, bmpSize, skipRects);
                if (skipRects.Size() > 0) {
                    skipRectsPtr = &skipRects;
                }
            }
            UpdateBitmapColors(bmp->GetBitmap(), textCol, bgCol, linkCol, skipRectsPtr);
            PrintBitmapLuminanceStats(bmp, skipRectsPtr);
        } else if (bmp) {
            diag(str::FormatTemp("  afterRender pageProbe=%s(%d)\n",
                                 FollowThemePageProbeLabel(EngineMupdfGetFollowThemePageProbe(engine, pageNo)),
                                 EngineMupdfGetFollowThemePageProbe(engine, pageNo)));
            const char* darkDump = getenv("SUMATRA_DUMP_DARK_BMP");
            if (darkDump && darkDump[0]) {
                ByteSlice img = SerializeBitmap(bmp->GetBitmap());
                if (!img.data() || img.size() == 0) {
                    if (img.data()) {
                        img.Free();
                    }
                    img = tga::SerializeBitmap(bmp->GetBitmap());
                }
                if (img.data() && img.size() > 0) {
                    bool ok = file::WriteFile(darkDump, img);
                    diag(str::FormatTemp("  dumped dark image %s ok=%d bytes=%zu\n", darkDump, ok ? 1 : 0, img.size()));
                    img.Free();
                }
            }
        }
        delete bmp;
        int nPages = engine->PageCount();
        int flipMax = nPages < 5 ? nPages : 5;
        for (int p = 1; p <= flipMax; p++) {
            if (p == pageNo) {
                continue;
            }
            RenderPageArgs flipLight(p, zoom, 0);
            i64 tFlipL = GetTickCount64();
            auto bmpL = engine->RenderPage(flipLight);
            i64 flipLightMs = (i64)(GetTickCount64() - tFlipL);
            delete bmpL;
            RenderPageArgs flipDark(p, zoom, 0);
            flipDark.darkProfile = args.darkProfile;
            i64 tFlipD = GetTickCount64();
            auto bmpD = engine->RenderPage(flipDark);
            i64 flipDarkMs = (i64)(GetTickCount64() - tFlipD);
            delete bmpD;
            diag(str::FormatTemp("  flip p%d light=%lldms dark=%lldms\n", p, flipLightMs, flipDarkMs));
        }
        SafeEngineRelease(&engine);
    }
    if (bench) {
        fclose(bench);
    }
}
static void extractPageText(EngineBase* engine, int pageNo) {
    PageTextUtf8 pageText = engine->ExtractPageTextUtf8(pageNo);
    if (!pageText.text) {
        return;
    }
    TempStr s = str::ReplaceTemp(pageText.text, "\n", "_");
    printf("text on page %d: '", pageNo);
    // print characters as hex because I don't know what kind of locale-specific mangling
    // printf() might do
    int idx = 0;
    while (s[idx] != 0) {
        char c = s[idx++];
        printf("%02x ", (u8)c);
    }
    printf("'\n");
    FreePageTextUtf8(&pageText);
}

static int CountMatchesFindNext(EngineBase* engine, const WCHAR* term, Vec<u64>* positions = nullptr,
                                bool wholeWord = false) {
    TextSearch ts(engine);
    ts.SetMatchWholeWord(wholeWord);
    int n = 0;
    if (ts.FindFirst(1, term)) {
        n++;
        if (positions) {
            positions->Append(((u64)(u32)ts.startPage << 32) | (u32)ts.startGlyph);
        }
        while (ts.FindNext()) {
            n++;
            if (positions) {
                positions->Append(((u64)(u32)ts.startPage << 32) | (u32)ts.startGlyph);
            }
        }
    }
    return n;
}

static void CollectMatchPositions(EngineBase* engine, const WCHAR* term, Vec<u64>& positions, bool wholeWord = false) {
    TextSearch ts(engine);
    ts.SetMatchWholeWord(wholeWord);
    ts.SetText(term);
    ts.SyncPageCount();
    for (int pageNo = 1; pageNo <= ts.nPages; pageNo++) {
        Vec<TextSearch::MatchSpan> spans;
        ts.CollectMatchesOnPage(pageNo, &spans);
        for (TextSearch::MatchSpan& span : spans) {
            u64 key = ((u64)(u32)span.startPage << 32) | (u32)span.startGlyph;
            positions.Append(key);
        }
    }
}

static void LogMissingFindNextPositions(const Vec<u64>& viaFind, const Vec<u64>& viaCollect) {
    int findIdx = 0;
    for (int i = 0; i < (int)viaCollect.size(); i++) {
        u64 expected = viaCollect[i];
        while (findIdx < (int)viaFind.size() && viaFind[findIdx] < expected) {
            findIdx++;
        }
        if (findIdx >= (int)viaFind.size() || viaFind[findIdx] != expected) {
            logf("  FindNext missing page=%d glyph=%d\n", (int)(expected >> 32), (int)(expected & 0xffffffff));
        }
    }
}

struct SearchBenchMemory {
    size_t workingSet = 0;
    size_t peakWorkingSet = 0;
};

static SearchBenchMemory GetSearchBenchMemory() {
    SearchBenchMemory result;
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    using GetProcessMemoryInfoFunc = BOOL(WINAPI*)(HANDLE, PPROCESS_MEMORY_COUNTERS, DWORD);
    auto getMemoryInfo =
        kernel32 ? (GetProcessMemoryInfoFunc)GetProcAddress(kernel32, "K32GetProcessMemoryInfo") : nullptr;
    if (getMemoryInfo && getMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
        result.workingSet = counters.WorkingSetSize;
        result.peakWorkingSet = counters.PeakWorkingSetSize;
    }
    return result;
}

static bool EqualMatchPositions(const Vec<u64>& a, const Vec<u64>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (int i = 0; i < (int)a.size(); i++) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

static void RemovePositionSuffix(Vec<u64>& positions, int pageNo) {
    for (int i = (int)positions.size() - 1; i >= 0; i--) {
        if ((int)(positions[i] >> 32) >= pageNo) {
            positions.RemoveAt(i);
        }
    }
}

static bool VerifyIncrementalMatchPositions(EngineBase* engine, const WCHAR* term) {
    Vec<u64> expected;
    CollectMatchPositions(engine, term, expected);

    int pageCount = engine->PageCount();
    int frontiers[] = {std::max(1, pageCount / 4), std::max(1, pageCount / 2), std::max(1, pageCount * 3 / 4),
                       pageCount};
    int resumeFromPage = 1;
    Vec<u64> actual;
    for (int frontier : frontiers) {
        RemovePositionSuffix(actual, resumeFromPage);
        TextSearch ts(engine);
        ts.SetMaxPageCount(frontier);
        ts.SetText(term);
        ts.SyncPageCount();
        int continuationPage = 0;
        for (int pageNo = resumeFromPage; pageNo <= frontier; pageNo++) {
            Vec<TextSearch::MatchSpan> spans;
            ts.CollectMatchesOnPage(pageNo, &spans, &continuationPage);
            for (TextSearch::MatchSpan& span : spans) {
                u64 key = ((u64)(u32)span.startPage << 32) | (u32)span.startGlyph;
                actual.Append(key);
            }
        }
        resumeFromPage = continuationPage > 0 ? continuationPage : frontier + 1;
    }
    bool same = EqualMatchPositions(expected, actual);
    logf("search-incremental term '%S': expected=%d actual=%d equal=%d\n", term, (int)expected.size(),
         (int)actual.size(), same);
    return same;
}

static double MedianOfThree(double* values) {
    if (values[0] > values[1]) {
        double tmp = values[0];
        values[0] = values[1];
        values[1] = tmp;
    }
    if (values[1] > values[2]) {
        double tmp = values[1];
        values[1] = values[2];
        values[2] = tmp;
    }
    if (values[0] > values[1]) {
        double tmp = values[0];
        values[0] = values[1];
        values[1] = tmp;
    }
    return values[1];
}

static bool BenchmarkSearchCacheStages(EngineBase* engine, const WCHAR* term, const char* termKind) {
    constexpr int kRounds = 3;
    double coldMs[kRounds]{};
    double hotMs[kRounds]{};
    double cachedMs[kRounds]{};
    bool ok = true;
    logf("search-bench term '%S' (%s)\n", term, termKind);
    for (int round = 0; round < kRounds; round++) {
        engine->ClearTextCache();
        Vec<u64> coldPositions;
        auto t = TimeGet();
        CollectMatchPositions(engine, term, coldPositions);
        coldMs[round] = TimeSinceInMs(t);
        SearchBenchMemory coldMem = GetSearchBenchMemory();

        Vec<u64> hotPositions;
        t = TimeGet();
        CollectMatchPositions(engine, term, hotPositions);
        hotMs[round] = TimeSinceInMs(t);
        SearchBenchMemory hotMem = GetSearchBenchMemory();

        volatile u64 checksum = 0;
        t = TimeGet();
        for (u64 key : hotPositions) {
            checksum ^= key;
        }
        cachedMs[round] = TimeSinceInMs(t);
        SearchBenchMemory cachedMem = GetSearchBenchMemory();

        bool same = EqualMatchPositions(coldPositions, hotPositions);
        ok = ok && same;
        logf(
            "  round %d: cold=%.2f ms hot=%.2f ms cached=%.4f ms matches=%d equal=%d checksum=%llu "
            "ws=%.1f/%.1f/%.1f MiB processPeak=%.1f MiB\n",
            round + 1, coldMs[round], hotMs[round], cachedMs[round], (int)hotPositions.size(), same,
            (unsigned long long)checksum, coldMem.workingSet / (1024.0 * 1024.0), hotMem.workingSet / (1024.0 * 1024.0),
            cachedMem.workingSet / (1024.0 * 1024.0), cachedMem.peakWorkingSet / (1024.0 * 1024.0));
    }
    logf("  median: cold=%.2f ms hot=%.2f ms cached=%.4f ms\n", MedianOfThree(coldMs), MedianOfThree(hotMs),
         MedianOfThree(cachedMs));
    return ok;
}

static bool VerifyUtf8TextCache(EngineBase* engine) {
    int len1 = 0, len2 = 0;
    const char* t1 = engine->GetTextForPageUtf8(1, &len1);
    const char* t2 = engine->GetTextForPageUtf8(1, &len2);
    if (t1 != t2 || len1 != len2) {
        logf("UTF-8 cache FAIL: ptr %p vs %p, len %d vs %d\n", t1, t2, len1, len2);
        return false;
    }
    logf("UTF-8 cache OK: page 1 len=%d\n", len1);
    return true;
}

void TestSearchCollect(const Flags& ci) {
    // The process already owns the console when -console was parsed.

    auto files = ci.fileNames;
    if (files.Size() == 0) {
        logf("search-collect: no file provided\n");
        return;
    }

    int failures = 0;
    const WCHAR* terms[] = {L"the", L"and", L"a", L"of", L"考试", L"考选试", nullptr};
    for (auto fileName : files) {
        logf("search-collect test: '%s'\n", fileName);
        auto engine = CreateEngineFromFile(fileName, nullptr, true);
        if (!engine) {
            logf("FAIL: could not open '%s'\n", fileName);
            failures++;
            continue;
        }
        // Standalone tests have no foreground tab to resume the progressive
        // MuPDF chapter counter. Treat this engine as foreground while waiting.
        EngineMupdfSetReflowLoadWhenForeground(engine, true);
        auto progressiveStart = TimeGet();
        while (EngineIsProgressiveEbookLoading(engine)) {
            Sleep(50);
        }
        logf("search-bench progressive load done: %.2f ms, pages=%d\n", TimeSinceInMs(progressiveStart),
             engine->PageCount());
        if (!VerifyUtf8TextCache(engine)) {
            failures++;
        }
        for (int i = 0; terms[i]; i++) {
            Vec<u64> findPositions;
            Vec<u64> collectPositions;
            int viaFind = CountMatchesFindNext(engine, terms[i], &findPositions);
            CollectMatchPositions(engine, terms[i], collectPositions);
            int viaCollect = (int)collectPositions.size();
            if (viaFind != viaCollect) {
                logf("FAIL term '%S': FindNext=%d Collect=%d\n", terms[i], viaFind, viaCollect);
                LogMissingFindNextPositions(findPositions, collectPositions);
                failures++;
            } else {
                logf("OK term '%S': %d matches\n", terms[i], viaFind);
            }
        }
        Vec<u64> hanPlain, hanWhole, hanNext;
        CollectMatchPositions(engine, L"考试", hanPlain);
        CollectMatchPositions(engine, L"考试", hanWhole, true);
        CountMatchesFindNext(engine, L"考试", &hanNext, true);
        bool hanOk = EqualMatchPositions(hanPlain, hanWhole) && EqualMatchPositions(hanWhole, hanNext);
        logf("search-han whole-word ignored: normal=%d whole=%d next=%d equal=%d\n", hanPlain.Size(), hanWhole.Size(),
             hanNext.Size(), hanOk);
        if (!hanOk) failures++;
        if (!BenchmarkSearchCacheStages(engine, L"the", "ordinary")) {
            failures++;
        }
        if (!BenchmarkSearchCacheStages(engine, L"a", "high-frequency")) {
            failures++;
        }
        if (!VerifyIncrementalMatchPositions(engine, L"the")) {
            failures++;
        }
        SafeEngineRelease(&engine);
    }
    if (failures) {
        logf("search-collect: %d failure(s)\n", failures);
        exit(1);
    }
    logf("search-collect: all checks passed\n");
}

static void TocJsonEscape(char* dst, int cap, const char* s) {
    int o = 0;
    for (int i = 0; s && s[i] && o < cap - 2; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') {
            if (o + 2 >= cap) {
                break;
            }
            dst[o++] = '\\';
            dst[o++] = (char)c;
            continue;
        }
        if (c < 32) {
            continue;
        }
        dst[o++] = (char)c;
    }
    dst[o] = 0;
}

static void FlattenExtractedToc(const Vec<ExtractedTocItem*>& roots, Vec<ExtractedTocItem*>& flat) {
    for (ExtractedTocItem* n : roots) {
        if (!n) {
            continue;
        }
        flat.Append(n);
        FlattenExtractedToc(n->children, flat);
    }
}

static void CompactText(const char* s, char* out, int cap) {
    int o = 0;
    for (int i = 0; s && s[i] && o < cap - 1; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == 0xA0) {
            continue;
        }
        if (c == 0xC2 && (unsigned char)s[i + 1] == 0xA8) {
            i++;
            continue;
        }
        if (c == 0xE3 && (unsigned char)s[i + 1] == 0x80 && (unsigned char)s[i + 2] == 0x80) {
            i += 2;
            continue;
        }
        if (c == 0xEF && (unsigned char)s[i + 1] == 0xBC && (unsigned char)s[i + 2] >= 0x90 &&
            (unsigned char)s[i + 2] <= 0x99) {
            out[o++] = (char)('0' + ((unsigned char)s[i + 2] - 0x90));
            i += 2;
            continue;
        }
        if (c == 0xEF && (unsigned char)s[i + 1] == 0xBC && (unsigned char)s[i + 2] == 0x8E) {
            out[o++] = '.';
            i += 2;
            continue;
        }
        out[o++] = (char)c;
    }
    out[o] = 0;
}

static void TruncateUtf8Bytes(char* s, int maxBytes) {
    int i = 0;
    while (s[i]) {
        unsigned char c = (unsigned char)s[i];
        int n = 1;
        if ((c & 0x80) == 0) {
            n = 1;
        } else if ((c & 0xE0) == 0xC0) {
            n = 2;
        } else if ((c & 0xF0) == 0xE0) {
            n = 3;
        } else if ((c & 0xF8) == 0xF0) {
            n = 4;
        } else {
            n = 1;
        }
        if (i + n > maxBytes) {
            break;
        }
        i += n;
    }
    s[i] = 0;
}

static char* CollectPageCompact(EngineBase* engine, int pageNo) {
    Vec<EngineMupdfPageLine> raw;
    EngineMupdfCollectPageLines(engine, pageNo, raw);
    int n = 0;
    for (int i = 0; i < raw.Size(); i++) {
        if (raw[i].text) {
            n += (int)str::Len(raw[i].text) + 1;
        }
    }
    char* buf = AllocArray<char>(n + 8);
    int o = 0;
    for (int i = 0; i < raw.Size(); i++) {
        if (!raw[i].text) {
            continue;
        }
        int len = (int)str::Len(raw[i].text);
        memcpy(buf + o, raw[i].text, (size_t)len);
        o += len;
    }
    buf[o] = 0;
    EngineMupdfFreePageLines(raw);
    // Image-only pages have no native stext; verify against the cached OCR
    // text instead so bench hit/miss is meaningful for scanned documents
    // (mirrors CollectPageScanLines' fallback).
    int glyphCount = 0;
    for (int i = 0; buf[i] && glyphCount < 20; i++) {
        char c = buf[i];
        bool ws = c == ' ' || c == '\t' || c == '\n' || c == '\r';
        if ((unsigned char)c >= 0x80 || !ws) {
            glyphCount++;
        }
    }
    if (glyphCount < 20 && engine) {
        int len = 0;
        Rect* coords = nullptr;
        const char* text = nullptr;
        if (engine->TryGetTextForPageUtf8(pageNo, &len, &coords, &text) && text && len > 0) {
            str::Free(buf);
            buf = str::Dup(text);
        }
    }
    char compact[8000];
    CompactText(buf, compact, (int)sizeof(compact));
    str::Free(buf);
    return str::Dup(compact);
}

static bool TitleHitsPage(const char* title, const char* pageCompact) {
    if (!title || !pageCompact || !pageCompact[0]) {
        return false;
    }
    char t[512];
    CompactText(title, t, (int)sizeof(t));
    if (!t[0]) {
        return false;
    }
    int len = (int)str::Len(t);
    if (len > 72) {
        TruncateUtf8Bytes(t, 72);
    }
    if (str::Find(pageCompact, t) != nullptr) {
        return true;
    }
    int start = 0;
    while (t[start] && ((unsigned char)t[start] < 128) &&
           (t[start] == '.' || (t[start] >= '0' && t[start] <= '9') || t[start] == '(' || t[start] == ')')) {
        start++;
    }
    return start > 0 && t[start] && str::Find(pageCompact, t + start) != nullptr;
}

// Pure-logic tests for the body-structure TOC ("从正文生成目录"): the v2
// reply schema check, the local candidate-id whitelist/dedup and bookmark
// tree construction. No document/engine required.
void TestBodyTocParsing(const Flags& ci) {
    if (ci.showConsole) {
        RedirectIOToConsole();
    }
    int failures = 0;
#define BODY_TOC_CHECK(cond, msg)                   \
    do {                                            \
        if (!(cond)) {                              \
            logf("body-toc-test: FAIL: %s\n", msg); \
            failures++;                             \
        }                                           \
    } while (0)

    TocStructureScanResult scan;
    scan.totalPages = 42;
    auto addCandidate = [&](int page, const char* text) {
        auto* c = new HeadingCandidate();
        c->id = scan.candidates.Size() + 1;
        c->pdfPage = page;
        c->text = str::Dup(text);
        scan.candidates.Append(c);
    };
    addCandidate(3, "第一章 总则");
    addCandidate(3, "第一节 立法目的");
    addCandidate(8, "第二章 机构职责");

    BODY_TOC_CHECK(IsBodyTocJsonCandidate("{\"toc\":[{\"candidate_id\":\"C1\"}]}"), "detect v2 payload");
    BODY_TOC_CHECK(!IsBodyTocJsonCandidate("{\"items\":[]}"), "v1 payload is not v2");
    BODY_TOC_CHECK(!IsBodyTocJsonCandidate("no json"), "prose is not v2");
    BODY_TOC_CHECK(!IsBodyTocJsonCandidate(nullptr), "null is not v2");

    const char* reply =
        "以下是识别结果：\n```json\n"
        "{\"toc\":["
        "{\"candidate_id\":\"C1\",\"level\":1},"
        "{\"candidate_id\":\"C2\",\"level\":2},"
        "{\"candidate_id\":\"C3\"},"               // missing level -> 1
        "{\"candidate_id\":\"C999\",\"level\":1}," // unknown id rejected
        "{\"candidate_id\":\"C2\",\"level\":3}"    // duplicate id dropped
        "],\"suspected_gaps\":[{\"after\":\"C3\",\"pdf_page\":20}]}\n"
        "```\n";
    Vec<BodyTocSelection> sel;
    BODY_TOC_CHECK(ParseBodyTocSelections(reply, scan, sel), "parse v2 reply");
    BODY_TOC_CHECK(sel.Size() == 3, "whitelist + dedup leave 3 selections");
    if (sel.Size() == 3) {
        BODY_TOC_CHECK(sel[0].candidateId == 1 && sel[0].level == 1, "selection 0");
        BODY_TOC_CHECK(sel[1].candidateId == 2 && sel[1].level == 2, "selection 1");
        BODY_TOC_CHECK(sel[2].candidateId == 3 && sel[2].level == 1, "selection 2 defaults to level 1");
    }

    Vec<ExtractedTocItem*> roots;
    BODY_TOC_CHECK(BuildBodyTocItems(scan, sel, roots) && roots.Size() == 2, "tree has 2 roots");
    if (roots.Size() == 2) {
        BODY_TOC_CHECK(str::Eq(roots[0]->title, "第一章 总则") && roots[0]->pageNo == 3 && roots[0]->level == 1,
                       "root 0 facts restored");
        BODY_TOC_CHECK(roots[0]->children.Size() == 1, "root 0 has one child");
        if (roots[0]->children.Size() == 1) {
            ExtractedTocItem* ch = roots[0]->children[0];
            BODY_TOC_CHECK(str::Eq(ch->title, "第一节 立法目的") && ch->pageNo == 3 && ch->level == 2 &&
                               ch->parent == roots[0] && ch->source == ExtractedTocSource::BodyInference,
                           "child facts restored");
        }
        BODY_TOC_CHECK(str::Eq(roots[1]->title, "第二章 机构职责") && roots[1]->pageNo == 8 && roots[1]->level == 1,
                       "root 1 facts restored");
    }
    DeleteExtractedTocItems(roots);

    // A level jump on an empty stack is clamped instead of inventing levels.
    Vec<BodyTocSelection> jumpSel;
    jumpSel.Append(BodyTocSelection{1, 4});
    Vec<ExtractedTocItem*> jumpRoots;
    BODY_TOC_CHECK(BuildBodyTocItems(scan, jumpSel, jumpRoots) && jumpRoots.Size() == 1 && jumpRoots[0]->level == 1,
                   "level jump clamped to 1");
    DeleteExtractedTocItems(jumpRoots);

    // GB/T 9704-2012: half-width ordinal parens in level-2 headings are
    // rewritten to full-width, while other levels and rawTitle stay verbatim.
    addCandidate(12, "(五) 聚焦生态化发展，提升共享协同能力。"); // id 4
    addCandidate(15, "(1) 试点工作");                            // id 5
    Vec<BodyTocSelection> parenSel;
    parenSel.Append(BodyTocSelection{1, 1});
    parenSel.Append(BodyTocSelection{4, 2});
    parenSel.Append(BodyTocSelection{5, 3});
    Vec<ExtractedTocItem*> parenRoots;
    BODY_TOC_CHECK(BuildBodyTocItems(scan, parenSel, parenRoots) && parenRoots.Size() == 1, "paren tree built");
    if (parenRoots.Size() == 1) {
        ExtractedTocItem* lvl1 = parenRoots[0];
        BODY_TOC_CHECK(lvl1->level == 1 && str::Eq(lvl1->title, "第一章 总则"), "level 1 title untouched");
        BODY_TOC_CHECK(lvl1->children.Size() == 1, "level 2 node present");
        if (lvl1->children.Size() == 1) {
            ExtractedTocItem* lvl2 = lvl1->children[0];
            BODY_TOC_CHECK(lvl2->level == 2 && str::StartsWith(lvl2->title, "\xEF\xBC\x88\xE4\xBA\x94\xEF\xBC\x89"),
                           "level 2 half-width parens normalized to full-width");
            BODY_TOC_CHECK(str::StartsWith(lvl2->rawTitle, "(五)"), "rawTitle keeps original text");
            BODY_TOC_CHECK(lvl2->children.Size() == 1, "level 3 node present");
            if (lvl2->children.Size() == 1) {
                ExtractedTocItem* lvl3 = lvl2->children[0];
                // Leading （1） wrappers are unified to GB fullwidth on every level;
                // the body-anchoring rawTitle still keeps the OCR half-width form.
                BODY_TOC_CHECK(lvl3->level == 3 && str::StartsWith(lvl3->title,
                                                                   "\xEF\xBC\x88"
                                                                   "1"
                                                                   "\xEF\xBC\x89"),
                               "level 3 half-width parens normalized to full-width");
            }
        }
    }
    DeleteExtractedTocItems(parenRoots);

    AutoFreeStr digest(BuildBodyTocDigest(scan));
    BODY_TOC_CHECK(
        str::Find(digest, "id=\"C1\"") && str::Find(digest, "第一章 总则") && str::Find(digest, "pdf_page: 8"),
        "digest keeps id, text and page");

    Vec<BodyTocSelection> bad;
    BODY_TOC_CHECK(!ParseBodyTocSelections("there is no json here", scan, bad), "prose rejected");
    Vec<BodyTocSelection> unknown;
    BODY_TOC_CHECK(!ParseBodyTocSelections("{\"toc\":[{\"candidate_id\":\"C404\",\"level\":1}]}", scan, unknown),
                   "all-unknown ids rejected");

#undef BODY_TOC_CHECK
    logf(failures ? "body-toc-test: %d FAILURE(S)\n" : "body-toc-test: all OK\n", failures);
}

void TestExtractTocBench(const Flags& ci) {
    if (ci.showConsole) {
        RedirectIOToConsole();
    }
    CreateDirectoryW(L"c:\\src\\sumatrapdf\\_toc_bench", nullptr);
    StrVec files;
    for (auto f : ci.fileNames) {
        files.Append(f);
    }
    if (files.Size() == 0) {
        ByteSlice data = file::ReadFile("c:\\src\\sumatrapdf\\_toc_bench\\files.txt");
        if (data.data() && data.sz > 0) {
            char* txt = AllocArray<char>((int)data.sz + 2);
            memcpy(txt, data.data(), data.sz);
            txt[data.sz] = 0;
            char* start = txt;
            for (int i = 0;; i++) {
                if (txt[i] == '\n' || txt[i] == 0) {
                    char save = txt[i];
                    txt[i] = 0;
                    if (start[0]) {
                        if (start[0] == '\r') {
                            start++;
                        }
                        int n = (int)str::Len(start);
                        if (n > 0 && start[n - 1] == '\r') {
                            start[n - 1] = 0;
                        }
                        if (start[0]) {
                            files.Append(start);
                        }
                    }
                    if (save == 0) {
                        break;
                    }
                    txt[i] = save;
                    start = txt + i + 1;
                }
            }
            str::Free(txt);
        }
        data.Free();
    }
    char pageBenchDir[MAX_PATH]{};
    if (GetEnvironmentVariableA("SUMATRA_TOC_PAGE_BENCH", pageBenchDir, dimof(pageBenchDir)) > 0) {
        for (auto fileName : files) {
            auto* engine = CreateEngineFromFile(fileName, nullptr, true);
            if (!engine) continue;
            Vec<int> pages;
            PtocFindCachedTocPages(engine, pages, true, true);
            PtJsonBuf result;
            result.Raw("{\"file\":");
            result.Escaped(fileName);
            result.Raw(",\"pageCount\":");
            result.Int(engine->PageCount());
            result.Raw(",\"prediction\":[");
            for (int i = 0; i < pages.Size(); i++) {
                if (i) result.Raw(",");
                result.Int(pages[i]);
            }
            result.Raw("]}");
            TempStr output = path::JoinTemp(pageBenchDir, str::FormatTemp("%s.json", path::GetBaseNameTemp(fileName)));
            dir::CreateForFile(output);
            AutoFree json(result.Steal());
            file::WriteFile(output, ByteSlice(json.Get()));
            // Collect the entire diagnostic window after recording the actual
            // production prediction, including pages skipped by early stopping.
            Vec<ScanLine> lines;
            int limit = engine->PageCount() < 30 ? engine->PageCount() : 30;
            for (int p = 1; p <= limit; p++) {
                if (!engine->HasCachedOcrText(p)) OcrRecognizeEnginePage(engine, p, false, OcrOperation::Toc);
                PtocCollectPageScanLines(engine, p, lines);
            }
            PtocDumpScanLinesJson(fileName, lines, limit, "page-detection-benchmark");
            PtocFreeScanLines(lines);
            SafeEngineRelease(&engine);
        }
        return;
    }
    FILE* out = fopen("c:\\src\\sumatrapdf\\_toc_bench\\report.jsonl", "w");
    FILE* sum = fopen("c:\\src\\sumatrapdf\\_toc_bench\\summary.txt", "w");
    int nOk = 0, nNoText = 0, nNoHead = 0, nFail = 0, nOpen = 0, nMiss = 0, nMono = 0, nJump = 0;
    for (auto fileName : files) {
        logf("toc-bench: %s\n", fileName);
        auto engine = CreateEngineFromFile(fileName, nullptr, true);
        if (!engine) {
            nOpen++;
            if (out) {
                fprintf(out, "{\"file\":\"%s\",\"status\":\"open-fail\"}\n", fileName);
            }
            continue;
        }
        char forceOcr[8]{};
        if (GetEnvironmentVariableA("SUMATRA_TOC_BENCH_OCR", forceOcr, dimof(forceOcr)) > 0) {
            for (int pageNo = 1; pageNo <= engine->PageCount(); pageNo++) {
                OcrRecognizeEnginePage(engine, pageNo, true, OcrOperation::AllPages);
            }
        }
        Vec<ExtractedTocItem*> roots;
        int nItems = 0;
        ExtractPdfTocKind kind = ExtractPdfTocFromEngine(engine, roots, &nItems);
        const char* st = "ok";
        if (kind == ExtractPdfTocKind::NoText) {
            st = "notext";
            nNoText++;
        } else if (kind == ExtractPdfTocKind::NoHeadings) {
            st = "noheadings";
            nNoHead++;
        } else if (kind != ExtractPdfTocKind::Ok) {
            st = "fail";
            nFail++;
        } else {
            nOk++;
        }
        Vec<ExtractedTocItem*> flat;
        FlattenExtractedToc(roots, flat);
        int miss = 0;
        int mono = 0;
        int jump = 0;
        int prevPage = 0;
        int prevLevel = 0;
        // Heap: a flat TOC can be large; a 256KB stack buffer overflows on some PDFs.
        const int kItemsCap = 256000;
        char* itemsBuf = AllocArray<char>(kItemsCap);
        if (!itemsBuf) {
            DeleteExtractedTocItems(roots);
            SafeEngineRelease(&engine);
            continue;
        }
        itemsBuf[0] = 0;
        int io = 0;
        for (int i = 0; i < flat.Size(); i++) {
            ExtractedTocItem* it = flat[i];
            if (prevPage > 0 && it->pageNo > 0 && it->pageNo < prevPage) {
                mono++;
            }
            if (it->pageNo > 0) {
                prevPage = it->pageNo;
            }
            // Hierarchy health: a child may only be one level below its
            // predecessor; anything deeper is an unanchored jump that usually
            // means a level-assignment bug.
            if (prevLevel > 0 && it->level > prevLevel + 1) {
                jump++;
            }
            prevLevel = it->level;
            char* pageTxt = it->pageNo > 0 ? CollectPageCompact(engine, it->pageNo) : nullptr;
            bool hit = TitleHitsPage(it->title, pageTxt);
            if (!hit) {
                miss++;
            }
            str::Free(pageTxt);
            char esc[400];
            TocJsonEscape(esc, (int)sizeof(esc), it->title ? it->title : "");
            if (io < kItemsCap - 80) {
                int n = snprintf(itemsBuf + io, (size_t)(kItemsCap - io),
                                 "%s{\"l\":%d,\"p\":%d,\"pp\":%d,\"tp\":%d,\"src\":%d,\"body\":%d,\"ver\":%d,\"hit\":%"
                                 "d,\"t\":\"%s\"}",
                                 io ? "," : "", it->level, it->pageNo, it->printedPage, it->tocPageNo, (int)it->source,
                                 it->bodyMatched ? 1 : 0, it->verified ? 1 : 0, hit ? 1 : 0, esc);
                if (n > 0) {
                    io += n;
                }
            }
        }
        nMiss += miss;
        nMono += mono;
        nJump += jump;
        char fesc[800];
        TocJsonEscape(fesc, (int)sizeof(fesc), fileName);
        if (out) {
            fprintf(out,
                    "{\"file\":\"%s\",\"status\":\"%s\",\"pages\":%d,\"n\":%d,\"miss\":%d,\"mono\":%d,\"jump\":%d,"
                    "\"items\":[%s]}\n",
                    fesc, st, engine->PageCount(), nItems, miss, mono, jump, itemsBuf);
        }
        if (sum) {
            fprintf(sum, "%s\t%s\tpages=%d n=%d miss=%d mono=%d jump=%d\n", st, fileName, engine->PageCount(), nItems,
                    miss, mono, jump);
        }
        free(itemsBuf);
        DeleteExtractedTocItems(roots);
        SafeEngineRelease(&engine);
    }
    if (sum) {
        fprintf(sum, "ok=%d notext=%d noheadings=%d fail=%d openfail=%d miss=%d mono=%d jump=%d files=%d\n", nOk,
                nNoText, nNoHead, nFail, nOpen, nMiss, nMono, nJump, files.Size());
        fclose(sum);
    }
    if (out) {
        fclose(out);
    }
    logf("toc-bench: ok=%d notext=%d noheadings=%d fail=%d openfail=%d miss=%d mono=%d jump=%d files=%d\n", nOk,
         nNoText, nNoHead, nFail, nOpen, nMiss, nMono, nJump, files.Size());
}

void TestExtractPage(const Flags& ci) {
    if (ci.showConsole) {
        RedirectIOToConsole();
    }

    int pageNo = ci.pageNumber;

    auto files = ci.fileNames;
    if (files.Size() == 0) {
        printf("no file provided\n");
        return;
    }
    for (auto fileName : files) {
        auto engine = CreateEngineFromFile(fileName, nullptr, true);
        if (engine == nullptr) {
            printf("failed to create engine for file '%s'\n", fileName);
            continue;
        }
        if (pageNo < 0) {
            int nPages = engine->PageCount();
            for (int i = 1; i <= nPages; i++) {
                extractPageText(engine, i);
            }
        } else {
            extractPageText(engine, pageNo);
        }

        SafeEngineRelease(&engine);
    }
}
