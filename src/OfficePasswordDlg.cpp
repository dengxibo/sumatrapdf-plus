/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/Dpi.h"
#include "utils/FileUtil.h"
#include "utils/WinUtil.h"

#include "wingui/UIModels.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"

#include "Settings.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "DisplayMode.h"
#include "SumatraPDF.h"
#include "MainWindow.h"
#include "WindowTab.h"
#include "Translations.h"
#include "Theme.h"
#include "AppDialogTheme.h"
#include "SumatraDialogs.h"
#include "OfficeCrypto.h"
#include "OfficePasswordDlg.h"

#include "DarkModeSubclass.h"

struct OfficePasswordDialog {
    HWND hwnd = nullptr;
    HWND hwndPathLabel = nullptr;
    HWND hwndNewLabel = nullptr;
    HWND hwndNewEdit = nullptr;
    HWND hwndConfirmLabel = nullptr;
    HWND hwndConfirmEdit = nullptr;
    HWND hwndDestEdit = nullptr;
    HWND hwndBrowseBtn = nullptr;
    HWND hwndActionBtn = nullptr;
    HWND hwndCancelBtn = nullptr;
    HFONT hFont = nullptr;
    HBRUSH brBg = nullptr;
    HBRUSH brCtrl = nullptr;
    bool fontOwned = false;
    bool changePassword = false;
    char* srcPath = nullptr;
    char* password = nullptr;
    MainWindow* win = nullptr;
};

static bool ReadEditPassword(HWND edit, char* out, int outLen) {
    WCHAR buf[256]{};
    GetWindowTextW(edit, buf, dimof(buf));
    TempStr utf8 = ToUtf8Temp(buf);
    if (str::IsEmpty(utf8)) {
        out[0] = 0;
        return false;
    }
    str::BufSet(out, outLen, utf8);
    SecureZeroMemory(buf, sizeof(buf));
    return true;
}

static bool AskOfficePassword(HWND hwnd, const char* path, const ByteSlice& encrypted, char** passwordOut) {
    for (int i = 0; i < 8; i++) {
        char* pwd = Dialog_GetPassword(hwnd, path::GetBaseNameTemp(path), nullptr, nullptr);
        if (!pwd) {
            return false;
        }
        ByteSlice plain;
        bool ok = OfficeCryptoDecrypt(encrypted.data(), encrypted.size(), pwd, plain);
        plain.Free();
        if (ok) {
            *passwordOut = pwd;
            return true;
        }
        str::Free(pwd);
    }
    return false;
}

static void OfficePasswordOnBrowse(OfficePasswordDialog* dlg) {
    WCHAR dstFileName[MAX_PATH + 1]{};
    GetWindowTextW(dlg->hwndDestEdit, dstFileName, MAX_PATH);
    TempStr ext = path::GetExtTemp(dlg->srcPath);
    const WCHAR* filter = L"Word\0*.docx;*.docm\0All Files\0*.*\0";
    const WCHAR* defExt = L"docx";
    if (str::EqI(ext, ".xlsx") || str::EqI(ext, ".xlsm")) {
        filter = L"Excel\0*.xlsx;*.xlsm\0All Files\0*.*\0";
        defExt = L"xlsx";
    } else if (str::EqI(ext, ".hwpx")) {
        filter = L"HWPX\0*.hwpx\0All Files\0*.*\0";
        defExt = L"hwpx";
    }

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = dlg->hwnd;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = filter;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrDefExt = defExt;
    if (AppGetSaveFileNameW(&ofn)) {
        SetWindowTextW(dlg->hwndDestEdit, dstFileName);
    }
}

static void OfficePasswordDoIt(OfficePasswordDialog* dlg) {
    TempStr destPath = HwndGetTextTemp(dlg->hwndDestEdit);
    if (str::IsEmpty(destPath) || path::IsSame(destPath, dlg->srcPath)) {
        MessageBoxWarning(dlg->hwnd, _TRA("Choose a different output file."),
                          dlg->changePassword ? _TRA("Change Password") : _TRA("Remove Password"));
        return;
    }

    char newPwd[256]{};
    char confirm[256]{};
    if (dlg->changePassword) {
        ReadEditPassword(dlg->hwndNewEdit, newPwd, dimof(newPwd));
        ReadEditPassword(dlg->hwndConfirmEdit, confirm, dimof(confirm));
        if (str::IsEmpty(newPwd) || !str::Eq(newPwd, confirm)) {
            MessageBoxWarning(dlg->hwnd, _TRA("The two passwords do not match."), _TRA("Change Password"));
            SecureZeroMemory(newPwd, sizeof(newPwd));
            SecureZeroMemory(confirm, sizeof(confirm));
            return;
        }
    }

    ByteSlice encrypted = file::ReadFile(dlg->srcPath);
    if (encrypted.empty() || !OfficeCryptoIsEncryptedPackage(encrypted.data(), encrypted.size())) {
        encrypted.Free();
        MessageBoxWarning(
            dlg->hwnd,
            dlg->changePassword ? _TRA("Failed to change the password.") : _TRA("Failed to remove the password."),
            dlg->changePassword ? _TRA("Change Password") : _TRA("Remove Password"));
        return;
    }

    char* password = str::Dup(dlg->password);
    ByteSlice plain;
    bool unlocked = password && OfficeCryptoDecrypt(encrypted.data(), encrypted.size(), password, plain);
    if (!unlocked) {
        str::Free(password);
        password = nullptr;
        plain.Free();
        unlocked = AskOfficePassword(dlg->hwnd, dlg->srcPath, encrypted, &password) &&
                   OfficeCryptoDecrypt(encrypted.data(), encrypted.size(), password, plain);
    }
    if (!unlocked) {
        encrypted.Free();
        str::Free(password);
        SecureZeroMemory(newPwd, sizeof(newPwd));
        SecureZeroMemory(confirm, sizeof(confirm));
        return;
    }

    ByteSlice output;
    bool wrote = false;
    if (dlg->changePassword) {
        int kind = OfficeCryptoEncryptionKind(encrypted.data(), encrypted.size());
        wrote =
            OfficeCryptoEncrypt(plain.data(), plain.size(), newPwd, kind, output) && file::WriteFile(destPath, output);
    } else {
        wrote = file::WriteFile(destPath, plain);
    }
    encrypted.Free();
    plain.Free();
    output.Free();
    str::Free(password);
    SecureZeroMemory(newPwd, sizeof(newPwd));
    SecureZeroMemory(confirm, sizeof(confirm));

    if (!wrote) {
        MessageBoxWarning(
            dlg->hwnd,
            dlg->changePassword ? _TRA("Failed to change the password.") : _TRA("Failed to remove the password."),
            dlg->changePassword ? _TRA("Change Password") : _TRA("Remove Password"));
        return;
    }

    MainWindow* win = dlg->win;
    TempStr path = str::DupTemp(destPath);
    DestroyWindow(dlg->hwnd);
    LoadArgs args(path, win);
    StartLoadDocument(&args);
}

static LRESULT CALLBACK OfficePasswordDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    OfficePasswordDialog* dlg = nullptr;
    if (msg == WM_CREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        dlg = (OfficePasswordDialog*)cs->lpCreateParams;
        dlg->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)dlg);
        return 0;
    }
    dlg = (OfficePasswordDialog*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!dlg) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_COMMAND: {
            int code = HIWORD(wp);
            HWND ctl = (HWND)lp;
            if (ctl == dlg->hwndBrowseBtn && code == BN_CLICKED) {
                OfficePasswordOnBrowse(dlg);
                return 0;
            }
            if (ctl == dlg->hwndActionBtn && code == BN_CLICKED) {
                OfficePasswordDoIt(dlg);
                return 0;
            }
            if (ctl == dlg->hwndCancelBtn && code == BN_CLICKED) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORLISTBOX: {
            HBRUSH brush = AppDialogCtlColorBrush(msg, wp, lp, dlg->brBg, dlg->brCtrl);
            if (brush) {
                return (LRESULT)brush;
            }
            break;
        }
        case WM_ERASEBKGND:
            if (AppDialogHandleEraseBkgnd(wp, hwnd, dlg->brBg)) {
                return 1;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            if (dlg->fontOwned && dlg->hFont) {
                DeleteObject(dlg->hFont);
            }
            if (dlg->brBg) {
                DeleteObject(dlg->brBg);
            }
            if (dlg->brCtrl) {
                DeleteObject(dlg->brCtrl);
            }
            str::Free(dlg->srcPath);
            str::Free(dlg->password);
            delete dlg;
            return DefWindowProc(hwnd, msg, wp, lp);
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static constexpr const WCHAR* kOfficePasswordWinClassName = L"SUMATRA_OFFICE_PASSWORD";
static bool gOfficePasswordWinClassRegistered = false;

static void ShowOfficePasswordDialog(MainWindow* win, bool changePassword) {
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->filePath) {
        return;
    }
    EngineBase* engine = tab->GetEngine();
    if (!EngineMupdfIsOfficePasswordProtected(engine)) {
        return;
    }

    if (!gOfficePasswordWinClassRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = OfficePasswordDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kOfficePasswordWinClassName;
        RegisterClassExW(&wc);
        gOfficePasswordWinClassRegistered = true;
    }

    OfficePasswordDialog* dlg = new OfficePasswordDialog();
    dlg->srcPath = str::Dup(tab->filePath);
    dlg->password = str::Dup(EngineMupdfGetOfficePassword(engine));
    dlg->win = win;
    dlg->changePassword = changePassword;

    int dpi = DpiGet(win->hwndFrame);
    if (dpi < 72) {
        dpi = 96;
    }
    AppDialogFonts fonts;
    fonts.CreateForDpi(dpi);
    dlg->hFont = fonts.body;
    fonts.body = nullptr;
    dlg->fontOwned = dlg->hFont != nullptr;
    if (!dlg->hFont) {
        dlg->hFont = GetDefaultGuiFont();
    }

    int padding = DpiScale(win->hwndFrame, 10);
    int rowGap = DpiScale(win->hwndFrame, 6);
    Size textSize = HwndMeasureText(win->hwndFrame, "Xg", dlg->hFont);
    int rowH = textSize.dy + DpiScale(win->hwndFrame, 8);
    int btnW = DpiScale(win->hwndFrame, 75);
    int browseW = DpiScale(win->hwndFrame, 30);
    int btnGap = DpiScale(win->hwndFrame, 4);
    int rows = changePassword ? 5 : 3;
    int dlgW = DpiScale(win->hwndFrame, 520);
    int dlgH = 2 * padding + rows * rowH + (rows - 1) * rowGap + DpiScale(win->hwndFrame, 40);

    const WCHAR* title = changePassword ? _TRW("Change Password") : _TRW("Remove Password");
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kOfficePasswordWinClassName, title,
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                dlgW, dlgH, win->hwndFrame, nullptr, GetModuleHandleW(nullptr), dlg);
    if (!hwnd) {
        str::Free(dlg->srcPath);
        str::Free(dlg->password);
        delete dlg;
        return;
    }

    // Child controls can paint while they are created. The brushes have to
    // exist before that, or the first frame stays the system white.
    dlg->brBg = CreateSolidBrush(AppDialogPanelBackgroundColor());
    dlg->brCtrl = CreateSolidBrush(ThemeWindowControlBackgroundColor());

    HINSTANCE h = GetModuleHandleW(nullptr);
    int x = padding;
    int y = padding;
    int w = dlgW - 2 * padding - DpiScale(hwnd, 16);

    dlg->hwndPathLabel =
        CreateWindowExW(0, L"STATIC", ToWStrTemp(tab->filePath), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_PATHELLIPSIS, x,
                        y, w, rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPathLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += rowH + rowGap;

    if (changePassword) {
        dlg->hwndNewLabel = CreateWindowExW(0, L"STATIC", _TRW("New password:"), WS_CHILD | WS_VISIBLE | SS_LEFT, x, y,
                                            DpiScale(hwnd, 120), rowH, hwnd, nullptr, h, nullptr);
        SendMessageW(dlg->hwndNewLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
        dlg->hwndNewEdit =
            CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_PASSWORD,
                            x + DpiScale(hwnd, 124), y, w - DpiScale(hwnd, 124), rowH, hwnd, nullptr, h, nullptr);
        SendMessageW(dlg->hwndNewEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
        SendMessageW(dlg->hwndNewEdit, EM_SETPASSWORDCHAR, (WPARAM)L'\x25CF', 0);
        y += rowH + rowGap;

        dlg->hwndConfirmLabel =
            CreateWindowExW(0, L"STATIC", _TRW("Confirm password:"), WS_CHILD | WS_VISIBLE | SS_LEFT, x, y,
                            DpiScale(hwnd, 120), rowH, hwnd, nullptr, h, nullptr);
        SendMessageW(dlg->hwndConfirmLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
        dlg->hwndConfirmEdit =
            CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_PASSWORD,
                            x + DpiScale(hwnd, 124), y, w - DpiScale(hwnd, 124), rowH, hwnd, nullptr, h, nullptr);
        SendMessageW(dlg->hwndConfirmEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
        SendMessageW(dlg->hwndConfirmEdit, EM_SETPASSWORDCHAR, (WPARAM)L'\x25CF', 0);
        y += rowH + rowGap;
    }

    TempStr destPath = MakeUniqueFilePathTemp(tab->filePath);
    dlg->hwndDestEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, ToWStrTemp(destPath), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, x, y,
                        w - browseW - btnGap, rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDestEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    dlg->hwndBrowseBtn = CreateWindowExW(0, L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, x + w - browseW,
                                         y, browseW, rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndBrowseBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += rowH + rowGap;

    const char* actionA = changePassword ? _TRA("Change Password") : _TRA("Remove Password");
    const WCHAR* action = changePassword ? _TRW("Change Password") : _TRW("Remove Password");
    Size actionSz = HwndMeasureText(hwnd, actionA, dlg->hFont);
    int actionW = std::max(btnW, actionSz.dx + DpiScale(hwnd, 28));
    int bx = x + w - btnW;
    dlg->hwndCancelBtn = CreateWindowExW(0, L"BUTTON", _TRW("Cancel"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, bx, y,
                                         btnW, rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndCancelBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    bx -= actionW + btnGap;
    dlg->hwndActionBtn = CreateWindowExW(0, L"BUTTON", action, WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, bx, y, actionW,
                                         rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndActionBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    CenterDialog(hwnd, win->hwndFrame);
    if (UseDarkModeLib()) {
        DarkMode::setDarkWndSafe(hwnd);
        DarkMode::setWindowEraseBgSubclass(hwnd);
    }
    AppDialogUseStandardControls(hwnd);
    AppDialogApplyChrome(hwnd);
    ShowWindow(hwnd, SW_SHOW);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

void ShowOfficeChangePasswordDialog(MainWindow* win) {
    ShowOfficePasswordDialog(win, true);
}

void ShowOfficeRemovePasswordDialog(MainWindow* win) {
    ShowOfficePasswordDialog(win, false);
}
