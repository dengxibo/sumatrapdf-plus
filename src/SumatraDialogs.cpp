/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include <imm.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include "utils/ScopedWin.h"
#include "wingui/DialogSizer.h"
#include "utils/WinUtil.h"
#include "utils/Dpi.h"
#include "utils/FileUtil.h"
#include "utils/ThreadUtil.h"
#include "utils/UITask.h"
#include "utils/JsonParser.h"
#include "utils/WinDynCalls.h"

#include "Settings.h"
#include "AppSettings.h"
#include "Accelerators.h"

#include "GlobalPrefs.h"
#include "EbookFontConfig.h"
#include "EbookFontMenu.h"
#include "EbookInstalledFonts.h"

#include "Annotation.h"
#include "SumatraPDF.h"
#include "resource.h"
#include "Commands.h"
#include "AppTools.h"
#include "SumatraDialogs.h"
#include "Canvas.h"
#include "MainWindow.h"
#include "Translations.h"
#include "Theme.h"
#include "AppDialogTheme.h"
#include "OverlayScrollbar.h"
#include "DarkModeSubclass.h"
#include "AiTocApi.h"
#include "InlineTranslateLang.h"
#include "InlineTranslate.h"
#include "SelectionToolbar.h"
#include "Toolbar.h"

// Modeless Enter/Esc routing (defined in wingui/Wnd.cpp).
HWND GetCurrentModelessDialog();
void SetCurrentModelessDialog(HWND);
const WCHAR* RegisterCustomListBox();

// http://msdn.microsoft.com/en-us/library/ms645398(v=VS.85).aspx
#pragma pack(push, 1)
struct DLGTEMPLATEEX {
    WORD dlgVer;    // 0x0001
    WORD signature; // 0xFFFF
    DWORD helpID;
    DWORD exStyle;
    DWORD style;
    WORD cDlgItems;
    short x, y, cx, cy;
    /*
    sz_Or_Ord menu;
    sz_Or_Ord windowClass;
    WCHAR     title[titleLen];
    WORD      pointsize;
    WORD      weight;
    BYTE      italic;
    BYTE      charset;
    WCHAR     typeface[stringLen];
    */
};
#pragma pack(pop)

DLGTEMPLATE* DupTemplate(int dlgId) {
    HRSRC dialogRC = FindResourceW(nullptr, MAKEINTRESOURCE(dlgId), RT_DIALOG);
    ReportIf(!dialogRC);
    HGLOBAL dlgTemplate = LoadResource(nullptr, dialogRC);
    ReportIf(!dlgTemplate);
    void* orig = LockResource(dlgTemplate);
    size_t size = SizeofResource(nullptr, dialogRC);
    ReportIf(size == 0);
    DLGTEMPLATE* ret = (DLGTEMPLATE*)memdup(orig, size);
    UnlockResource(orig);
    return ret;
}

/*
Type: sz_Or_Ord

A variable-length array of 16-bit elements that identifies a menu resource for the dialog box. If the first element of
this array is 0x0000, the dialog box has no menu and the array has no other elements. If the first element is 0xFFFF,
the array has one additional element that specifies the ordinal value of a menu resource in an executable file. If the
first element has any other value, the system treats the array as a null-terminated Unicode string that specifies the
name of a menu resource in an executable file.
*/
static u8* SkipSzOrOrd(u8* d) {
    WORD* pw = (WORD*)d;
    WORD w = *pw++;
    if (w == 0x0000) {
        // no menu
    } else if (w == 0xffff) {
        // menu id followed by another WORD item
        pw++;
    } else {
        // anything else: zero-terminated WCHAR*
        WCHAR* s = (WCHAR*)pw;
        while (*s) {
            s++;
        }
        s++;
        pw = (WORD*)s;
    }
    return (u8*)pw;
}

static u8* SkipSz(u8* d) {
    WCHAR* s = (WCHAR*)d;
    while (*s) {
        s++;
    }
    s++;
    return (u8*)s;
}

static bool IsDlgTemplateEx(DLGTEMPLATE* tpl) {
    return tpl->style == MAKELONG(0x0001, 0xFFFF);
}

static bool HasDlgTemplateExFont(DLGTEMPLATEEX* tpl) {
    DWORD style = tpl->style & (DS_SETFONT | DS_FIXEDSYS);
    return style != 0;
}

// gets a dialog template from the resources and sets the RTL flag
// cf. http://www.ureader.com/msg/1484387.aspx
static void SetDlgTemplateRtl(DLGTEMPLATE* tpl) {
    if (IsDlgTemplateEx(tpl)) {
        ((DLGTEMPLATEEX*)tpl)->exStyle |= WS_EX_LAYOUTRTL;
    } else {
        tpl->dwExtendedStyle |= WS_EX_LAYOUTRTL;
    }
}

static int ToFontPointSize(int fontSize) {
    int res = (fontSize * 72) / 96;
    return res;
}

// https://stackoverflow.com/questions/14370238/can-i-dynamically-change-the-font-size-of-a-dialog-window-created-with-c-in-vi
// TODO: if changing font name would have do more complicated dance of replacing
// variable string in the middle of the struct
static void SetDlgTemplateExFont(DLGTEMPLATE* tmp, bool isRtl, int fontSize) {
    ReportIf(!IsDlgTemplateEx(tmp));
    if (isRtl) {
        SetDlgTemplateRtl(tmp);
    }
    DLGTEMPLATEEX* tpl = (DLGTEMPLATEEX*)tmp;
    ReportIf(!HasDlgTemplateExFont(tpl));
    u8* d = (u8*)tpl;
    d += sizeof(DLGTEMPLATEEX);
    // sz_Or_Ord menu
    d = SkipSzOrOrd(d);
    // sz_Or_Ord windowClass;
    d = SkipSzOrOrd(d);
    // WCHAR[] title
    d = SkipSz(d);
    // WCHAR pointSize;
    WORD* wd = (WORD*)d;
    fontSize = ToFontPointSize(fontSize);
    *wd = fontSize;
}

DLGTEMPLATE* GetRtLDlgTemplate(int dlgId) {
    DLGTEMPLATE* tpl = DupTemplate(dlgId);
    SetDlgTemplateRtl(tpl);
    return tpl;
}

struct AppDialogInit {
    DLGPROC proc;
    LPARAM data;
};

static INT_PTR CALLBACK AppDialogDispatch(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    constexpr const wchar_t* prop = L"SumatraAppDialogProc";
    DLGPROC proc = (DLGPROC)GetPropW(hwnd, prop);
    if (msg == WM_INITDIALOG) {
        auto* init = (AppDialogInit*)lp;
        proc = init->proc;
        SetPropW(hwnd, prop, (HANDLE)proc);
        INT_PTR result = proc(hwnd, msg, wp, init->data);
        if (IsWindow(hwnd)) {
            // Run after dialog-specific initialization/themes. Include editable
            // combos and child pages, without changing each dialog's behavior.
            AppDialogUseStandardControls(hwnd);
            AppDialogApplyChrome(hwnd);
        }
        return result;
    }
    INT_PTR result = proc ? proc(hwnd, msg, wp, lp) : FALSE;
    if (msg == WM_NCDESTROY) {
        RemovePropW(hwnd, prop);
    }
    return result;
}

// creates a dialog box that dynamically gets a right-to-left layout if needed
INT_PTR CreateAppDialogBox(int dlgId, HWND parent, DLGPROC DlgProc, LPARAM data) {
    RegisterCustomListBox();
    RegisterCustomComboBox();
    AppDialogInit init{DlgProc, data};
    bool isRtl = IsUIRtl();
    bool isDefaultFont = IsAppFontSizeDefault();
    if (!isRtl && isDefaultFont) {
        return DialogBoxParam(nullptr, MAKEINTRESOURCE(dlgId), parent, AppDialogDispatch, (LPARAM)&init);
    }

    DLGTEMPLATE* tpl = DupTemplate(dlgId);
    int fntSize = GetAppFontSize();
    if (isDefaultFont) {
        SetDlgTemplateRtl(tpl);
    } else {
        SetDlgTemplateExFont(tpl, isRtl, fntSize);
    }

    INT_PTR res = DialogBoxIndirectParamW(nullptr, tpl, parent, AppDialogDispatch, (LPARAM)&init);
    free(tpl);
    return res;
}

HWND CreateAppDialogModeless(int dlgId, HWND parent, DLGPROC DlgProc, LPARAM data) {
    RegisterCustomListBox();
    RegisterCustomComboBox();
    AppDialogInit init{DlgProc, data};
    bool isRtl = IsUIRtl();
    bool isDefaultFont = IsAppFontSizeDefault();
    if (!isRtl && isDefaultFont) {
        return CreateDialogParamW(nullptr, MAKEINTRESOURCE(dlgId), parent, AppDialogDispatch, (LPARAM)&init);
    }

    DLGTEMPLATE* tpl = DupTemplate(dlgId);
    int fntSize = GetAppFontSize();
    if (isDefaultFont) {
        SetDlgTemplateRtl(tpl);
    } else {
        SetDlgTemplateExFont(tpl, isRtl, fntSize);
    }

    HWND hwnd = CreateDialogIndirectParamW(nullptr, tpl, parent, AppDialogDispatch, (LPARAM)&init);
    free(tpl);
    return hwnd;
}

/* For passing data to/from GetPassword dialog */
struct Dialog_GetPassword_Data {
    const char* fileName; /* name of the file for which we need the password */
    char* pwdOut;         /* password entered by the user */
    bool* remember;       /* remember the password (encrypted) or ask again? */
    bool* showPassword;   /* keep the "show password" state across retries */
};

static INT_PTR CALLBACK Dialog_GetPassword_Proc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp) {
    Dialog_GetPassword_Data* data;

    //[ ACCESSKEY_GROUP Password Dialog
    if (WM_INITDIALOG == msg) {
        data = (Dialog_GetPassword_Data*)lp;
        HwndSetText(hDlg, _TRA("Enter password"));
        SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)data);
        if (UseDarkModeLib()) {
            DarkMode::setDarkWndSafe(hDlg);
        }
        UpdateWindowCaptionTheme(hDlg);
        EnableWindow(GetDlgItem(hDlg, IDC_REMEMBER_PASSWORD), data->remember != nullptr);

        TempStr txt = str::FormatTemp(_TRA("Enter password for %s"), data->fileName);
        HwndSetDlgItemText(hDlg, IDC_GET_PASSWORD_LABEL, txt);
        HwndSetDlgItemText(hDlg, IDC_GET_PASSWORD_EDIT, "");
        HwndSetDlgItemText(hDlg, IDC_STATIC, _TRA("&Password:"));
        HwndSetDlgItemText(hDlg, IDC_SHOW_PASSWORD, _TRA("&Show password"));
        HwndSetDlgItemText(hDlg, IDC_REMEMBER_PASSWORD, _TRA("&Remember the password for this document"));
        HwndSetDlgItemText(hDlg, IDOK, _TRA("OK"));
        HwndSetDlgItemText(hDlg, IDCANCEL, _TRA("Cancel"));
        if (data->showPassword && *data->showPassword) {
            CheckDlgButton(hDlg, IDC_SHOW_PASSWORD, BST_CHECKED);
            HWND hwndEdit = GetDlgItem(hDlg, IDC_GET_PASSWORD_EDIT);
            SendMessageW(hwndEdit, EM_SETPASSWORDCHAR, 0, 0);
            InvalidateRect(hwndEdit, nullptr, TRUE);
        }

        CenterDialog(hDlg);
        HwndSetFocus(GetDlgItem(hDlg, IDC_GET_PASSWORD_EDIT));
        BringWindowToTop(hDlg);
        return FALSE;
    }
    //] ACCESSKEY_GROUP Password Dialog

    char* tmp;
    switch (msg) {
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDOK:
                    data = (Dialog_GetPassword_Data*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
                    tmp = HwndGetTextTemp(GetDlgItem(hDlg, IDC_GET_PASSWORD_EDIT));
                    data->pwdOut = str::Dup(tmp);
                    if (data->remember) {
                        *data->remember = BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_REMEMBER_PASSWORD);
                    }
                    EndDialog(hDlg, IDOK);
                    return TRUE;

                case IDCANCEL:
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;

                case IDC_SHOW_PASSWORD: {
                    HWND hwndEdit = GetDlgItem(hDlg, IDC_GET_PASSWORD_EDIT);
                    bool show = BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_SHOW_PASSWORD);
                    data = (Dialog_GetPassword_Data*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
                    if (data && data->showPassword) {
                        *data->showPassword = show;
                    }
                    SendMessageW(hwndEdit, EM_SETPASSWORDCHAR, show ? 0 : (WPARAM)L'\x25CF', 0);
                    InvalidateRect(hwndEdit, nullptr, TRUE);
                    return TRUE;
                }
            }
            break;
    }
    return FALSE;
}

/* Shows a 'get password' dialog for a given file.
   Returns a password entered by user as a newly allocated string or
   nullptr if user cancelled the dialog or there was an error.
   Caller needs to free() the result.
*/
char* Dialog_GetPassword(HWND hwndParent, const char* fileName, bool* rememberPassword, bool* showPassword) {
    Dialog_GetPassword_Data data = {nullptr};
    data.fileName = fileName;
    data.remember = rememberPassword;
    data.showPassword = showPassword;

    INT_PTR res = CreateAppDialogBox(IDD_DIALOG_GET_PASSWORD, hwndParent, Dialog_GetPassword_Proc, (LPARAM)&data);
    if (IDOK != res) {
        free(data.pwdOut);
        return nullptr;
    }
    return data.pwdOut;
}

/* For passing data to/from GoToPage dialog */
struct Dialog_GoToPage_Data {
    char* currPageLabel = nullptr; // currently shown page label
    int pageCount = 0;             // total number of pages
    bool onlyNumeric = false;      // whether the page label must be numeric
    char* newPageLabel = nullptr;  // page number entered by user

    ~Dialog_GoToPage_Data() {
        str::Free(currPageLabel);
        str::Free(newPageLabel);
    }
};

static INT_PTR CALLBACK Dialog_GoToPage_Proc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp) {
    HWND editPageNo;
    Dialog_GoToPage_Data* data;

    //[ ACCESSKEY_GROUP GoTo Page Dialog
    if (WM_INITDIALOG == msg) {
        data = (Dialog_GoToPage_Data*)lp;
        SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)data);
        if (UseDarkModeLib()) {
            DarkMode::setDarkWndSafe(hDlg);
        }
        UpdateWindowCaptionTheme(hDlg);
        HwndSetText(hDlg, _TRA("Go to page"));

        editPageNo = GetDlgItem(hDlg, IDC_GOTO_PAGE_EDIT);
        if (!data->onlyNumeric) {
            SetWindowLong(editPageNo, GWL_STYLE, GetWindowLong(editPageNo, GWL_STYLE) & ~ES_NUMBER);
        }
        ReportIf(!data->currPageLabel);
        HwndSetDlgItemText(hDlg, IDC_GOTO_PAGE_EDIT, data->currPageLabel);
        TempStr totalCount = str::FormatTemp(_TRA("(of %d)"), data->pageCount);
        HwndSetDlgItemText(hDlg, IDC_GOTO_PAGE_LABEL_OF, totalCount);

        EditSelectAll(editPageNo);
        HwndSetDlgItemText(hDlg, IDC_STATIC, _TRA("&Go to page:"));
        HwndSetDlgItemText(hDlg, IDOK, _TRA("Go to page"));
        HwndSetDlgItemText(hDlg, IDCANCEL, _TRA("Cancel"));

        CenterDialog(hDlg);
        HwndSetFocus(editPageNo);
        return FALSE;
    }
    //] ACCESSKEY_GROUP GoTo Page Dialog

    char* tmp;
    switch (msg) {
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDOK:
                    data = (Dialog_GoToPage_Data*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
                    editPageNo = GetDlgItem(hDlg, IDC_GOTO_PAGE_EDIT);
                    tmp = HwndGetTextTemp(editPageNo);
                    str::ReplaceWithCopy(&data->newPageLabel, tmp);
                    EndDialog(hDlg, IDOK);
                    return TRUE;

                case IDCANCEL:
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

/* Shows a 'go to page' dialog and returns the page label entered by the user
   or nullptr if user clicked the "cancel" button or there was an error.
   The caller must free() the result. */
char* Dialog_GoToPage(HWND hwnd, const char* currentPageLabel, int pageCount, bool onlyNumeric) {
    Dialog_GoToPage_Data data;
    data.currPageLabel = str::Dup(currentPageLabel);
    data.pageCount = pageCount;
    data.onlyNumeric = onlyNumeric;
    data.newPageLabel = nullptr;

    CreateAppDialogBox(IDD_DIALOG_GOTO_PAGE, hwnd, Dialog_GoToPage_Proc, (LPARAM)&data);
    return str::Dup(data.newPageLabel);
}

/* For passing data to/from Find dialog */
struct Dialog_Find_Data {
    char* searchTerm;
    bool matchCase;
    WNDPROC editWndProc;
};

static LRESULT CALLBACK Dialog_Find_Edit_Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ExtendedEditWndProc(hwnd, msg, wp, lp);

    Dialog_Find_Data* data = (Dialog_Find_Data*)GetWindowLongPtr(GetParent(hwnd), GWLP_USERDATA);
    return CallWindowProc(data->editWndProc, hwnd, msg, wp, lp);
}

static INT_PTR CALLBACK Dialog_Find_Proc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp) {
    Dialog_Find_Data* data;

    switch (msg) {
        case WM_INITDIALOG: {
            //[ ACCESSKEY_GROUP Find Dialog
            data = (Dialog_Find_Data*)lp;
            SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)data);
            if (UseDarkModeLib()) {
                DarkMode::setDarkWndSafe(hDlg);
            }
            UpdateWindowCaptionTheme(hDlg);
            HwndSetText(hDlg, _TRA("Find"));
            HwndSetDlgItemText(hDlg, IDC_STATIC, _TRA("&Find what:"));
            HwndSetDlgItemText(hDlg, IDC_MATCH_CASE, _TRA("&Match case"));
            HwndSetDlgItemText(hDlg, IDC_FIND_NEXT_HINT, _TRA("Hint: Use the F3 key for finding again"));
            HwndSetDlgItemText(hDlg, IDOK, _TRA("Find"));
            HwndSetDlgItemText(hDlg, IDCANCEL, _TRA("Cancel"));
            if (data->searchTerm) {
                HwndSetDlgItemText(hDlg, IDC_FIND_EDIT, data->searchTerm);
            }
            data->searchTerm = nullptr;
            CheckDlgButton(hDlg, IDC_MATCH_CASE, data->matchCase ? BST_CHECKED : BST_UNCHECKED);
            data->editWndProc = (WNDPROC)SetWindowLongPtr(GetDlgItem(hDlg, IDC_FIND_EDIT), GWLP_WNDPROC,
                                                          (LONG_PTR)Dialog_Find_Edit_Proc);
            EditSelectAll(GetDlgItem(hDlg, IDC_FIND_EDIT));

            CenterDialog(hDlg);
            HwndSetFocus(GetDlgItem(hDlg, IDC_FIND_EDIT));
            return FALSE;
            //] ACCESSKEY_GROUP Find Dialog
        }

        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDOK: {
                    data = (Dialog_Find_Data*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
                    TempStr tmp = HwndGetTextTemp(GetDlgItem(hDlg, IDC_FIND_EDIT));
                    data->searchTerm = str::Dup(tmp);
                    data->matchCase = BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_MATCH_CASE);
                    EndDialog(hDlg, IDOK);
                    return TRUE;
                }

                case IDCANCEL:
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

/* Shows a 'Find' dialog and returns the new search term entered by the user
   or nullptr if the search was canceled. previousSearch is the search term to
   be displayed as default. */
char* Dialog_Find(HWND hwnd, const char* previousSearch, bool* matchCase) {
    Dialog_Find_Data data;
    data.searchTerm = str::DupTemp(previousSearch);
    data.matchCase = matchCase ? *matchCase : false;
    INT_PTR res = CreateAppDialogBox(IDD_DIALOG_FIND, hwnd, Dialog_Find_Proc, (LPARAM)&data);
    if (res != IDOK) {
        return nullptr;
    }

    if (matchCase) {
        *matchCase = data.matchCase;
    }
    return data.searchTerm;
}

/* For passing data to/from ChangeLanguage dialog */
struct Dialog_ChangeLanguage_Data {
    const char* langCode;
};

// maps listbox index to lang index when filtered
static Vec<int>* gLangListMap = nullptr;

static void FilterLangList(HWND hDlg, const char* filter, const char* currLangCode) {
    HWND langList = GetDlgItem(hDlg, IDC_CHANGE_LANG_LANG_LIST);
    ListBox_ResetContent(langList);

    delete gLangListMap;
    gLangListMap = new Vec<int>();

    int itemToSelect = 0;
    for (int i = 0; i < trans::GetLangsCount(); i++) {
        const char* name = trans::GetLangNameByIdx(i);
        if (filter && *filter && !str::ContainsI(name, filter)) {
            continue;
        }
        auto langName = ToWStrTemp(name);
        ListBox_AppendString_NoSort(langList, langName);
        const char* langCode = trans::GetLangCodeByIdx(i);
        if (str::Eq(langCode, currLangCode)) {
            itemToSelect = gLangListMap->Size();
        }
        gLangListMap->Append(i);
    }
    if (gLangListMap->Size() > 0) {
        ListBox_SetCurSel(langList, itemToSelect);
    }
}

static INT_PTR CALLBACK Dialog_ChangeLanguage_Proc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp) {
    Dialog_ChangeLanguage_Data* data;
    HWND langList;

    if (WM_INITDIALOG == msg) {
        DIALOG_SIZER_START(sz)
        DIALOG_SIZER_ENTRY(IDOK, DS_MoveX | DS_MoveY)
        DIALOG_SIZER_ENTRY(IDCANCEL, DS_MoveX | DS_MoveY)
        DIALOG_SIZER_ENTRY(IDC_CHANGE_LANG_SEARCH, DS_SizeX)
        DIALOG_SIZER_ENTRY(IDC_CHANGE_LANG_LANG_LIST, DS_SizeY | DS_SizeX)
        DIALOG_SIZER_END()
        DialogSizer_Set(hDlg, sz, TRUE);

        data = (Dialog_ChangeLanguage_Data*)lp;
        SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)data);
        if (UseDarkModeLib()) {
            DarkMode::setDarkWndSafe(hDlg);
        }
        UpdateWindowCaptionTheme(hDlg);
        // for non-latin languages this depends on the correct fonts being installed,
        // otherwise all the user will see are squares
        HwndSetText(hDlg, _TRA("Change Language"));

        FilterLangList(hDlg, nullptr, data->langCode);

        langList = GetDlgItem(hDlg, IDC_CHANGE_LANG_LANG_LIST);
        // the language list is meant to be laid out left-to-right
        SetWindowExStyle(langList, WS_EX_LAYOUTRTL, false);
        HwndSetDlgItemText(hDlg, IDOK, _TRA("OK"));
        HwndSetDlgItemText(hDlg, IDCANCEL, _TRA("Cancel"));

        RegisterAppDialogForTheme(
            hDlg,
            [](HWND dialog, void*) {
                AppDialogApplyChrome(dialog);
                RedrawWindow(dialog, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            },
            nullptr);

        CenterDialog(hDlg);
        HwndSetFocus(GetDlgItem(hDlg, IDC_CHANGE_LANG_SEARCH));
        return FALSE;
    }

    switch (msg) {
        case WM_COMMAND:
            data = (Dialog_ChangeLanguage_Data*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
            if (LOWORD(wp) == IDC_CHANGE_LANG_SEARCH && HIWORD(wp) == EN_CHANGE) {
                char* filter = HwndGetTextTemp(GetDlgItem(hDlg, IDC_CHANGE_LANG_SEARCH));
                FilterLangList(hDlg, filter, data->langCode);
                return TRUE;
            }
            if (HIWORD(wp) == LBN_DBLCLK) {
                ReportIf(IDC_CHANGE_LANG_LANG_LIST != LOWORD(wp));
                langList = GetDlgItem(hDlg, IDC_CHANGE_LANG_LANG_LIST);
                ReportIf(langList != (HWND)lp);
                int idx = (int)ListBox_GetCurSel(langList);
                if (gLangListMap && idx >= 0 && idx < gLangListMap->Size()) {
                    int langIdx = gLangListMap->At(idx);
                    data->langCode = trans::GetLangCodeByIdx(langIdx);
                    EndDialog(hDlg, IDOK);
                }
                return FALSE;
            }
            switch (LOWORD(wp)) {
                case IDOK: {
                    langList = GetDlgItem(hDlg, IDC_CHANGE_LANG_LANG_LIST);
                    int idx = ListBox_GetCurSel(langList);
                    if (gLangListMap && idx >= 0 && idx < gLangListMap->Size()) {
                        int langIdx = gLangListMap->At(idx);
                        data->langCode = trans::GetLangCodeByIdx(langIdx);
                    }
                    EndDialog(hDlg, IDOK);
                }
                    return TRUE;

                case IDCANCEL:
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;
            }
            break;
    }

    return FALSE;
}

/* Returns nullptr  -1 if user choses 'cancel' */
const char* Dialog_ChangeLanguge(HWND hwnd, const char* currLangCode) {
    Dialog_ChangeLanguage_Data data;
    data.langCode = currLangCode;

    INT_PTR res = CreateAppDialogBox(IDD_DIALOG_CHANGE_LANGUAGE, hwnd, Dialog_ChangeLanguage_Proc, (LPARAM)&data);
    delete gLangListMap;
    gLangListMap = nullptr;
    if (IDCANCEL == res) {
        return nullptr;
    }
    return data.langCode;
}

TempStr ZoomLevelStr(float zoom) {
    if (zoom == kZoomFitPage) {
        return (TempStr)_TRA("Fit Page");
    }
    if (zoom == kZoomFitWidth) {
        return (TempStr)_TRA("Fit Width");
    }
    if (zoom == kZoomFitContent) {
        return (TempStr)_TRA("Fit Content");
    }
    if (zoom == kZoomShrinkToFit) {
        return (TempStr)_TRA("Shrink To Fit");
    }
    if (zoom == 0) {
        return (TempStr) "-";
    }
    TempStr res = str::FormatTemp("%.f%%", zoom);
    return res;
}

// clang-format off
static float gZoomLevels[] = {
    kZoomFitPage,
    kZoomFitWidth,
    kZoomFitContent,
    kZoomShrinkToFit,
    0,
    6400.0,
    3200.0,
    1600.0,
    800.0,
    400.0,
    200.0,
    150.0,
    125.0,
    100.0,
    50.0,
    25.0,
    12.5,
    8.33f
};
static float gZoomLevelsChm[] = {
    800.0,
    400.0,
    200.0,
    150.0,
    125.0,
    100.0,
    50.0,
    25.0,
};
// clang-format on

static Vec<float>* gCurrZoomLevels = nullptr;

static void AddZoomLevel(float zoomLevel, HWND hwnd, Vec<float>* levels) {
    TempStr s = ZoomLevelStr(zoomLevel);
    CbAddString(hwnd, s);
    levels->Append(zoomLevel);
}

static void SetupZoomComboBox(HWND hDlg, UINT idComboBox, bool forChm, float currZoom) {
    HWND hwnd = GetDlgItem(hDlg, idComboBox);

    auto prefs = gGlobalPrefs;
    auto customZoomLevels = prefs->zoomLevels;
    auto currZoomLevels = new Vec<float>();
    int n = customZoomLevels->Size();
    if (n > 0) {
        if (!forChm) {
            float* zoomLevels = gZoomLevels;
            for (int i = 0; i < 4; i++) {
                AddZoomLevel(zoomLevels[i], hwnd, currZoomLevels);
            }
        }
        float maxZoom = forChm ? 800 : kZoomMax;
        float minZoom = forChm ? 16 : kZoomMin;
        for (int i = 0; i < n; i++) {
            float zl = customZoomLevels->At(n - i - 1); // largest first
            if (zl >= minZoom && zl <= maxZoom) {
                AddZoomLevel(zl, hwnd, currZoomLevels);
            }
        }
    } else {
        float* zoomLevels = forChm ? gZoomLevelsChm : gZoomLevels;
        n = forChm ? dimofi(gZoomLevelsChm) : dimofi(gZoomLevels);
        for (int i = 0; i < n; i++) {
            AddZoomLevel(zoomLevels[i], hwnd, currZoomLevels);
        }
    }

    n = currZoomLevels->Size();
    for (int i = 0; i < n; i++) {
        float zl = currZoomLevels->At(i);
        if (zl == currZoom) {
            CbSetCurrentSelection(hwnd, i);
        }
    }

    if (SendDlgItemMessage(hDlg, idComboBox, CB_GETCURSEL, 0, 0) == -1) {
        TempStr customZoom = str::FormatTemp("%.0f%%", currZoom);
        SetDlgItemTextW(hDlg, idComboBox, ToWStrTemp(customZoom));
    }
    // CBS_DROPDOWN selects the edit text after CB_SETCURSEL; clear so idle
    // Options rows do not look "highlighted".
    SendMessageW(hwnd, CB_SETEDITSEL, 0, MAKELPARAM(-1, 0));
    delete gCurrZoomLevels;
    gCurrZoomLevels = currZoomLevels;
}

static float GetZoomComboBoxValue(HWND hDlg, UINT idComboBox, float defaultZoom) {
    float newZoom = defaultZoom;
    int idx = ComboBox_GetCurSel(GetDlgItem(hDlg, idComboBox));
    if (idx == -1) {
        char* customZoom = HwndGetTextTemp(GetDlgItem(hDlg, idComboBox));
        float zoom = (float)atof(customZoom);
        newZoom = limitValue(zoom, kZoomMin, kZoomMax);
        return newZoom;
    }
    newZoom = gCurrZoomLevels->At(idx);
    if (newZoom == 0) {
        newZoom = defaultZoom;
    }
    return newZoom;
}

struct Dialog_CustomZoom_Data {
    float zoomArg = 0;
    float zoomResult = 0;
    bool forChm = false;
};

static INT_PTR CALLBACK Dialog_CustomZoom_Proc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp) {
    Dialog_CustomZoom_Data* data;

    switch (msg) {
        case WM_INITDIALOG:
            //[ ACCESSKEY_GROUP Zoom Dialog
            data = (Dialog_CustomZoom_Data*)lp;
            SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)data);
            if (UseDarkModeLib()) {
                DarkMode::setDarkWndSafe(hDlg);
            }
            UpdateWindowCaptionTheme(hDlg);
            SetupZoomComboBox(hDlg, IDC_DEFAULT_ZOOM, data->forChm, data->zoomArg);

            HwndSetText(hDlg, _TRA("Zoom factor"));
            HwndSetDlgItemText(hDlg, IDC_STATIC, _TRA("&Magnification:"));
            HwndSetDlgItemText(hDlg, IDOK, _TRA("Zoom"));
            HwndSetDlgItemText(hDlg, IDCANCEL, _TRA("Cancel"));

            CenterDialog(hDlg);
            HwndSetFocus(GetDlgItem(hDlg, IDC_DEFAULT_ZOOM));
            return FALSE;
            //] ACCESSKEY_GROUP Zoom Dialog

        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDOK:
                    data = (Dialog_CustomZoom_Data*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
                    data->zoomResult = GetZoomComboBoxValue(hDlg, IDC_DEFAULT_ZOOM, data->zoomArg);
                    EndDialog(hDlg, IDOK);
                    return TRUE;

                case IDCANCEL:
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

bool Dialog_CustomZoom(HWND hwnd, bool forChm, float* currZoomInOut) {
    Dialog_CustomZoom_Data data;
    data.forChm = forChm;
    data.zoomArg = *currZoomInOut;
    INT_PTR res = CreateAppDialogBox(IDD_DIALOG_CUSTOM_ZOOM, hwnd, Dialog_CustomZoom_Proc, (LPARAM)&data);
    if (res == IDCANCEL) {
        return false;
    }

    *currZoomInOut = data.zoomResult;
    return true;
}

static INT_PTR CALLBACK Dialog_ChangeScrollbar_Proc(HWND hDlg, UINT msg, WPARAM wp, LPARAM) {
    switch (msg) {
        case WM_INITDIALOG: {
            if (UseDarkModeLib()) {
                DarkMode::setDarkWndSafe(hDlg);
            }
            UpdateWindowCaptionTheme(hDlg);
            const char* s = gGlobalPrefs->scrollbars;
            int checkId = IDC_SCROLLBAR_WINDOWS;
            if (str::EqI(s, "smart")) {
                checkId = IDC_SCROLLBAR_SMART;
            } else if (str::EqI(s, "hidden")) {
                checkId = IDC_SCROLLBAR_HIDDEN;
            }
            CheckRadioButton(hDlg, IDC_SCROLLBAR_WINDOWS, IDC_SCROLLBAR_HIDDEN, checkId);
            HwndSetText(hDlg, _TRA("Change Scrollbar"));
            HwndSetDlgItemText(hDlg, IDC_SCROLLBAR_WINDOWS, _TRA("Standard scrollbars"));
            HwndSetDlgItemText(hDlg, IDC_SCROLLBAR_SMART, _TRA("Auto-hide scrollbars"));
            HwndSetDlgItemText(hDlg, IDC_SCROLLBAR_HIDDEN, _TRA("No scrollbars"));
            HwndSetDlgItemText(hDlg, IDOK, _TRA("OK"));
            HwndSetDlgItemText(hDlg, IDCANCEL, _TRA("Cancel"));
            CenterDialog(hDlg);
            return TRUE;
        }
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDOK: {
                    const char* val = "windows";
                    if (IsDlgButtonChecked(hDlg, IDC_SCROLLBAR_SMART) == BST_CHECKED) {
                        val = "smart";
                    } else if (IsDlgButtonChecked(hDlg, IDC_SCROLLBAR_HIDDEN) == BST_CHECKED) {
                        val = "hidden";
                    }
                    str::ReplaceWithCopy(&gGlobalPrefs->scrollbars, val);
                    EndDialog(hDlg, IDOK);
                    return TRUE;
                }
                case IDCANCEL:
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

bool Dialog_ChangeScrollbar(HWND hwnd) {
    INT_PTR res = CreateAppDialogBox(IDD_DIALOG_CHANGE_SCROLLBAR, hwnd, Dialog_ChangeScrollbar_Proc, 0);
    return res == IDOK;
}

static const int gSettingsGeneralControls[] = {IDC_GROUP_UPDATE,
                                               IDC_CHECK_FOR_UPDATES,
                                               IDC_GROUP_SESSION,
                                               IDC_REMEMBER_OPENED_FILES,
                                               IDC_REMEMBER_STATE_PER_DOCUMENT,
                                               IDC_RESTORE_SESSION,
                                               IDC_LAZY_LOADING,
                                               IDC_REUSE_INSTANCE,
                                               IDC_GROUP_FILE_CHANGES,
                                               IDC_RELOAD_MODIFIED,
                                               IDC_GROUP_ANNOT_AUTHOR,
                                               IDC_DEFAULT_AUTHOR_LABEL,
                                               IDC_DEFAULT_AUTHOR};
static const int gSettingsInterfaceControls[] = {IDC_GROUP_APPEARANCE,
                                                 IDC_THEME_LABEL,
                                                 IDC_THEME,
                                                 IDC_LIGHT_WARM_INTENSITY_LABEL,
                                                 IDC_LIGHT_WARM_INTENSITY,
                                                 IDC_LIGHT_WARM_RESET,
                                                 IDC_LIGHT_WARM_BRIGHTNESS_LABEL,
                                                 IDC_LIGHT_WARM_BRIGHTNESS,
                                                 IDC_CUSTOM_BASE_COLOR,
                                                 IDC_CUSTOM_PAGE_COLOR_LABEL,
                                                 IDC_CUSTOM_PAGE_COLOR,
                                                 IDC_CUSTOM_MARGIN_COLOR_LABEL,
                                                 IDC_CUSTOM_MARGIN_COLOR,
                                                 IDC_DOCUMENT_COLOR_LABEL,
                                                 IDC_DOCUMENT_COLOR,
                                                 IDC_GROUP_TOOLBAR,
                                                 IDC_USE_TABS,
                                                 IDC_NO_HOME_TAB,
                                                 IDC_SHOW_MENUBAR_WITH_TABS,
                                                 IDC_SHOW_TOOLBAR,
                                                 IDC_SHOW_ANNOT_TOOLBAR_BUTTONS,
                                                 IDC_SHOW_EBOOK_TOOLBAR_BUTTONS,
                                                 IDC_SHOW_DISPLAY_TOOLBAR_BUTTONS,
                                                 IDC_SHOW_READING_TOOLBAR_BUTTONS,
                                                 IDC_TABS_MRU,
                                                 IDC_TAB_FONT_SIZE_LABEL,
                                                 IDC_TAB_FONT_SIZE,
                                                 IDC_TAB_BAR_HEIGHT_LABEL,
                                                 IDC_TAB_BAR_HEIGHT,
                                                 IDC_MAX_OPEN_DOCUMENTS_LABEL,
                                                 IDC_MAX_OPEN_DOCUMENTS,
                                                 IDC_GROUP_SCROLLBARS,
                                                 IDC_SCROLLBARS_LABEL,
                                                 IDC_SCROLLBARS,
                                                 IDC_GROUP_SIDEBAR,
                                                 IDC_TREE_FONT_LABEL,
                                                 IDC_TREE_FONT_NAME,
                                                 IDC_TREE_FONT_SIZE_LABEL,
                                                 IDC_TREE_FONT_SIZE,
                                                 IDC_TREE_WRAP_LABELS};
static const int gSettingsReadingControls[] = {IDC_GROUP_DEFAULT_VIEW,
                                               IDC_DEFAULT_LAYOUT_LABEL,
                                               IDC_DEFAULT_LAYOUT,
                                               IDC_DEFAULT_ZOOM_LABEL,
                                               IDC_DEFAULT_ZOOM,
                                               IDC_DEFAULT_SHOW_TOC,
                                               IDC_OPEN_EPUB_CONTINUOUS_FACING,
                                               IDC_GROUP_SCROLLING,
                                               IDC_SMOOTH_SCROLL,
                                               IDC_WHEEL_SCROLL_LINES_LABEL,
                                               IDC_WHEEL_SCROLL_LINES,
                                               IDC_SCROLLBAR_SINGLE_PAGE,
                                               IDC_FAST_SCROLL_OVER_SCROLLBAR,
                                               IDC_GROUP_DISPLAY_QUALITY,
                                               IDC_ENGINEERING_ENHANCE_LABEL,
                                               IDC_ENGINEERING_ENHANCE,
                                               IDC_ENABLE_ANTIALIAS,
                                               IDC_GROUP_EBOOK_FONTS,
                                               IDC_EBOOK_LATIN_FONT_LABEL,
                                               IDC_EBOOK_LATIN_FONT,
                                               IDC_EBOOK_CJK_FONT_LABEL,
                                               IDC_EBOOK_CJK_FONT,
                                               IDC_EBOOK_FONT_SIZE_LABEL,
                                               IDC_EBOOK_FONT_SIZE,
                                               IDC_EBOOK_OVERRIDE_FONT,
                                               IDC_GROUP_FULLSCREEN,
                                               IDC_FULLSCREEN_TOOLBAR_LABEL,
                                               IDC_FULLSCREEN_TOOLBAR,
                                               IDC_PREVENT_SLEEP_FULLSCREEN,
                                               IDC_GROUP_COPY_TEXT,
                                               IDC_COPY_SINGLE_PARAGRAPH,
                                               IDC_GROUP_PAGES,
                                               IDC_SKIP_DELETE_PAGE_CONFIRM};
static const int gSettingsReadAloudControls[] = {
    IDC_GROUP_RA_VOICE,           IDC_RA_VOICE_MODE_LABEL,   IDC_RA_VOICE_MODE,
    IDC_RA_VOICE_PICK_LABEL,      IDC_RA_VOICE_PICK,         IDC_RA_PREVIEW,
    IDC_RA_OFFLINE_VOICES,        IDC_RA_ONLINE_CONFIG,      IDC_GROUP_RA_HIGHLIGHT,
    IDC_RA_HIGHLIGHT_COLOR_LABEL, IDC_RA_HIGHLIGHT_COLOR,    IDC_RA_HIGHLIGHT_RESET,
    IDC_RA_AUTO_FOLLOW,           IDC_GROUP_RA_NARRATION,    IDC_RA_NARRATION_USE_AUDIO,
    IDC_RA_NARRATION_HINT,        IDC_RA_NARRATION_USE_COLOR};
static const int gSettingsOcrControls[] = {IDC_GROUP_OCR,      IDC_AUTO_OCR,         IDC_OCR_DESCRIPTION,
                                           IDC_OCR_AUTO_SAVE,  IDC_OCR_SAVE_WARNING, IDC_GROUP_SMART_TOC,
                                           IDC_TOC_MODE_LABEL, IDC_TOC_MODE,         IDC_TOC_MODE_DESCRIPTION};
static const int gSettingsAiControls[] = {IDC_GROUP_ASK_AI,
                                          IDC_ENABLE_ASK_AI,
                                          IDC_AI_PROVIDER,
                                          IDC_GROUP_INLINE_TRANSLATE,
                                          IDC_ENABLE_INLINE_TRANSLATE,
                                          IDC_TRANSLATE_TARGET_LABEL,
                                          IDC_TRANSLATE_TARGET,
                                          IDC_TRANSLATE_VOLC_AK_LABEL,
                                          IDC_TRANSLATE_VOLC_AK,
                                          IDC_TRANSLATE_VOLC_SK_LABEL,
                                          IDC_TRANSLATE_VOLC_SK,
                                          IDC_TRANSLATE_VOLC_TEST,
                                          IDC_TRANSLATE_HINT,
                                          IDC_GROUP_AITOC_API,
                                          IDC_AITOC_API_BASEURL_LABEL,
                                          IDC_AITOC_API_BASEURL,
                                          IDC_AITOC_API_KEY_LABEL,
                                          IDC_AITOC_API_KEY,
                                          IDC_AITOC_API_MODEL_LABEL,
                                          IDC_AITOC_API_MODEL,
                                          IDC_AITOC_API_TEST,
                                          IDC_AITOC_API_PROFILE_LABEL,
                                          IDC_AITOC_API_PROFILE,
                                          IDC_AITOC_API_ADD,
                                          IDC_AITOC_API_REMOVE,
                                          IDC_AITOC_API_NAME_LABEL,
                                          IDC_AITOC_API_NAME,
                                          IDC_AITOC_API_FETCH_MODELS,
                                          IDC_AITOC_API_CONCURRENCY_LABEL,
                                          IDC_AITOC_API_CONCURRENCY,
                                          IDC_AI_CHAT_GROUP,
                                          IDC_AI_CHAT_PROFILE_LABEL,
                                          IDC_AI_CHAT_PROFILE,
                                          IDC_AI_CHAT_MODEL_LABEL,
                                          IDC_AI_CHAT_MODEL,
                                          IDC_AI_CHAT_CHOOSE,
                                          IDC_AI_CHAT_HINT,
                                          IDC_AI_VISION_HINT};
static const int gSettingsAdvancedControls[] = {IDC_GROUP_WINDOW,
                                                IDC_ESC_TO_EXIT,
                                                IDC_FULL_PATH_IN_TITLE,
                                                IDC_GROUP_DISPLAY,
                                                IDC_CUSTOM_DPI_LABEL,
                                                IDC_CUSTOM_DPI,
                                                IDC_GROUP_PDF,
                                                IDC_SHOW_LINKS,
                                                IDC_SECTION_INVERSESEARCH,
                                                IDC_CMDLINE_LABEL,
                                                IDC_CMDLINE,
                                                IDC_MORE_EXPERT_SETTINGS,
                                                IDC_OPEN_ADVANCED_OPTIONS};

static const int gSettingsSelectionControls[] = {IDC_GROUP_SELTOOL, IDC_SELTOOL_SHOW,           IDC_SELTOOL_AVAIL_LABEL,
                                                 IDC_SELTOOL_AVAIL, IDC_SELTOOL_SELECTED_LABEL, IDC_SELTOOL_SELECTED,
                                                 IDC_SELTOOL_ADD,   IDC_SELTOOL_REMOVE,         IDC_SELTOOL_UP,
                                                 IDC_SELTOOL_DOWN,  IDC_SELTOOL_RESET};

static const int gSettingsShortcutControls[] = {IDC_SHORTCUT_SEARCH,
                                                IDC_SHORTCUT_GROUP,
                                                IDC_SHORTCUT_GROUP_ALL,
                                                IDC_SHORTCUT_GROUP_VIEW,
                                                IDC_SHORTCUT_GROUP_NAVIGATION,
                                                IDC_SHORTCUT_GROUP_ANNOTATIONS,
                                                IDC_SHORTCUT_GROUP_BOOKMARKS,
                                                IDC_SHORTCUT_COMMAND_LABEL,
                                                IDC_SHORTCUT_BINDING_LABEL,
                                                IDC_SHORTCUT_COMMANDS,
                                                IDC_SHORTCUT_HINT,
                                                IDC_SHORTCUT_CLEAR,
                                                IDC_SHORTCUT_STATUS};
static void UpdateShortcutGroupMode(HWND dialog, int availableWidth);
static COLORREF SettingsCategoryBlend(COLORREF bg, COLORREF foreground, int percent);
static void UpdateShortcutEditor(HWND dialog);
static bool gSettingsShortcutsChanged = false;
static int gSettingsInitialPage = 0;

// long translations (German, Russian) need wider labels: move the controls
// right of the labels over, keeping the right edge of the group
// Grow label column and shift fields so translated (often Chinese) labels fit.
static void FitSettingsLabelColumn(HWND hDlg, const int* labelIds, int labelCount, const int* fieldIds, int fieldCount,
                                   int refFieldId, int gapDlg = 6) {
    HWND firstLabel = GetDlgItem(hDlg, labelIds[0]);
    HWND refField = GetDlgItem(hDlg, refFieldId);
    HDC hdc = GetDC(hDlg);
    if (!firstLabel || !refField || !hdc) {
        return;
    }
    HFONT font = (HFONT)SendMessageW(hDlg, WM_GETFONT, 0, 0);
    HFONT oldFont = font ? (HFONT)SelectObject(hdc, font) : nullptr;
    int need = 0;
    for (int i = 0; i < labelCount; i++) {
        TempWStr s = HwndGetTextWTemp(GetDlgItem(hDlg, labelIds[i]));
        RECT rc{};
        DrawTextW(hdc, s, -1, &rc, DT_CALCRECT | DT_SINGLELINE);
        need = std::max(need, (int)(rc.right - rc.left));
    }
    if (oldFont) {
        SelectObject(hdc, oldFont);
    }
    ReleaseDC(hDlg, hdc);

    Rect label = MapRectToWindow(WindowRect(firstLabel), HWND_DESKTOP, hDlg);
    Rect field = MapRectToWindow(WindowRect(refField), HWND_DESKTOP, hDlg);
    int gap = DpiScale(hDlg, gapDlg);
    int shift = label.x + need + gap - field.x;
    if (shift <= 0) {
        return;
    }
    int right = field.Right();
    for (int i = 0; i < labelCount; i++) {
        HWND h = GetDlgItem(hDlg, labelIds[i]);
        Rect r = MapRectToWindow(WindowRect(h), HWND_DESKTOP, hDlg);
        SetWindowPos(h, nullptr, r.x, r.y, r.dx + shift, r.dy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    for (int i = 0; i < fieldCount; i++) {
        HWND h = GetDlgItem(hDlg, fieldIds[i]);
        Rect r = MapRectToWindow(WindowRect(h), HWND_DESKTOP, hDlg);
        int dx = r.dx;
        // full-width controls keep the right edge; short ones just move
        if (r.Right() >= right - 1) {
            dx -= shift;
        } else if (r.Right() + shift > right) {
            dx = std::max(right - (r.x + shift), DpiScale(hDlg, 40));
        }
        // a combo's window height is its dropped-down height
        WCHAR cls[32]{};
        GetClassNameW(h, cls, dimof(cls));
        int dy = str::EqI(cls, L"SumatraCombo") ? DpiScale(hDlg, 300) : r.dy;
        SetWindowPos(h, nullptr, r.x + shift, r.y, dx, dy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static void FitSettingsInterfaceLabels(HWND hDlg) {
    static const int labelIds[] = {IDC_THEME_LABEL, IDC_DOCUMENT_COLOR_LABEL, IDC_SCROLLBARS_LABEL};
    static const int fieldIds[] = {IDC_THEME,
                                   IDC_DOCUMENT_COLOR,
                                   IDC_SCROLLBARS,
                                   IDC_CUSTOM_BASE_COLOR,
                                   IDC_CUSTOM_PAGE_COLOR,
                                   IDC_CUSTOM_MARGIN_COLOR};
    FitSettingsLabelColumn(hDlg, labelIds, dimof(labelIds), fieldIds, dimof(fieldIds), IDC_THEME);
}

static void FitSettingsReadingLabels(HWND hDlg) {
    static const int labelIds[] = {IDC_DEFAULT_LAYOUT_LABEL, IDC_DEFAULT_ZOOM_LABEL,       IDC_EBOOK_LATIN_FONT_LABEL,
                                   IDC_EBOOK_CJK_FONT_LABEL, IDC_FULLSCREEN_TOOLBAR_LABEL, IDC_DEFAULT_AUTHOR_LABEL};
    static const int fieldIds[] = {IDC_DEFAULT_LAYOUT, IDC_DEFAULT_ZOOM,       IDC_EBOOK_LATIN_FONT,
                                   IDC_EBOOK_CJK_FONT, IDC_FULLSCREEN_TOOLBAR, IDC_DEFAULT_AUTHOR};
    FitSettingsLabelColumn(hDlg, labelIds, dimof(labelIds), fieldIds, dimof(fieldIds), IDC_DEFAULT_LAYOUT);
}

static void FitSettingsOcrLabels(HWND hDlg) {
    static const int labelIds[] = {IDC_TOC_MODE_LABEL};
    static const int fieldIds[] = {IDC_TOC_MODE};
    FitSettingsLabelColumn(hDlg, labelIds, dimof(labelIds), fieldIds, dimof(fieldIds), IDC_TOC_MODE);
}

static void FitSettingsReadAloudLabels(HWND hDlg) {
    static const int labelIds[] = {IDC_RA_VOICE_MODE_LABEL, IDC_RA_VOICE_PICK_LABEL, IDC_RA_HIGHLIGHT_COLOR_LABEL};
    static const int fieldIds[] = {IDC_RA_VOICE_MODE,     IDC_RA_VOICE_PICK,    IDC_RA_PREVIEW,
                                   IDC_RA_OFFLINE_VOICES, IDC_RA_ONLINE_CONFIG, IDC_RA_HIGHLIGHT_COLOR,
                                   IDC_RA_HIGHLIGHT_RESET};
    FitSettingsLabelColumn(hDlg, labelIds, dimof(labelIds), fieldIds, dimof(fieldIds), IDC_RA_VOICE_MODE);
}

// Align AI page label/field columns after translation (Chinese labels are wider).
static void FitSettingsAiLabels(HWND hDlg) {
    static const int labelIds[] = {
        IDC_TRANSLATE_TARGET_LABEL,  IDC_TRANSLATE_VOLC_AK_LABEL, IDC_TRANSLATE_VOLC_SK_LABEL,
        IDC_AITOC_API_PROFILE_LABEL, IDC_AITOC_API_NAME_LABEL,    IDC_AITOC_API_BASEURL_LABEL,
        IDC_AITOC_API_KEY_LABEL,     IDC_AITOC_API_MODEL_LABEL,   IDC_AITOC_API_CONCURRENCY_LABEL,
        IDC_AI_CHAT_PROFILE_LABEL,   IDC_AI_CHAT_MODEL_LABEL,
    };
    // Fields that share the main value column.
    static const int fullFieldIds[] = {
        IDC_TRANSLATE_TARGET,  IDC_TRANSLATE_VOLC_AK, IDC_AITOC_API_NAME,
        IDC_AITOC_API_BASEURL, IDC_AITOC_API_KEY,     IDC_AI_CHAT_PROFILE,
    };
    // Fields that leave room for a right-side button.
    static const int midFieldIds[] = {IDC_TRANSLATE_VOLC_SK, IDC_AITOC_API_PROFILE, IDC_AITOC_API_MODEL,
                                      IDC_AITOC_API_CONCURRENCY, IDC_AI_CHAT_MODEL};

    HWND firstLabel = GetDlgItem(hDlg, labelIds[0]);
    HWND firstField = GetDlgItem(hDlg, IDC_TRANSLATE_TARGET);
    if (!firstLabel || !firstField) {
        return;
    }
    HDC hdc = GetDC(hDlg);
    if (!hdc) {
        return;
    }
    HFONT font = (HFONT)SendMessageW(hDlg, WM_GETFONT, 0, 0);
    HFONT oldFont = font ? (HFONT)SelectObject(hdc, font) : nullptr;
    int need = 0;
    for (int id : labelIds) {
        TempWStr s = HwndGetTextWTemp(GetDlgItem(hDlg, id));
        RECT rc{};
        DrawTextW(hdc, s, -1, &rc, DT_CALCRECT | DT_SINGLELINE);
        need = std::max(need, (int)(rc.right - rc.left));
    }
    // Keep the Web AI controls on one row, allowing for translated text widths.
    HWND enable = GetDlgItem(hDlg, IDC_ENABLE_ASK_AI);
    HWND provider = GetDlgItem(hDlg, IDC_AI_PROVIDER);
    Rect enableRect = MapRectToWindow(WindowRect(enable), HWND_DESKTOP, hDlg);
    Rect providerRect = MapRectToWindow(WindowRect(provider), HWND_DESKTOP, hDlg);
    RECT textRect{};
    DrawTextW(hdc, HwndGetTextWTemp(enable), -1, &textRect, DT_CALCRECT | DT_SINGLELINE);
    int enableWidth = textRect.right - textRect.left + DpiScale(hDlg, 24);
    int inlineGap = DpiScale(hDlg, 12);
    int providerX = enableRect.x + enableWidth + inlineGap;
    SetWindowPos(enable, nullptr, enableRect.x, enableRect.y, enableWidth, enableRect.dy,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(provider, nullptr, providerX, providerRect.y, providerRect.Right() - providerX, DpiScale(hDlg, 300),
                 SWP_NOZORDER | SWP_NOACTIVATE);
    if (oldFont) {
        SelectObject(hdc, oldFont);
    }
    ReleaseDC(hDlg, hdc);

    Rect label = MapRectToWindow(WindowRect(firstLabel), HWND_DESKTOP, hDlg);
    Rect field = MapRectToWindow(WindowRect(firstField), HWND_DESKTOP, hDlg);
    int gap = DpiScale(hDlg, 8);
    int shift = label.x + need + gap - field.x;
    if (shift == 0) {
        return;
    }
    // Growing labels: push fields right. Shrinking: leave RC spacing.
    if (shift < 0) {
        return;
    }
    int fullRight = field.Right();
    for (int id : labelIds) {
        HWND h = GetDlgItem(hDlg, id);
        Rect r = MapRectToWindow(WindowRect(h), HWND_DESKTOP, hDlg);
        SetWindowPos(h, nullptr, r.x, r.y, r.dx + shift, r.dy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    for (int id : fullFieldIds) {
        HWND h = GetDlgItem(hDlg, id);
        Rect r = MapRectToWindow(WindowRect(h), HWND_DESKTOP, hDlg);
        int dx = std::max(fullRight - (r.x + shift), DpiScale(hDlg, 80));
        WCHAR cls[32]{};
        GetClassNameW(h, cls, dimof(cls));
        int dy = str::EqI(cls, L"SumatraCombo") ? DpiScale(hDlg, 300) : r.dy;
        SetWindowPos(h, nullptr, r.x + shift, r.y, dx, dy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    for (int id : midFieldIds) {
        HWND h = GetDlgItem(hDlg, id);
        Rect r = MapRectToWindow(WindowRect(h), HWND_DESKTOP, hDlg);
        WCHAR cls[32]{};
        GetClassNameW(h, cls, dimof(cls));
        int dy = str::EqI(cls, L"SumatraCombo") ? DpiScale(hDlg, 300) : r.dy;
        // Keep the right edge so the field never runs under its button.
        int dx = std::max(r.dx - shift, DpiScale(hDlg, 60));
        SetWindowPos(h, nullptr, r.x + shift, r.y, dx, dy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

struct SettingsScrollItem {
    HWND hwnd;
    Rect rect;
    Rect layoutRect;
    int resizeHeight;
    int id = 0;
    bool isGroup = false;
    bool visible = false;
    Rect clip{-1, -1, 0, 0};
};

static Vec<SettingsScrollItem> gSettingsScrollItems;
static struct {
    int current = -1;
    bool treeFonts = false;
    bool ebookFonts = false;
    bool readAloud = false;
} gSettingsPages;
static Vec<Rect> gAppearanceSavedRects;
static Vec<int> gAppearanceSavedHeights;
static bool gAppearanceLayoutReady = false;
static HWND gSettingsScrollbar = nullptr;
static HWND gSettingsFooter = nullptr;
static Rect gSettingsViewport;
static Rect gSettingsCategoryRect;
static Rect gSettingsOkRect;
static Rect gSettingsCancelRect;
static int gSettingsScrollPos = 0;
static int gSettingsScrollMax = 0;
static int gSettingsWheelRemainder = 0;
static int gSettingsClientWidth = 0;
static bool gSettingsScrollLayout = false;
static int gSettingsLayoutDpi = 96;
static constexpr UINT kSettingsDpiLayoutMsg = WM_APP + 0x52;

static void ScaleSettingsLayout(int dpi) {
    int oldDpi = gSettingsLayoutDpi;
    if (dpi <= 0 || dpi == oldDpi) return;
    auto scaleRect = [=](Rect& r) {
        r.x = MulDiv(r.x, dpi, oldDpi);
        r.y = MulDiv(r.y, dpi, oldDpi);
        r.dx = MulDiv(r.dx, dpi, oldDpi);
        r.dy = MulDiv(r.dy, dpi, oldDpi);
    };
    for (auto& item : gSettingsScrollItems) {
        scaleRect(item.rect);
        item.resizeHeight = MulDiv(item.resizeHeight, dpi, oldDpi);
        item.clip = {-1, -1, 0, 0};
    }
    for (int i = 0; i < gAppearanceSavedRects.Size(); i++) {
        scaleRect(gAppearanceSavedRects[i]);
        gAppearanceSavedHeights[i] = MulDiv(gAppearanceSavedHeights[i], dpi, oldDpi);
    }
    scaleRect(gSettingsViewport);
    scaleRect(gSettingsCategoryRect);
    scaleRect(gSettingsOkRect);
    scaleRect(gSettingsCancelRect);
    gSettingsScrollPos = MulDiv(gSettingsScrollPos, dpi, oldDpi);
    gSettingsClientWidth = MulDiv(gSettingsClientWidth, dpi, oldDpi);
    gSettingsLayoutDpi = dpi;
}

static void CompactSettingsPage(HWND hwnd) {
    int firstGroupTop = INT_MAX;
    for (auto& item : gSettingsScrollItems) {
        // The dialog itself may still be hidden during WM_INITDIALOG.
        item.visible = (GetWindowLongPtrW(item.hwnd, GWL_STYLE) & WS_VISIBLE) != 0;
        item.layoutRect = item.rect;
        if (item.visible && item.isGroup) {
            firstGroupTop = std::min(firstGroupTop, item.rect.y);
        }
    }
    if (firstGroupTop == INT_MAX) return;
    int dpi = gSettingsLayoutDpi > 0 ? gSettingsLayoutDpi : DpiGet(hwnd);
    int pad = MulDiv(10, dpi, 96);
    int originalBottom = firstGroupTop;
    int compactBottom = gSettingsViewport.y + MulDiv(4, dpi, 96);
    for (;;) {
        SettingsScrollItem* group = nullptr;
        for (auto& item : gSettingsScrollItems) {
            if (!item.visible || !item.isGroup || item.rect.y < originalBottom) continue;
            if (!group || item.rect.y < group->rect.y) group = &item;
        }
        if (!group) break;
        int y = compactBottom + std::min(pad, group->rect.y - originalBottom);
        int bottom = group->rect.y;
        for (auto& item : gSettingsScrollItems) {
            if (&item == group || !item.visible) continue;
            if (item.rect.y >= group->rect.y && item.rect.y < group->rect.Bottom()) {
                item.layoutRect.y = item.rect.y + y - group->rect.y;
                bottom = std::max(bottom, item.rect.Bottom());
            }
        }
        group->layoutRect.y = y;
        group->layoutRect.dy = std::min(group->rect.dy, bottom - group->rect.y + pad);
        originalBottom = group->rect.Bottom();
        compactBottom = group->layoutRect.Bottom();
    }
    // Advanced options below the optional inverse-search group follow the
    // last visible group, so hiding that group leaves no empty section.
    int trailingTop = INT_MAX;
    for (const auto& item : gSettingsScrollItems) {
        if (item.visible && item.rect.y >= originalBottom) {
            trailingTop = std::min(trailingTop, item.rect.y);
        }
    }
    for (auto& item : gSettingsScrollItems) {
        if (!item.visible) continue;
        if (item.rect.y >= originalBottom && trailingTop != INT_MAX) {
            item.layoutRect.y = compactBottom + pad + item.rect.y - trailingTop;
        }
    }
}

static void WidenSettingsPage(HWND hwnd, int extraWidth) {
    if (extraWidth == 0) {
        return;
    }
    // Keep label columns and compact numeric fields at their original widths.
    // Buttons beside a field follow the right edge; the field fills the space.
    static const int rightIds[] = {IDC_TREE_FONT_SIZE_LABEL, IDC_TREE_FONT_SIZE,   IDC_TRANSLATE_VOLC_TEST,
                                   IDC_AITOC_API_ADD,        IDC_AITOC_API_REMOVE, IDC_AITOC_API_FETCH_MODELS,
                                   IDC_AITOC_API_TEST,       IDC_AI_CHAT_CHOOSE,   IDC_SHORTCUT_BINDING_LABEL,
                                   IDC_SHORTCUT_CLEAR};
    static const int stretchIds[] = {IDC_TRANSLATE_VOLC_SK, IDC_AITOC_API_PROFILE, IDC_AITOC_API_MODEL,
                                     IDC_AI_CHAT_MODEL};
    int right = 0;
    for (const auto& item : gSettingsScrollItems) {
        int id = item.id;
        if (id >= IDC_SHORTCUT_GROUP_ALL && id <= IDC_SHORTCUT_GROUP_BOOKMARKS) continue;
        if (!item.isGroup) right = std::max(right, item.rect.Right());
    }
    int stretchFrom = right - DpiScale(hwnd, 4);
    for (auto& item : gSettingsScrollItems) {
        if (!item.visible) continue;
        int id = item.id;
        if (id >= IDC_SHORTCUT_GROUP_ALL && id <= IDC_SHORTCUT_GROUP_BOOKMARKS) continue;
        bool anchored = false;
        for (int rightId : rightIds) {
            if (id != rightId) continue;
            item.layoutRect.x += extraWidth;
            anchored = true;
            break;
        }
        if (anchored) continue;
        bool stretch = item.isGroup || item.rect.Right() >= stretchFrom;
        for (int stretchId : stretchIds) {
            if (id == stretchId) stretch = true;
        }
        if (stretch) {
            item.layoutRect.dx = std::max(DpiScale(hwnd, 40), item.layoutRect.dx + extraWidth);
        }
    }
}

static int SettingsMinTrackWidth(HWND hwnd) {
    Rect window = WindowRect(hwnd);
    Rect client = ClientRect(hwnd);
    int nc = std::max(0, window.dx - client.dx);
    int dpi = gSettingsLayoutDpi > 0 ? gSettingsLayoutDpi : DpiGet(hwnd);
    int pad = MulDiv(12, dpi, 96);
    int contentMin = gSettingsCategoryRect.Right() + pad + MulDiv(240, dpi, 96);
    int buttonsMin = pad + gSettingsOkRect.dx + MulDiv(8, dpi, 96) + gSettingsCancelRect.dx + pad;
    int minClient = std::max(contentMin, buttonsMin) + GetSystemMetrics(SM_CXVSCROLL);
    int minW = std::max(minClient + nc, MulDiv(360, dpi, 96));
    Rect work = GetWorkAreaRect(window, hwnd);
    if (work.dx > 0) {
        minW = std::min(minW, work.dx);
    }
    return minW;
}

static void PositionSettingsControls(bool scrolling) {
    DeferWinPosHelper moves;
    for (auto& item : gSettingsScrollItems) {
        if (!item.visible) {
            continue;
        }
        Rect r = item.layoutRect;
        r.y -= gSettingsScrollPos;
        Rect clip = r.Intersect(gSettingsViewport);
        // Only controls crossing the viewport edges need new window regions.
        // Regions are local to the child, so a fully visible control keeps its clip.
        if (!clip.IsEmpty()) {
            clip.Offset(-r.x, -r.y);
        } else if (scrolling && item.clip.IsEmpty()) {
            continue;
        }
        if (clip != item.clip) {
            HRGN region =
                clip.IsEmpty() ? CreateRectRgn(0, 0, 0, 0) : CreateRectRgn(clip.x, clip.y, clip.Right(), clip.Bottom());
            if (SetWindowRgn(item.hwnd, region, FALSE)) {
                item.clip = clip;
            } else {
                DeleteObject(region);
            }
        }
        UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW | SWP_NOCOPYBITS;
        if (scrolling || (!item.isGroup && r.dx == WindowRect(item.hwnd).dx)) {
            flags |= SWP_NOSIZE;
        }
        // A combo's closed face is shorter than its drop-down list.
        int height = item.isGroup ? r.dy : item.resizeHeight;
        moves.SetWindowPos(item.hwnd, nullptr, r.x, r.y, r.dx, height, flags);
    }
}

static void ScrollSettingsViewport(HWND hwnd, int pos) {
    pos = limitValue(pos, 0, gSettingsScrollMax);
    if (!gSettingsScrollbar || gSettingsScrollLayout || pos == gSettingsScrollPos) {
        return;
    }
    gSettingsScrollLayout = true;
    gSettingsScrollPos = pos;
    PositionSettingsControls(true);
    SetScrollPos(gSettingsScrollbar, SB_CTL, pos, TRUE);
    gSettingsScrollLayout = false;
    // Coalesce wheel and thumb updates. Leave the stationary navigation and
    // footer out of the erase pass; the scrollbar invalidates itself.
    RECT repaint = ToRECT(gSettingsViewport);
    RedrawWindow(hwnd, &repaint, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

static void LayoutSettingsViewport(HWND hwnd, int pos) {
    if (!gSettingsScrollbar || gSettingsScrollLayout) {
        return;
    }
    gSettingsScrollLayout = true;
    Rect client = ClientRect(hwnd);
    int pad = MulDiv(12, gSettingsLayoutDpi, 96);
    Size okSize = AppDialogButtonSize(GetDlgItem(hwnd, IDOK), gSettingsLayoutDpi);
    Size cancelSize = AppDialogButtonSize(GetDlgItem(hwnd, IDCANCEL), gSettingsLayoutDpi);
    gSettingsOkRect.dx = okSize.dx;
    gSettingsCancelRect.dx = cancelSize.dx;
    gSettingsOkRect.dy = gSettingsCancelRect.dy = std::max(okSize.dy, cancelSize.dy);
    int buttonH = std::max(gSettingsOkRect.dy, gSettingsCancelRect.dy);
    int footerY = std::max(pad, client.dy - pad - buttonH);
    gSettingsViewport.dy = std::max(1, footerY - pad - gSettingsViewport.y);
    int barW = GetSystemMetrics(SM_CXVSCROLL);
    gSettingsViewport.dx = std::max(1, client.dx - barW - gSettingsViewport.x);
    UpdateShortcutGroupMode(hwnd, std::min(gSettingsViewport.dx - pad, client.dx - gSettingsViewport.x - pad));
    CompactSettingsPage(hwnd);
    // extraWidth is negative when the window is narrower than the original
    // layout, so groups and stretch fields follow a horizontal shrink.
    WidenSettingsPage(hwnd, client.dx - gSettingsClientWidth - barW);
    int bottom = gSettingsViewport.y;
    for (const auto& item : gSettingsScrollItems) {
        if (item.visible) {
            bottom = std::max(bottom, item.layoutRect.Bottom());
        }
    }
    gSettingsScrollMax = std::max(0, bottom - gSettingsViewport.Bottom());
    gSettingsScrollPos = limitValue(pos, 0, gSettingsScrollMax);
    PositionSettingsControls(false);
    MoveWindow(GetDlgItem(hwnd, IDC_SETTINGS_CATEGORY), gSettingsCategoryRect.x, gSettingsCategoryRect.y,
               gSettingsCategoryRect.dx, std::max(1, gSettingsViewport.Bottom() - gSettingsCategoryRect.y), FALSE);
    // Keep an opaque footer above content painting, with its buttons on top.
    SetWindowPos(gSettingsFooter, HWND_TOP, 0, gSettingsViewport.Bottom(), client.dx,
                 client.dy - gSettingsViewport.Bottom(), SWP_NOACTIVATE | SWP_NOREDRAW);
    SetWindowPos(GetDlgItem(hwnd, IDCANCEL), HWND_TOP, client.dx - pad - gSettingsCancelRect.dx, footerY,
                 gSettingsCancelRect.dx, gSettingsCancelRect.dy, SWP_NOACTIVATE | SWP_NOREDRAW);
    SetWindowPos(GetDlgItem(hwnd, IDOK), HWND_TOP,
                 client.dx - pad - MulDiv(8, gSettingsLayoutDpi, 96) - gSettingsCancelRect.dx - gSettingsOkRect.dx,
                 footerY, gSettingsOkRect.dx, gSettingsOkRect.dy, SWP_NOACTIVATE | SWP_NOREDRAW);
    MoveWindow(gSettingsScrollbar, client.dx - barW, gSettingsViewport.y, barW, gSettingsViewport.dy, FALSE);
    SCROLLINFO si{sizeof(si)};
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMax = gSettingsViewport.dy + gSettingsScrollMax - 1;
    si.nPage = gSettingsViewport.dy;
    si.nPos = gSettingsScrollPos;
    SetScrollInfo(gSettingsScrollbar, SB_CTL, &si, TRUE);
    ShowWindow(gSettingsScrollbar, gSettingsScrollMax ? SW_SHOWNA : SW_HIDE);
    gSettingsScrollLayout = false;
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

static void EnsureSettingsFocusVisible(HWND hwnd) {
    HWND focus = GetFocus();
    for (const auto& item : gSettingsScrollItems) {
        if (!item.visible || (focus != item.hwnd && !IsChild(item.hwnd, focus))) continue;
        // Combo windows are sized to their dropped height for the list popup.
        // Use the closed face (layoutRect) so focusing a combo does not scroll
        // as if a 300px-tall control were suddenly on screen.
        Rect r = item.layoutRect;
        r.y -= gSettingsScrollPos;
        if (r.y < gSettingsViewport.y) {
            ScrollSettingsViewport(hwnd, gSettingsScrollPos + r.y - gSettingsViewport.y);
        } else if (r.Bottom() > gSettingsViewport.Bottom()) {
            ScrollSettingsViewport(hwnd, gSettingsScrollPos + r.Bottom() - gSettingsViewport.Bottom());
        }
        break;
    }
}

static void SnapshotAppearanceLayout();
static void UpdateWarmIntensityAvailability(HWND hDlg);
static SettingsScrollItem* FindSettingsScrollItem(HWND hwnd);

static void RefreshSettingsComboScrollItem(HWND combo) {
    SettingsScrollItem* item = FindSettingsScrollItem(combo);
    if (!item) {
        return;
    }
    RECT dropped{};
    if (!SendMessageW(combo, CB_GETDROPPEDCONTROLRECT, 0, (LPARAM)&dropped)) {
        return;
    }
    item->resizeHeight = dropped.bottom - dropped.top;
    RECT faceRect{};
    AppDialogComboClosedFaceRect(combo, &faceRect);
    if (faceRect.bottom > 0) {
        POINT origin{0, 0};
        ClientToScreen(combo, &origin);
        RECT windowRc = ToRECT(WindowRect(combo));
        int face = (origin.y - windowRc.top) + faceRect.bottom;
        if (face > 0) {
            item->rect.dy = face;
            item->layoutRect.dy = face;
        }
    }
    item->clip = {-1, -1, 0, 0};
}

static void UpdateWarmIntensityAvailability(HWND hDlg);
static void AlignSettingsLabelsToModelRects(HWND hDlg);

static void SetSettingsPageControlsVisible(HWND hDlg, int page) {
    struct PageControls {
        const int* ids;
        int count;
    } pages[] = {{gSettingsGeneralControls, dimof(gSettingsGeneralControls)},
                 {gSettingsInterfaceControls, dimof(gSettingsInterfaceControls)},
                 {gSettingsReadingControls, dimof(gSettingsReadingControls)},
                 {gSettingsReadAloudControls, dimof(gSettingsReadAloudControls)},
                 {gSettingsOcrControls, dimof(gSettingsOcrControls)},
                 {gSettingsAiControls, dimof(gSettingsAiControls)},
                 {gSettingsShortcutControls, dimof(gSettingsShortcutControls)},
                 {gSettingsSelectionControls, dimof(gSettingsSelectionControls)},
                 {gSettingsAdvancedControls, dimof(gSettingsAdvancedControls)}};
    auto* prefs = (GlobalPrefs*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
    bool showInverseSearch = prefs && prefs->enableTeXEnhancements && CanAccessDisk();
    for (int i = 0; i < dimof(pages); i++) {
        for (int j = 0; j < pages[i].count; j++) {
            int id = pages[i].ids[j];
            bool isInverseSearch = id == IDC_SECTION_INVERSESEARCH || id == IDC_CMDLINE_LABEL || id == IDC_CMDLINE;
            bool show = i == page && (!isInverseSearch || showInverseSearch);
            HWND child = GetDlgItem(hDlg, id);
            if (!child) {
                continue;
            }
            bool visible = (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) != 0;
            if (show != visible) {
                ShowWindow(child, show ? SW_SHOWNA : SW_HIDE);
            }
        }
    }
}

// Labels on hidden pages sit on the same coordinates. Align one page at a time
// so each label centers on its own field.
static void AlignAllSettingsPageLabels(HWND hDlg) {
    int current = gSettingsPages.current;
    for (int page = 0; page < 9; page++) {
        SetSettingsPageControlsVisible(hDlg, page);
        if (page == kSettingsPageInterface) {
            UpdateWarmIntensityAvailability(hDlg);
        }
        AppDialogAlignFieldLabels(hDlg);
    }
    if (current >= 0) {
        SetSettingsPageControlsVisible(hDlg, current);
        if (current == kSettingsPageInterface) {
            UpdateWarmIntensityAvailability(hDlg);
        }
    }
}

static void InitSettingsViewport(HWND hwnd) {
    // Do this before the scroll regions are captured. Later layout restores
    // those rects, so a label moved afterwards would jump back.
    AlignAllSettingsPageLabels(hwnd);
    gSettingsLayoutDpi = DpiGet(hwnd);
    gSettingsScrollItems.Reset();
    gSettingsScrollPos = gSettingsScrollMax = gSettingsWheelRemainder = 0;
    gSettingsClientWidth = ClientRect(hwnd).dx;
    gSettingsCategoryRect = MapRectToWindow(WindowRect(GetDlgItem(hwnd, IDC_SETTINGS_CATEGORY)), HWND_DESKTOP, hwnd);
    gSettingsOkRect = MapRectToWindow(WindowRect(GetDlgItem(hwnd, IDOK)), HWND_DESKTOP, hwnd);
    gSettingsCancelRect = MapRectToWindow(WindowRect(GetDlgItem(hwnd, IDCANCEL)), HWND_DESKTOP, hwnd);
    Rect firstGroup = MapRectToWindow(WindowRect(GetDlgItem(hwnd, IDC_GROUP_UPDATE)), HWND_DESKTOP, hwnd);
    gSettingsViewport =
        Rect(firstGroup.x, gSettingsCategoryRect.y, gSettingsClientWidth - firstGroup.x, gSettingsCategoryRect.dy);
    HFONT labelFont = nullptr;
    int labelHeight = 0;
    DeferWinPosHelper positions;
    for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        int id = GetDlgCtrlID(child);
        if (id == IDOK || id == IDCANCEL || id == IDC_SETTINGS_CATEGORY) continue;
        Rect r = MapRectToWindow(WindowRect(child), HWND_DESKTOP, hwnd);
        int height = r.dy;
        WCHAR cls[32]{};
        GetClassNameW(child, cls, dimof(cls));
        // Resource labels can be shorter than the selected UI font. Their
        // viewport regions must include the full line, even without scrolling.
        if (str::EqI(cls, L"Static")) {
            HFONT font = GetWindowFont(child);
            if (font != labelFont || !labelHeight) {
                labelFont = font;
                HDC dc = GetDC(child);
                HGDIOBJ oldFont = SelectObject(dc, font);
                TEXTMETRICW tm{};
                GetTextMetricsW(dc, &tm);
                SelectObject(dc, oldFont);
                ReleaseDC(child, dc);
                labelHeight = tm.tmHeight + tm.tmExternalLeading;
            }
            if (r.dy < labelHeight) {
                height = r.dy = labelHeight;
                positions.SetWindowPos(child, nullptr, 0, 0, r.dx, r.dy,
                                       SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
            }
        }
        RECT dropped{};
        if (str::EqI(cls, L"SumatraCombo") && SendMessageW(child, CB_GETDROPPEDCONTROLRECT, 0, (LPARAM)&dropped)) {
            height = dropped.bottom - dropped.top;
            // Window rect includes the dropped list. Clip the scroll region to
            // the closed face, or the unthemed frame paints over the next row.
            RECT faceRect{};
            AppDialogComboClosedFaceRect(child, &faceRect);
            if (faceRect.bottom > 0) {
                POINT origin{0, 0};
                ClientToScreen(child, &origin);
                RECT windowRc = ToRECT(WindowRect(child));
                int face = (origin.y - windowRc.top) + faceRect.bottom;
                if (face > 0 && face < r.dy) {
                    r.dy = face;
                }
            }
        }
        // Clip content behind the footer. Move group boxes behind their fields
        // as a batch after walking the dialog's original sibling order.
        LONG_PTR style = GetWindowLongPtrW(child, GWL_STYLE);
        if (!(style & WS_CLIPSIBLINGS)) {
            SetWindowLongPtrW(child, GWL_STYLE, style | WS_CLIPSIBLINGS);
        }
        bool group = str::EqI(cls, L"Button") && (style & BS_TYPEMASK) == BS_GROUPBOX;
        if (group) {
            positions.SetWindowPos(child, HWND_BOTTOM, 0, 0, 0, 0,
                                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOREDRAW);
        }
        gSettingsScrollItems.Append({child, r, r, height, id, group});
    }
    positions.End();
    // Reserve the scrollbar outside the existing controls, without narrowing
    // translated labels or changing each page's established geometry.
    Rect window = WindowRect(hwnd);
    Rect work = GetWorkAreaRect(window, hwnd);
    int margin = DpiScale(hwnd, 16);
    int maxW = work.dx > margin ? work.dx - margin : work.dx;
    int maxH = work.dy > margin ? work.dy - margin : work.dy;
    int width = window.dx + GetSystemMetrics(SM_CXVSCROLL);
    int height = window.dy;
    if (maxW > 0) {
        width = std::min(width, maxW);
    }
    if (maxH > 0) {
        height = std::min(height, maxH);
    }
    int minW = SettingsMinTrackWidth(hwnd);
    if (maxW > 0) {
        minW = std::min(minW, maxW);
    }
    width = std::max(width, minW);
    gSettingsScrollbar = CreateWindowExW(0, RegisterCustomScrollbar(), nullptr, WS_CHILD | SBS_VERT, 0, 0, 0, 0, hwnd,
                                         nullptr, GetModuleHandleW(nullptr), nullptr);
    gSettingsFooter = CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 0, 0, hwnd,
                                      nullptr, GetModuleHandleW(nullptr), nullptr);
    // SetWindowPos sends WM_SIZE synchronously. Lay out just once at the final size.
    gSettingsScrollLayout = true;
    SetWindowPos(hwnd, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    gSettingsScrollLayout = false;
    SnapshotAppearanceLayout();
    UpdateWarmIntensityAvailability(hwnd);
    LayoutSettingsViewport(hwnd, 0);
}

static void InitSettingsTreeFonts(HWND hDlg, const GlobalPrefs* prefs) {
    if (!prefs) {
        return;
    }
    HWND treeFont = GetDlgItem(hDlg, IDC_TREE_FONT_NAME);
    CbAddString(treeFont, _TRA("Automatic"));
    Vec<char*> fontFamilies;
    CollectInstalledLatinFontFamilies(&fontFamilies);
    Vec<char*> cjkFontFamilies;
    CollectInstalledCjkFontFamilies(&cjkFontFamilies);
    for (char* family : cjkFontFamilies) {
        bool exists = false;
        for (char* existing : fontFamilies) {
            if (str::EqI(existing, family)) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            fontFamilies.Append(str::Dup(family));
        }
    }
    int treeFontSelection = 0;
    int treeFontIndex = 1;
    for (char* family : fontFamilies) {
        CbAddString(treeFont, family);
        if (prefs->treeFontName && str::EqI(family, prefs->treeFontName)) {
            treeFontSelection = treeFontIndex;
        }
        treeFontIndex++;
    }
    if (prefs->treeFontName &&
        (str::EqI(prefs->treeFontName, "automatic") || str::Eq(prefs->treeFontName, _TRA("Automatic")))) {
        treeFontSelection = 0;
    }
    CbSetCurrentSelection(treeFont, treeFontSelection);
    DeleteVecMembers(fontFamilies);
    DeleteVecMembers(cjkFontFamilies);
}

static void InitSettingsEbookFonts(HWND hDlg, const GlobalPrefs* prefs) {
    if (!prefs) {
        return;
    }
    Vec<char*> ebookLatinFamilies;
    Vec<char*> ebookCjkFamilies;
    CollectEbookFontFamilies(&ebookLatinFamilies, &ebookCjkFamilies);
    HWND ebookLatinFont = GetDlgItem(hDlg, IDC_EBOOK_LATIN_FONT);
    HWND ebookCjkFont = GetDlgItem(hDlg, IDC_EBOOK_CJK_FONT);
    int ebookLatinSelection = 0;
    int ebookCjkSelection = 0;
    bool ebookLatinFound = false;
    bool ebookCjkFound = false;
    for (int i = 0; i < ebookLatinFamilies.Size(); i++) {
        char* family = ebookLatinFamilies[i];
        CbAddString(ebookLatinFont, family);
        if (EbookLatinFontFamiliesEquivalent(family, prefs->eBookUI.fontFamily)) {
            ebookLatinSelection = i;
            ebookLatinFound = true;
        }
    }
    for (int i = 0; i < ebookCjkFamilies.Size(); i++) {
        char* family = ebookCjkFamilies[i];
        CbAddString(ebookCjkFont, family);
        if (EbookCjkFontFamiliesEquivalent(family, prefs->eBookUI.cjkFontFamily)) {
            ebookCjkSelection = i;
            ebookCjkFound = true;
        }
    }
    if (!ebookLatinFound && prefs->eBookUI.fontFamily) {
        ebookLatinSelection = ebookLatinFamilies.Size();
        CbAddString(ebookLatinFont, prefs->eBookUI.fontFamily);
    }
    if (!ebookCjkFound && prefs->eBookUI.cjkFontFamily) {
        ebookCjkSelection = ebookCjkFamilies.Size();
        CbAddString(ebookCjkFont, prefs->eBookUI.cjkFontFamily);
    }
    CbSetCurrentSelection(ebookLatinFont, ebookLatinSelection);
    CbSetCurrentSelection(ebookCjkFont, ebookCjkSelection);
    InitEbookFontCombo(ebookLatinFont);
    InitEbookFontCombo(ebookCjkFont);
    HWND heightRef = GetDlgItem(hDlg, IDC_DEFAULT_LAYOUT);
    LayoutEbookFontCombo(ebookLatinFont, heightRef);
    LayoutEbookFontCombo(ebookCjkFont, heightRef);
    DeleteVecMembers(ebookLatinFamilies);
    DeleteVecMembers(ebookCjkFamilies);
}

static void ShowSettingsPage(HWND hDlg, int page) {
    struct PageControls {
        const int* ids;
        int count;
    } pages[] = {{gSettingsGeneralControls, dimof(gSettingsGeneralControls)},
                 {gSettingsInterfaceControls, dimof(gSettingsInterfaceControls)},
                 {gSettingsReadingControls, dimof(gSettingsReadingControls)},
                 {gSettingsReadAloudControls, dimof(gSettingsReadAloudControls)},
                 {gSettingsOcrControls, dimof(gSettingsOcrControls)},
                 {gSettingsAiControls, dimof(gSettingsAiControls)},
                 {gSettingsShortcutControls, dimof(gSettingsShortcutControls)},
                 {gSettingsSelectionControls, dimof(gSettingsSelectionControls)},
                 {gSettingsAdvancedControls, dimof(gSettingsAdvancedControls)}};
    page = limitValue(page, 0, dimof(pages) - 1);
    auto* prefs = (GlobalPrefs*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
    if (gSettingsPages.current == page) {
        return;
    }
    // Populate expensive controls once, while the new page is still hidden.
    if (page == kSettingsPageInterface && !gSettingsPages.treeFonts) {
        InitSettingsTreeFonts(hDlg, prefs);
        RefreshSettingsComboScrollItem(GetDlgItem(hDlg, IDC_TREE_FONT_NAME));
        gSettingsPages.treeFonts = true;
    } else if (page == kSettingsPageReading && !gSettingsPages.ebookFonts) {
        InitSettingsEbookFonts(hDlg, prefs);
        RefreshSettingsComboScrollItem(GetDlgItem(hDlg, IDC_EBOOK_LATIN_FONT));
        RefreshSettingsComboScrollItem(GetDlgItem(hDlg, IDC_EBOOK_CJK_FONT));
        gSettingsPages.ebookFonts = true;
    } else if (page == kSettingsPageReadAloud && !gSettingsPages.readAloud) {
        ReadAloudSettingsPageInit(hDlg);
        RefreshSettingsComboScrollItem(GetDlgItem(hDlg, IDC_RA_VOICE_MODE));
        RefreshSettingsComboScrollItem(GetDlgItem(hDlg, IDC_RA_VOICE_PICK));
        gSettingsPages.readAloud = true;
    }
    bool showInverseSearch = prefs && prefs->enableTeXEnhancements && CanAccessDisk();
    DeferWinPosHelper visibility;
    for (int i = 0; i < dimof(pages); i++) {
        if (gSettingsPages.current >= 0 && i != gSettingsPages.current && i != page) {
            continue;
        }
        for (int j = 0; j < pages[i].count; j++) {
            int id = pages[i].ids[j];
            bool isInverseSearch = id == IDC_SECTION_INVERSESEARCH || id == IDC_CMDLINE_LABEL || id == IDC_CMDLINE;
            bool show = i == page && (!isInverseSearch || showInverseSearch);
            HWND child = GetDlgItem(hDlg, id);
            if (show == ((GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) != 0)) {
                continue;
            }
            UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW;
            visibility.SetWindowPos(child, nullptr, 0, 0, 0, 0, flags | (show ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
        }
    }
    visibility.End();
    gSettingsPages.current = page;
    if (page == kSettingsPageInterface) {
        UpdateWarmIntensityAvailability(hDlg);
    }
    if (page == 6) {
        UpdateShortcutGroupMode(hDlg, WindowRect(GetDlgItem(hDlg, IDC_SHORTCUT_SEARCH)).dx);
        UpdateShortcutEditor(hDlg);
    }
    LayoutSettingsViewport(hDlg, 0);
}

enum ShortcutGroup {
    ShortcutGroupAll,
    ShortcutGroupView,
    ShortcutGroupNavigation,
    ShortcutGroupAnnotations,
    ShortcutGroupBookmarks,
};

static const char* kShortcutGroupLabels[] = {
    _TRN("All"),         _TRN("View and zoom"),           _TRN("Navigation and search"),
    _TRN("Annotations"), _TRN("Bookmarks and favorites"),
};

struct ShortcutOption {
    ShortcutGroup group;
    int command;
    const char* name;
    const char* label;
};

#define SHORTCUT_OPTION(group, cmd, label) {ShortcutGroup##group, cmd, #cmd, _TRN(label)}
static const ShortcutOption kShortcutOptions[] = {
    SHORTCUT_OPTION(View, CmdSinglePageView, "Single-page layout"),
    SHORTCUT_OPTION(View, CmdFacingView, "Facing"),
    SHORTCUT_OPTION(View, CmdBookView, "Book View"),
    SHORTCUT_OPTION(View, CmdToggleContinuousView, "Toggle Continuous View"),
    SHORTCUT_OPTION(View, CmdZoomFitPage, "Fit page (zoom)"),
    SHORTCUT_OPTION(View, CmdZoomFitWidth, "Fit Width"),
    SHORTCUT_OPTION(View, CmdZoomFitContent, "Fit Content"),
    SHORTCUT_OPTION(View, CmdZoomActualSize, "Actual Size"),
    SHORTCUT_OPTION(View, CmdZoomIn, "Zoom In"),
    SHORTCUT_OPTION(View, CmdZoomOut, "Zoom Out"),
    SHORTCUT_OPTION(View, CmdRotateLeft, "Rotate Left"),
    SHORTCUT_OPTION(View, CmdRotateRight, "Rotate Right"),
    SHORTCUT_OPTION(View, CmdToggleFullscreen, "Fullscreen"),
    SHORTCUT_OPTION(Navigation, CmdGoToPrevPage, "Previous Page"),
    SHORTCUT_OPTION(Navigation, CmdGoToNextPage, "Next Page"),
    SHORTCUT_OPTION(Navigation, CmdGoToFirstPage, "First Page"),
    SHORTCUT_OPTION(Navigation, CmdGoToLastPage, "Last Page"),
    SHORTCUT_OPTION(Navigation, CmdGoToPage, "Go to Page"),
    SHORTCUT_OPTION(Navigation, CmdFindFirst, "Find"),
    SHORTCUT_OPTION(Navigation, CmdFindPrev, "Find Previous"),
    SHORTCUT_OPTION(Navigation, CmdFindNext, "Find Next"),
    SHORTCUT_OPTION(Navigation, CmdNavigateBack, "Back"),
    SHORTCUT_OPTION(Navigation, CmdNavigateForward, "Forward"),
    SHORTCUT_OPTION(Navigation, CmdDeleteCurrentPage, "Delete Current Page"),
    SHORTCUT_OPTION(Annotations, CmdCreateAnnotHighlight, "Highlight"),
    SHORTCUT_OPTION(Annotations, CmdCreateAnnotUnderline, "Underline"),
    SHORTCUT_OPTION(Annotations, CmdCreateAnnotStrikeOut, "Strike Out"),
    SHORTCUT_OPTION(Annotations, CmdCreateAnnotText, "Text Annotation"),
    SHORTCUT_OPTION(Annotations, CmdCreateAnnotFreeText, "Free Text"),
    SHORTCUT_OPTION(Annotations, CmdCreateAnnotSquareOutline, "Rectangle Outline"),
    SHORTCUT_OPTION(Annotations, CmdCreateAnnotSquare, "Rectangle Area"),
    SHORTCUT_OPTION(Annotations, CmdCreateAnnotCircle, "Circle"),
    SHORTCUT_OPTION(Annotations, CmdCreateAnnotLine, "Line"),
    SHORTCUT_OPTION(Annotations, CmdCreateAnnotPolyLine, "Poly Line"),
    SHORTCUT_OPTION(Annotations, CmdCreateAnnotInk, "Ink"),
    SHORTCUT_OPTION(Annotations, CmdCreateCover, "Cover Selection"),
    SHORTCUT_OPTION(Annotations, CmdEditAnnotations, "Edit Annotations"),
    SHORTCUT_OPTION(Annotations, CmdDeleteAnnotation, "Delete Annotation"),
    SHORTCUT_OPTION(Annotations, CmdToggleShowAnnotations, "Toggle Annotations"),
    SHORTCUT_OPTION(Annotations, CmdSaveAnnotations, "Save Annotations"),
    SHORTCUT_OPTION(Bookmarks, CmdToggleBookmarks, "Show or Hide Bookmarks"),
    SHORTCUT_OPTION(Bookmarks, CmdTocLocateCurrentChapter, "Locate Current Chapter"),
    SHORTCUT_OPTION(Bookmarks, CmdFavoriteAdd, "Add to Favorites"),
    SHORTCUT_OPTION(Bookmarks, CmdFavoriteToggle, "Show or Hide Favorites"),
};
#undef SHORTCUT_OPTION

static const WCHAR* kShortcutSettingsState = L"ShortcutSettingsState";

struct ShortcutSettingsState {
    struct Edit {
        bool changed = false;
        char key[24]{};
    };
    Edit edits[dimof(kShortcutOptions)];
    int selected = -1;
    int stripWidth = 0;
};

static ShortcutSettingsState* GetShortcutSettingsState(HWND dialog) {
    return (ShortcutSettingsState*)GetPropW(dialog, kShortcutSettingsState);
}

static Shortcut* EditableShortcut(int option) {
    auto& list = *gGlobalPrefs->shortcuts;
    for (int i = (int)list.Size() - 1; i >= 0; --i) {
        Shortcut* shortcut = list[i];
        if (shortcut && str::EqI(shortcut->cmd, kShortcutOptions[option].name)) return shortcut;
    }
    return nullptr;
}

static int FindShortcutOption(int command) {
    for (int i = 0; i < dimof(kShortcutOptions); ++i) {
        if (kShortcutOptions[i].command == command) return i;
    }
    return -1;
}

static bool ShortcutKeysMatch(const char* left, const char* right) {
    ACCEL a{}, b{};
    return !str::IsEmpty(left) && !str::IsEmpty(right) && ParseShortcutString(left, a) &&
           ParseShortcutString(right, b) && a.fVirt == b.fVirt && a.key == b.key;
}

static const char* ShortcutCommandLabel(int command) {
    if (auto custom = FindCustomCommand(command)) {
        if (!str::IsEmpty(custom->name)) return custom->name;
        command = custom->origId;
    }
    int option = FindShortcutOption(command);
    if (option >= 0) return trans::GetTranslation(kShortcutOptions[option].label);
    const char* description = GetCommandDescription(command);
    return description ? trans::GetTranslation(description) : _TRA("Another command");
}

static int ShortcutConflict(ShortcutSettingsState* state, const char* key) {
    int selected = state->selected;
    for (int i = 0; i < dimof(kShortcutOptions); ++i) {
        if (i != selected && state->edits[i].changed && ShortcutKeysMatch(key, state->edits[i].key))
            return kShortcutOptions[i].command;
    }
    Shortcut* edited = EditableShortcut(selected);
    for (Shortcut* entry : *gGlobalPrefs->shortcuts) {
        if (!entry || entry == edited || !ShortcutKeysMatch(key, entry->key)) continue;
        int command = GetCommandIdByName(entry->cmd);
        int option = FindShortcutOption(command);
        if (option >= 0 && state->edits[option].changed && EditableShortcut(option) == entry) continue;
        return entry->cmdId > 0 ? entry->cmdId : CmdNone;
    }
    // Named selection handlers, external viewers and global hotkeys may also own a key.
    for (CustomCommand* command = gFirstCustomCommand; command; command = command->next) {
        if (command->origId == CmdScreenshot || command->origId == CmdSelectionHandler ||
            command->origId == CmdViewWithExternalViewer) {
            if (ShortcutKeysMatch(key, command->key)) return command->id;
        }
    }
    return 0;
}

static void UpdateShortcutGroupMode(HWND dialog, int availableWidth) {
    auto* state = GetShortcutSettingsState(dialog);
    HWND list = GetDlgItem(dialog, IDC_SHORTCUT_COMMANDS);
    if (!state || !(GetWindowLongPtrW(list, GWL_STYLE) & WS_VISIBLE)) return;
    bool strip = state->stripWidth > 0 && DpiScale(dialog, state->stripWidth) <= availableWidth;
    ShowWindow(GetDlgItem(dialog, IDC_SHORTCUT_GROUP), strip ? SW_HIDE : SW_SHOWNA);
    for (int i = 0; i < dimof(kShortcutGroupLabels); ++i) {
        ShowWindow(GetDlgItem(dialog, IDC_SHORTCUT_GROUP_ALL + i), strip ? SW_SHOWNA : SW_HIDE);
    }
}

static void FitShortcutGroupStrip(HWND dialog) {
    auto* state = GetShortcutSettingsState(dialog);
    HWND first = GetDlgItem(dialog, IDC_SHORTCUT_GROUP_ALL);
    Rect row = MapRectToWindow(WindowRect(first), HWND_DESKTOP, dialog);
    int x = row.x;
    for (int i = 0; i < dimof(kShortcutGroupLabels); ++i) {
        HWND button = GetDlgItem(dialog, IDC_SHORTCUT_GROUP_ALL + i);
        const char* label = trans::GetTranslation(kShortcutGroupLabels[i]);
        HwndSetText(button, label);
        int width = HwndMeasureText(button, label, GetWindowFont(button)).dx + DpiScale(dialog, 16);
        MoveWindow(button, x, row.y, width, row.dy, FALSE);
        x += width + DpiScale(dialog, 4);
    }
    if (!(GetWindowLongPtrW(dialog, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)) {
        state->stripWidth = MulDiv(x - row.x, 96, DpiGet(dialog));
    }
}

static const char* ShortcutBindingText(ShortcutSettingsState* state, int index) {
    const auto& edit = state->edits[index];
    if (edit.changed && edit.key[0]) return edit.key;
    if (!edit.changed) {
        Shortcut* saved = EditableShortcut(index);
        if (saved && !str::IsEmpty(saved->key)) return saved->key;
    }
    int command = kShortcutOptions[index].command;
    const char* key =
        edit.changed ? GetBuiltInShortcutLabelTemp(command) : AppendAccelKeyToMenuStringTemp(str::DupTemp(""), command);
    return str::IsEmpty(key) ? "" : key + 1;
}

static void DrawShortcutOption(HWND dialog, DRAWITEMSTRUCT* item) {
    auto* state = GetShortcutSettingsState(dialog);
    int index = (int)item->itemData;
    if (!state || index < 0 || index >= dimof(kShortcutOptions)) return;
    bool selected = (item->itemState & ODS_SELECTED) != 0;
    RECT row = item->rcItem;
    row.right -= DpiScale(dialog, 16);
    COLORREF bg = selected ? ThemeInspectorSelectedBackgroundColor() : ThemeSidebarBackgroundColor();
    ScopedGdiObj<HBRUSH> background(CreateSolidBrush(bg));
    FillRect(item->hDC, &row, background);
    const int pad = DpiScale(dialog, 7);
    RECT label = row;
    label.left += pad;
    label.right -= std::min(DpiScale(dialog, 135), (int)(row.right - row.left) / 2);
    RECT binding = row;
    binding.left = label.right + pad;
    binding.right -= pad;
    SetBkMode(item->hDC, TRANSPARENT);
    COLORREF text = selected ? ThemeInspectorSelectedTextColor() : ThemeWindowTextColor();
    SetTextColor(item->hDC, text);
    UINT flags = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
    DrawTextW(item->hDC, ToWStrTemp(trans::GetTranslation(kShortcutOptions[index].label)), -1, &label, flags);
    if (!selected) SetTextColor(item->hDC, ThemeWindowTextDisabledColor());
    DrawTextW(item->hDC, ToWStrTemp(ShortcutBindingText(state, index)), -1, &binding, flags | DT_RIGHT);
    if (item->itemState & ODS_FOCUS) DrawFocusRect(item->hDC, &row);
}

static void DrawShortcutGroup(HWND dialog, DRAWITEMSTRUCT* item) {
    int selected = (int)SendDlgItemMessageW(dialog, IDC_SHORTCUT_GROUP, CB_GETCURSEL, 0, 0);
    bool active = (int)item->CtlID == IDC_SHORTCUT_GROUP_ALL + selected;
    COLORREF bg = AppDialogPanelBackgroundColor();
    COLORREF text = ThemeWindowTextColor();
    COLORREF accent = ThemeWindowLinkColor();
    ScopedGdiObj<HBRUSH> base(CreateSolidBrush(bg));
    FillRect(item->hDC, &item->rcItem, base);
    RECT box = item->rcItem;
    InflateRect(&box, 0, -DpiScale(dialog, 3));
    int radius = DpiScale(dialog, 6);
    if (active || (item->itemState & ODS_SELECTED)) {
        int amount = active ? (ThemeUsesDarkChrome() ? 18 : 10) : 6;
        ScopedGdiObj<HBRUSH> fill(CreateSolidBrush(SettingsCategoryBlend(bg, active ? accent : text, amount)));
        ScopedSelectObject selectBrush(item->hDC, fill);
        ScopedSelectObject selectPen(item->hDC, GetStockObject(NULL_PEN));
        RoundRect(item->hDC, box.left, box.top, box.right, box.bottom, radius, radius);
    }
    if ((item->itemState & ODS_FOCUS) && !(item->itemState & ODS_NOFOCUSRECT) &&
        !(SendMessageW(item->hwndItem, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
        ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, DpiScale(dialog, 1), accent));
        ScopedSelectObject selectBrush(item->hDC, GetStockObject(NULL_BRUSH));
        ScopedSelectObject selectPen(item->hDC, pen);
        RoundRect(item->hDC, box.left, box.top, box.right, box.bottom, radius, radius);
    }
    SetBkMode(item->hDC, TRANSPARENT);
    SetTextColor(item->hDC, text);
    DrawTextW(item->hDC, HwndGetTextWTemp(item->hwndItem), -1, &item->rcItem,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

static void UpdateShortcutEditor(HWND dialog) {
    auto* state = GetShortcutSettingsState(dialog);
    if (!state) return;
    int row = (int)SendDlgItemMessageW(dialog, IDC_SHORTCUT_COMMANDS, LB_GETCURSEL, 0, 0);
    state->selected =
        row == LB_ERR ? -1 : (int)SendDlgItemMessageW(dialog, IDC_SHORTCUT_COMMANDS, LB_GETITEMDATA, row, 0);
    bool hasCustom = false;
    const char* hint = "";
    if (state->selected >= 0 && state->selected < dimof(kShortcutOptions)) {
        auto& edit = state->edits[state->selected];
        Shortcut* saved = EditableShortcut(state->selected);
        hasCustom = edit.changed ? edit.key[0] != 0 : saved && !str::IsEmpty(saved->key);
        hint = str::FormatTemp(_TRA("Selected: %s"), trans::GetTranslation(kShortcutOptions[state->selected].label));
    }
    HwndSetDlgItemText(dialog, IDC_SHORTCUT_HINT, hint);
    HwndSetDlgItemText(dialog, IDC_SHORTCUT_STATUS,
                       state->selected >= 0 ? _TRA("Select a command and press its shortcut. Click OK to save.")
                                            : _TRA("No matching commands"));
    HWND remove = GetDlgItem(dialog, IDC_SHORTCUT_CLEAR);
    if (!hasCustom && GetFocus() == remove) SetFocus(GetDlgItem(dialog, IDC_SHORTCUT_COMMANDS));
    EnableWindow(remove, hasCustom);
    EnableWindow(GetDlgItem(dialog, IDC_SHORTCUT_COMMANDS), state->selected >= 0);
    for (int i = 0; i < dimof(kShortcutGroupLabels); ++i) {
        InvalidateRect(GetDlgItem(dialog, IDC_SHORTCUT_GROUP_ALL + i), nullptr, FALSE);
    }
}

static void RefreshShortcutOptions(HWND dialog) {
    auto* state = GetShortcutSettingsState(dialog);
    int previous = state->selected;
    HWND list = GetDlgItem(dialog, IDC_SHORTCUT_COMMANDS);
    TempStr search = HwndGetTextTemp(GetDlgItem(dialog, IDC_SHORTCUT_SEARCH));
    int group = (int)SendDlgItemMessageW(dialog, IDC_SHORTCUT_GROUP, CB_GETCURSEL, 0, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    int first = -1;
    for (int i = 0; i < dimof(kShortcutOptions); ++i) {
        const auto& option = kShortcutOptions[i];
        if (str::IsEmpty(search) && group > ShortcutGroupAll && option.group != group) continue;
        const char* label = trans::GetTranslation(option.label);
        if (!str::IsEmpty(search) && !str::ContainsI(label, search) && !str::ContainsI(option.label, search) &&
            !str::ContainsI(option.name, search))
            continue;
        const char* key = ShortcutBindingText(state, i);
        const char* caption = str::IsEmpty(key) ? label : str::JoinTemp(label, "\t", key);
        int row = (int)SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)ToWStrTemp(caption));
        if (row < 0) continue;
        SendMessageW(list, LB_SETITEMDATA, row, i);
        if (first < 0 || i == previous) first = row;
    }
    SendMessageW(list, LB_SETCURSEL, first, 0);
    UpdateShortcutEditor(dialog);
}

static void CaptureShortcut(HWND dialog, const char* key) {
    auto* state = GetShortcutSettingsState(dialog);
    if (!state || state->selected < 0) return;
    int selected = state->selected;
    int conflict = ShortcutConflict(state, key);
    if (conflict) {
        HwndSetDlgItemText(
            dialog, IDC_SHORTCUT_STATUS,
            str::FormatTemp(_TRA("This shortcut is already assigned to %s."), ShortcutCommandLabel(conflict)));
        return;
    }
    auto& edit = state->edits[selected];
    edit.changed = true;
    str::BufSet(edit.key, dimof(edit.key), key);
    RefreshShortcutOptions(dialog);
    int current = FindCurrentShortcutCommand(key);
    const char* status = _TRA("Shortcut changed. Click OK to save.");
    if (current && current != kShortcutOptions[selected].command) {
        status = str::FormatTemp(_TRA("The default shortcut for %s will be replaced."), ShortcutCommandLabel(current));
    }
    HwndSetDlgItemText(dialog, IDC_SHORTCUT_STATUS, status);
}

static void RemoveShortcut(HWND dialog) {
    auto* state = GetShortcutSettingsState(dialog);
    int selected = state->selected;
    if (selected < 0) return;
    auto& edit = state->edits[selected];
    Shortcut* saved = EditableShortcut(selected);
    bool hasCustom = edit.changed ? edit.key[0] != 0 : saved && !str::IsEmpty(saved->key);
    if (!hasCustom) {
        HwndSetDlgItemText(dialog, IDC_SHORTCUT_STATUS, _TRA("This command has no custom shortcut to remove."));
        return;
    }
    edit.changed = true;
    edit.key[0] = 0;
    RefreshShortcutOptions(dialog);
    HwndSetDlgItemText(dialog, IDC_SHORTCUT_STATUS, _TRA("Custom shortcut removed. Click OK to save."));
}

static bool HandleShortcutCapture(HWND dialog, const MSG& msg) {
    if (msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) return false;
    HWND list = GetDlgItem(dialog, IDC_SHORTCUT_COMMANDS);
    if (msg.hwnd == GetDlgItem(dialog, IDC_SHORTCUT_SEARCH) && msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
        if (IsWindowEnabled(list)) SetFocus(list);
        return true;
    }
    if (msg.hwnd != list || !IsWindowEnabled(list)) return false;
    bool ctrl = IsCtrlPressed(), alt = IsAltPressed(), shift = IsShiftPressed();
    if (msg.hwnd == list && !ctrl && !alt && !shift) {
        switch (msg.wParam) {
            case VK_UP:
            case VK_DOWN:
            case VK_HOME:
            case VK_END:
            case VK_PRIOR:
            case VK_NEXT:
                return false;
        }
    }
    if (!ctrl && !alt && !shift && (msg.wParam == VK_DELETE || msg.wParam == VK_BACK)) {
        RemoveShortcut(dialog);
        return true;
    }
    TempStr key = FormatShortcutKeyTemp((UINT)msg.wParam, ctrl, alt, shift);
    if (!key) return false;
    if (!(msg.lParam & (1LL << 30))) CaptureShortcut(dialog, key);
    return true;
}

static void InitShortcutOptions(HWND dialog) {
    SetPropW(dialog, kShortcutSettingsState, new ShortcutSettingsState());
    ImmAssociateContextEx(GetDlgItem(dialog, IDC_SHORTCUT_COMMANDS), nullptr, 0);
    FitShortcutGroupStrip(dialog);
    HwndSetDlgItemText(dialog, IDC_SHORTCUT_COMMAND_LABEL, _TRA("Command"));
    HwndSetDlgItemText(dialog, IDC_SHORTCUT_BINDING_LABEL, _TRA("Shortcut key"));
    HWND groups = GetDlgItem(dialog, IDC_SHORTCUT_GROUP);
    for (const char* label : kShortcutGroupLabels) CbAddString(groups, trans::GetTranslation(label));
    CbSetCurrentSelection(groups, ShortcutGroupAll);
    SendDlgItemMessageW(dialog, IDC_SHORTCUT_SEARCH, EM_SETCUEBANNER, TRUE,
                        (LPARAM)ToWStrTemp(_TRA("Search commands:")));
    HwndSetDlgItemText(dialog, IDC_SHORTCUT_CLEAR, _TRA("Remove custom shortcut"));
    RefreshShortcutOptions(dialog);
}

static bool CommitShortcutOptions(HWND dialog) {
    auto* state = GetShortcutSettingsState(dialog);
    bool changed = false;
    for (int i = 0; i < dimof(kShortcutOptions); ++i) {
        auto& edit = state->edits[i];
        if (!edit.changed) continue;
        Shortcut* entry = EditableShortcut(i);
        if (!entry && edit.key[0]) {
            entry = new Shortcut{};
            entry->cmd = str::Dup(kShortcutOptions[i].name);
            gGlobalPrefs->shortcuts->Append(entry);
        }
        if (entry) {
            str::ReplaceWithCopy(&entry->key, edit.key);
            changed = true;
        }
    }
    return changed;
}

static constexpr const WCHAR* kAiTocSettingsStateProp = L"AiTocSettingsState";
static LONG gAiTocSettingsToken = 0;

using AiTocUiProfile = AiApiProfile;

struct AiTocSettingsState {
    Vec<AiTocUiProfile> profiles;
    Vec<char*> models;
    int current = 0;
    int chatProfile = -1;
    unsigned fetchGeneration = 0;
    LONG token = 0;
    bool loading = false;
    HWND fetchTip = nullptr;
    WCHAR* fetchTipText = nullptr;

    ~AiTocSettingsState() {
        if (fetchTip) {
            DestroyWindow(fetchTip);
        }
        str::Free(fetchTipText);
        for (auto& profile : profiles) {
            profile.Free();
        }
        for (auto* model : models) {
            str::Free(model);
        }
        profiles.Reset();
        models.Reset();
    }
};

static AiTocSettingsState* GetAiTocSettingsState(HWND hDlg) {
    return (AiTocSettingsState*)GetPropW(hDlg, kAiTocSettingsStateProp);
}

static void AiTocJsonString(StrBuilder& out, const char* s) {
    out.AppendChar('"');
    if (s) {
        for (const u8* p = (const u8*)s; *p; p++) {
            u8 c = *p;
            if (c == '"') {
                out.Append("\\\"");
            } else if (c == '\\') {
                out.Append("\\\\");
            } else if (c < 0x20) {
                out.AppendFmt("\\u%04x", (int)c);
            } else {
                out.AppendChar((char)c);
            }
        }
    }
    out.AppendChar('"');
}

static void AiTocClearModels(AiTocSettingsState* state) {
    for (auto* model : state->models) {
        str::Free(model);
    }
    state->models.Reset();
}

static void AiTocAddTip(HWND tip, HWND owner, HWND ctrl, WCHAR* text) {
    if (!tip || !ctrl || !text) {
        return;
    }
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.hwnd = owner;
    ti.uId = (UINT_PTR)ctrl;
    ti.lpszText = text;
    SendMessageW(tip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
}

static void AiTocAddFetchModelsTip(HWND hDlg) {
    auto* state = GetAiTocSettingsState(hDlg);
    if (!state || state->fetchTip) {
        return;
    }
    HWND tip =
        CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, CW_USEDEFAULT,
                        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, hDlg, nullptr, GetModuleHandle(nullptr), nullptr);
    if (!tip) {
        return;
    }
    SetWindowPos(tip, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    ThemeTooltip(tip);
    SendMessageW(tip, TTM_SETMAXTIPWIDTH, 0, 320);
    state->fetchTipText = str::Dup(
        ToWStrTemp(_TRA("Ask the API for model names and put the one you pick in the box. You can also type a name.")));
    state->fetchTip = tip;
    AiTocAddTip(tip, hDlg, GetDlgItem(hDlg, IDC_AITOC_API_FETCH_MODELS), state->fetchTipText);
}

static void AiTocSaveVisibleProfile(HWND hDlg) {
    auto* state = GetAiTocSettingsState(hDlg);
    if (!state || state->loading || state->current < 0 || state->current >= state->profiles.Size()) {
        return;
    }
    auto& p = state->profiles[state->current];
    str::ReplaceWithCopy(&p.name, HwndGetTextTemp(GetDlgItem(hDlg, IDC_AITOC_API_NAME)));
    str::ReplaceWithCopy(&p.baseUrl, HwndGetTextTemp(GetDlgItem(hDlg, IDC_AITOC_API_BASEURL)));
    str::ReplaceWithCopy(&p.key, HwndGetTextTemp(GetDlgItem(hDlg, IDC_AITOC_API_KEY)));
    str::ReplaceWithCopy(&p.model, HwndGetTextTemp(GetDlgItem(hDlg, IDC_AITOC_API_MODEL)));
    BOOL valid = FALSE;
    UINT n = GetDlgItemInt(hDlg, IDC_AITOC_API_CONCURRENCY, &valid, FALSE);
    p.concurrency = valid ? limitValue((int)n, 1, 8) : 4;
    if (str::IsEmptyOrWhiteSpace(p.name)) {
        str::ReplaceWithCopy(&p.name, str::FormatTemp("Platform %d", state->current + 1));
    }
}

static void AiTocRefreshProfileSelector(HWND hDlg) {
    auto* state = GetAiTocSettingsState(hDlg);
    HWND combo = GetDlgItem(hDlg, IDC_AITOC_API_PROFILE);
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < state->profiles.Size(); i++) {
        const char* name = state->profiles[i].name;
        CbAddString(combo, name && *name ? name : str::FormatTemp("Platform %d", i + 1));
    }
    CbSetCurrentSelection(combo, state->current);
    HWND chat = GetDlgItem(hDlg, IDC_AI_CHAT_PROFILE);
    SendMessageW(chat, CB_RESETCONTENT, 0, 0);
    CbAddString(chat, _TRA("Follow general AI configuration"));
    for (auto& profile : state->profiles) {
        CbAddString(chat, str::FormatTemp(_TRA("%s (saved configuration)"), profile.name ? profile.name : ""));
    }
    CbSetCurrentSelection(chat, state->chatProfile + 1);
    EnableWindow(GetDlgItem(hDlg, IDC_AITOC_API_REMOVE), state->profiles.Size() > 1);
}

static void AiTocShowProfile(HWND hDlg) {
    auto* state = GetAiTocSettingsState(hDlg);
    if (!state || state->current < 0 || state->current >= state->profiles.Size()) {
        return;
    }
    auto& p = state->profiles[state->current];
    state->loading = true;
    HwndSetDlgItemText(hDlg, IDC_AITOC_API_NAME, p.name ? p.name : "");
    HwndSetDlgItemText(hDlg, IDC_AITOC_API_BASEURL, p.baseUrl ? p.baseUrl : "");
    HwndSetDlgItemText(hDlg, IDC_AITOC_API_KEY, p.key ? p.key : "");
    HwndSetDlgItemText(hDlg, IDC_AITOC_API_MODEL, p.model ? p.model : "");
    SetDlgItemInt(hDlg, IDC_AITOC_API_CONCURRENCY, p.concurrency, FALSE);
    state->loading = false;
    AiTocClearModels(state);
    state->fetchGeneration++;
    AiTocRefreshProfileSelector(hDlg);
    EnableWindow(GetDlgItem(hDlg, IDC_AITOC_API_FETCH_MODELS), TRUE);
    EnableWindow(GetDlgItem(hDlg, IDC_AI_CHAT_CHOOSE), TRUE);
}

static void AiTocInitProfiles(HWND hDlg, GlobalPrefs* prefs) {
    auto* state = new AiTocSettingsState();
    state->token = InterlockedIncrement(&gAiTocSettingsToken);
    state->current = AiApiLoadProfiles(prefs, state->profiles);
    state->chatProfile = prefs->aiChatApiProfile;
    if (state->chatProfile < -1 || state->chatProfile >= state->profiles.Size()) state->chatProfile = -1;
    HwndSetDlgItemText(hDlg, IDC_AI_CHAT_MODEL,
                       prefs->aiChatApiProfile == state->chatProfile ? prefs->aiChatModel : "");
    SetPropW(hDlg, kAiTocSettingsStateProp, state);
    AiTocShowProfile(hDlg);
    AiTocAddFetchModelsTip(hDlg);
}

static void AiTocCommitProfiles(HWND hDlg, GlobalPrefs* prefs) {
    auto* state = GetAiTocSettingsState(hDlg);
    if (!state) {
        return;
    }
    AiTocSaveVisibleProfile(hDlg);
    prefs->aiChatApiProfile = state->chatProfile;
    str::ReplaceWithCopy(&prefs->aiChatModel, HwndGetTextTemp(GetDlgItem(hDlg, IDC_AI_CHAT_MODEL)));
    auto& active = state->profiles[state->current];
    str::ReplaceWithCopy(&prefs->aiTocApiBaseUrl, active.baseUrl ? active.baseUrl : "");
    str::ReplaceWithCopy(&prefs->aiTocApiKey, active.key ? active.key : "");
    str::ReplaceWithCopy(&prefs->aiTocApiModel, active.model ? active.model : "");
    prefs->aiTocApiConcurrency = active.concurrency;
    StrBuilder out;
    out.AppendFmt("{\"active\":%d,\"profiles\":[", state->current);
    for (int i = 0; i < state->profiles.Size(); i++) {
        auto& p = state->profiles[i];
        if (i) {
            out.AppendChar(',');
        }
        out.Append("{\"name\":");
        AiTocJsonString(out, p.name);
        out.Append(",\"base_url\":");
        AiTocJsonString(out, p.baseUrl);
        out.Append(",\"api_key\":");
        AiTocJsonString(out, p.key);
        out.Append(",\"model\":");
        AiTocJsonString(out, p.model);
        out.AppendFmt(",\"concurrency\":%d}", p.concurrency);
    }
    out.Append("]}");
    str::ReplaceWithCopy(&prefs->aiTocApiProfiles, out.Get());
}

struct AiTocFetchModelsReq {
    bool chat = false;
    HWND hwnd = nullptr;
    LONG token = 0;
    unsigned generation = 0;
    char* baseUrl = nullptr;
    char* key = nullptr;
    Vec<char*> models;
    char* error = nullptr;

    ~AiTocFetchModelsReq() {
        str::Free(baseUrl);
        str::Free(key);
        str::Free(error);
        for (auto* model : models) {
            str::Free(model);
        }
        models.Reset();
    }
};

struct AiModelPickData {
    Vec<char*>* models = nullptr;
    const char* current = nullptr;
    char* chosen = nullptr;
};

static bool AiModelPickIsCurrent(AiModelPickData* data, LRESULT src) {
    return data && data->current && data->current[0] && data->models && src >= 0 && src < data->models->Size() &&
           str::EqI(data->models->At((int)src), data->current);
}

// Single-choice lists mark the item in use at the trailing edge. A leading
// check column reads as a set of empty checkboxes.
static void AiModelPickDrawItem(HWND hDlg, DRAWITEMSTRUCT* dis) {
    if (!dis || dis->CtlID != IDC_AI_MODEL_LIST || dis->itemID == (UINT)-1) {
        return;
    }
    HWND list = dis->hwndItem;
    HDC dc = dis->hDC;
    RECT rc = dis->rcItem;
    bool selected = (dis->itemState & ODS_SELECTED) != 0;
    RECT row = rc;
    row.right = std::max((LONG)row.left, row.right - DpiScale(list, 16));
    COLORREF bg = ThemeSidebarBackgroundColor();
    ScopedGdiObj<HBRUSH> background(CreateSolidBrush(bg));
    FillRect(dc, &rc, background);
    COLORREF text = ThemeWindowTextColor();
    if (selected) {
        ScopedGdiObj<HBRUSH> brush(CreateSolidBrush(ThemeInspectorSelectedBackgroundColor()));
        FillRect(dc, &row, brush);
        text = ThemeInspectorSelectedTextColor();
    }

    WCHAR buf[512]{};
    int n = (int)SendMessageW(list, LB_GETTEXT, dis->itemID, (LPARAM)buf);
    if (n < 0) {
        n = 0;
        buf[0] = 0;
    }

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, text);
    HFONT font = (HFONT)SendMessageW(list, WM_GETFONT, 0, 0);
    HFONT oldFont = font ? (HFONT)SelectObject(dc, font) : nullptr;
    int pad = DpiScale(list, 8);
    RECT textRc = row;
    textRc.left = rc.left + pad;
    if (AiModelPickIsCurrent((AiModelPickData*)GetWindowLongPtr(hDlg, GWLP_USERDATA), (LRESULT)dis->itemData)) {
        SIZE markSz{};
        GetTextExtentPoint32W(dc, L"✓", 1, &markSz);
        int gap = DpiScale(list, 10);
        int markW = std::max((int)markSz.cx, DpiScale(list, 12));
        RECT markRc = row;
        markRc.right -= gap;
        markRc.left = markRc.right - markW;
        textRc.right = markRc.left - gap;
        DrawTextW(dc, L"✓", 1, &markRc, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    }
    DrawTextW(dc, buf, n, &textRc, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (oldFont) {
        SelectObject(dc, oldFont);
    }
}

static void AiModelPickFill(HWND hDlg, const char* filter) {
    auto* data = (AiModelPickData*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
    HWND list = GetDlgItem(hDlg, IDC_AI_MODEL_LIST);
    int keepSrc = -1;
    int sel = (int)SendMessageW(list, LB_GETCURSEL, 0, 0);
    if (sel >= 0) {
        LRESULT src = SendMessageW(list, LB_GETITEMDATA, sel, 0);
        if (src != LB_ERR) {
            keepSrc = (int)src;
        }
    }
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    int selectShown = -1;
    if (data && data->models) {
        for (int i = 0; i < data->models->Size(); i++) {
            const char* name = data->models->At(i);
            if (filter && *filter && !str::ContainsI(name, filter)) {
                continue;
            }
            bool isCurrent = AiModelPickIsCurrent(data, i);
            int idx = (int)SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)ToWStrTemp(name));
            if (idx < 0) {
                continue;
            }
            SendMessageW(list, LB_SETITEMDATA, idx, (LPARAM)i);
            bool keep = keepSrc == i;
            if (keep || (selectShown < 0 && keepSrc < 0 && isCurrent)) {
                selectShown = idx;
            }
        }
    }
    if (selectShown >= 0) {
        SendMessageW(list, LB_SETCURSEL, selectShown, 0);
    }
    EnableWindow(GetDlgItem(hDlg, IDOK), selectShown >= 0);
}

static void AiModelPickApplySelection(HWND hDlg) {
    auto* data = (AiModelPickData*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
    HWND list = GetDlgItem(hDlg, IDC_AI_MODEL_LIST);
    int sel = (int)SendMessageW(list, LB_GETCURSEL, 0, 0);
    if (!data || !data->models || sel < 0) {
        return;
    }
    LRESULT src = SendMessageW(list, LB_GETITEMDATA, sel, 0);
    if (src == LB_ERR || src < 0 || src >= data->models->Size()) {
        return;
    }
    str::ReplaceWithCopy(&data->chosen, data->models->At((int)src));
    EndDialog(hDlg, IDOK);
}

static INT_PTR CALLBACK Dialog_AiModelPick_Proc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) {
        auto* data = (AiModelPickData*)lp;
        SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)data);
        if (UseDarkModeLib()) {
            DarkMode::setDarkWndSafe(hDlg);
        }
        UpdateWindowCaptionTheme(hDlg);
        HwndSetText(hDlg, _TRA("Choose a model"));
        HwndSetDlgItemText(hDlg, IDOK, _TRA("OK"));
        HwndSetDlgItemText(hDlg, IDCANCEL, _TRA("Cancel"));
        HWND list = GetDlgItem(hDlg, IDC_AI_MODEL_LIST);
        SetWindowLongPtrW(list, GWL_STYLE, GetWindowLongPtrW(list, GWL_STYLE) | LBS_OWNERDRAWFIXED);
        HWND search = GetDlgItem(hDlg, IDC_AI_MODEL_SEARCH);
        // Cue text, not the edit's value: dim until the user types, and it does not filter.
        const WCHAR* cue = data->current && data->current[0] ? ToWStrTemp(data->current) : _TRW("Search models");
        SendMessageW(search, EM_SETCUEBANNER, TRUE, (LPARAM)cue);
        AiModelPickFill(hDlg, nullptr);
        CenterDialog(hDlg);
        HwndSetFocus(search);
        return FALSE;
    }
    if (msg == WM_DRAWITEM) {
        AiModelPickDrawItem(hDlg, (DRAWITEMSTRUCT*)lp);
        return TRUE;
    }
    switch (msg) {
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDC_AI_MODEL_SEARCH:
                    if (HIWORD(wp) == EN_CHANGE) {
                        char* filter = str::Dup(HwndGetTextTemp(GetDlgItem(hDlg, IDC_AI_MODEL_SEARCH)));
                        if (filter) {
                            str::TrimWSInPlace(filter, str::TrimOpt::Both);
                        }
                        AiModelPickFill(hDlg, filter);
                        str::Free(filter);
                    }
                    return TRUE;
                case IDC_AI_MODEL_LIST:
                    if (HIWORD(wp) == LBN_SELCHANGE) {
                        int sel = (int)SendMessageW(GetDlgItem(hDlg, IDC_AI_MODEL_LIST), LB_GETCURSEL, 0, 0);
                        EnableWindow(GetDlgItem(hDlg, IDOK), sel >= 0);
                    } else if (HIWORD(wp) == LBN_DBLCLK) {
                        AiModelPickApplySelection(hDlg);
                    }
                    return TRUE;
                case IDOK:
                    AiModelPickApplySelection(hDlg);
                    return TRUE;
                case IDCANCEL:
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

char* PickAiModel(HWND owner, Vec<char*>& models, const char* current) {
    AiModelPickData pick;
    pick.models = &models;
    pick.current = current;
    CreateAppDialogBox(IDD_DIALOG_AI_MODEL_PICK, owner, Dialog_AiModelPick_Proc, (LPARAM)&pick);
    return pick.chosen;
}

static void AiTocFetchModelsFinished(AiTocFetchModelsReq* req) {
    if (IsWindow(req->hwnd)) {
        auto* state = GetAiTocSettingsState(req->hwnd);
        if (state && state->token == req->token && state->fetchGeneration == req->generation) {
            EnableWindow(GetDlgItem(req->hwnd, IDC_AI_CHAT_CHOOSE), TRUE);
            EnableWindow(GetDlgItem(req->hwnd, IDC_AITOC_API_FETCH_MODELS), TRUE);
            if (req->error) {
                AppMessageBoxW(req->hwnd, ToWStrTemp(req->error), ToWStrTemp(_TRA("Choose a model")), MB_ICONWARNING);
            } else {
                AiTocClearModels(state);
                for (auto* model : req->models) {
                    state->models.Append(str::Dup(model));
                }
                if (state->models.IsEmpty()) {
                    AppMessageBoxW(
                        req->hwnd,
                        ToWStrTemp(_TRA("None of the models from the API can be used here. Type a chat model "
                                        "name instead.")),
                        ToWStrTemp(_TRA("Choose a model")), MB_ICONINFORMATION);
                } else {
                    AiModelPickData pick;
                    pick.models = &state->models;
                    char* current = str::Dup(
                        HwndGetTextTemp(GetDlgItem(req->hwnd, req->chat ? IDC_AI_CHAT_MODEL : IDC_AITOC_API_MODEL)));
                    pick.current = current;
                    if (CreateAppDialogBox(IDD_DIALOG_AI_MODEL_PICK, req->hwnd, Dialog_AiModelPick_Proc,
                                           (LPARAM)&pick) == IDOK &&
                        pick.chosen) {
                        HwndSetDlgItemText(req->hwnd, req->chat ? IDC_AI_CHAT_MODEL : IDC_AITOC_API_MODEL, pick.chosen);
                    }
                    str::Free(current);
                    str::Free(pick.chosen);
                }
            }
        }
    }
    delete req;
}

static void AiTocFetchModelsWorker(AiTocFetchModelsReq* req) {
    AiTocApiFetchModels(req->baseUrl, req->key, req->models, &req->error, !req->chat);
    uitask::Post(MkFunc0<AiTocFetchModelsReq>(AiTocFetchModelsFinished, req), "AiTocFetchModels");
}

struct AiTocApiTestReq {
    HWND hwnd = nullptr;
    LONG token = 0;
    char* baseUrl = nullptr;
    char* key = nullptr;
    char* model = nullptr;
    char* msg = nullptr;
    bool ok = false;
};

static void AiTocApiTestFinished(AiTocApiTestReq* req) {
    auto* state = IsWindow(req->hwnd) ? GetAiTocSettingsState(req->hwnd) : nullptr;
    HWND owner = state && state->token == req->token ? req->hwnd : nullptr;
    const WCHAR* caption = ToWStrTemp(_TRA("AI table of contents"));
    if (owner) EnableWindow(GetDlgItem(owner, IDC_AITOC_API_TEST), TRUE);
    if (req->msg && owner) {
        AppMessageBoxW(owner, ToWStrTemp(req->msg), caption, req->ok ? MB_ICONINFORMATION : MB_ICONWARNING);
    }
    str::Free(req->msg);
    str::Free(req->baseUrl);
    str::Free(req->key);
    str::Free(req->model);
    delete req;
}

static void AiTocApiTestWorker(AiTocApiTestReq* req) {
    char* textMsg = nullptr;
    char* visionMsg = nullptr;
    bool textOk = AiTocApiTestConnection(req->baseUrl, req->key, req->model, &textMsg);
    bool visionOk = AiTocApiTestConnection(req->baseUrl, req->key, req->model, &visionMsg, true);
    req->ok = textOk && visionOk;
    req->msg = str::Format("%s: %s\n%s: %s%s%s%s%s", _TRA("Text generation"), textOk ? _TRA("Passed") : _TRA("Failed"),
                           _TRA("Image recognition"), visionOk ? _TRA("Passed") : _TRA("Not verified"),
                           !textOk && textMsg ? "\n\n" : "", !textOk && textMsg ? textMsg : "",
                           !visionOk && visionMsg ? "\n\n" : "", !visionOk && visionMsg ? visionMsg : "");
    str::Free(textMsg);
    str::Free(visionMsg);
    uitask::Post(MkFunc0<AiTocApiTestReq>(AiTocApiTestFinished, req), "AiTocApiTest");
}

struct VolcTranslateTestReq {
    HWND hwnd = nullptr;
    LONG token = 0;
    char* ak = nullptr;
    char* sk = nullptr;
    char* result = nullptr;
    char* err = nullptr;
    bool ok = false;
};

static void VolcTranslateTestFinished(VolcTranslateTestReq* req) {
    auto* state = IsWindow(req->hwnd) ? GetAiTocSettingsState(req->hwnd) : nullptr;
    HWND owner = state && state->token == req->token ? req->hwnd : nullptr;
    if (owner) {
        EnableWindow(GetDlgItem(owner, IDC_TRANSLATE_VOLC_TEST), TRUE);
        const WCHAR* caption = ToWStrTemp(_TRA("Volcengine Translate"));
        TempStr msg = nullptr;
        if (req->ok) {
            msg = str::FormatTemp("%s\n\nHello, world. \xE2\x86\x92 %s", _TRA("Volcengine Translate works."),
                                  req->result ? req->result : "");
        } else {
            msg = str::FormatTemp("%s\n\n%s", _TRA("Volcengine Translate failed:"), req->err ? req->err : "");
        }
        AppMessageBoxW(owner, ToWStrTemp(msg), caption, req->ok ? MB_ICONINFORMATION : MB_ICONWARNING);
    }
    str::Free(req->ak);
    str::Free(req->sk);
    str::Free(req->result);
    str::Free(req->err);
    delete req;
}

static void VolcTranslateTestWorker(VolcTranslateTestReq* req) {
    req->ok = InlineTranslateVolcTest(req->ak, req->sk, &req->result, &req->err);
    uitask::Post(MkFunc0<VolcTranslateTestReq>(VolcTranslateTestFinished, req), "VolcTranslateTest");
}

// Selection toolbar buttons (Settings -> Selection): show, hide, reorder,
// and restore the default. Edits Annotations.SelectionToolbar and
// Annotations.SelectionToolbarButtons.

static const WCHAR* kSelToolbarStateProp = L"SelToolbarSettingsState";
static constexpr UINT_PTR kSelToolbarListSubclassId = 2;

struct SelToolbarSettingsState {
    Vec<int> selected; // command ids in toolbar order
};

static SelToolbarSettingsState* GetSelToolbarState(HWND dialog) {
    return (SelToolbarSettingsState*)GetPropW(dialog, kSelToolbarStateProp);
}

static int SelToolbarDip(HWND hwnd, int px) {
    int dpi = gSettingsLayoutDpi > 0 ? gSettingsLayoutDpi : DpiGet(hwnd);
    return MulDiv(px, dpi, 96);
}

static void SelToolbarListSetItemHeight(HWND list) {
    if (!list) {
        return;
    }
    SendMessageW(list, LB_SETITEMHEIGHT, 0, SelToolbarDip(list, 28));
}

static LRESULT CALLBACK SelToolbarListSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR subclassId,
                                                   DWORD_PTR) {
    if (msg == WM_SETFONT) {
        // SumatraList sizes rows to the text. Restore the taller owner-draw
        // row after a font or DPI refresh so the icons are not clipped.
        LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
        SelToolbarListSetItemHeight(hwnd);
        return result;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, SelToolbarListSubclassProc, subclassId);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void SelToolbarInstallList(HWND list) {
    if (!list) {
        return;
    }
    SetWindowSubclass(list, SelToolbarListSubclassProc, kSelToolbarListSubclassId, 0);
    SelToolbarListSetItemHeight(list);
}

static const char* SelToolbarCmdLabel(int cmdId) {
    auto* def = FindSelectionToolbarDef(cmdId);
    return def ? def->label : nullptr;
}

static int SelToolbarSelRow(HWND list) {
    int n = (int)SendMessageW(list, LB_GETSELCOUNT, 0, 0);
    if (n <= 0) {
        return -1;
    }
    int row = -1;
    SendMessageW(list, LB_GETSELITEMS, 1, (LPARAM)&row);
    return row;
}

static void SelToolbarUpdateButtons(HWND dialog) {
    auto* state = GetSelToolbarState(dialog);
    if (!state) {
        return;
    }
    bool on = IsDlgButtonChecked(dialog, IDC_SELTOOL_SHOW) == BST_CHECKED;
    HWND avail = GetDlgItem(dialog, IDC_SELTOOL_AVAIL);
    HWND sel = GetDlgItem(dialog, IDC_SELTOOL_SELECTED);
    int availSel = on ? SelToolbarSelRow(avail) : -1;
    int selSel = on ? SelToolbarSelRow(sel) : -1;
    EnableWindow(avail, on);
    EnableWindow(sel, on);
    EnableWindow(GetDlgItem(dialog, IDC_SELTOOL_ADD), on && availSel >= 0);
    EnableWindow(GetDlgItem(dialog, IDC_SELTOOL_REMOVE), on && selSel >= 0);
    EnableWindow(GetDlgItem(dialog, IDC_SELTOOL_UP), on && selSel > 0);
    EnableWindow(GetDlgItem(dialog, IDC_SELTOOL_DOWN), on && selSel >= 0 && selSel < state->selected.Size() - 1);
    EnableWindow(GetDlgItem(dialog, IDC_SELTOOL_RESET), on);
}

static void SelToolbarFillLists(HWND dialog) {
    auto* state = GetSelToolbarState(dialog);
    if (!state) {
        return;
    }
    HWND sel = GetDlgItem(dialog, IDC_SELTOOL_SELECTED);
    SendMessageW(sel, LB_RESETCONTENT, 0, 0);
    SelToolbarListSetItemHeight(sel);
    for (int cmdId : state->selected) {
        const char* label = SelToolbarCmdLabel(cmdId);
        if (!label) {
            continue;
        }
        int row = (int)SendMessageW(sel, LB_ADDSTRING, 0, (LPARAM)ToWStrTemp(_TRA(label)));
        if (row >= 0) {
            SendMessageW(sel, LB_SETITEMDATA, row, cmdId);
        }
    }
    HWND avail = GetDlgItem(dialog, IDC_SELTOOL_AVAIL);
    SendMessageW(avail, LB_RESETCONTENT, 0, 0);
    SelToolbarListSetItemHeight(avail);
    int nDefs = 0;
    auto* defs = GetSelectionToolbarButtonDefs(nDefs);
    for (int i = 0; i < nDefs; i++) {
        bool taken = false;
        for (int cmdId : state->selected) {
            if (cmdId == defs[i].cmdId) {
                taken = true;
                break;
            }
        }
        if (taken) {
            continue;
        }
        int row = (int)SendMessageW(avail, LB_ADDSTRING, 0, (LPARAM)ToWStrTemp(_TRA(defs[i].label)));
        if (row >= 0) {
            SendMessageW(avail, LB_SETITEMDATA, row, defs[i].cmdId);
        }
    }
    SelToolbarUpdateButtons(dialog);
}

static void SelToolbarInit(HWND dialog, GlobalPrefs* prefs) {
    auto* state = new SelToolbarSettingsState();
    int* ids = nullptr;
    int n = ParseSelectionToolbarOrder(prefs->annotations.selectionToolbarButtons, &ids);
    for (int i = 0; i < n; i++) {
        if (FindSelectionToolbarDef(ids[i])) {
            state->selected.Append(ids[i]);
        }
    }
    free(ids);
    SetPropW(dialog, kSelToolbarStateProp, (HANDLE)state);
    CheckDlgButton(dialog, IDC_SELTOOL_SHOW, prefs->annotations.selectionToolbar ? BST_CHECKED : BST_UNCHECKED);
    SelToolbarInstallList(GetDlgItem(dialog, IDC_SELTOOL_AVAIL));
    SelToolbarInstallList(GetDlgItem(dialog, IDC_SELTOOL_SELECTED));
    SelToolbarFillLists(dialog);
}

static void SelToolbarCommit(HWND dialog, GlobalPrefs* prefs) {
    auto* state = GetSelToolbarState(dialog);
    if (!state || !prefs) {
        return;
    }
    prefs->annotations.selectionToolbar = IsDlgButtonChecked(dialog, IDC_SELTOOL_SHOW) == BST_CHECKED;
    char* joined = SerializeSelectionToolbarOrder(state->selected.LendData(), state->selected.Size());
    str::ReplaceWithCopy(&prefs->annotations.selectionToolbarButtons, joined);
    str::Free(joined);
}

static void SelToolbarAdd(HWND dialog) {
    auto* state = GetSelToolbarState(dialog);
    if (!state) {
        return;
    }
    HWND avail = GetDlgItem(dialog, IDC_SELTOOL_AVAIL);
    int n = (int)SendMessageW(avail, LB_GETSELCOUNT, 0, 0);
    if (n <= 0) {
        return;
    }
    Vec<int> rows;
    rows.AppendBlanks((size_t)n);
    SendMessageW(avail, LB_GETSELITEMS, n, (LPARAM)rows.LendData());
    int lastInserted = -1;
    for (int i = 0; i < n && state->selected.Size() < kSelectionToolbarMaxButtons; i++) {
        int cmdId = (int)SendMessageW(avail, LB_GETITEMDATA, rows[i], 0);
        if (!FindSelectionToolbarDef(cmdId)) {
            continue;
        }
        bool dup = false;
        for (int have : state->selected) {
            if (have == cmdId) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            state->selected.Append(cmdId);
            lastInserted = state->selected.Size() - 1;
        }
    }
    SelToolbarFillLists(dialog);
    if (lastInserted >= 0) {
        SendMessageW(GetDlgItem(dialog, IDC_SELTOOL_SELECTED), LB_SETCURSEL, lastInserted, 0);
    }
    SelToolbarUpdateButtons(dialog);
}

static void SelToolbarRemove(HWND dialog) {
    auto* state = GetSelToolbarState(dialog);
    if (!state) {
        return;
    }
    HWND sel = GetDlgItem(dialog, IDC_SELTOOL_SELECTED);
    int n = (int)SendMessageW(sel, LB_GETSELCOUNT, 0, 0);
    if (n <= 0) {
        return;
    }
    Vec<int> rows;
    rows.AppendBlanks((size_t)n);
    SendMessageW(sel, LB_GETSELITEMS, n, (LPARAM)rows.LendData());
    Vec<int> removed;
    for (int r : rows) {
        removed.Append((int)SendMessageW(sel, LB_GETITEMDATA, r, 0));
    }
    int firstRow = rows[0];
    Vec<int> kept;
    for (int id : state->selected) {
        bool drop = false;
        for (int rm : removed) {
            if (rm == id) {
                drop = true;
                break;
            }
        }
        if (!drop) {
            kept.Append(id);
        }
    }
    state->selected.Reset();
    for (int id : kept) {
        state->selected.Append(id);
    }
    SelToolbarFillLists(dialog);
    if (state->selected.Size() > 0) {
        int caret = std::min(firstRow, state->selected.Size() - 1);
        SendMessageW(sel, LB_SETCURSEL, caret, 0);
    }
    SelToolbarUpdateButtons(dialog);
}

static void SelToolbarMove(HWND dialog, int dir) {
    auto* state = GetSelToolbarState(dialog);
    if (!state) {
        return;
    }
    HWND sel = GetDlgItem(dialog, IDC_SELTOOL_SELECTED);
    int idx = SelToolbarSelRow(sel);
    int j = idx + dir;
    if (idx < 0 || j < 0 || j >= state->selected.Size()) {
        return;
    }
    int tmp = state->selected.At(idx);
    state->selected.At(idx) = state->selected.At(j);
    state->selected.At(j) = tmp;
    SelToolbarFillLists(dialog);
    SendMessageW(sel, LB_SETCURSEL, j, 0);
    SelToolbarUpdateButtons(dialog);
}

static void SelToolbarReset(HWND dialog) {
    auto* state = GetSelToolbarState(dialog);
    if (!state) {
        return;
    }
    int* ids = nullptr;
    int n = ParseSelectionToolbarOrder(GetSelectionToolbarDefaultOrder(), &ids);
    state->selected.Reset();
    for (int i = 0; i < n; i++) {
        state->selected.Append(ids[i]);
    }
    free(ids);
    SelToolbarFillLists(dialog);
    if (n > 0) {
        SendMessageW(GetDlgItem(dialog, IDC_SELTOOL_SELECTED), LB_SETCURSEL, 0, 0);
    }
    SelToolbarUpdateButtons(dialog);
}

static void DrawSelToolbarListItem(DRAWITEMSTRUCT* dis) {
    if (!dis || dis->itemID == (UINT)-1) {
        return;
    }
    bool selected = (dis->itemState & ODS_SELECTED) != 0;
    RECT row = dis->rcItem;
    COLORREF bg = selected ? ThemeInspectorSelectedBackgroundColor() : ThemeSidebarBackgroundColor();
    ScopedGdiObj<HBRUSH> background(CreateSolidBrush(bg));
    FillRect(dis->hDC, &row, background);
    int iconSize = SelToolbarDip(dis->hwndItem, 20);
    int textPad = SelToolbarDip(dis->hwndItem, 7);
    auto* def = FindSelectionToolbarDef((int)dis->itemData);
    RECT label = row;
    if (def) {
        Rect glyph(row.left + textPad, row.top + ((row.bottom - row.top) - iconSize) / 2, iconSize, iconSize);
        DrawSvgIcon(dis->hDC, glyph, def->icon, ThemeWindowTextColor(), bg);
        label.left = glyph.x + glyph.dx + textPad;
    } else {
        label.left = row.left + textPad;
    }
    WCHAR buf[128]{};
    SendMessageW(dis->hwndItem, LB_GETTEXT, dis->itemID, (LPARAM)buf);
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, selected ? ThemeInspectorSelectedTextColor() : ThemeWindowTextColor());
    DrawTextW(dis->hDC, buf, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (dis->itemState & ODS_FOCUS) {
        DrawFocusRect(dis->hDC, &row);
    }
}

static void UpdateSettingsDependencies(HWND hDlg) {
    bool rememberFiles = IsDlgButtonChecked(hDlg, IDC_REMEMBER_OPENED_FILES) == BST_CHECKED;
    EnableWindow(GetDlgItem(hDlg, IDC_REMEMBER_STATE_PER_DOCUMENT), rememberFiles);

    bool useTabs = IsDlgButtonChecked(hDlg, IDC_USE_TABS) == BST_CHECKED;
    EnableWindow(GetDlgItem(hDlg, IDC_NO_HOME_TAB), useTabs);
    EnableWindow(GetDlgItem(hDlg, IDC_SHOW_MENUBAR_WITH_TABS), useTabs);
    EnableWindow(GetDlgItem(hDlg, IDC_MAX_OPEN_DOCUMENTS_LABEL), useTabs);
    EnableWindow(GetDlgItem(hDlg, IDC_MAX_OPEN_DOCUMENTS), useTabs);

    bool showToolbar = IsDlgButtonChecked(hDlg, IDC_SHOW_TOOLBAR) == BST_CHECKED;
    EnableWindow(GetDlgItem(hDlg, IDC_SHOW_ANNOT_TOOLBAR_BUTTONS), showToolbar);
    EnableWindow(GetDlgItem(hDlg, IDC_SHOW_EBOOK_TOOLBAR_BUTTONS), showToolbar);
    EnableWindow(GetDlgItem(hDlg, IDC_SHOW_DISPLAY_TOOLBAR_BUTTONS), showToolbar);
    EnableWindow(GetDlgItem(hDlg, IDC_SHOW_READING_TOOLBAR_BUTTONS), showToolbar);

    bool restoreSession = IsDlgButtonChecked(hDlg, IDC_RESTORE_SESSION) == BST_CHECKED;
    EnableWindow(GetDlgItem(hDlg, IDC_LAZY_LOADING), restoreSession);

    bool askAi = IsDlgButtonChecked(hDlg, IDC_ENABLE_ASK_AI) == BST_CHECKED;
    EnableWindow(GetDlgItem(hDlg, IDC_AI_PROVIDER), askAi);

    bool inlineTr = IsDlgButtonChecked(hDlg, IDC_ENABLE_INLINE_TRANSLATE) == BST_CHECKED;
    EnableWindow(GetDlgItem(hDlg, IDC_TRANSLATE_TARGET_LABEL), inlineTr);
    EnableWindow(GetDlgItem(hDlg, IDC_TRANSLATE_TARGET), inlineTr);
    EnableWindow(GetDlgItem(hDlg, IDC_TRANSLATE_VOLC_AK_LABEL), inlineTr);
    EnableWindow(GetDlgItem(hDlg, IDC_TRANSLATE_VOLC_AK), inlineTr);
    EnableWindow(GetDlgItem(hDlg, IDC_TRANSLATE_VOLC_SK_LABEL), inlineTr);
    EnableWindow(GetDlgItem(hDlg, IDC_TRANSLATE_VOLC_SK), inlineTr);
    EnableWindow(GetDlgItem(hDlg, IDC_TRANSLATE_VOLC_TEST), inlineTr);
    EnableWindow(GetDlgItem(hDlg, IDC_TRANSLATE_HINT), inlineTr);
}

static AppDialogBrushes gSettingsDialogBrushes;
static HWND gSettingsDialogHwnd = nullptr;
static INT_PTR gSettingsDialogResult = IDCANCEL;
static BOOL CALLBACK SoftenSettingsInputTheme(HWND hwnd, LPARAM);

static void CloseSettingsDialog(HWND hDlg, INT_PTR result) {
    gSettingsDialogResult = result;
    if (hDlg && IsWindow(hDlg)) {
        DestroyWindow(hDlg);
    }
}

static constexpr UINT_PTR kWarmSliderPreviewTimer = 0x5753;
static HWND gWarmSliderPreviewDialog = nullptr;

static void ApplyWarmSliderPreview(HWND hDlg) {
    KillTimer(hDlg, kWarmSliderPreviewTimer);
    RemovePropW(hDlg, L"WarmSliderPreviewPending");
    HWND slider = GetDlgItem(hDlg, IDC_LIGHT_WARM_INTENSITY);
    if (!IsWindowEnabled(slider)) return;
    int strength = (int)SendMessageW(slider, TBM_GETPOS, 0, 0);
    int brightness = (int)SendDlgItemMessageW(hDlg, IDC_LIGHT_WARM_BRIGHTNESS, TBM_GETPOS, 0, 0);
    if (gGlobalPrefs->lightWarmIntensity != strength || gGlobalPrefs->lightWarmBrightness != brightness) {
        gGlobalPrefs->lightWarmIntensity = strength;
        gGlobalPrefs->lightWarmBrightness = brightness;
        gWarmSliderPreviewDialog = hDlg;
        gWarmColorPreview = true;
        SetCurrentThemeFromSettings();
        gWarmColorPreview = false;
        gWarmSliderPreviewDialog = nullptr;
        RedrawWindow(hDlg, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
}

static bool SettingsUsesCustomLight(HWND hDlg) {
    int index = (int)SendDlgItemMessage(hDlg, IDC_THEME, CB_GETCURSEL, 0, 0);
    return index >= 0 && str::EqI(GetThemeName(index), "Light-Custom");
}

static TempStr ColorChipCaption(const char* stored, COLORREF rgb) {
    char* s = (stored && stored[0] == '#') ? str::DupTemp(stored) : SerializeColorTemp(rgb & 0x00FFFFFF);
    if (!s) {
        return str::DupTemp("");
    }
    for (char* p = s; *p; p++) {
        if (*p >= 'a' && *p <= 'f') {
            *p = (char)(*p - 'a' + 'A');
        }
    }
    return s;
}

static void SetColorChipCaption(HWND hDlg, int id, const char* stored, COLORREF rgb) {
    HwndSetDlgItemText(hDlg, id, ColorChipCaption(stored, rgb));
    InvalidateRect(GetDlgItem(hDlg, id), nullptr, FALSE);
}

static int ColorLuma(COLORREF c) {
    u8 r, g, b;
    UnpackColor(c, r, g, b);
    return (r * 299 + g * 587 + b * 114) / 1000;
}

static COLORREF BlendColor(COLORREF a, COLORREF b, int aWeight, int bWeight) {
    int den = aWeight + bWeight;
    if (den <= 0) {
        return a;
    }
    return RGB((GetRValue(a) * aWeight + GetRValue(b) * bWeight) / den,
               (GetGValue(a) * aWeight + GetGValue(b) * bWeight) / den,
               (GetBValue(a) * aWeight + GetBValue(b) * bWeight) / den);
}

// A rim that stays visible when the swatch is close to the field fill.
static COLORREF ColorFieldSwatchEdge(COLORREF swatch, COLORREF fill) {
    COLORREF ink = ColorLuma(fill) >= 140 ? RGB(0, 0, 0) : RGB(255, 255, 255);
    return BlendColor(swatch, ink, 4, 1);
}

// Factory sentinels mean "use the custom theme", not a color of their own.
// White paper is retinted from the base color; the default margin is ignored
// and the theme window color is used instead.
static bool PageColorFollowsTheme() {
    const char* s = gGlobalPrefs ? gGlobalPrefs->fixedPageUI.backgroundColor : nullptr;
    if (!s || !s[0]) {
        return true;
    }
    return (ParseColor(s, RGB(255, 255, 255)) & 0x00FFFFFF) == RGB(255, 255, 255);
}

static bool MarginColorFollowsTheme() {
    const char* s = gGlobalPrefs ? gGlobalPrefs->mainWindowBackground : nullptr;
    if (!s || !s[0] || str::EqI(s, "#80fff200")) {
        return true;
    }
    ParsedColor parsed;
    ParseColor(parsed, s);
    constexpr COLORREF kDefaultMargin = (RGB(0xff, 0xf2, 0) - 0x80000000);
    return parsed.parsedOk && parsed.col == kDefaultMargin;
}

static COLORREF EffectivePageChipColor() {
    if (PageColorFollowsTheme()) {
        COLORREF bg = 0;
        ThemePageRenderColors(bg, true);
        return bg & 0x00FFFFFF;
    }
    return ParseColor(gGlobalPrefs->fixedPageUI.backgroundColor, RGB(255, 255, 255)) & 0x00FFFFFF;
}

static COLORREF EffectiveMarginChipColor() {
    if (MarginColorFollowsTheme()) {
        COLORREF bg = 0;
        ThemeDocumentColors(bg);
        return bg & 0x00FFFFFF;
    }
    return ParseColor(gGlobalPrefs->mainWindowBackground, 0) & 0x00FFFFFF;
}

// Pointer state for the three composite color fields. The source menu and the
// subclass below share these so hover, press, and the open menu paint together.
struct ColorFieldPointer {
    HWND hwnd = nullptr;
    int part = 0; // 1 = swatch and hex, 2 = source menu
};
static ColorFieldPointer gColorFieldHot;
static ColorFieldPointer gColorFieldPress;
static HWND gColorFieldMenuFor = nullptr;
static int gColorFieldActivateX = -1;
static int gColorFieldDownX = -1;
static bool gColorSourceMenuOpen = false;

static bool ColorFieldIsSplit(int id) {
    return id == IDC_CUSTOM_PAGE_COLOR || id == IDC_CUSTOM_MARGIN_COLOR;
}

static bool ColorFieldFollows(int id) {
    return id == IDC_CUSTOM_PAGE_COLOR ? PageColorFollowsTheme() : MarginColorFollowsTheme();
}

static COLORREF ColorFieldSwatch(int id) {
    if (id == IDC_CUSTOM_BASE_COLOR) {
        return (COLORREF)gGlobalPrefs->lightCustomColor & 0x00FFFFFF;
    }
    if (id == IDC_CUSTOM_PAGE_COLOR) {
        return EffectivePageChipColor();
    }
    return EffectiveMarginChipColor();
}

// Right-hand source segment. Both split fields measure the same two labels,
// so the divider lands on the same x.
static int ColorSourcePaneWidth(HWND hwnd, HDC hdc = nullptr) {
    bool ownDc = hdc == nullptr;
    if (ownDc) {
        hdc = GetDC(hwnd);
    }
    HFONT font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
    HFONT old = font && hdc ? (HFONT)SelectObject(hdc, font) : nullptr;
    int text = 0;
    if (hdc) {
        const char* keys[] = {"Follow the base color", "Follow the theme", "Custom color"};
        for (const char* key : keys) {
            TempWStr s = ToWStrTemp(_TRA(key));
            RECT rc{};
            DrawTextW(hdc, s, -1, &rc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            text = std::max(text, (int)rc.right);
        }
    }
    if (old) {
        SelectObject(hdc, old);
    }
    if (ownDc && hdc) {
        ReleaseDC(hwnd, hdc);
    }
    int pane = text + DpiScale(hwnd, 10) + DpiScale(hwnd, 22);
    RECT client{};
    GetClientRect(hwnd, &client);
    int total = client.right - client.left;
    int minLeft = DpiScale(hwnd, 96);
    if (total > minLeft && pane > total - minLeft) {
        pane = std::max(DpiScale(hwnd, 64), total - minLeft);
    }
    return std::max(pane, DpiScale(hwnd, 64));
}

static int ColorFieldPartAt(HWND hwnd, int x, int id) {
    if (!ColorFieldIsSplit(id)) {
        return 1;
    }
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (x >= rc.right - ColorSourcePaneWidth(hwnd)) {
        return 2;
    }
    return 1;
}

// Same chevron box as the closed theme combo.
static void DrawColorFieldChevron(HWND hwnd, HDC hdc, const RECT& box, COLORREF ink) {
    int halfArrow = std::max(1, DpiScale(hwnd, 7) / 2);
    int aw = halfArrow * 2;
    int ax = box.right - DpiScale(hwnd, 10) - aw;
    RECT arrow{ax - DpiScale(hwnd, 3), box.top, ax + aw + DpiScale(hwnd, 3), box.bottom};
    HFONT font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
    HFONT old = font ? (HFONT)SelectObject(hdc, font) : nullptr;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, ink);
    DrawTextW(hdc, L"\u02c5", -1, &arrow, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (old) {
        SelectObject(hdc, old);
    }
}

static bool DrawSettingsColorChip(DRAWITEMSTRUCT* dis) {
    if (!dis || !gGlobalPrefs) {
        return false;
    }
    int id = (int)dis->CtlID;
    if (id != IDC_CUSTOM_BASE_COLOR && !ColorFieldIsSplit(id)) {
        return false;
    }
    bool split = ColorFieldIsSplit(id);
    bool locked = split && ColorFieldFollows(id);
    COLORREF swatch = ColorFieldSwatch(id);
    HWND hwnd = dis->hwndItem;
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;

    // Same face as the theme combo: page behind the stroke, control fill, radius 8.
    COLORREF page = ThemeUsesDarkChrome() ? AppDialogPanelBackgroundColor() : ThemeWindowControlBackgroundColor();
    COLORREF fill = AppDialogEditBackgroundColor();
    bool focused = (dis->itemState & ODS_FOCUS) != 0 || GetFocus() == hwnd;
    bool dropped = gColorFieldMenuFor == hwnd;
    bool hotVisual = gColorFieldHot.hwnd == hwnd && ThemeUsesDarkChrome();
    int borderDelta = 32;
    if (hotVisual || dropped) {
        borderDelta = 48;
    }
    if (focused) {
        borderDelta = 56;
    }
    COLORREF border = ThemeUsesDarkChrome()
                          ? AccentColor(ThemeWindowLinkColor(), (hotVisual || dropped || focused) ? 0 : -20)
                          : AccentColor(page, borderDelta);
    {
        ScopedGdiObj<HBRUSH> pageBr(CreateSolidBrush(page));
        FillRect(hdc, &rc, pageBr);
    }
    RECT box = rc;
    InflateRect(&box, -1, -1);
    int rad = DpiScale(hwnd, 8);
    int h = box.bottom - box.top;

    int pressPart = 0;
    if (gColorFieldPress.hwnd == hwnd) {
        pressPart = gColorFieldPress.part;
    } else if ((dis->itemState & ODS_SELECTED) != 0) {
        pressPart = (split && locked) ? 2 : 1;
    }
    int hotPart = gColorFieldHot.hwnd == hwnd ? gColorFieldHot.part : 0;
    if (split && locked && hotPart == 1) {
        hotPart = 0;
    }
    if (split && locked && pressPart == 1) {
        pressPart = 0;
    }
    COLORREF face = fill;
    if (!split) {
        if (pressPart) {
            face = AccentColor(fill, 8);
        } else if (hotPart && ThemeUsesDarkChrome()) {
            face = AccentColor(fill, 0, 8);
        }
    }
    {
        ScopedGdiObj<HBRUSH> fillBr(CreateSolidBrush(face));
        ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, border));
        ScopedSelectObject sb(hdc, fillBr);
        ScopedSelectObject sp(hdc, pen);
        RoundRect(hdc, box.left, box.top, box.right, box.bottom, rad, rad);
    }

    int pane = split ? ColorSourcePaneWidth(hwnd, hdc) : 0;
    int splitX = box.right - pane;
    if (split && (hotPart || pressPart)) {
        int part = pressPart ? pressPart : hotPart;
        COLORREF seg = pressPart ? AccentColor(fill, 8) : AccentColor(fill, ThemeUsesDarkChrome() ? 0 : 6, 8);
        RECT slice = box;
        InflateRect(&slice, -1, -1);
        if (part == 2) {
            slice.left = splitX;
        } else {
            slice.right = splitX;
        }
        HRGN rgn = CreateRoundRectRgn(box.left, box.top, box.right + 1, box.bottom + 1, rad, rad);
        if (rgn) {
            SelectClipRgn(hdc, rgn);
        }
        ScopedGdiObj<HBRUSH> segBr(CreateSolidBrush(seg));
        FillRect(hdc, &slice, segBr);
        SelectClipRgn(hdc, nullptr);
        DeleteObject(rgn);
        ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, border));
        ScopedSelectObject sp(hdc, pen);
        ScopedSelectObject sb(hdc, GetStockObject(HOLLOW_BRUSH));
        RoundRect(hdc, box.left, box.top, box.right, box.bottom, rad, rad);
    }

    int pad = DpiScale(hwnd, 8);
    int sw = std::max(DpiScale(hwnd, 8), (int)(box.bottom - box.top) - DpiScale(hwnd, 10));
    RECT chip{box.left + pad, (box.top + box.bottom - sw) / 2, 0, 0};
    chip.right = chip.left + sw;
    chip.bottom = chip.top + sw;
    COLORREF edge = ColorFieldSwatchEdge(swatch, fill);
    {
        ScopedGdiObj<HBRUSH> swBr(CreateSolidBrush(swatch));
        ScopedGdiObj<HPEN> swPen(CreatePen(PS_SOLID, 1, edge));
        ScopedSelectObject sb(hdc, swBr);
        ScopedSelectObject sp(hdc, swPen);
        int chipRad = DpiScale(hwnd, 4);
        RoundRect(hdc, chip.left, chip.top, chip.right, chip.bottom, chipRad, chipRad);
    }

    COLORREF ink = ThemeWindowTextColor();
    COLORREF hexInk = locked ? ThemeInspectorSecondaryTextColor() : ink;
    HFONT font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
    HFONT old = font ? (HFONT)SelectObject(hdc, font) : nullptr;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, hexInk);
    TempWStr hex = ToWStrTemp(ColorChipCaption(nullptr, swatch));
    RECT hexRc = box;
    hexRc.left = chip.right + DpiScale(hwnd, 8);
    hexRc.right = split ? splitX - DpiScale(hwnd, 6) : box.right - DpiScale(hwnd, 8);
    DrawTextW(hdc, hex, -1, &hexRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

    if (split) {
        ScopedGdiObj<HPEN> divPen(CreatePen(PS_SOLID, 1, border));
        ScopedSelectObject sp(hdc, divPen);
        int y0 = box.top + std::min(DpiScale(hwnd, 4), std::max(1, h / 5));
        int y1 = box.bottom - std::min(DpiScale(hwnd, 4), std::max(1, h / 5));
        MoveToEx(hdc, splitX, y0, nullptr);
        LineTo(hdc, splitX, y1);
        SetTextColor(hdc, ink);
        const char* source =
            locked ? _TRA(SettingsUsesCustomLight(GetParent(hwnd)) ? "Follow the base color" : "Follow the theme")
                   : _TRA("Custom color");
        RECT src = box;
        src.left = splitX + DpiScale(hwnd, 8);
        src.right = box.right - DpiScale(hwnd, 16);
        DrawTextW(hdc, ToWStrTemp(source), -1, &src,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        DrawColorFieldChevron(hwnd, hdc, box, ink);
    }
    if (old) {
        SelectObject(hdc, old);
    }
    return true;
}

static void RefreshCustomThemeColorButtons(HWND hDlg) {
    if (!gGlobalPrefs) {
        return;
    }
    SetColorChipCaption(hDlg, IDC_CUSTOM_BASE_COLOR, nullptr, (COLORREF)gGlobalPrefs->lightCustomColor);
    // Page and margin show the color actually in use. Defaults display the
    // theme-derived color, not the sentinel values #ffffff and #80fff200.
    SetColorChipCaption(hDlg, IDC_CUSTOM_PAGE_COLOR, nullptr, EffectivePageChipColor());
    SetColorChipCaption(hDlg, IDC_CUSTOM_MARGIN_COLOR, nullptr, EffectiveMarginChipColor());
}

static void ApplyCustomThemeColorChange(bool pagePaper) {
    if (pagePaper) {
        UpdateDocumentColors(true);
        return;
    }
    // A non-default margin color also tints light-theme chrome. Re-read it the
    // same way startup does, then repaint the frame.
    SetCurrentThemeFromSettings();
    for (MainWindow* win : gWindows) {
        win->RedrawAllIncludingNonClient();
    }
}

// One picker for the three custom-theme chips. Confirming the same RGB is a
// no-op, so the default margin color keeps its unused alpha (#80fff200).
static bool ChooseRgbColor(HWND owner, COLORREF current, COLORREF* picked) {
    COLORREF presets[16]{};
    CHOOSECOLORW picker{sizeof(picker)};
    picker.hwndOwner = owner;
    picker.rgbResult = current & 0x00FFFFFF;
    picker.lpCustColors = presets;
    picker.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (!ChooseColorW(&picker)) {
        return false;
    }
    COLORREF next = picker.rgbResult & 0x00FFFFFF;
    if (next == (current & 0x00FFFFFF)) {
        return false;
    }
    *picked = next;
    return true;
}

static bool PickStoredColor(HWND hDlg, char** value, ParsedColor* parsed, COLORREF shown) {
    COLORREF picked;
    if (!ChooseRgbColor(hDlg, shown, &picked)) {
        return false;
    }
    str::ReplaceWithCopy(value, SerializeColorTemp(picked));
    if (parsed) {
        parsed->wasParsed = false;
    }
    return true;
}

static void RestoreColorFollowsTheme(HWND hDlg, bool page) {
    if (!gGlobalPrefs) {
        return;
    }
    if (page) {
        str::ReplaceWithCopy(&gGlobalPrefs->fixedPageUI.backgroundColor, "#ffffff");
        gGlobalPrefs->fixedPageUI.backgroundColorParsed.wasParsed = false;
    } else {
        str::ReplaceWithCopy(&gGlobalPrefs->mainWindowBackground, "#80fff200");
        gGlobalPrefs->mainWindowBackgroundParsed.wasParsed = false;
    }
    RefreshCustomThemeColorButtons(hDlg);
    ApplyCustomThemeColorChange(page);
}

static void SetColorFollowSource(HWND hDlg, bool page, bool follow) {
    if (!gGlobalPrefs) {
        return;
    }
    bool now = page ? PageColorFollowsTheme() : MarginColorFollowsTheme();
    if (now == follow) {
        RefreshCustomThemeColorButtons(hDlg);
        return;
    }
    if (follow) {
        RestoreColorFollowsTheme(hDlg, page);
        return;
    }
    // Leaving follow keeps the color on screen and makes it editable.
    COLORREF frozen = page ? EffectivePageChipColor() : EffectiveMarginChipColor();
    if (page) {
        str::ReplaceWithCopy(&gGlobalPrefs->fixedPageUI.backgroundColor, SerializeColorTemp(frozen));
        gGlobalPrefs->fixedPageUI.backgroundColorParsed.wasParsed = false;
    } else {
        str::ReplaceWithCopy(&gGlobalPrefs->mainWindowBackground, SerializeColorTemp(frozen));
        gGlobalPrefs->mainWindowBackgroundParsed.wasParsed = false;
    }
    RefreshCustomThemeColorButtons(hDlg);
    ApplyCustomThemeColorChange(page);
}

static constexpr UINT kColorSourceFollowId = 1;
static constexpr UINT kColorSourceCustomId = 2;

static void ShowColorSourceMenu(HWND hDlg, int id) {
    if (!ColorFieldIsSplit(id) || gColorSourceMenuOpen) {
        return;
    }
    HWND ctrl = GetDlgItem(hDlg, id);
    if (!ctrl) {
        return;
    }
    // The themed popup painter reads the menu string. An owner-drawn item
    // with no label is only a check mark.
    bool follows = ColorFieldFollows(id);
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }
    const char* followLabel = SettingsUsesCustomLight(hDlg) ? "Follow the base color" : "Follow the theme";
    AppendMenuW(menu, MF_STRING | (follows ? MF_CHECKED : 0), kColorSourceFollowId, ToWStrTemp(_TRA(followLabel)));
    AppendMenuW(menu, MF_STRING | (follows ? 0 : MF_CHECKED), kColorSourceCustomId, ToWStrTemp(_TRA("Custom color")));

    RECT rc{};
    GetWindowRect(ctrl, &rc);
    gColorSourceMenuOpen = true;
    gColorFieldMenuFor = ctrl;
    InvalidateRect(ctrl, nullptr, FALSE);
    int cmd = (int)TrackPopupMenu(menu, TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_NONOTIFY | TPM_VERTICAL,
                                  rc.right, rc.bottom, 0, hDlg, nullptr);
    gColorSourceMenuOpen = false;
    gColorFieldMenuFor = nullptr;
    DestroyMenu(menu);
    InvalidateRect(ctrl, nullptr, FALSE);
    if (cmd == kColorSourceFollowId || cmd == kColorSourceCustomId) {
        SetColorFollowSource(hDlg, id == IDC_CUSTOM_PAGE_COLOR, cmd == kColorSourceFollowId);
    }
}

static void ActivateColorField(HWND hDlg, int id) {
    HWND ctrl = GetDlgItem(hDlg, id);
    if (!ctrl || !gGlobalPrefs) {
        gColorFieldActivateX = -1;
        return;
    }
    int x = gColorFieldActivateX;
    gColorFieldActivateX = -1;
    bool split = ColorFieldIsSplit(id);
    bool source = false;
    if (split && x >= 0) {
        source = ColorFieldPartAt(ctrl, x, id) == 2;
    } else if (split && x < 0 && ColorFieldFollows(id)) {
        source = true;
    }
    if (source) {
        ShowColorSourceMenu(hDlg, id);
        return;
    }
    if (split && ColorFieldFollows(id)) {
        return;
    }
    if (id == IDC_CUSTOM_BASE_COLOR) {
        COLORREF picked;
        if (ChooseRgbColor(hDlg, (COLORREF)gGlobalPrefs->lightCustomColor, &picked)) {
            gGlobalPrefs->lightCustomColor = (int)picked;
            SetTheme("Light-Custom");
            RefreshCustomThemeColorButtons(hDlg);
        }
        return;
    }
    if (id == IDC_CUSTOM_PAGE_COLOR) {
        if (PickStoredColor(hDlg, &gGlobalPrefs->fixedPageUI.backgroundColor,
                            &gGlobalPrefs->fixedPageUI.backgroundColorParsed, EffectivePageChipColor())) {
            RefreshCustomThemeColorButtons(hDlg);
            ApplyCustomThemeColorChange(true);
        }
        return;
    }
    if (PickStoredColor(hDlg, &gGlobalPrefs->mainWindowBackground, &gGlobalPrefs->mainWindowBackgroundParsed,
                        EffectiveMarginChipColor())) {
        RefreshCustomThemeColorButtons(hDlg);
        ApplyCustomThemeColorChange(false);
    }
}

static constexpr UINT_PTR kColorFieldSubclassId = 0xC0C0;

static LRESULT CALLBACK ColorFieldProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR subclassId, DWORD_PTR) {
    int id = GetDlgCtrlID(hwnd);
    switch (msg) {
        case WM_MOUSEMOVE: {
            int part = ColorFieldPartAt(hwnd, GET_X_LPARAM(lp), id);
            if (gColorFieldHot.hwnd != hwnd || gColorFieldHot.part != part) {
                gColorFieldHot.hwnd = hwnd;
                gColorFieldHot.part = part;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            break;
        }
        case WM_MOUSELEAVE:
            if (gColorFieldHot.hwnd == hwnd) {
                gColorFieldHot = {};
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case WM_LBUTTONDOWN:
            gColorFieldDownX = GET_X_LPARAM(lp);
            gColorFieldPress.hwnd = hwnd;
            gColorFieldPress.part = ColorFieldPartAt(hwnd, gColorFieldDownX, id);
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case WM_LBUTTONUP: {
            gColorFieldActivateX = gColorFieldDownX >= 0 ? gColorFieldDownX : GET_X_LPARAM(lp);
            gColorFieldDownX = -1;
            if (gColorFieldPress.hwnd == hwnd) {
                gColorFieldPress = {};
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
            gColorFieldActivateX = -1;
            return result;
        }
        case WM_KEYUP:
            if (wp == VK_SPACE) {
                gColorFieldActivateX = -1;
                LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
                gColorFieldActivateX = -1;
                return result;
            }
            break;
        case WM_KEYDOWN:
            if (ColorFieldIsSplit(id) && (wp == VK_DOWN || wp == VK_F4)) {
                ShowColorSourceMenu(GetParent(hwnd), id);
                return 0;
            }
            break;
        case WM_SYSKEYDOWN:
            if (ColorFieldIsSplit(id) && wp == VK_DOWN) {
                ShowColorSourceMenu(GetParent(hwnd), id);
                return 0;
            }
            break;
        case WM_GETDLGCODE:
            if (ColorFieldIsSplit(id)) {
                return DefSubclassProc(hwnd, msg, wp, lp) | DLGC_WANTARROWS;
            }
            break;
        case WM_CAPTURECHANGED:
            if (gColorFieldPress.hwnd == hwnd) {
                gColorFieldPress = {};
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case WM_NCDESTROY:
            if (gColorFieldHot.hwnd == hwnd) {
                gColorFieldHot = {};
            }
            if (gColorFieldPress.hwnd == hwnd) {
                gColorFieldPress = {};
            }
            RemoveWindowSubclass(hwnd, ColorFieldProc, subclassId);
            break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void InstallColorFieldSubclass(HWND hDlg) {
    int ids[] = {IDC_CUSTOM_BASE_COLOR, IDC_CUSTOM_PAGE_COLOR, IDC_CUSTOM_MARGIN_COLOR};
    for (int id : ids) {
        HWND ctrl = GetDlgItem(hDlg, id);
        if (!ctrl) {
            continue;
        }
        RemoveWindowSubclass(ctrl, ColorFieldProc, kColorFieldSubclassId);
        SetWindowSubclass(ctrl, ColorFieldProc, kColorFieldSubclassId, 0);
    }
}

// Match the closed theme combo, so the three fields share its height and corner.
static void SyncColorFieldHeight(HWND hDlg) {
    HWND combo = GetDlgItem(hDlg, IDC_THEME);
    if (!combo) {
        return;
    }
    RECT face{};
    AppDialogComboClosedFaceRect(combo, &face);
    int faceH = face.bottom - face.top;
    if (faceH < DpiScale(hDlg, 16)) {
        return;
    }
    int ids[] = {IDC_CUSTOM_BASE_COLOR, IDC_CUSTOM_PAGE_COLOR, IDC_CUSTOM_MARGIN_COLOR};
    RECT rects[3]{};
    HWND hwnds[3]{};
    for (int i = 0; i < 3; i++) {
        hwnds[i] = GetDlgItem(hDlg, ids[i]);
        if (!hwnds[i]) {
            return;
        }
        GetWindowRect(hwnds[i], &rects[i]);
        MapWindowPoints(HWND_DESKTOP, hDlg, (POINT*)&rects[i], 2);
    }
    int gap = DpiScale(hDlg, 2);
    for (int i = 0; i < 3; i++) {
        int h = faceH;
        int limit = (i < 2) ? (int)rects[i + 1].top - gap : (int)rects[i].bottom + DpiScale(hDlg, 6);
        if ((int)rects[i].top + h > limit) {
            h = std::max((int)(rects[i].bottom - rects[i].top), limit - (int)rects[i].top);
        }
        if (h == (int)(rects[i].bottom - rects[i].top)) {
            continue;
        }
        SetWindowPos(hwnds[i], nullptr, rects[i].left, rects[i].top, rects[i].right - rects[i].left, h,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static SettingsScrollItem* FindSettingsScrollItem(HWND hwnd) {
    for (auto& item : gSettingsScrollItems) {
        if (item.hwnd == hwnd) {
            return &item;
        }
    }
    return nullptr;
}

static bool SettingsModelItemIsField(const SettingsScrollItem& item) {
    WCHAR cls[32]{};
    GetClassNameW(item.hwnd, cls, dimof(cls));
    if (str::EqI(cls, L"Edit") || str::EqI(cls, L"SumatraCombo") || str::EqI(cls, L"msctls_trackbar32")) {
        return true;
    }
    if (!str::EqI(cls, L"Button")) {
        return false;
    }
    UINT type = (UINT)GetWindowLongPtrW(item.hwnd, GWL_STYLE) & BS_TYPEMASK;
    return type != BS_GROUPBOX && type != BS_CHECKBOX && type != BS_AUTOCHECKBOX && type != BS_3STATE &&
           type != BS_AUTO3STATE && type != BS_RADIOBUTTON && type != BS_AUTORADIOBUTTON;
}

// Theme changes move appearance rows in item.rect. Center each visible label on
// that model rect. Window positions may already be scrolled, so they are not
// written back into item.rect.
static void AlignSettingsLabelsToModelRects(HWND hDlg) {
    if (gSettingsScrollItems.Size() == 0) {
        return;
    }
    int maxGap = DpiScale(hDlg, 28);
    int maxCenterDelta = DpiScale(hDlg, 20);
    for (auto& label : gSettingsScrollItems) {
        if ((GetWindowLongPtrW(label.hwnd, GWL_STYLE) & WS_VISIBLE) == 0) {
            continue;
        }
        WCHAR cls[32]{};
        GetClassNameW(label.hwnd, cls, dimof(cls));
        if (!str::EqI(cls, L"Static") || GetWindowTextLengthW(label.hwnd) <= 0) {
            continue;
        }
        if (label.rect.dy > DpiScale(hDlg, 22)) {
            continue;
        }
        SettingsScrollItem* best = nullptr;
        int bestGap = INT_MAX;
        int bestDelta = INT_MAX;
        int labelCy = label.rect.y + label.rect.dy / 2;
        for (auto& field : gSettingsScrollItems) {
            if (&field == &label || (GetWindowLongPtrW(field.hwnd, GWL_STYLE) & WS_VISIBLE) == 0) {
                continue;
            }
            if (!SettingsModelItemIsField(field)) {
                continue;
            }
            int gap = field.rect.x - label.rect.Right();
            if (gap < -DpiScale(hDlg, 8) || gap > maxGap) {
                continue;
            }
            int fieldCy = field.rect.y + field.rect.dy / 2;
            int delta = std::abs(labelCy - fieldCy);
            if (delta > maxCenterDelta) {
                continue;
            }
            if (gap < bestGap || (gap == bestGap && delta < bestDelta)) {
                bestGap = gap;
                bestDelta = delta;
                best = &field;
            }
        }
        if (!best) {
            continue;
        }
        int fieldCy = best->rect.y + best->rect.dy / 2;
        label.rect.y = fieldCy - label.rect.dy / 2;
        label.layoutRect.y = label.rect.y;
    }
}

static void SnapshotAppearanceLayout() {
    gAppearanceSavedRects.Reset();
    gAppearanceSavedHeights.Reset();
    for (auto& item : gSettingsScrollItems) {
        gAppearanceSavedRects.Append(item.rect);
        gAppearanceSavedHeights.Append(item.resizeHeight);
    }
    gAppearanceLayoutReady = gSettingsScrollItems.Size() > 0;
}

static void RestoreAppearanceLayoutRects() {
    if (!gAppearanceLayoutReady || gAppearanceSavedRects.Size() != gSettingsScrollItems.Size()) {
        return;
    }
    for (int i = 0; i < gSettingsScrollItems.Size(); i++) {
        gSettingsScrollItems[i].rect = gAppearanceSavedRects[i];
        gSettingsScrollItems[i].resizeHeight = gAppearanceSavedHeights[i];
    }
}

static void SetSettingsItemY(HWND hDlg, int id, int y) {
    HWND hwnd = GetDlgItem(hDlg, id);
    SettingsScrollItem* item = FindSettingsScrollItem(hwnd);
    if (!item) {
        return;
    }
    item->rect.y = y;
    item->layoutRect.y = y;
    Rect r = MapRectToWindow(WindowRect(hwnd), HWND_DESKTOP, hDlg);
    int windowY = y - gSettingsScrollPos;
    if (r.y != windowY) {
        SetWindowPos(hwnd, nullptr, r.x, windowY, r.dx, r.dy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static int SettingsItemSavedY(HWND hDlg, int id) {
    HWND hwnd = GetDlgItem(hDlg, id);
    if (gAppearanceLayoutReady && gAppearanceSavedRects.Size() == gSettingsScrollItems.Size()) {
        for (int i = 0; i < gSettingsScrollItems.Size(); i++) {
            if (gSettingsScrollItems[i].hwnd == hwnd) {
                return gAppearanceSavedRects[i].y;
            }
        }
    }
    SettingsScrollItem* item = FindSettingsScrollItem(hwnd);
    return item ? item->rect.y : 0;
}

static int SettingsItemHeight(HWND hDlg, int id) {
    SettingsScrollItem* item = FindSettingsScrollItem(GetDlgItem(hDlg, id));
    if (!item) {
        return DpiScale(hDlg, 22);
    }
    return item->resizeHeight > 0 ? item->resizeHeight : item->rect.dy;
}

static void PlaceAppearanceLabel(HWND hDlg, int labelId, int fieldId) {
    SettingsScrollItem* field = FindSettingsScrollItem(GetDlgItem(hDlg, fieldId));
    SettingsScrollItem* label = FindSettingsScrollItem(GetDlgItem(hDlg, labelId));
    if (!field || !label) {
        return;
    }
    int fieldY = field->rect.y;
    int fieldH = field->resizeHeight > 0 ? field->resizeHeight : field->rect.dy;
    int labelH = label->rect.dy;
    SetSettingsItemY(hDlg, labelId, fieldY + (fieldH - labelH) / 2);
}

static bool SettingsControlOnInterfacePage(int id) {
    for (int controlId : gSettingsInterfaceControls) {
        if (controlId == id) {
            return true;
        }
    }
    return false;
}

// Page and margin rows sit under the rows this theme actually shows. Warm keeps
// its two sliders, so those two color rows go below brightness and the group grows.
static void PlaceAppearanceColorRows(HWND hDlg, bool custom, bool warm, bool dark) {
    if (!gAppearanceLayoutReady) {
        return;
    }
    RestoreAppearanceLayoutRects();

    int themeY = SettingsItemSavedY(hDlg, IDC_THEME);
    int docY = SettingsItemSavedY(hDlg, IDC_DOCUMENT_COLOR);
    int pitch = docY - themeY;
    if (pitch < DpiScale(hDlg, 20)) {
        pitch = DpiScale(hDlg, 32);
    }
    int baseFieldY = SettingsItemSavedY(hDlg, IDC_CUSTOM_BASE_COLOR);
    int pageFieldY = baseFieldY;
    int marginFieldY = baseFieldY + pitch;
    if (custom) {
        pageFieldY = baseFieldY + pitch;
        marginFieldY = pageFieldY + pitch;
    } else if (warm) {
        int brightY = SettingsItemSavedY(hDlg, IDC_LIGHT_WARM_BRIGHTNESS);
        int brightH = SettingsItemHeight(hDlg, IDC_LIGHT_WARM_BRIGHTNESS);
        pageFieldY = brightY + brightH + DpiScale(hDlg, 6);
        marginFieldY = pageFieldY + pitch;
    } else if (dark || !warm) {
        pageFieldY = baseFieldY;
        marginFieldY = baseFieldY + pitch;
    }
    SetSettingsItemY(hDlg, IDC_CUSTOM_PAGE_COLOR, pageFieldY);
    SetSettingsItemY(hDlg, IDC_CUSTOM_MARGIN_COLOR, marginFieldY);
    PlaceAppearanceLabel(hDlg, IDC_CUSTOM_PAGE_COLOR_LABEL, IDC_CUSTOM_PAGE_COLOR);
    PlaceAppearanceLabel(hDlg, IDC_CUSTOM_MARGIN_COLOR_LABEL, IDC_CUSTOM_MARGIN_COLOR);

    SyncColorFieldHeight(hDlg);
    int colorIds[] = {IDC_CUSTOM_BASE_COLOR, IDC_CUSTOM_PAGE_COLOR, IDC_CUSTOM_MARGIN_COLOR};
    for (int id : colorIds) {
        SettingsScrollItem* item = FindSettingsScrollItem(GetDlgItem(hDlg, id));
        if (!item) {
            continue;
        }
        Rect r = MapRectToWindow(WindowRect(item->hwnd), HWND_DESKTOP, hDlg);
        item->rect.dy = r.dy;
        item->resizeHeight = r.dy;
    }
    PlaceAppearanceLabel(hDlg, IDC_CUSTOM_PAGE_COLOR_LABEL, IDC_CUSTOM_PAGE_COLOR);
    PlaceAppearanceLabel(hDlg, IDC_CUSTOM_MARGIN_COLOR_LABEL, IDC_CUSTOM_MARGIN_COLOR);

    SettingsScrollItem* group = FindSettingsScrollItem(GetDlgItem(hDlg, IDC_GROUP_APPEARANCE));
    if (!group) {
        return;
    }
    int pad = DpiScale(hDlg, 10);
    int needBottom = group->rect.y;
    int appearanceIds[] = {IDC_THEME,
                           IDC_DOCUMENT_COLOR,
                           IDC_LIGHT_WARM_INTENSITY_LABEL,
                           IDC_LIGHT_WARM_INTENSITY,
                           IDC_LIGHT_WARM_RESET,
                           IDC_LIGHT_WARM_BRIGHTNESS_LABEL,
                           IDC_LIGHT_WARM_BRIGHTNESS,
                           IDC_CUSTOM_BASE_COLOR,
                           IDC_CUSTOM_PAGE_COLOR_LABEL,
                           IDC_CUSTOM_PAGE_COLOR,
                           IDC_CUSTOM_MARGIN_COLOR_LABEL,
                           IDC_CUSTOM_MARGIN_COLOR};
    for (int id : appearanceIds) {
        HWND hwnd = GetDlgItem(hDlg, id);
        // The dialog itself may still be hidden during WM_INITDIALOG.
        if (!hwnd || !(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE)) {
            continue;
        }
        SettingsScrollItem* item = FindSettingsScrollItem(hwnd);
        if (!item) {
            continue;
        }
        // Combo resizeHeight is the dropped list. The closed face is rect.dy.
        needBottom = std::max(needBottom, item->rect.Bottom());
    }
    int oldBottom = group->rect.Bottom();
    int newBottom = needBottom + pad;
    if (newBottom > oldBottom) {
        int extra = newBottom - oldBottom;
        group->rect.dy += extra;
        // Other pages share the same Y band as this group. Shifting every
        // control below it pulls later rows out of their own groups.
        for (int i = 0; i < gSettingsScrollItems.Size(); i++) {
            if (!SettingsControlOnInterfacePage(gSettingsScrollItems[i].id)) {
                continue;
            }
            if (gAppearanceSavedRects[i].y >= oldBottom) {
                gSettingsScrollItems[i].rect.y += extra;
            }
        }
    }
}

static void UpdateWarmIntensityAvailability(HWND hDlg) {
    int index = (int)SendDlgItemMessage(hDlg, IDC_THEME, CB_GETCURSEL, 0, 0);
    bool enabled = index >= 0 && str::EqI(GetThemeName(index), "Light-Warm");
    bool custom = SettingsUsesCustomLight(hDlg);
    bool dark = index >= 0 && IsDarkThemeIndex(index);
    bool pageColors = index >= 0;
    HwndSetDlgItemText(hDlg, IDC_LIGHT_WARM_INTENSITY_LABEL,
                       custom ? _TRA("Base color:") : _TRA("Light-Warm intensity:"));
    HwndSetDlgItemText(hDlg, IDC_LIGHT_WARM_RESET, _TRA("Reset"));
    HwndSetDlgItemText(hDlg, IDC_CUSTOM_PAGE_COLOR_LABEL, _TRA("Page color:"));
    HwndSetDlgItemText(hDlg, IDC_CUSTOM_MARGIN_COLOR_LABEL, _TRA("Around the page:"));
    RefreshCustomThemeColorButtons(hDlg);
    bool appearanceVisible = (GetWindowLongPtrW(GetDlgItem(hDlg, IDC_THEME), GWL_STYLE) & WS_VISIBLE) != 0;
    if (appearanceVisible) {
        ShowWindow(GetDlgItem(hDlg, IDC_LIGHT_WARM_INTENSITY_LABEL), enabled || custom ? SW_SHOWNA : SW_HIDE);
        ShowWindow(GetDlgItem(hDlg, IDC_LIGHT_WARM_INTENSITY), enabled ? SW_SHOWNA : SW_HIDE);
        ShowWindow(GetDlgItem(hDlg, IDC_LIGHT_WARM_RESET), enabled ? SW_SHOWNA : SW_HIDE);
        ShowWindow(GetDlgItem(hDlg, IDC_CUSTOM_BASE_COLOR), custom ? SW_SHOWNA : SW_HIDE);
        int pageColorIds[] = {IDC_CUSTOM_PAGE_COLOR_LABEL, IDC_CUSTOM_PAGE_COLOR, IDC_CUSTOM_MARGIN_COLOR_LABEL,
                              IDC_CUSTOM_MARGIN_COLOR};
        for (int id : pageColorIds) {
            ShowWindow(GetDlgItem(hDlg, id), pageColors ? SW_SHOWNA : SW_HIDE);
        }
    }
    for (int id : {IDC_LIGHT_WARM_BRIGHTNESS_LABEL, IDC_LIGHT_WARM_BRIGHTNESS}) {
        HWND control = GetDlgItem(hDlg, id);
        if (appearanceVisible) ShowWindow(control, enabled ? SW_SHOWNA : SW_HIDE);
        EnableWindow(control, enabled);
    }
    if (gAppearanceLayoutReady) {
        PlaceAppearanceColorRows(hDlg, custom, enabled, dark);
    }
    if (appearanceVisible) {
        AlignSettingsLabelsToModelRects(hDlg);
    }
    EnableWindow(GetDlgItem(hDlg, IDC_LIGHT_WARM_INTENSITY_LABEL), enabled || custom);
    EnableWindow(GetDlgItem(hDlg, IDC_LIGHT_WARM_INTENSITY), enabled);
    EnableWindow(GetDlgItem(hDlg, IDC_LIGHT_WARM_RESET), enabled);
    // Color rows move with the theme, and Warm needs the appearance group to grow.
    if (gSettingsScrollbar) {
        LayoutSettingsViewport(hDlg, gSettingsScrollPos);
    }
}

static void SyncSettingsThemeCombo(HWND hDlg) {
    HWND themes = GetDlgItem(hDlg, IDC_THEME);
    if (!themes || !gGlobalPrefs || !gGlobalPrefs->theme) {
        return;
    }
    for (int i = 0; i < GetThemeCount(); i++) {
        if (str::EqI(GetThemeName(i), gGlobalPrefs->theme)) {
            CbSetCurrentSelection(themes, i);
            break;
        }
    }
    UpdateWarmIntensityAvailability(hDlg);
}

// CBS_DROPDOWN (not DROPDOWNLIST) selects edit text after theme/chrome refresh.
static constexpr UINT kClearSettingsComboSelMsg = WM_APP + 0x51;

static BOOL CALLBACK ClearSettingsComboEditSelProc(HWND hwnd, LPARAM) {
    WCHAR cls[32]{};
    if (GetClassNameW(hwnd, cls, dimof(cls)) <= 0 || !str::EqI(cls, L"SumatraCombo")) {
        return TRUE;
    }
    // CBS_DROPDOWN=2, CBS_DROPDOWNLIST=3 — mask equals DROPDOWN only for editable.
    if (((DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE) & CBS_DROPDOWNLIST) != CBS_DROPDOWN) {
        return TRUE;
    }
    // Posted after the dialog is up, when the arrow button metrics exist.
    // The init-time inset runs too early and leaves the edit over the chevron.
    AppDialogInsetComboEdit(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
    SendMessageW(hwnd, CB_SETEDITSEL, 0, MAKELPARAM(-1, 0));
    COMBOBOXINFO info{sizeof(info)};
    if (GetAppComboBoxInfo(hwnd, &info) && info.hwndItem) {
        SendMessageW(info.hwndItem, EM_SETSEL, (WPARAM)-1, 0);
    }
    return TRUE;
}

static void ClearSettingsComboEditSelections(HWND hDlg) {
    if (hDlg && IsWindow(hDlg)) {
        EnumChildWindows(hDlg, ClearSettingsComboEditSelProc, 0);
    }
}

static void SettingsCategoryRefreshChrome(HWND category);

static void PaintWarmSlider(HWND hwnd, HDC dc) {
    RECT client{}, channel{}, thumb{};
    GetClientRect(hwnd, &client);
    SendMessageW(hwnd, TBM_GETCHANNELRECT, 0, (LPARAM)&channel);
    SendMessageW(hwnd, TBM_GETTHUMBRECT, 0, (LPARAM)&thumb);
    FillRect(dc, &client, gSettingsDialogBrushes.background);

    int inset = DpiScale(hwnd, 2);
    InflateRect(&thumb, -inset, -inset);
    int centerY = (channel.top + channel.bottom) / 2;
    channel.top = centerY - DpiScale(hwnd, 1);
    channel.bottom = centerY + DpiScale(hwnd, 1);
    COLORREF panel = AppDialogPanelBackgroundColor();
    ScopedGdiObj<HBRUSH> rail(CreateSolidBrush(AccentColor(panel, 30)));
    FillRect(dc, &channel, rail);

    POINT mouse{};
    GetCursorPos(&mouse);
    ScreenToClient(hwnd, &mouse);
    int state = TUS_NORMAL;
    if (!IsWindowEnabled(hwnd))
        state = TUS_DISABLED;
    else if (GetCapture() == hwnd)
        state = TUS_PRESSED;
    else if (PtInRect(&thumb, mouse))
        state = TUS_HOT;
    else if (GetFocus() == hwnd)
        state = TUS_FOCUSED;

    HTHEME theme = OpenThemeData(hwnd, L"TRACKBAR");
    HRESULT drawn = E_FAIL;
    if (theme) {
        drawn = DrawThemeBackground(theme, dc, TKP_THUMBBOTTOM, state, &thumb, nullptr);
        CloseThemeData(theme);
    }
    if (FAILED(drawn)) {
        ScopedGdiObj<HBRUSH> ink(
            CreateSolidBrush(IsWindowEnabled(hwnd) ? ThemeWindowLinkColor() : AccentColor(panel, 38)));
        FillRect(dc, &thumb, ink);
    }
    if (GetFocus() == hwnd && !(SendMessageW(hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
        InflateRect(&client, -1, -1);
        DrawFocusRect(dc, &client);
    }
}

static LRESULT CALLBACK WarmSliderProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        Rect client = ClientRect(hwnd);
        if (client.dx > 0 && client.dy > 0) {
            DoubleBuffer buffer(hwnd, client);
            PaintWarmSlider(hwnd, buffer.GetDC());
            buffer.Flush(dc, &ps.rcPaint);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_PRINTCLIENT) {
        PaintWarmSlider(hwnd, (HDC)wp);
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, WarmSliderProc, id);
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == WM_CAPTURECHANGED || msg == WM_LBUTTONUP || msg == WM_LBUTTONDOWN || msg == WM_MOUSEMOVE ||
        msg == WM_ENABLE || msg == WM_SETFOCUS || msg == WM_KILLFOCUS || msg == WM_UPDATEUISTATE || msg == TBM_SETPOS) {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    return result;
}

static void SettingsDialogThemeRefresh(HWND hwnd, void*) {
    if (!hwnd || !IsWindow(hwnd)) {
        return;
    }
    gSettingsDialogBrushes.Destroy();
    gSettingsDialogBrushes.Create();
    if (hwnd == gWarmSliderPreviewDialog) {
        AppDialogRefreshPalette(hwnd);
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        return;
    }
    AppDialogApplyChrome(hwnd);
    SettingsCategoryRefreshChrome(GetDlgItem(hwnd, IDC_SETTINGS_CATEGORY));
    SelToolbarListSetItemHeight(GetDlgItem(hwnd, IDC_SELTOOL_AVAIL));
    SelToolbarListSetItemHeight(GetDlgItem(hwnd, IDC_SELTOOL_SELECTED));
    EnumChildWindows(hwnd, SoftenSettingsInputTheme, 0);
    SyncSettingsThemeCombo(hwnd);
    HWND heightRef = GetDlgItem(hwnd, IDC_DEFAULT_LAYOUT);
    LayoutEbookFontCombo(GetDlgItem(hwnd, IDC_EBOOK_LATIN_FONT), heightRef);
    LayoutEbookFontCombo(GetDlgItem(hwnd, IDC_EBOOK_CJK_FONT), heightRef);
    ClearSettingsComboEditSelections(hwnd);
    LayoutSettingsViewport(hwnd, gSettingsScrollPos);
    // Chrome/theme work can re-select edit text after this returns.
    PostMessageW(hwnd, kClearSettingsComboSelMsg, 0, 0);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
static constexpr UINT_PTR kSettingsCategorySubclassId = 1;
static int gSettingsCategoryHover = -1;

static int SettingsCategoryDip(HWND hwnd, int px) {
    // WM_DPICHANGED publishes gSettingsLayoutDpi before GetDpiForWindow catches
    // up. Row padding has to follow that DPI or the sidebar keeps the old size.
    int dpi = gSettingsLayoutDpi > 0 ? gSettingsLayoutDpi : DpiGet(hwnd);
    return MulDiv(px, dpi, 96);
}

static int SettingsCategoryItemHeight(HWND hwnd, HFONT font) {
    HDC dc = GetDC(hwnd);
    HFONT old = nullptr;
    if (dc && font) {
        old = (HFONT)SelectObject(dc, font);
    }
    TEXTMETRICW tm{};
    if (dc) {
        GetTextMetricsW(dc, &tm);
    }
    if (dc && old) {
        SelectObject(dc, old);
    }
    if (dc) {
        ReleaseDC(hwnd, dc);
    }
    int h = tm.tmHeight + SettingsCategoryDip(hwnd, 14);
    if (h < 1) {
        h = SettingsCategoryDip(hwnd, 22);
    }
    return std::max(h, SettingsCategoryDip(hwnd, 32));
}

static COLORREF SettingsCategoryBlend(COLORREF bg, COLORREF foreground, int percent) {
    int rest = 100 - percent;
    return RGB((GetRValue(bg) * rest + GetRValue(foreground) * percent) / 100,
               (GetGValue(bg) * rest + GetGValue(foreground) * percent) / 100,
               (GetBValue(bg) * rest + GetBValue(foreground) * percent) / 100);
}

static void SettingsCategoryRefreshChrome(HWND category) {
    if (!category) return;
    DarkMode::removeCustomBorderForListBoxOrEditCtrlSubclass(category);
    SetWindowTheme(category, L"", L"");
    SetWindowLongPtrW(category, GWL_STYLE, GetWindowLongPtrW(category, GWL_STYLE) & ~WS_BORDER);
    SetWindowLongPtrW(category, GWL_EXSTYLE, GetWindowLongPtrW(category, GWL_EXSTYLE) & ~WS_EX_CLIENTEDGE);
    SetWindowPos(category, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    InvalidateRect(category, nullptr, TRUE);
}

static void SettingsCategoryListSetItemHeight(HWND category) {
    if (!category) {
        return;
    }
    HFONT font = (HFONT)SendMessageW(category, WM_GETFONT, 0, 0);
    SendMessageW(category, LB_SETITEMHEIGHT, 0, SettingsCategoryItemHeight(category, font));
}

static void SettingsCategoryInvalidateItem(HWND category, int idx) {
    if (!category || idx < 0) {
        return;
    }
    RECT rc{};
    if (ListBox_GetItemRect(category, idx, &rc) != LB_ERR) {
        InvalidateRect(category, &rc, FALSE);
    }
}

static int SettingsCategoryItemFromPoint(HWND category, POINTS pts) {
    DWORD hit = (DWORD)SendMessageW(category, LB_ITEMFROMPOINT, 0, MAKELPARAM(pts.x, pts.y));
    if (HIWORD(hit)) {
        return -1;
    }
    int idx = (int)LOWORD(hit);
    int n = (int)ListBox_GetCount(category);
    if (idx < 0 || idx >= n) {
        return -1;
    }
    return idx;
}

static LRESULT CALLBACK SettingsCategorySubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR subclassId,
                                                     DWORD_PTR) {
    switch (msg) {
        case WM_SETFONT: {
            // SumatraList treats WM_SETFONT as a request to size rows to the
            // text. The settings sidebar uses a taller designed row, and a DPI
            // change sends WM_SETFONT, which otherwise packs the labels together.
            LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
            SettingsCategoryListSetItemHeight(hwnd);
            return result;
        }
        case WM_PAINT: {
            LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
            HDC dc = GetDC(hwnd);
            if (dc) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                rc.left = std::max(rc.left, rc.right - 1);
                COLORREF col = SettingsCategoryBlend(AppDialogPanelBackgroundColor(), ThemeWindowTextColor(), 12);
                ScopedGdiObj<HBRUSH> brush(CreateSolidBrush(col));
                FillRect(dc, &rc, brush);
                ReleaseDC(hwnd, dc);
            }
            return result;
        }
        case WM_UPDATEUISTATE:
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
            InvalidateRect(hwnd, nullptr, FALSE);
            return result;
        }
        case WM_MOUSEMOVE: {
            POINTS pts = MAKEPOINTS(lp);
            int idx = SettingsCategoryItemFromPoint(hwnd, pts);
            if (idx != gSettingsCategoryHover) {
                int old = gSettingsCategoryHover;
                gSettingsCategoryHover = idx;
                SettingsCategoryInvalidateItem(hwnd, old);
                SettingsCategoryInvalidateItem(hwnd, idx);
            }
            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            break;
        }
        case WM_MOUSELEAVE:
            if (gSettingsCategoryHover >= 0) {
                int old = gSettingsCategoryHover;
                gSettingsCategoryHover = -1;
                SettingsCategoryInvalidateItem(hwnd, old);
            }
            break;
        case WM_ERASEBKGND: {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            COLORREF bg = AppDialogPanelBackgroundColor();
            HBRUSH br = CreateSolidBrush(bg);
            FillRect((HDC)wp, &rc, br);
            DeleteObject(br);
            return TRUE;
        }
        case WM_NCDESTROY:
            gSettingsCategoryHover = -1;
            RemoveWindowSubclass(hwnd, SettingsCategorySubclassProc, subclassId);
            break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void SettingsCategoryListInstallHover(HWND category) {
    if (!category) {
        return;
    }
    gSettingsCategoryHover = -1;
    RemoveWindowSubclass(category, SettingsCategorySubclassProc, kSettingsCategorySubclassId);
    SetWindowSubclass(category, SettingsCategorySubclassProc, kSettingsCategorySubclassId, 0);
    SettingsCategoryRefreshChrome(category);
}

// Settings navigation follows the dialog palette in all four themes.
static void SettingsCategoryDrawItem(HWND category, DRAWITEMSTRUCT* dis) {
    if (!dis || dis->itemID == (UINT)-1) {
        return;
    }
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    bool selected = (dis->itemState & ODS_SELECTED) != 0;
    bool hovered = ((int)dis->itemID == gSettingsCategoryHover) && !selected;

    COLORREF rowBg = AppDialogPanelBackgroundColor();
    COLORREF text = ThemeWindowTextColor();
    HBRUSH rowBr = CreateSolidBrush(rowBg);
    FillRect(hdc, &rc, rowBr);
    DeleteObject(rowBr);

    // Leave a gap between rows. The highlight sits inside that gap so it does not touch the next label.
    int gap = SettingsCategoryDip(category, 3);
    RECT box = rc;
    box.left += SettingsCategoryDip(category, 4);
    box.right -= SettingsCategoryDip(category, 6);
    box.top += gap;
    box.bottom -= gap;
    if (box.bottom <= box.top) {
        box = rc;
    }
    if (selected || hovered) {
        COLORREF tint = selected ? ThemeWindowLinkColor() : text;
        int amount = selected ? (ThemeUsesDarkChrome() ? 18 : 10) : 6;
        COLORREF boxBg = SettingsCategoryBlend(rowBg, tint, amount);
        ScopedGdiObj<HBRUSH> brush(CreateSolidBrush(boxBg));
        ScopedSelectObject selectBrush(hdc, brush);
        ScopedSelectObject selectPen(hdc, GetStockObject(NULL_PEN));
        int radius = SettingsCategoryDip(category, 6);
        RoundRect(hdc, box.left, box.top, box.right, box.bottom, radius, radius);
    }
    if ((dis->itemState & ODS_FOCUS) && !(dis->itemState & ODS_NOFOCUSRECT) &&
        !(SendMessageW(category, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
        RECT focus = box;
        InflateRect(&focus, -SettingsCategoryDip(category, 2), -SettingsCategoryDip(category, 2));
        DrawFocusRect(hdc, &focus);
    }

    WCHAR buf[256]{};
    int n = (int)SendMessageW(category, LB_GETTEXT, dis->itemID, (LPARAM)buf);
    if (n < 0) {
        n = 0;
    }

    HFONT font = (HFONT)SendMessageW(category, WM_GETFONT, 0, 0);
    HFONT oldFont = font ? (HFONT)SelectObject(hdc, font) : nullptr;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, text);
    TEXTMETRICW tm{};
    GetTextMetricsW(hdc, &tm);
    RECT textRc = box;
    int padX = SettingsCategoryDip(category, 12);
    textRc.left += padX;
    textRc.right -= padX;
    // DT_VCENTER centers the em box. Internal leading sits above the glyphs, so the
    // letters look low in the highlight. Shift up by half of that leading.
    int nudge = tm.tmInternalLeading / 2;
    if (nudge > 0) {
        textRc.top -= nudge;
        textRc.bottom -= nudge;
    }
    DrawTextW(hdc, buf, n, &textRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    if (oldFont) {
        SelectObject(hdc, oldFont);
    }
}

static BOOL CALLBACK SoftenSettingsInputTheme(HWND hwnd, LPARAM) {
    WCHAR cls[32]{};
    GetClassNameW(hwnd, cls, dimof(cls));
    // Untheme Edit/Combo so Warm CTLCOLOR cream shows instead of pure white.
    if (str::EqI(cls, L"Edit") || str::EqI(cls, L"SumatraCombo")) {
        if (DynSetWindowTheme) {
            DynSetWindowTheme(hwnd, L"", L"");
        }
    }
    return TRUE;
}

static const char* SettingsCategoryLabel(const char* key, const char* fallback) {
    // Separate navigation translations from shared page titles and AI role labels.
    const char* label = trans::GetTranslation(key);
    return str::Eq(label, key) ? trans::GetTranslation(fallback) : label;
}

static INT_PTR CALLBACK Dialog_Settings_Proc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp) {
    GlobalPrefs* prefs;

    switch (msg) {
        //[ ACCESSKEY_GROUP Settings Dialog
        case WM_INITDIALOG: {
            prefs = (GlobalPrefs*)lp;
            SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)prefs);
            gSettingsDialogHwnd = hDlg;
            gSettingsPages = {};
            gSettingsDialogBrushes.Create();
            // Apply fonts before measuring labels, combo faces and viewport clips.
            AppDialogUseStandardControls(hDlg);
            AppDialogApplyChrome(hDlg);
            EnumChildWindows(hDlg, SoftenSettingsInputTheme, 0);
            RegisterAppDialogForTheme(hDlg, SettingsDialogThemeRefresh, nullptr);
            {
                HWND hwndCb = GetDlgItem(hDlg, IDC_DEFAULT_LAYOUT);
                // Fill the page layouts into the select box
                CbAddString(hwndCb, _TRA("Automatic"));
                CbAddString(hwndCb, _TRA("Single Page"));
                CbAddString(hwndCb, _TRA("Facing"));
                CbAddString(hwndCb, _TRA("Book View"));
                CbAddString(hwndCb, _TRA("Continuous"));
                CbAddString(hwndCb, _TRA("Continuous Facing"));
                CbAddString(hwndCb, _TRA("Continuous Book View"));
                int selIdx = (int)prefs->defaultDisplayModeEnum - (int)DisplayMode::Automatic;
                CbSetCurrentSelection(hwndCb, selIdx);
            }

            SetupZoomComboBox(hDlg, IDC_DEFAULT_ZOOM, false, prefs->defaultZoomFloat);

            CheckDlgButton(hDlg, IDC_DEFAULT_SHOW_TOC, prefs->showToc ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_OPEN_EPUB_CONTINUOUS_FACING,
                           prefs->eBookUI.openEpubInContinuousFacing ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_EBOOK_OVERRIDE_FONT,
                           prefs->eBookUI.overrideBookFont ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_REMEMBER_STATE_PER_DOCUMENT,
                           prefs->rememberStatePerDocument ? BST_CHECKED : BST_UNCHECKED);
            EnableWindow(GetDlgItem(hDlg, IDC_REMEMBER_STATE_PER_DOCUMENT), prefs->rememberOpenedFiles);
            CheckDlgButton(hDlg, IDC_USE_TABS, prefs->useTabs ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_CHECK_FOR_UPDATES, prefs->checkForUpdates ? BST_CHECKED : BST_UNCHECKED);
            EnableWindow(GetDlgItem(hDlg, IDC_CHECK_FOR_UPDATES), HasPermission(Perm::InternetAccess));
            CheckDlgButton(hDlg, IDC_REMEMBER_OPENED_FILES, prefs->rememberOpenedFiles ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_RESTORE_SESSION, prefs->restoreSession ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_LAZY_LOADING, prefs->lazyLoading ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_REUSE_INSTANCE, prefs->reuseInstance ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_NO_HOME_TAB, !prefs->noHomeTab ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_SHOW_MENUBAR_WITH_TABS, prefs->showMenubarWithTabs ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_SHOW_TOOLBAR, prefs->showToolbar ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_SHOW_ANNOT_TOOLBAR_BUTTONS,
                           prefs->showAnnotToolbarButtons ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_SHOW_EBOOK_TOOLBAR_BUTTONS,
                           prefs->showEbookToolbarButtons ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_SHOW_DISPLAY_TOOLBAR_BUTTONS,
                           prefs->showDisplayToolbarButtons ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_SHOW_READING_TOOLBAR_BUTTONS,
                           prefs->showReadingToolbarButtons ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_TABS_MRU, prefs->tabsMru ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_SMOOTH_SCROLL, prefs->smoothScroll ? BST_CHECKED : BST_UNCHECKED);
            SetDlgItemInt(hDlg, IDC_WHEEL_SCROLL_LINES, ValidWheelScrollLines(prefs->wheelScrollLines), FALSE);
            CheckDlgButton(hDlg, IDC_SCROLLBAR_SINGLE_PAGE, prefs->scrollbarInSinglePage ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_RELOAD_MODIFIED, prefs->reloadModifiedDocuments ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_PREVENT_SLEEP_FULLSCREEN,
                           prefs->preventSleepInFullscreen ? BST_CHECKED : BST_UNCHECKED);
            HWND fullscreenToolbar = GetDlgItem(hDlg, IDC_FULLSCREEN_TOOLBAR);
            CbAddString(fullscreenToolbar, _TRA("Always show"));
            CbAddString(fullscreenToolbar, _TRA("Auto-hide"));
            CbAddString(fullscreenToolbar, _TRA("Always hide"));
            int fullscreenToolbarSel = 1;
            if (str::EqI(prefs->fullscreenToolbarMode, "Always")) {
                fullscreenToolbarSel = 0;
            } else if (str::EqI(prefs->fullscreenToolbarMode, "Never")) {
                fullscreenToolbarSel = 2;
            }
            CbSetCurrentSelection(fullscreenToolbar, fullscreenToolbarSel);
            CheckDlgButton(hDlg, IDC_TREE_WRAP_LABELS, prefs->treeWrapLabels ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_FAST_SCROLL_OVER_SCROLLBAR,
                           prefs->fastScrollOverScrollbar ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_ENABLE_ANTIALIAS, !prefs->disableAntiAlias ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_COPY_SINGLE_PARAGRAPH,
                           prefs->copySelectionAsSingleParagraph ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_SKIP_DELETE_PAGE_CONFIRM,
                           prefs->skipDeletePageConfirm ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_AUTO_OCR, prefs->autoOcrScanPages ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_OCR_AUTO_SAVE, prefs->ocrAutoSave ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_ENABLE_ASK_AI, prefs->enableAskAI ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_ENABLE_INLINE_TRANSLATE,
                           prefs->enableInlineTranslate ? BST_CHECKED : BST_UNCHECKED);
            HwndSetDlgItemText(hDlg, IDC_TRANSLATE_VOLC_AK, prefs->translateVolcAccessKey);
            HwndSetDlgItemText(hDlg, IDC_TRANSLATE_VOLC_SK, prefs->translateVolcSecretKey);
            CheckDlgButton(hDlg, IDC_ESC_TO_EXIT, prefs->escToExit ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_FULL_PATH_IN_TITLE, prefs->fullPathInTitle ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_SHOW_LINKS, prefs->showLinks ? BST_CHECKED : BST_UNCHECKED);
            SetDlgItemInt(hDlg, IDC_TREE_FONT_SIZE, prefs->treeFontSize, FALSE);
            SetDlgItemInt(hDlg, IDC_TAB_FONT_SIZE, prefs->tabFontSize, FALSE);
            SetDlgItemInt(hDlg, IDC_TAB_BAR_HEIGHT, prefs->tabBarHeight, FALSE);
            SetDlgItemInt(hDlg, IDC_MAX_OPEN_DOCUMENTS, prefs->maxOpenDocuments > 0 ? prefs->maxOpenDocuments : 0,
                          FALSE);
            float ebookSize = prefs->eBookUI.defaultFontSize;
            SetDlgItemInt(hDlg, IDC_EBOOK_FONT_SIZE, (int)(ebookSize > 0.f ? ebookSize : kDefaultEbookReaderFontSizePx),
                          FALSE);
            SetDlgItemInt(hDlg, IDC_CUSTOM_DPI, prefs->customScreenDPI, FALSE);
            HwndSetDlgItemText(hDlg, IDC_DEFAULT_AUTHOR, prefs->annotations.defaultAuthor);
            SendMessageW(GetDlgItem(hDlg, IDC_DEFAULT_AUTHOR), EM_SETCUEBANNER, TRUE,
                         (LPARAM)ToWStrTemp(_TRA("Windows user name")));
            AiTocInitProfiles(hDlg, prefs);

            HWND category = GetDlgItem(hDlg, IDC_SETTINGS_CATEGORY);
            gSettingsLayoutDpi = DpiGet(hDlg);
            SettingsCategoryListSetItemHeight(category);
            SettingsCategoryListInstallHover(category);
            SendMessageW(category, LB_ADDSTRING, 0, (LPARAM)(WCHAR*)ToWStrTemp(_TRA("General")));
            SendMessageW(category, LB_ADDSTRING, 0, (LPARAM)(WCHAR*)ToWStrTemp(_TRA("Interface")));
            SendMessageW(category, LB_ADDSTRING, 0, (LPARAM)(WCHAR*)ToWStrTemp(_TRA("Reading")));
            SendMessageW(category, LB_ADDSTRING, 0, (LPARAM)(WCHAR*)ToWStrTemp(_TRA("Read Aloud")));
            SendMessageW(category, LB_ADDSTRING, 0,
                         (LPARAM)ToWStrTemp(SettingsCategoryLabel(_TRN("OCR (settings navigation)"), _TRN("OCR"))));
            SendMessageW(category, LB_ADDSTRING, 0,
                         (LPARAM)ToWStrTemp(SettingsCategoryLabel(_TRN("AI (settings navigation)"), _TRN("AI"))));
            SendMessageW(category, LB_ADDSTRING, 0, (LPARAM)ToWStrTemp(_TRA("Keyboard shortcuts")));
            SendMessageW(category, LB_ADDSTRING, 0, (LPARAM)ToWStrTemp(_TRA("Selection page")));
            SendMessageW(category, LB_ADDSTRING, 0, (LPARAM)(WCHAR*)ToWStrTemp(_TRA("Advanced")));
            ListBox_SetCurSel(category, gSettingsInitialPage);
            InitShortcutOptions(hDlg);
            SelToolbarInit(hDlg, prefs);

            HWND scrollbars = GetDlgItem(hDlg, IDC_SCROLLBARS);
            CbAddString(scrollbars, _TRA("Standard scrollbars"));
            CbAddString(scrollbars, _TRA("Auto-hide scrollbars"));
            CbAddString(scrollbars, _TRA("No scrollbars"));
            int scrollbarIdx = seqstrings::StrToIdxIS(gScrollbarModeNames, prefs->scrollbars);
            if (scrollbarIdx == kScrollbarOverlay)
                scrollbarIdx = kScrollbarWindows;
            else if (scrollbarIdx == kScrollbarHidden)
                scrollbarIdx = 2;
            CbSetCurrentSelection(scrollbars, std::max(0, scrollbarIdx));

            HWND themes = GetDlgItem(hDlg, IDC_THEME);
            int themeSelection = 0;
            for (int i = 0; i < GetThemeCount(); i++) {
                const char* name = GetThemeName(i);
                CbAddString(themes, name);
                if (str::EqI(name, prefs->theme)) {
                    themeSelection = i;
                }
            }
            CbSetCurrentSelection(themes, themeSelection);

            HWND documentColors = GetDlgItem(hDlg, IDC_DOCUMENT_COLOR);
            CbAddString(documentColors, _TRA("Keep original document colors"));
            CbAddString(documentColors, _TRA("Match the current theme"));
            CbSetCurrentSelection(documentColors, str::EqI(prefs->documentColorMode, "original") ? 0 : 1);

            HWND engineering = GetDlgItem(hDlg, IDC_ENGINEERING_ENHANCE);
            CbAddString(engineering, _TRA("Off"));
            CbAddString(engineering, _TRA("Automatic"));
            CbAddString(engineering, _TRA("On"));
            int engineeringSelection = str::EqI(prefs->engineeringDrawingEnhance, "on")    ? 2
                                       : str::EqI(prefs->engineeringDrawingEnhance, "off") ? 0
                                                                                           : 1;
            CbSetCurrentSelection(engineering, engineeringSelection);

            HWND tocMode = GetDlgItem(hDlg, IDC_TOC_MODE);
            CbAddString(tocMode, _TRA("Conservative"));
            CbAddString(tocMode, _TRA("Standard (recommended)"));
            CbAddString(tocMode, _TRA("Detailed"));
            int tocSelection = str::EqI(prefs->extractPdfTocMode, "conservative") ? 0
                               : str::EqI(prefs->extractPdfTocMode, "detailed")   ? 2
                                                                                  : 1;
            CbSetCurrentSelection(tocMode, tocSelection);

            HWND aiProvider = GetDlgItem(hDlg, IDC_AI_PROVIDER);
            CbAddString(aiProvider, _TRA("Doubao"));
            CbAddString(aiProvider, _TRA("DeepSeek"));
            CbAddString(aiProvider, _TRA("ChatGPT"));
            int providerSelection = str::EqI(prefs->aiChatProvider, "deepseek")  ? 1
                                    : str::EqI(prefs->aiChatProvider, "chatgpt") ? 2
                                                                                 : 0;
            CbSetCurrentSelection(aiProvider, providerSelection);

            HWND translateTarget = GetDlgItem(hDlg, IDC_TRANSLATE_TARGET);
            int nTargets = 0;
            const TranslateTargetOption* targets = GetTranslateTargetOptions(&nTargets);
            for (int i = 0; i < nTargets; i++) {
                CbAddString(translateTarget, _TRA(targets[i].label));
            }
            CbSetCurrentSelection(translateTarget, FindTranslateTargetOptionIndex(prefs->translateTargetMode));

            HwndSetText(hDlg, _TRA("SumatraPDF Options"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_RA_VOICE, _TRA("Voice"));
            HwndSetDlgItemText(hDlg, IDC_RA_VOICE_MODE_LABEL, _TRA("Voice &source:"));
            HwndSetDlgItemText(hDlg, IDC_RA_VOICE_PICK_LABEL, _TRA("&Voice:"));
            HwndSetDlgItemText(hDlg, IDC_RA_PREVIEW, _TRA("&Preview"));
            HwndSetDlgItemText(hDlg, IDC_RA_OFFLINE_VOICES, _TRA("Offline &voices..."));
            HwndSetDlgItemText(hDlg, IDC_RA_ONLINE_CONFIG, _TRA("Online &setup..."));
            HwndSetDlgItemText(hDlg, IDC_GROUP_RA_HIGHLIGHT, _TRA("Highlight and follow"));
            HwndSetDlgItemText(hDlg, IDC_RA_HIGHLIGHT_COLOR_LABEL, _TRA("Highlight co&lor:"));
            HwndSetDlgItemText(hDlg, IDC_RA_HIGHLIGHT_RESET, _TRA("&Reset"));
            HwndSetDlgItemText(hDlg, IDC_RA_AUTO_FOLLOW, _TRA("&Follow the text being read"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_RA_NARRATION, _TRA("Narrated books (EPUB 3)"));
            HwndSetDlgItemText(hDlg, IDC_RA_NARRATION_USE_AUDIO,
                               _TRA("Play the book's recorded narration when &available"));
            HwndSetDlgItemText(hDlg, IDC_RA_NARRATION_HINT,
                               _TRA("When off, narrated books are read with the voice above."));
            HwndSetDlgItemText(hDlg, IDC_RA_NARRATION_USE_COLOR, _TRA("Use the book's highlight c&olor"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_UPDATE, _TRA("Updates"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_SESSION, _TRA("Startup and session"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_FILE_CHANGES, _TRA("File changes"));
            HwndSetDlgItemText(hDlg, IDC_LAZY_LOADING, _TRA("&Lazy-load inactive tabs"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_APPEARANCE, _TRA("Appearance"));
            HwndSetDlgItemText(hDlg, IDC_THEME_LABEL, _TRA("&Theme:"));
            HwndSetDlgItemText(hDlg, IDC_LIGHT_WARM_RESET, _TRA("Reset"));
            HwndSetDlgItemText(hDlg, IDC_LIGHT_WARM_INTENSITY_LABEL, _TRA("Light-Warm intensity:"));
            SetWindowSubclass(GetDlgItem(hDlg, IDC_LIGHT_WARM_INTENSITY), WarmSliderProc, 1, 0);
            InstallColorFieldSubclass(hDlg);
            HwndSetDlgItemText(hDlg, IDC_LIGHT_WARM_BRIGHTNESS_LABEL, _TRA("Brightness:"));
            SetWindowSubclass(GetDlgItem(hDlg, IDC_LIGHT_WARM_BRIGHTNESS), WarmSliderProc, 1, 0);
            SendDlgItemMessageW(hDlg, IDC_LIGHT_WARM_BRIGHTNESS, TBM_SETRANGE, TRUE, MAKELPARAM(65, 100));
            SendDlgItemMessageW(hDlg, IDC_LIGHT_WARM_BRIGHTNESS, TBM_SETPOS, TRUE,
                                limitValue(prefs->lightWarmBrightness, 65, 100));
            SendDlgItemMessage(hDlg, IDC_LIGHT_WARM_INTENSITY, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
            SendDlgItemMessage(hDlg, IDC_LIGHT_WARM_INTENSITY, TBM_SETPOS, TRUE,
                               limitValue(prefs->lightWarmIntensity, 0, 100));
            UpdateWarmIntensityAvailability(hDlg);
            HwndSetDlgItemText(hDlg, IDC_DOCUMENT_COLOR_LABEL, _TRA("Default document &colors:"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_TOOLBAR, _TRA("Tabs and toolbar"));
            HwndSetDlgItemText(hDlg, IDC_TAB_FONT_SIZE_LABEL, _TRA("Tab fo&nt size (0 = auto, 6-72):"));
            HwndSetDlgItemText(hDlg, IDC_TAB_BAR_HEIGHT_LABEL, _TRA("Tab bar &height (0 = auto, 16-128):"));
            HwndSetDlgItemText(hDlg, IDC_MAX_OPEN_DOCUMENTS_LABEL, _TRA("Maximum open &documents (0 = no limit):"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_SCROLLBARS, _TRA("Scrollbars"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_SIDEBAR, _TRA("Contents / favorites sidebar"));
            HwndSetDlgItemText(hDlg, IDC_TREE_FONT_LABEL, _TRA("Tree &font:"));
            HwndSetDlgItemText(hDlg, IDC_TREE_FONT_SIZE_LABEL, _TRA("Si&ze (0 = auto, 6-72):"));
            HwndSetDlgItemText(hDlg, IDC_TREE_WRAP_LABELS, _TRA("&Wrap long titles"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_SELTOOL, _TRA("Selection toolbar"));
            HwndSetDlgItemText(hDlg, IDC_SELTOOL_SHOW, _TRA("Show the selection &toolbar"));
            HwndSetDlgItemText(hDlg, IDC_SELTOOL_AVAIL_LABEL, _TRA("A&vailable:"));
            HwndSetDlgItemText(hDlg, IDC_SELTOOL_SELECTED_LABEL, _TRA("&Shown:"));
            HwndSetDlgItemText(hDlg, IDC_SELTOOL_ADD, _TRA("&Add"));
            HwndSetDlgItemText(hDlg, IDC_SELTOOL_REMOVE, _TRA("Re&move"));
            HwndSetDlgItemText(hDlg, IDC_SELTOOL_UP, _TRA("&Up"));
            HwndSetDlgItemText(hDlg, IDC_SELTOOL_DOWN, _TRA("&Down"));
            HwndSetDlgItemText(hDlg, IDC_SELTOOL_RESET, _TRA("Restore de&fault"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_DEFAULT_VIEW, _TRA("Default view"));
            HwndSetDlgItemText(hDlg, IDC_OPEN_EPUB_CONTINUOUS_FACING,
                               _TRA("Open new ebooks in continuous facing view (EPUB, MOBI, AZW, etc.)"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_SCROLLING, _TRA("Scrolling"));
            HwndSetDlgItemText(hDlg, IDC_FAST_SCROLL_OVER_SCROLLBAR, _TRA("Fast page scrolling over the scroll&bar"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_DISPLAY_QUALITY, _TRA("Display quality"));
            HwndSetDlgItemText(hDlg, IDC_ENGINEERING_ENHANCE_LABEL, _TRA("Engineering drawing &enhancement:"));
            HwndSetDlgItemText(hDlg, IDC_ENABLE_ANTIALIAS, _TRA("Enable PDF &anti-aliasing"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_EBOOK_FONTS, _TRA("Ebook fonts"));
            HwndSetDlgItemText(hDlg, IDC_EBOOK_LATIN_FONT_LABEL, _TRA("&Western body font:"));
            HwndSetDlgItemText(hDlg, IDC_EBOOK_CJK_FONT_LABEL, _TRA("&CJK body font:"));
            HwndSetDlgItemText(hDlg, IDC_EBOOK_FONT_SIZE_LABEL, _TRA("Default size (8-32 px):"));
            HwndSetDlgItemText(hDlg, IDC_EBOOK_OVERRIDE_FONT, _TRA("&Override body font"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_COPY_TEXT, _TRA("Copy text"));
            HwndSetDlgItemText(hDlg, IDC_COPY_SINGLE_PARAGRAPH, _TRA("Copy as one paragraph by default"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_PAGES, _TRA("Pages"));
            HwndSetDlgItemText(hDlg, IDC_SKIP_DELETE_PAGE_CONFIRM, _TRA("Don't prompt when deleting pages"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_FULLSCREEN, _TRA("Fullscreen"));
            HwndSetDlgItemText(hDlg, IDC_FULLSCREEN_TOOLBAR_LABEL, _TRA("Fullscreen &toolbar:"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_ANNOT_AUTHOR, _TRA("Annotations"));
            HwndSetDlgItemText(hDlg, IDC_DEFAULT_AUTHOR_LABEL, _TRA("Default &author:"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_OCR, _TRA("OCR"));
            HwndSetDlgItemText(hDlg, IDC_AUTO_OCR, _TRA("Automatically OCR scanned pages"));
            HwndSetDlgItemText(hDlg, IDC_OCR_DESCRIPTION,
                               _TRA("Recognized text can be selected, copied, searched, and read aloud."));
            HwndSetDlgItemText(hDlg, IDC_OCR_AUTO_SAVE, _TRA("Automatically &save PDF after OCR or TOC processing"));
            HwndSetDlgItemText(hDlg, IDC_OCR_SAVE_WARNING,
                               _TRA("Processing results may overwrite the current PDF file."));
            HwndSetDlgItemText(hDlg, IDC_GROUP_SMART_TOC, _TRA("Smart contents"));
            HwndSetDlgItemText(hDlg, IDC_TOC_MODE_LABEL, _TRA("Extraction &detail:"));
            HwndSetDlgItemText(hDlg, IDC_TOC_MODE_DESCRIPTION,
                               _TRA("Balanced accuracy and completeness is recommended."));
            HwndSetDlgItemText(hDlg, IDC_GROUP_ASK_AI, _TRA("Web AI"));
            HwndSetDlgItemText(hDlg, IDC_ENABLE_ASK_AI, _TRA("&Enable Web AI"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_INLINE_TRANSLATE, _TRA("Translate"));
            HwndSetDlgItemText(hDlg, IDC_ENABLE_INLINE_TRANSLATE, _TRA("Enable &inline translate"));
            HwndSetDlgItemText(hDlg, IDC_TRANSLATE_TARGET_LABEL, _TRA("Target &language:"));
            HwndSetDlgItemText(hDlg, IDC_TRANSLATE_VOLC_AK_LABEL, _TRA("Volc &Access Key:"));
            HwndSetDlgItemText(hDlg, IDC_TRANSLATE_VOLC_SK_LABEL, _TRA("Volc &Secret Key:"));
            HwndSetDlgItemText(hDlg, IDC_TRANSLATE_HINT,
                               _TRA("Without Volc keys, or if Volc fails, translation uses the general AI API below."));
            HwndSetDlgItemText(hDlg, IDC_GROUP_AITOC_API, _TRA("General AI API (TOC, translation fallback)"));
            HwndSetDlgItemText(hDlg, IDC_AITOC_API_PROFILE_LABEL, _TRA("&Platform:"));
            HwndSetDlgItemText(hDlg, IDC_AITOC_API_ADD, _TRA("&Add"));
            HwndSetDlgItemText(hDlg, IDC_AITOC_API_REMOVE, _TRA("&Remove"));
            HwndSetDlgItemText(hDlg, IDC_AITOC_API_NAME_LABEL, _TRA("&Name:"));
            HwndSetDlgItemText(hDlg, IDC_AITOC_API_BASEURL_LABEL, _TRA("API &base URL:"));
            HwndSetDlgItemText(hDlg, IDC_AITOC_API_KEY_LABEL, _TRA("API &key:"));
            HwndSetDlgItemText(hDlg, IDC_AITOC_API_MODEL_LABEL, _TRA("&Model:"));
            HwndSetDlgItemText(hDlg, IDC_AITOC_API_FETCH_MODELS, _TRA("&Choose..."));
            HwndSetDlgItemText(hDlg, IDC_AITOC_API_CONCURRENCY_LABEL, _TRA("&Parallel (1-8):"));
            HwndSetDlgItemText(hDlg, IDC_AITOC_API_TEST, _TRA("&Test"));
            HwndSetDlgItemText(hDlg, IDC_AI_CHAT_GROUP, _TRA("Default AI conversation"));
            HwndSetDlgItemText(hDlg, IDC_AI_CHAT_PROFILE_LABEL, _TRA("Chat API:"));
            HwndSetDlgItemText(hDlg, IDC_AI_CHAT_MODEL_LABEL, _TRA("Chat model:"));
            HwndSetDlgItemText(hDlg, IDC_AI_CHAT_CHOOSE, _TRA("&Choose..."));
            HwndSetDlgItemText(hDlg, IDC_AI_CHAT_HINT, _TRA("Empty model inherits the selected API model."));
            HwndSetDlgItemText(hDlg, IDC_AI_VISION_HINT, _TRA("Vision models recommended for TOC images."));
            HwndSetDlgItemText(hDlg, IDC_TRANSLATE_VOLC_TEST, _TRA("&Test"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_WINDOW, _TRA("Window"));
            HwndSetDlgItemText(hDlg, IDC_ESC_TO_EXIT, _TRA("E&xit the application with Esc"));
            HwndSetDlgItemText(hDlg, IDC_FULL_PATH_IN_TITLE, _TRA("Show the full file &path in the title bar"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_DISPLAY, _TRA("Display"));
            HwndSetDlgItemText(hDlg, IDC_CUSTOM_DPI_LABEL, _TRA("Custom &DPI (0 = automatic):"));
            HwndSetDlgItemText(hDlg, IDC_GROUP_PDF, _TRA("PDF"));
            HwndSetDlgItemText(hDlg, IDC_SHOW_LINKS, _TRA("Show &link borders"));
            HwndSetDlgItemText(hDlg, IDC_MORE_EXPERT_SETTINGS, _TRA("More expert settings"));
            HwndSetDlgItemText(hDlg, IDC_DEFAULT_LAYOUT_LABEL, _TRA("Default &Layout:"));
            HwndSetDlgItemText(hDlg, IDC_DEFAULT_ZOOM_LABEL, _TRA("Default &Zoom:"));
            HwndSetDlgItemText(hDlg, IDC_DEFAULT_SHOW_TOC, _TRA("Show the &bookmarks sidebar when available"));
            HwndSetDlgItemText(hDlg, IDC_REMEMBER_STATE_PER_DOCUMENT, _TRA("&Remember settings for each document"));
            HwndSetDlgItemText(hDlg, IDC_USE_TABS, _TRA("Use &tabs (requires restart)"));
            HwndSetDlgItemText(hDlg, IDC_CHECK_FOR_UPDATES, _TRA("Automatically check for &updates"));
            HwndSetDlgItemText(hDlg, IDC_REMEMBER_OPENED_FILES, _TRA("Remember &opened files"));
            HwndSetDlgItemText(hDlg, IDC_RESTORE_SESSION, _TRA("Restore the last &session at startup"));
            HwndSetDlgItemText(hDlg, IDC_REUSE_INSTANCE, _TRA("Open new files in the existing &instance"));
            HwndSetDlgItemText(hDlg, IDC_NO_HOME_TAB, _TRA("Keep a &Home tab (requires restart)"));
            HwndSetDlgItemText(hDlg, IDC_SHOW_MENUBAR_WITH_TABS, _TRA("Show the &menu bar with tabs"));
            HwndSetDlgItemText(hDlg, IDC_SHOW_TOOLBAR, _TRA("Show the tool&bar"));
            HwndSetDlgItemText(hDlg, IDC_SHOW_ANNOT_TOOLBAR_BUTTONS, _TRA("Show quick &annotation buttons"));
            HwndSetDlgItemText(hDlg, IDC_SHOW_EBOOK_TOOLBAR_BUTTONS, _TRA("Show &ebook font buttons"));
            HwndSetDlgItemText(hDlg, IDC_SHOW_DISPLAY_TOOLBAR_BUTTONS, _TRA("Show &display tool buttons"));
            HwndSetDlgItemText(hDlg, IDC_SHOW_READING_TOOLBAR_BUTTONS, _TRA("Show &reading tool buttons"));
            HwndSetDlgItemText(hDlg, IDC_TABS_MRU, _TRA("Ctrl+Tab uses most recently used &order"));
            HwndSetDlgItemText(hDlg, IDC_SCROLLBARS_LABEL, _TRA("&Scrollbars:"));
            HwndSetDlgItemText(hDlg, IDC_SMOOTH_SCROLL, _TRA("Use s&mooth scrolling"));
            HwndSetDlgItemText(hDlg, IDC_WHEEL_SCROLL_LINES_LABEL, _TRA("Wheel lines (0 = Windows, 1-100):"));
            HwndSetDlgItemText(hDlg, IDC_SCROLLBAR_SINGLE_PAGE, _TRA("Show a scrollbar in single-&page mode"));
            HwndSetDlgItemText(hDlg, IDC_RELOAD_MODIFIED, _TRA("Automatically &reload changed documents"));
            HwndSetDlgItemText(hDlg, IDC_PREVENT_SLEEP_FULLSCREEN,
                               _TRA("Prevent sleep in &fullscreen or presentation mode"));
            HwndSetDlgItemText(hDlg, IDC_SECTION_INVERSESEARCH, _TRA("Set inverse search command-line"));
            HwndSetDlgItemText(hDlg, IDC_CMDLINE_LABEL, _TRA("Command invoked when you double-click a PDF document:"));
            HwndSetDlgItemText(hDlg, IDC_OPEN_ADVANCED_OPTIONS, _TRA("Open &Advanced Options File..."));
            HwndSetDlgItemText(hDlg, IDOK, _TRA("OK"));
            HwndSetDlgItemText(hDlg, IDCANCEL, _TRA("Cancel"));

            if (prefs->enableTeXEnhancements && CanAccessDisk()) {
                // Fill the combo with the list of possible inverse search commands
                // Try to select a correct default when first showing this dialog
                const char* cmdLine = prefs->inverseSearchCmdLine;
                HWND hwndComboBox = GetDlgItem(hDlg, IDC_CMDLINE);
                Vec<TextEditor*> textEditors;
                DetectTextEditors(textEditors);
                StrVec detected;
                for (auto e : textEditors) {
                    const char* open = e->openFileCmd;
                    AppendIfNotExists(&detected, open);
                }
                if (cmdLine) {
                    AppendIfNotExists(&detected, cmdLine);
                } else {
                    if (detected.Size() > 0) {
                        cmdLine = detected[0];
                    }
                }
                for (char* s : detected) {
                    // if no existing command was selected then set the user custom command in the combo
                    CbAddString(hwndComboBox, s);
                }

                // Find the index of the active command line
                TempWStr cmdLineW = ToWStrTemp(cmdLine);
                LRESULT ind = SendMessageW(hwndComboBox, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)cmdLineW);
                if (CB_ERR == ind) {
                    HwndSetDlgItemText(hDlg, IDC_CMDLINE, cmdLine);
                } else {
                    // select the active command
                    CbSetCurrentSelection(hwndComboBox, ind);
                }
            } else {
                ShowWindow(GetDlgItem(hDlg, IDC_SECTION_INVERSESEARCH), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_CMDLINE_LABEL), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_CMDLINE), SW_HIDE);
            }

            FitSettingsInterfaceLabels(hDlg);
            FitSettingsReadingLabels(hDlg);
            FitSettingsReadAloudLabels(hDlg);
            FitSettingsOcrLabels(hDlg);
            FitSettingsAiLabels(hDlg);
            ClearSettingsComboEditSelections(hDlg);
            ShowSettingsPage(hDlg, gSettingsInitialPage);
            UpdateSettingsDependencies(hDlg);
            SyncColorFieldHeight(hDlg);
            InitSettingsViewport(hDlg);
            CenterDialog(hDlg);
            HwndSetFocus(category);
            PostMessageW(hDlg, kClearSettingsComboSelMsg, 0, 0);
            return FALSE;
        }
            //] ACCESSKEY_GROUP Settings Dialog

        case kClearSettingsComboSelMsg:
            ClearSettingsComboEditSelections(hDlg);
            return TRUE;

        case WM_SIZE:
            LayoutSettingsViewport(hDlg, gSettingsScrollPos);
            return FALSE;

        case WM_DPICHANGED:
            if (gSettingsScrollbar) {
                // Let the per-monitor dialog manager scale controls and fonts
                // first. WM_SIZE during that pass must not restore old geometry.
                gSettingsScrollLayout = true;
                int dpi = RoundUp((int)HIWORD(wp), 4);
                if (dpi < 72) {
                    dpi = 96;
                }
                ScaleSettingsLayout(dpi);
                PostMessageW(hDlg, kSettingsDpiLayoutMsg, 0, 0);
            }
            return FALSE;

        case kSettingsDpiLayoutMsg:
            gSettingsScrollLayout = false;
            // Dialog fonts are created once at open. Rebuild them for the DPI
            // from WM_DPICHANGED, then restore the sidebar row height that
            // WM_SETFONT collapsed to the text size.
            AppDialogRefreshFontsForDpi(hDlg, gSettingsLayoutDpi);
            SettingsCategoryListSetItemHeight(GetDlgItem(hDlg, IDC_SETTINGS_CATEGORY));
            SelToolbarListSetItemHeight(GetDlgItem(hDlg, IDC_SELTOOL_AVAIL));
            SelToolbarListSetItemHeight(GetDlgItem(hDlg, IDC_SELTOOL_SELECTED));
            LayoutSettingsViewport(hDlg, gSettingsScrollPos);
            EnsureSettingsFocusVisible(hDlg);
            return TRUE;

        case WM_GETMINMAXINFO:
            if (gSettingsScrollbar) {
                auto info = (MINMAXINFO*)lp;
                info->ptMinTrackSize.x = SettingsMinTrackWidth(hDlg);
                info->ptMinTrackSize.y = MulDiv(220, gSettingsLayoutDpi > 0 ? gSettingsLayoutDpi : DpiGet(hDlg), 96);
                return TRUE;
            }
            return FALSE;

        case WM_VSCROLL:
            if ((HWND)lp == gSettingsScrollbar && gSettingsScrollbar) {
                int pos = gSettingsScrollPos;
                SCROLLINFO si{sizeof(si)};
                si.fMask = SIF_TRACKPOS;
                GetScrollInfo(gSettingsScrollbar, SB_CTL, &si);
                int line = DpiScale(hDlg, 24);
                switch (LOWORD(wp)) {
                    case SB_TOP:
                        pos = 0;
                        break;
                    case SB_BOTTOM:
                        pos = gSettingsScrollMax;
                        break;
                    case SB_LINEUP:
                        pos -= line;
                        break;
                    case SB_LINEDOWN:
                        pos += line;
                        break;
                    case SB_PAGEUP:
                        pos -= gSettingsViewport.dy;
                        break;
                    case SB_PAGEDOWN:
                        pos += gSettingsViewport.dy;
                        break;
                    case SB_THUMBTRACK:
                    case SB_THUMBPOSITION:
                        pos = si.nTrackPos;
                        break;
                }
                ScrollSettingsViewport(hDlg, pos);
                return TRUE;
            }
            return FALSE;

        case WM_MOUSEWHEEL:
            if (gSettingsScrollbar) {
                Point pt(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                MapWindowPoints(HWND_DESKTOP, hDlg, (POINT*)&pt, 1);
                if (!gSettingsViewport.Contains(pt)) {
                    return FALSE;
                }
                gSettingsWheelRemainder += GET_WHEEL_DELTA_WPARAM(wp);
                int steps = gSettingsWheelRemainder / WHEEL_DELTA;
                gSettingsWheelRemainder %= WHEEL_DELTA;
                if (steps == 0) {
                    return TRUE;
                }
                ScrollSettingsViewport(hDlg, gSettingsScrollPos - steps * DpiScale(hDlg, 48));
                return TRUE;
            }
            return FALSE;

        case WM_MEASUREITEM: {
            MEASUREITEMSTRUCT* mis = (MEASUREITEMSTRUCT*)lp;
            if (mis && (mis->CtlID == IDC_EBOOK_LATIN_FONT || mis->CtlID == IDC_EBOOK_CJK_FONT)) {
                // Keep list rows a fixed, DPI-scaled preview height (closed face
                // uses LayoutEbookFontCombo / CB_SETITEMHEIGHT -1 separately).
                int listDy = DpiScale(hDlg, 28);
                HWND layout = GetDlgItem(hDlg, IDC_DEFAULT_LAYOUT);
                int editDy = layout ? (int)SendMessageW(layout, CB_GETITEMHEIGHT, (WPARAM)-1, 0) : 0;
                if (editDy > 0 && listDy < editDy + DpiScale(hDlg, 8)) {
                    listDy = editDy + DpiScale(hDlg, 8);
                }
                mis->itemHeight = (UINT)listDy;
                return TRUE;
            }
            if (mis && mis->CtlID == IDC_SETTINGS_CATEGORY) {
                HFONT font = (HFONT)SendMessageW(hDlg, WM_GETFONT, 0, 0);
                mis->itemHeight = (UINT)SettingsCategoryItemHeight(hDlg, font);
                return TRUE;
            }
            break;
        }

        case WM_DRAWITEM: {
            DRAWITEMSTRUCT* dis = (DRAWITEMSTRUCT*)lp;
            if (dis && (dis->CtlID == IDC_SELTOOL_AVAIL || dis->CtlID == IDC_SELTOOL_SELECTED)) {
                DrawSelToolbarListItem(dis);
                return TRUE;
            }
            if (dis && dis->CtlID == IDC_SHORTCUT_COMMANDS) {
                DrawShortcutOption(hDlg, dis);
                return TRUE;
            }
            if (dis && dis->CtlID >= IDC_SHORTCUT_GROUP_ALL && dis->CtlID <= IDC_SHORTCUT_GROUP_BOOKMARKS) {
                DrawShortcutGroup(hDlg, dis);
                return TRUE;
            }
            if (DrawEbookFontComboItem(dis)) return TRUE;
            if (dis && dis->CtlID == IDC_SETTINGS_CATEGORY) {
                SettingsCategoryDrawItem(dis->hwndItem, dis);
                return TRUE;
            }
            if (DrawSettingsColorChip(dis)) {
                return TRUE;
            }
            if (ReadAloudSettingsPageDrawItem(dis)) {
                return TRUE;
            }
            break;
        }

        case WM_ERASEBKGND:
            return AppDialogHandleEraseBkgnd(wp, hDlg, gSettingsDialogBrushes.background);

        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            if (msg == WM_CTLCOLORLISTBOX && (HWND)lp == GetDlgItem(hDlg, IDC_SETTINGS_CATEGORY)) {
                SetTextColor((HDC)wp, ThemeWindowTextColor());
                SetBkColor((HDC)wp, AppDialogPanelBackgroundColor());
                return (INT_PTR)gSettingsDialogBrushes.background;
            }
            HBRUSH br =
                AppDialogCtlColorBrush(msg, wp, lp, gSettingsDialogBrushes.background, gSettingsDialogBrushes.control);
            if (br) {
                return (INT_PTR)br;
            }
            break;
        }

        case WM_ACTIVATE:
            SetCurrentModelessDialog(LOWORD(wp) == WA_INACTIVE ? nullptr : hDlg);
            if (LOWORD(wp) != WA_INACTIVE) {
                // Returning from the toolbar theme toggle can leave DROPDOWN
                // edit text selected (blue / white inverse).
                PostMessageW(hDlg, kClearSettingsComboSelMsg, 0, 0);
            }
            return FALSE;

        case WM_CLOSE:
            CloseSettingsDialog(hDlg, IDCANCEL);
            return TRUE;

        case WM_DESTROY:
            gSettingsScrollbar = nullptr;
            gSettingsFooter = nullptr;
            gSettingsScrollItems.Reset();
            gSettingsPages = {};
            gAppearanceSavedRects.Reset();
            gAppearanceSavedHeights.Reset();
            gAppearanceLayoutReady = false;
            ReadAloudSettingsPageDestroy();
            delete (ShortcutSettingsState*)RemovePropW(hDlg, kShortcutSettingsState);
            delete (SelToolbarSettingsState*)RemovePropW(hDlg, kSelToolbarStateProp);
            delete GetAiTocSettingsState(hDlg);
            RemovePropW(hDlg, kAiTocSettingsStateProp);
            gSettingsCategoryHover = -1;
            gSettingsDialogBrushes.Destroy();
            KillTimer(hDlg, kWarmSliderPreviewTimer);
            RemovePropW(hDlg, L"WarmSliderPreviewPending");
            UnregisterAppDialogForTheme(hDlg);
            if (GetCurrentModelessDialog() == hDlg) {
                SetCurrentModelessDialog(nullptr);
            }
            if (gSettingsDialogHwnd == hDlg) {
                gSettingsDialogHwnd = nullptr;
            }
            break;

        case WM_TIMER:
            if (wp == kWarmSliderPreviewTimer) {
                ApplyWarmSliderPreview(hDlg);
                return TRUE;
            }
            break;

        case WM_HSCROLL:
            if (lp && ((HWND)lp == GetDlgItem(hDlg, IDC_LIGHT_WARM_INTENSITY) ||
                       (HWND)lp == GetDlgItem(hDlg, IDC_LIGHT_WARM_BRIGHTNESS))) {
                InvalidateRect((HWND)lp, nullptr, FALSE);
                if (LOWORD(wp) == TB_ENDTRACK) {
                    ApplyWarmSliderPreview(hDlg);
                } else {
                    if (!GetPropW(hDlg, L"WarmSliderPreviewPending") &&
                        SetTimer(hDlg, kWarmSliderPreviewTimer, 65, nullptr)) {
                        SetPropW(hDlg, L"WarmSliderPreviewPending", (HANDLE)1);
                    }
                }
                return TRUE;
            }
            break;

        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDC_SHORTCUT_GROUP_ALL:
                case IDC_SHORTCUT_GROUP_VIEW:
                case IDC_SHORTCUT_GROUP_NAVIGATION:
                case IDC_SHORTCUT_GROUP_ANNOTATIONS:
                case IDC_SHORTCUT_GROUP_BOOKMARKS:
                    if (HIWORD(wp) == BN_CLICKED) {
                        CbSetCurrentSelection(GetDlgItem(hDlg, IDC_SHORTCUT_GROUP),
                                              LOWORD(wp) - IDC_SHORTCUT_GROUP_ALL);
                        SendMessageW(hDlg, WM_COMMAND, MAKEWPARAM(IDC_SHORTCUT_GROUP, CBN_SELCHANGE), 0);
                    }
                    return TRUE;
                case IDC_SHORTCUT_GROUP:
                    if (HIWORD(wp) == CBN_SELCHANGE) {
                        if (GetWindowTextLengthW(GetDlgItem(hDlg, IDC_SHORTCUT_SEARCH))) {
                            SetDlgItemTextW(hDlg, IDC_SHORTCUT_SEARCH, L"");
                        } else {
                            RefreshShortcutOptions(hDlg);
                        }
                    }
                    return TRUE;
                case IDC_SHORTCUT_SEARCH:
                    if (HIWORD(wp) == EN_CHANGE && GetShortcutSettingsState(hDlg)) {
                        if (GetWindowTextLengthW(GetDlgItem(hDlg, IDC_SHORTCUT_SEARCH)))
                            CbSetCurrentSelection(GetDlgItem(hDlg, IDC_SHORTCUT_GROUP), ShortcutGroupAll);
                        RefreshShortcutOptions(hDlg);
                    }
                    return TRUE;
                case IDC_SHORTCUT_COMMANDS:
                    if (HIWORD(wp) == LBN_SELCHANGE) UpdateShortcutEditor(hDlg);
                    return TRUE;
                case IDC_SHORTCUT_CLEAR:
                    if (HIWORD(wp) == BN_CLICKED) RemoveShortcut(hDlg);
                    return TRUE;
                case IDC_SELTOOL_SHOW:
                    if (HIWORD(wp) == BN_CLICKED) SelToolbarUpdateButtons(hDlg);
                    return TRUE;
                case IDC_SELTOOL_ADD:
                    if (HIWORD(wp) == BN_CLICKED) SelToolbarAdd(hDlg);
                    return TRUE;
                case IDC_SELTOOL_REMOVE:
                    if (HIWORD(wp) == BN_CLICKED) SelToolbarRemove(hDlg);
                    return TRUE;
                case IDC_SELTOOL_UP:
                    if (HIWORD(wp) == BN_CLICKED) SelToolbarMove(hDlg, -1);
                    return TRUE;
                case IDC_SELTOOL_DOWN:
                    if (HIWORD(wp) == BN_CLICKED) SelToolbarMove(hDlg, 1);
                    return TRUE;
                case IDC_SELTOOL_RESET:
                    if (HIWORD(wp) == BN_CLICKED) SelToolbarReset(hDlg);
                    return TRUE;
                case IDC_SELTOOL_AVAIL:
                case IDC_SELTOOL_SELECTED:
                    if (HIWORD(wp) == LBN_SELCHANGE) SelToolbarUpdateButtons(hDlg);
                    return TRUE;
                case IDC_LIGHT_WARM_RESET:
                    SendDlgItemMessage(hDlg, IDC_LIGHT_WARM_INTENSITY, TBM_SETPOS, TRUE, 20);
                    SendDlgItemMessageW(hDlg, IDC_LIGHT_WARM_BRIGHTNESS, TBM_SETPOS, TRUE, 100);
                    ApplyWarmSliderPreview(hDlg);
                    return TRUE;
                case IDC_CUSTOM_BASE_COLOR:
                case IDC_CUSTOM_PAGE_COLOR:
                case IDC_CUSTOM_MARGIN_COLOR:
                    if (HIWORD(wp) == BN_CLICKED) {
                        ActivateColorField(hDlg, LOWORD(wp));
                    }
                    return TRUE;
                case IDC_THEME:
                    if (HIWORD(wp) == CBN_SELCHANGE) {
                        int index = (int)SendDlgItemMessage(hDlg, IDC_THEME, CB_GETCURSEL, 0, 0);
                        if (const char* name = GetThemeName(index)) SetTheme(name);
                        UpdateWarmIntensityAvailability(hDlg);
                        return TRUE;
                    }
                    break;
                case IDC_EBOOK_LATIN_FONT:
                case IDC_EBOOK_CJK_FONT:
                    EbookFontComboCommand((HWND)lp, HIWORD(wp));
                    return TRUE;

                case IDOK: {
                    if (GetPropW(hDlg, L"WarmSliderPreviewPending")) ApplyWarmSliderPreview(hDlg);
                    prefs = (GlobalPrefs*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
                    BOOL wheelLinesOk = FALSE;
                    int wheelLines = (int)GetDlgItemInt(hDlg, IDC_WHEEL_SCROLL_LINES, &wheelLinesOk, FALSE);
                    if (!wheelLinesOk || wheelLines < 0 || wheelLines > 100) {
                        ListBox_SetCurSel(GetDlgItem(hDlg, IDC_SETTINGS_CATEGORY), kSettingsPageReading);
                        ShowSettingsPage(hDlg, kSettingsPageReading);
                        MessageBoxWarning(hDlg,
                                          _TRA("Wheel scroll lines must be between 0 and 100 (0 follows Windows)."),
                                          _TRA("Invalid value"));
                        HwndSetFocus(GetDlgItem(hDlg, IDC_WHEEL_SCROLL_LINES));
                        EnsureSettingsFocusVisible(hDlg);
                        return TRUE;
                    }
                    BOOL treeSizeOk = FALSE;
                    int treeFontSize = (int)GetDlgItemInt(hDlg, IDC_TREE_FONT_SIZE, &treeSizeOk, FALSE);
                    BOOL tabFontSizeOk = FALSE;
                    int tabFontSize = (int)GetDlgItemInt(hDlg, IDC_TAB_FONT_SIZE, &tabFontSizeOk, FALSE);
                    BOOL tabBarHeightOk = FALSE;
                    int tabBarHeight = (int)GetDlgItemInt(hDlg, IDC_TAB_BAR_HEIGHT, &tabBarHeightOk, FALSE);
                    BOOL maxOpenDocumentsOk = FALSE;
                    int maxOpenDocuments = (int)GetDlgItemInt(hDlg, IDC_MAX_OPEN_DOCUMENTS, &maxOpenDocumentsOk, FALSE);
                    BOOL ebookFontSizeOk = FALSE;
                    int ebookFontSize = (int)GetDlgItemInt(hDlg, IDC_EBOOK_FONT_SIZE, &ebookFontSizeOk, FALSE);
                    BOOL dpiOk = FALSE;
                    int customDpi = (int)GetDlgItemInt(hDlg, IDC_CUSTOM_DPI, &dpiOk, FALSE);
                    if (!treeSizeOk || (treeFontSize != 0 && (treeFontSize < 6 || treeFontSize > 72))) {
                        MessageBoxWarning(hDlg, _TRA("Tree font size must be 0 (automatic) or between 6 and 72."),
                                          _TRA("Invalid value"));
                        HwndSetFocus(GetDlgItem(hDlg, IDC_TREE_FONT_SIZE));
                        return TRUE;
                    }
                    if (!tabFontSizeOk || (tabFontSize != 0 && (tabFontSize < 6 || tabFontSize > 72))) {
                        MessageBoxWarning(hDlg, _TRA("Tab font size must be 0 (automatic) or between 6 and 72."),
                                          _TRA("Invalid value"));
                        HwndSetFocus(GetDlgItem(hDlg, IDC_TAB_FONT_SIZE));
                        return TRUE;
                    }
                    if (!tabBarHeightOk || (tabBarHeight != 0 && (tabBarHeight < 16 || tabBarHeight > 128))) {
                        MessageBoxWarning(hDlg, _TRA("Tab bar height must be 0 (automatic) or between 16 and 128."),
                                          _TRA("Invalid value"));
                        HwndSetFocus(GetDlgItem(hDlg, IDC_TAB_BAR_HEIGHT));
                        return TRUE;
                    }
                    if (!maxOpenDocumentsOk || maxOpenDocuments < 0) {
                        ListBox_SetCurSel(GetDlgItem(hDlg, IDC_SETTINGS_CATEGORY), kSettingsPageInterface);
                        ShowSettingsPage(hDlg, kSettingsPageInterface);
                        MessageBoxWarning(hDlg, _TRA("Maximum open documents must be 0 (no limit) or greater."),
                                          _TRA("Invalid value"));
                        HwndSetFocus(GetDlgItem(hDlg, IDC_MAX_OPEN_DOCUMENTS));
                        EnsureSettingsFocusVisible(hDlg);
                        return TRUE;
                    }
                    if (!ebookFontSizeOk || ebookFontSize < kEbookFontSizeMinPx ||
                        ebookFontSize > kEbookFontSizeMaxPx) {
                        MessageBoxWarning(hDlg, _TRA("Ebook font sizes must be between 8 and 32 px."),
                                          _TRA("Invalid value"));
                        HwndSetFocus(GetDlgItem(hDlg, IDC_EBOOK_FONT_SIZE));
                        return TRUE;
                    }
                    if (!dpiOk || (customDpi != 0 && (customDpi < 72 || customDpi > 600))) {
                        MessageBoxWarning(hDlg, _TRA("Custom DPI must be 0 (automatic) or between 72 and 600."),
                                          _TRA("Invalid value"));
                        HwndSetFocus(GetDlgItem(hDlg, IDC_CUSTOM_DPI));
                        return TRUE;
                    }
                    if (ReadAloudSettingsPageNeedsOfflineVoice(hDlg)) {
                        ListBox_SetCurSel(GetDlgItem(hDlg, IDC_SETTINGS_CATEGORY), kSettingsPageReadAloud);
                        ShowSettingsPage(hDlg, kSettingsPageReadAloud);
                        MessageBoxWarning(hDlg, _TRA("Download an offline voice before choosing this source."),
                                          _TRA("Read Aloud"));
                        HwndSetFocus(GetDlgItem(hDlg, IDC_RA_OFFLINE_VOICES));
                        return TRUE;
                    }
                    ReadAloudSettingsPageApply(hDlg);
                    prefs->defaultDisplayModeEnum =
                        (DisplayMode)(SendDlgItemMessage(hDlg, IDC_DEFAULT_LAYOUT, CB_GETCURSEL, 0, 0) +
                                      (int)DisplayMode::Automatic);
                    prefs->defaultZoomFloat = GetZoomComboBoxValue(hDlg, IDC_DEFAULT_ZOOM, prefs->defaultZoomFloat);

                    prefs->showToc = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_DEFAULT_SHOW_TOC));
                    prefs->eBookUI.openEpubInContinuousFacing =
                        (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_OPEN_EPUB_CONTINUOUS_FACING));
                    prefs->rememberStatePerDocument =
                        (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_REMEMBER_STATE_PER_DOCUMENT));
                    prefs->useTabs = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_USE_TABS));
                    prefs->checkForUpdates = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_CHECK_FOR_UPDATES));
                    prefs->rememberOpenedFiles = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_REMEMBER_OPENED_FILES));
                    prefs->restoreSession = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_RESTORE_SESSION));
                    prefs->lazyLoading = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_LAZY_LOADING));
                    prefs->reuseInstance = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_REUSE_INSTANCE));
                    prefs->noHomeTab = (BST_CHECKED != IsDlgButtonChecked(hDlg, IDC_NO_HOME_TAB));
                    prefs->showMenubarWithTabs = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_SHOW_MENUBAR_WITH_TABS));
                    prefs->showToolbar = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_SHOW_TOOLBAR));
                    prefs->showAnnotToolbarButtons =
                        (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_SHOW_ANNOT_TOOLBAR_BUTTONS));
                    prefs->showEbookToolbarButtons =
                        (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_SHOW_EBOOK_TOOLBAR_BUTTONS));
                    prefs->showDisplayToolbarButtons =
                        (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_SHOW_DISPLAY_TOOLBAR_BUTTONS));
                    prefs->showReadingToolbarButtons =
                        (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_SHOW_READING_TOOLBAR_BUTTONS));
                    prefs->tabsMru = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_TABS_MRU));
                    prefs->smoothScroll = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_SMOOTH_SCROLL));
                    prefs->wheelScrollLines = wheelLines;
                    prefs->scrollbarInSinglePage = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_SCROLLBAR_SINGLE_PAGE));
                    prefs->reloadModifiedDocuments = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_RELOAD_MODIFIED));
                    prefs->preventSleepInFullscreen =
                        (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_PREVENT_SLEEP_FULLSCREEN));
                    int fullscreenToolbarSel =
                        (int)SendDlgItemMessage(hDlg, IDC_FULLSCREEN_TOOLBAR, CB_GETCURSEL, 0, 0);
                    const char* fullscreenToolbarMode = "AutoHide";
                    if (fullscreenToolbarSel == 0) {
                        fullscreenToolbarMode = "Always";
                    } else if (fullscreenToolbarSel == 2) {
                        fullscreenToolbarMode = "Never";
                    }
                    str::ReplaceWithCopy(&prefs->fullscreenToolbarMode, fullscreenToolbarMode);
                    prefs->treeWrapLabels = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_TREE_WRAP_LABELS));
                    prefs->fastScrollOverScrollbar =
                        (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_FAST_SCROLL_OVER_SCROLLBAR));
                    prefs->disableAntiAlias = (BST_CHECKED != IsDlgButtonChecked(hDlg, IDC_ENABLE_ANTIALIAS));
                    prefs->copySelectionAsSingleParagraph =
                        IsDlgButtonChecked(hDlg, IDC_COPY_SINGLE_PARAGRAPH) == BST_CHECKED;
                    prefs->skipDeletePageConfirm =
                        IsDlgButtonChecked(hDlg, IDC_SKIP_DELETE_PAGE_CONFIRM) == BST_CHECKED;
                    prefs->autoOcrScanPages = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_AUTO_OCR));
                    prefs->ocrAutoSave = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_OCR_AUTO_SAVE));
                    prefs->enableAskAI = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_ENABLE_ASK_AI));
                    prefs->enableInlineTranslate =
                        (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_ENABLE_INLINE_TRANSLATE));
                    {
                        char* ak = HwndGetTextTemp(GetDlgItem(hDlg, IDC_TRANSLATE_VOLC_AK));
                        char* sk = HwndGetTextTemp(GetDlgItem(hDlg, IDC_TRANSLATE_VOLC_SK));
                        str::ReplaceWithCopy(&prefs->translateVolcAccessKey, ak);
                        str::ReplaceWithCopy(&prefs->translateVolcSecretKey, sk);
                        int targetIdx = (int)SendDlgItemMessage(hDlg, IDC_TRANSLATE_TARGET, CB_GETCURSEL, 0, 0);
                        int nTargets = 0;
                        const TranslateTargetOption* targets = GetTranslateTargetOptions(&nTargets);
                        if (targetIdx < 0 || targetIdx >= nTargets) {
                            targetIdx = 0;
                        }
                        str::ReplaceWithCopy(&prefs->translateTargetMode, targets[targetIdx].mode);
                    }
                    prefs->escToExit = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_ESC_TO_EXIT));
                    prefs->fullPathInTitle = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_FULL_PATH_IN_TITLE));
                    prefs->showLinks = (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_SHOW_LINKS));
                    prefs->treeFontSize = treeFontSize;
                    prefs->tabFontSize = tabFontSize;
                    prefs->tabBarHeight = tabBarHeight;
                    prefs->maxOpenDocuments = maxOpenDocuments;
                    prefs->eBookUI.defaultFontSize = (float)ebookFontSize;
                    prefs->customScreenDPI = customDpi;

                    int themeIdx = (int)SendDlgItemMessage(hDlg, IDC_THEME, CB_GETCURSEL, 0, 0);
                    const char* themeName = GetThemeName(themeIdx);
                    if (themeName) {
                        str::ReplaceWithCopy(&prefs->theme, themeName);
                    }
                    if (gSettingsPages.ebookFonts) {
                        const char* ebookLatinFontName =
                            EbookFontComboSelection(GetDlgItem(hDlg, IDC_EBOOK_LATIN_FONT));
                        const char* ebookCjkFontName = EbookFontComboSelection(GetDlgItem(hDlg, IDC_EBOOK_CJK_FONT));
                        const char* ebookLatinFont = NormalizeEbookLatinFontFamily(ebookLatinFontName);
                        const char* ebookCjkFont = NormalizeEbookCjkFontFamily(ebookCjkFontName);
                        if (!EbookLatinFontFamiliesEquivalent(prefs->eBookUI.fontFamily, ebookLatinFont)) {
                            str::ReplaceWithCopy(&prefs->eBookUI.fontFamily, ebookLatinFont);
                        }
                        if (!EbookCjkFontFamiliesEquivalent(prefs->eBookUI.cjkFontFamily, ebookCjkFont)) {
                            str::ReplaceWithCopy(&prefs->eBookUI.cjkFontFamily, ebookCjkFont);
                            str::Free(prefs->eBookUI.cjkFontFile);
                            prefs->eBookUI.cjkFontFile = nullptr;
                        }
                    }
                    prefs->eBookUI.overrideBookFont =
                        (BST_CHECKED == IsDlgButtonChecked(hDlg, IDC_EBOOK_OVERRIDE_FONT));
                    int documentColorIdx = (int)SendDlgItemMessage(hDlg, IDC_DOCUMENT_COLOR, CB_GETCURSEL, 0, 0);
                    str::ReplaceWithCopy(&prefs->documentColorMode, documentColorIdx == 0 ? "original" : "theme");
                    int engineeringIdx = (int)SendDlgItemMessage(hDlg, IDC_ENGINEERING_ENHANCE, CB_GETCURSEL, 0, 0);
                    const char* engineeringMode = engineeringIdx == 0 ? "off" : engineeringIdx == 2 ? "on" : "auto";
                    str::ReplaceWithCopy(&prefs->engineeringDrawingEnhance, engineeringMode);
                    int tocModeIdx = (int)SendDlgItemMessage(hDlg, IDC_TOC_MODE, CB_GETCURSEL, 0, 0);
                    const char* tocMode = tocModeIdx == 0 ? "conservative" : tocModeIdx == 2 ? "detailed" : "standard";
                    str::ReplaceWithCopy(&prefs->extractPdfTocMode, tocMode);
                    int providerIdx = (int)SendDlgItemMessage(hDlg, IDC_AI_PROVIDER, CB_GETCURSEL, 0, 0);
                    const char* provider = providerIdx == 1 ? "deepseek" : providerIdx == 2 ? "chatgpt" : "doubao";
                    str::ReplaceWithCopy(&prefs->aiChatProvider, provider);
                    if (gSettingsPages.treeFonts) {
                        int treeFontIdx = (int)SendDlgItemMessage(hDlg, IDC_TREE_FONT_NAME, CB_GETCURSEL, 0, 0);
                        if (treeFontIdx <= 0) {
                            str::ReplaceWithCopy(&prefs->treeFontName, "automatic");
                        } else {
                            char* treeFontName = HwndGetTextTemp(GetDlgItem(hDlg, IDC_TREE_FONT_NAME));
                            str::ReplaceWithCopy(&prefs->treeFontName,
                                                 str::IsEmptyOrWhiteSpace(treeFontName) ? "automatic" : treeFontName);
                        }
                    }
                    char* defaultAuthor = HwndGetTextTemp(GetDlgItem(hDlg, IDC_DEFAULT_AUTHOR));
                    str::TrimWSInPlace(defaultAuthor, str::TrimOpt::Both);
                    str::ReplaceWithCopy(&prefs->annotations.defaultAuthor, defaultAuthor);
                    SelToolbarCommit(hDlg, prefs);
                    AiTocCommitProfiles(hDlg, prefs);
                    int scrollbarIdx = (int)SendDlgItemMessage(hDlg, IDC_SCROLLBARS, CB_GETCURSEL, 0, 0);
                    if (scrollbarIdx == 2) scrollbarIdx = kScrollbarHidden;
                    const char* scrollbarMode = seqstrings::IdxToStr(gScrollbarModeNames, scrollbarIdx);
                    if (scrollbarMode) {
                        str::ReplaceWithCopy(&prefs->scrollbars, scrollbarMode);
                    }
                    if (prefs->enableTeXEnhancements && CanAccessDisk()) {
                        char* tmp = HwndGetTextTemp(GetDlgItem(hDlg, IDC_CMDLINE));
                        char* cmdLine = str::Dup(tmp);
                        str::ReplacePtr(&prefs->inverseSearchCmdLine, cmdLine);
                    }
                    gSettingsShortcutsChanged = CommitShortcutOptions(hDlg);
                    CloseSettingsDialog(hDlg, IDOK);
                    return TRUE;
                }

                case IDCANCEL:
                    CloseSettingsDialog(hDlg, IDCANCEL);
                    return TRUE;

                case IDC_REMEMBER_OPENED_FILES: {
                    UpdateSettingsDependencies(hDlg);
                }
                    return TRUE;

                case IDC_USE_TABS:
                case IDC_SHOW_TOOLBAR:
                case IDC_RESTORE_SESSION:
                case IDC_ENABLE_ASK_AI:
                case IDC_ENABLE_INLINE_TRANSLATE:
                    UpdateSettingsDependencies(hDlg);
                    return TRUE;

                case IDC_AITOC_API_PROFILE:
                    if (HIWORD(wp) == CBN_SELCHANGE) {
                        auto* state = GetAiTocSettingsState(hDlg);
                        int next = ComboBox_GetCurSel(GetDlgItem(hDlg, IDC_AITOC_API_PROFILE));
                        if (state && next >= 0 && next < state->profiles.Size() && next != state->current) {
                            AiTocSaveVisibleProfile(hDlg);
                            if (state->chatProfile < 0) HwndSetDlgItemText(hDlg, IDC_AI_CHAT_MODEL, "");
                            state->current = next;
                            AiTocShowProfile(hDlg);
                        }
                    }
                    return TRUE;

                case IDC_AITOC_API_ADD: {
                    auto* state = GetAiTocSettingsState(hDlg);
                    if (!state) {
                        return TRUE;
                    }
                    AiTocSaveVisibleProfile(hDlg);
                    AiTocUiProfile p;
                    p.name = str::Format("Platform %d", state->profiles.Size() + 1);
                    state->profiles.Append(p);
                    state->current = state->profiles.Size() - 1;
                    AiTocShowProfile(hDlg);
                    SetFocus(GetDlgItem(hDlg, IDC_AITOC_API_NAME));
                    return TRUE;
                }

                case IDC_AITOC_API_REMOVE: {
                    auto* state = GetAiTocSettingsState(hDlg);
                    if (!state || state->profiles.Size() <= 1) {
                        return TRUE;
                    }
                    if (state->chatProfile < 0 || state->chatProfile == state->current) {
                        state->chatProfile = -1;
                        HwndSetDlgItemText(hDlg, IDC_AI_CHAT_MODEL, "");
                    } else if (state->chatProfile > state->current)
                        state->chatProfile--;
                    state->profiles[state->current].Free();
                    state->profiles.RemoveAt(state->current);
                    state->current = std::min(state->current, state->profiles.Size() - 1);
                    AiTocShowProfile(hDlg);
                    return TRUE;
                }

                case IDC_AITOC_API_NAME:
                    if (HIWORD(wp) == EN_KILLFOCUS) {
                        AiTocSaveVisibleProfile(hDlg);
                        AiTocRefreshProfileSelector(hDlg);
                    }
                    return TRUE;

                case IDC_AITOC_API_BASEURL:
                case IDC_AITOC_API_KEY:
                    if (HIWORD(wp) == EN_CHANGE) {
                        auto* state = GetAiTocSettingsState(hDlg);
                        if (state && !state->loading) {
                            if (LOWORD(wp) == IDC_AITOC_API_BASEURL &&
                                (state->chatProfile < 0 || state->chatProfile == state->current))
                                HwndSetDlgItemText(hDlg, IDC_AI_CHAT_MODEL, "");
                            state->fetchGeneration++;
                            EnableWindow(GetDlgItem(hDlg, IDC_AI_CHAT_CHOOSE), TRUE);
                            AiTocClearModels(state);
                            EnableWindow(GetDlgItem(hDlg, IDC_AITOC_API_FETCH_MODELS), TRUE);
                        }
                    }
                    return TRUE;

                case IDC_AI_CHAT_PROFILE: {
                    auto* state = GetAiTocSettingsState(hDlg);
                    if (state && HIWORD(wp) == CBN_SELCHANGE && !state->loading) {
                        state->chatProfile = ComboBox_GetCurSel(GetDlgItem(hDlg, IDC_AI_CHAT_PROFILE)) - 1;
                        HwndSetDlgItemText(hDlg, IDC_AI_CHAT_MODEL, "");
                        state->fetchGeneration++;
                        EnableWindow(GetDlgItem(hDlg, IDC_AI_CHAT_CHOOSE), TRUE);
                    }
                    return TRUE;
                }
                case IDC_AI_CHAT_CHOOSE:
                case IDC_AITOC_API_FETCH_MODELS: {
                    auto* state = GetAiTocSettingsState(hDlg);
                    if (!state) {
                        return TRUE;
                    }
                    auto* req = new AiTocFetchModelsReq();
                    req->hwnd = hDlg;
                    req->token = state->token;
                    req->generation = ++state->fetchGeneration;
                    req->chat = LOWORD(wp) == IDC_AI_CHAT_CHOOSE;
                    AiTocSaveVisibleProfile(hDlg);
                    req->baseUrl = str::Dup(HwndGetTextTemp(GetDlgItem(hDlg, IDC_AITOC_API_BASEURL)));
                    req->key = str::Dup(HwndGetTextTemp(GetDlgItem(hDlg, IDC_AITOC_API_KEY)));
                    if (req->chat) {
                        auto& profile = state->profiles[state->chatProfile < 0 ? state->current : state->chatProfile];
                        str::ReplaceWithCopy(&req->baseUrl, profile.baseUrl);
                        str::ReplaceWithCopy(&req->key, profile.key);
                    }
                    EnableWindow(GetDlgItem(hDlg, IDC_AI_CHAT_CHOOSE), FALSE);
                    EnableWindow(GetDlgItem(hDlg, IDC_AITOC_API_FETCH_MODELS), FALSE);
                    RunAsync(MkFunc0<AiTocFetchModelsReq>(AiTocFetchModelsWorker, req), "AiTocFetchModels");
                    return TRUE;
                }

                case IDC_TRANSLATE_VOLC_TEST: {
                    char* ak = HwndGetTextTemp(GetDlgItem(hDlg, IDC_TRANSLATE_VOLC_AK));
                    char* sk = HwndGetTextTemp(GetDlgItem(hDlg, IDC_TRANSLATE_VOLC_SK));
                    str::TrimWSInPlace(ak, str::TrimOpt::Both);
                    str::TrimWSInPlace(sk, str::TrimOpt::Both);
                    if (str::IsEmpty(ak) || str::IsEmpty(sk)) {
                        AppMessageBoxW(hDlg, ToWStrTemp(_TRA("Enter both the Access Key and Secret Key first.")),
                                       ToWStrTemp(_TRA("Volcengine Translate")), MB_ICONWARNING);
                        HwndSetFocus(
                            GetDlgItem(hDlg, str::IsEmpty(ak) ? IDC_TRANSLATE_VOLC_AK : IDC_TRANSLATE_VOLC_SK));
                        return TRUE;
                    }
                    auto* req = new VolcTranslateTestReq();
                    req->hwnd = hDlg;
                    auto* state = GetAiTocSettingsState(hDlg);
                    req->token = state ? state->token : 0;
                    req->ak = str::Dup(ak);
                    req->sk = str::Dup(sk);
                    EnableWindow(GetDlgItem(hDlg, IDC_TRANSLATE_VOLC_TEST), FALSE);
                    RunAsync(MkFunc0<VolcTranslateTestReq>(VolcTranslateTestWorker, req), "VolcTranslateTest");
                    return TRUE;
                }

                case IDC_AITOC_API_TEST: {
                    auto* req = new AiTocApiTestReq();
                    req->hwnd = hDlg;
                    auto* state = GetAiTocSettingsState(hDlg);
                    req->token = state ? state->token : 0;
                    req->baseUrl = str::Dup(HwndGetTextTemp(GetDlgItem(hDlg, IDC_AITOC_API_BASEURL)));
                    req->key = str::Dup(HwndGetTextTemp(GetDlgItem(hDlg, IDC_AITOC_API_KEY)));
                    req->model = str::Dup(HwndGetTextTemp(GetDlgItem(hDlg, IDC_AITOC_API_MODEL)));
                    EnableWindow(GetDlgItem(hDlg, IDC_AITOC_API_TEST), FALSE);
                    RunAsync(MkFunc0<AiTocApiTestReq>(AiTocApiTestWorker, req), "AiTocApiTest");
                    return TRUE;
                }

                case IDC_SETTINGS_CATEGORY:
                    if (HIWORD(wp) == LBN_SELCHANGE) {
                        int page = ListBox_GetCurSel(GetDlgItem(hDlg, IDC_SETTINGS_CATEGORY));
                        ShowSettingsPage(hDlg, page);
                    }
                    return TRUE;

                case IDC_OPEN_ADVANCED_OPTIONS:
                    // Close first: saving the file can reload and replace gGlobalPrefs,
                    // invalidating the pointer held by this dialog.
                    CloseSettingsDialog(hDlg, IDC_OPEN_ADVANCED_OPTIONS);
                    return TRUE;

                case IDC_DEFAULT_SHOW_TOC:
                case IDC_REMEMBER_STATE_PER_DOCUMENT:
                case IDC_CHECK_FOR_UPDATES:
                    return TRUE;

                case IDC_RA_VOICE_MODE:
                case IDC_RA_VOICE_PICK:
                case IDC_RA_PREVIEW:
                case IDC_RA_OFFLINE_VOICES:
                case IDC_RA_ONLINE_CONFIG:
                case IDC_RA_HIGHLIGHT_COLOR:
                case IDC_RA_HIGHLIGHT_RESET:
                    ReadAloudSettingsPageOnCommand(hDlg, LOWORD(wp), HIWORD(wp));
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

INT_PTR Dialog_Settings(HWND hwnd, GlobalPrefs* prefs, int initialPage) {
    if (gSettingsDialogHwnd && IsWindow(gSettingsDialogHwnd)) {
        if (initialPage == kSettingsPageInterface) {
            ListBox_SetCurSel(GetDlgItem(gSettingsDialogHwnd, IDC_SETTINGS_CATEGORY), initialPage);
            ShowSettingsPage(gSettingsDialogHwnd, initialPage);
        }
        HwndToForeground(gSettingsDialogHwnd);
        return IDCANCEL;
    }

    gSettingsInitialPage = initialPage;
    int warmIntensityBefore = prefs->lightWarmIntensity;
    int warmBrightnessBefore = prefs->lightWarmBrightness;
    int customColorBefore = prefs->lightCustomColor;
    char* pageColorBefore = str::Dup(prefs->fixedPageUI.backgroundColor);
    char* marginColorBefore = str::Dup(prefs->mainWindowBackground);
    char* themeBefore = str::Dup(prefs->theme);
    char* lightBefore = str::Dup(prefs->lastLightTheme);
    char* darkBefore = str::Dup(prefs->lastDarkTheme);
    bool dontSaveBefore = gDontSaveSettings;
    gDontSaveSettings = true; // Never persist temporary theme/strength previews.
    defer {
        gDontSaveSettings = dontSaveBefore;
        str::Free(themeBefore);
        str::Free(lightBefore);
        str::Free(darkBefore);
        str::Free(pageColorBefore);
        str::Free(marginColorBefore);
    };
    gSettingsDialogResult = IDCANCEL;
    gSettingsShortcutsChanged = false;
    // Modeless create + local pump: keep the owner enabled so the toolbar
    // light/dark theme toggle stays clickable while Options is open.
    HWND hDlg = CreateAppDialogModeless(IDD_DIALOG_SETTINGS, hwnd, Dialog_Settings_Proc, (LPARAM)prefs);
    gSettingsInitialPage = 0;
    if (!hDlg) {
        return IDCANCEL;
    }
    SetCurrentModelessDialog(hDlg);
    ShowWindow(hDlg, SW_SHOW);
    // IsWindowVisible includes the parent. Recompute after modeless creation
    // has shown the dialog, so the first page is compacted immediately.
    LayoutSettingsViewport(hDlg, 0);
    HwndSetFocus(hDlg);

    MSG msg;
    while (hDlg && IsWindow(hDlg)) {
        BOOL ret = GetMessageW(&msg, nullptr, 0, 0);
        if (ret == 0) {
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (ret == -1) {
            break;
        }
        HWND dlg = GetCurrentModelessDialog();
        if (HandleShortcutCapture(hDlg, msg)) {
            continue;
        }
        if (dlg && IsDialogMessageW(dlg, &msg)) {
            if (dlg == hDlg && IsWindow(hDlg) && (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN)) {
                EnsureSettingsFocusVisible(hDlg);
            }
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        uitask::DrainQueue();
    }
    if (GetCurrentModelessDialog() == hDlg) {
        SetCurrentModelessDialog(nullptr);
    }
    gSettingsDialogHwnd = nullptr;
    if (gSettingsDialogResult != IDOK) {
        bool changed = gGlobalPrefs->lightWarmIntensity != warmIntensityBefore ||
                       gGlobalPrefs->lightWarmBrightness != warmBrightnessBefore ||
                       gGlobalPrefs->lightCustomColor != customColorBefore ||
                       !str::Eq(gGlobalPrefs->theme, themeBefore);
        gGlobalPrefs->lightWarmIntensity = warmIntensityBefore;
        gGlobalPrefs->lightWarmBrightness = warmBrightnessBefore;
        gGlobalPrefs->lightCustomColor = customColorBefore;
        str::ReplaceWithCopy(&gGlobalPrefs->theme, themeBefore);
        str::ReplaceWithCopy(&gGlobalPrefs->lastLightTheme, lightBefore);
        str::ReplaceWithCopy(&gGlobalPrefs->lastDarkTheme, darkBefore);
        bool pageColorChanged = !str::Eq(gGlobalPrefs->fixedPageUI.backgroundColor, pageColorBefore);
        bool marginColorChanged = !str::Eq(gGlobalPrefs->mainWindowBackground, marginColorBefore);
        str::ReplaceWithCopy(&gGlobalPrefs->fixedPageUI.backgroundColor, pageColorBefore);
        gGlobalPrefs->fixedPageUI.backgroundColorParsed.wasParsed = false;
        str::ReplaceWithCopy(&gGlobalPrefs->mainWindowBackground, marginColorBefore);
        gGlobalPrefs->mainWindowBackgroundParsed.wasParsed = false;
        if (changed || marginColorChanged) {
            SetCurrentThemeFromSettings();
        }
        if (pageColorChanged) {
            UpdateDocumentColors(true);
        }
        if (marginColorChanged) {
            for (MainWindow* win : gWindows) {
                win->RedrawAllIncludingNonClient();
            }
        }
        // Resolving the restored theme also updates remembered light/dark names.
        str::ReplaceWithCopy(&gGlobalPrefs->lastLightTheme, lightBefore);
        str::ReplaceWithCopy(&gGlobalPrefs->lastDarkTheme, darkBefore);
    }
    if (gSettingsShortcutsChanged) RefreshShortcutBindings();
    return gSettingsDialogResult;
}

bool TestShortcutOptions() {
    gSettingsInitialPage = 6;
    HWND dialog = CreateAppDialogModeless(IDD_DIALOG_SETTINGS, nullptr, Dialog_Settings_Proc, (LPARAM)gGlobalPrefs);
    gSettingsInitialPage = 0;
    if (!dialog) return false;
    defer {
        DestroyWindow(dialog);
    };
    auto* state = GetShortcutSettingsState(dialog);
    HWND categories = GetDlgItem(dialog, IDC_SETTINGS_CATEGORY);
    WCHAR category[128]{};
    SendMessageW(categories, LB_GETTEXT, 6, (LPARAM)category);
    HWND list = GetDlgItem(dialog, IDC_SHORTCUT_COMMANDS);
    bool ok = str::Eq(category, ToWStrTemp(_TRA("Keyboard shortcuts"))) && IsWindowEnabled(list);
    HWND search = GetDlgItem(dialog, IDC_SHORTCUT_SEARCH);
    Rect searchRect = WindowRect(search);
    Rect listRect = WindowRect(list);
    ok = searchRect.dx == listRect.dx && searchRect.Bottom() < listRect.y && ok;
    HWND groups = GetDlgItem(dialog, IDC_SHORTCUT_GROUP);
    UpdateShortcutGroupMode(dialog, 1);
    ok = (GetWindowLongPtrW(groups, GWL_STYLE) & WS_VISIBLE) &&
         !(GetWindowLongPtrW(GetDlgItem(dialog, IDC_SHORTCUT_GROUP_ALL), GWL_STYLE) & WS_VISIBLE) && ok;
    UpdateShortcutGroupMode(dialog, searchRect.dx);
    if (const char* snapshot = getenv("SUMATRA_TEST_SHORTCUT_SNAPSHOT")) {
        Rect client = ClientRect(dialog);
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP image = CreateMemoryBitmap(client.Size());
        if (dc && image) {
            HGDIOBJ previous = SelectObject(dc, image);
            SendMessageW(dialog, WM_PRINT, (WPARAM)dc, PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
            SelectObject(dc, previous);
            ByteSlice bytes = SerializeBitmap(image);
            ok = !bytes.empty() && file::WriteFile(snapshot, bytes) && ok;
            bytes.Free();
        } else {
            ok = false;
        }
        if (image) DeleteObject(image);
        if (dc) DeleteDC(dc);
    }
    CbSetCurrentSelection(groups, ShortcutGroupNavigation);
    SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_SHORTCUT_GROUP, CBN_SELCHANGE), (LPARAM)groups);
    int visible = (int)SendMessageW(list, LB_GETCOUNT, 0, 0);
    ok = visible > 0 && visible < dimof(kShortcutOptions) && ok;
    for (int row = 0; row < visible; ++row) {
        int option = (int)SendMessageW(list, LB_GETITEMDATA, row, 0);
        ok = option >= 0 && option < dimof(kShortcutOptions) &&
             kShortcutOptions[option].group == ShortcutGroupNavigation && ok;
    }
    SetDlgItemTextW(dialog, IDC_SHORTCUT_SEARCH, L"CmdZoomFitWidth");
    ok = SendMessageW(groups, CB_GETCURSEL, 0, 0) == ShortcutGroupAll && ok;
    ok = SendMessageW(list, LB_GETCOUNT, 0, 0) == 1 && state->selected == FindShortcutOption(CmdZoomFitWidth) && ok;
    MSG msg{};
    msg.hwnd = list;
    msg.message = WM_KEYDOWN;
    msg.wParam = VK_DOWN;
    ok = !HandleShortcutCapture(dialog, msg) && ok;
    msg.wParam = VK_F8;
    ok = HandleShortcutCapture(dialog, msg) && str::Eq(state->edits[state->selected].key, "F8") && ok;
    ok = CommitShortcutOptions(dialog) && ok;
    Shortcut* saved = EditableShortcut(state->selected);
    ok = saved && str::Eq(saved->key, "F8") && ok;
    SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_SHORTCUT_CLEAR, BN_CLICKED), 0);
    ok = state->edits[state->selected].changed && !state->edits[state->selected].key[0] && ok;
    ok = CommitShortcutOptions(dialog) && saved && str::IsEmpty(saved->key) && ok;
    return ok;
}

bool TestReadingPageLayout() {
    gSettingsInitialPage = kSettingsPageReading;
    HWND dialog = CreateAppDialogModeless(IDD_DIALOG_SETTINGS, nullptr, Dialog_Settings_Proc, (LPARAM)gGlobalPrefs);
    gSettingsInitialPage = 0;
    if (!dialog) return false;
    defer {
        DestroyWindow(dialog);
    };

    HWND pages = GetDlgItem(dialog, IDC_GROUP_PAGES);
    HWND check = GetDlgItem(dialog, IDC_SKIP_DELETE_PAGE_CONFIRM);
    HWND copy = GetDlgItem(dialog, IDC_GROUP_COPY_TEXT);
    HWND copyCheck = GetDlgItem(dialog, IDC_COPY_SINGLE_PARAGRAPH);
    if (!pages || !check || !copy || !copyCheck) return false;

    Rect pagesRc = WindowRect(pages);
    Rect checkRc = WindowRect(check);
    Rect copyRc = WindowRect(copy);
    Rect copyCheckRc = WindowRect(copyCheck);
    bool ok = (GetWindowLongPtrW(pages, GWL_STYLE) & WS_VISIBLE) && (GetWindowLongPtrW(check, GWL_STYLE) & WS_VISIBLE);
    ok = checkRc.x >= pagesRc.x && checkRc.Right() <= pagesRc.Right() && checkRc.y >= pagesRc.y &&
         checkRc.Bottom() <= pagesRc.Bottom() && ok;
    ok = pagesRc.y >= copyRc.Bottom() && ok;
    int gap = pagesRc.y - copyRc.Bottom();
    ok = gap >= 0 && gap <= DpiScale(dialog, 16) && ok;
    ok = checkRc.y >= copyCheckRc.Bottom() && ok;
    ok = pagesRc.dy >= checkRc.dy + DpiScale(dialog, 16) && ok;

    HWND categories = GetDlgItem(dialog, IDC_SETTINGS_CATEGORY);
    ListBox_SetCurSel(categories, 0);
    SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_SETTINGS_CATEGORY, LBN_SELCHANGE), (LPARAM)categories);
    ok = !(GetWindowLongPtrW(pages, GWL_STYLE) & WS_VISIBLE) && !(GetWindowLongPtrW(check, GWL_STYLE) & WS_VISIBLE) &&
         ok;

    ListBox_SetCurSel(categories, 6);
    SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_SETTINGS_CATEGORY, LBN_SELCHANGE), (LPARAM)categories);
    SetDlgItemTextW(dialog, IDC_SHORTCUT_SEARCH, L"CmdDeleteCurrentPage");
    HWND list = GetDlgItem(dialog, IDC_SHORTCUT_COMMANDS);
    ok = SendMessageW(list, LB_GETCOUNT, 0, 0) == 1 && ok;
    int option = (int)SendMessageW(list, LB_GETITEMDATA, 0, 0);
    ok = option >= 0 && option < dimof(kShortcutOptions) && kShortcutOptions[option].command == CmdDeleteCurrentPage &&
         ok;

    if (const char* snapshot = getenv("SUMATRA_TEST_READING_LAYOUT_SNAPSHOT")) {
        ListBox_SetCurSel(categories, kSettingsPageReading);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_SETTINGS_CATEGORY, LBN_SELCHANGE), (LPARAM)categories);
        LayoutSettingsViewport(dialog, gSettingsScrollMax);
        Rect client = ClientRect(dialog);
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP image = CreateMemoryBitmap(client.Size());
        if (dc && image) {
            HGDIOBJ previous = SelectObject(dc, image);
            SendMessageW(dialog, WM_PRINT, (WPARAM)dc, PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
            SelectObject(dc, previous);
            ByteSlice bytes = SerializeBitmap(image);
            ok = !bytes.empty() && file::WriteFile(snapshot, bytes) && ok;
            bytes.Free();
        } else {
            ok = false;
        }
        if (image) DeleteObject(image);
        if (dc) DeleteDC(dc);
    }
    return ok;
}

#ifndef ID_APPLY_NOW
#define ID_APPLY_NOW 0x3021
#endif

static INT_PTR CALLBACK Sheet_Print_Advanced_Proc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp) {
    Print_Advanced_Data* data;

    switch (msg) {
        //[ ACCESSKEY_GROUP Advanced Print Tab
        case WM_INITDIALOG:
            data = (Print_Advanced_Data*)((PROPSHEETPAGE*)lp)->lParam;
            SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)data);
            if (UseDarkModeLib()) {
                DarkMode::setDarkWndSafe(hDlg);
            }
            UpdateWindowCaptionTheme(hDlg);
            HwndSetDlgItemText(hDlg, IDC_SECTION_PRINT_RANGE, _TRA("Print range"));
            HwndSetDlgItemText(hDlg, IDC_PRINT_RANGE_ALL, _TRA("&All selected pages"));
            HwndSetDlgItemText(hDlg, IDC_PRINT_RANGE_EVEN, _TRA("&Even pages only"));
            HwndSetDlgItemText(hDlg, IDC_PRINT_RANGE_ODD, _TRA("&Odd pages only"));
            HwndSetDlgItemText(hDlg, IDC_SECTION_PRINT_SCALE, _TRA("Page scaling"));
            HwndSetDlgItemText(hDlg, IDC_PRINT_SCALE_SHRINK, _TRA("&Shrink pages to printable area (if necessary)"));
            HwndSetDlgItemText(hDlg, IDC_PRINT_SCALE_FIT, _TRA("&Fit pages to printable area"));
            HwndSetDlgItemText(hDlg, IDC_PRINT_SCALE_NONE, _TRA("&Use original page sizes"));
            HwndSetDlgItemText(hDlg, IDC_SECTION_PRINT_COMPATIBILITY, _TRA("Compatibility"));

            CheckRadioButton(hDlg, IDC_PRINT_RANGE_ALL, IDC_PRINT_RANGE_ODD,
                             data->range == PrintRangeAdv::Even  ? IDC_PRINT_RANGE_EVEN
                             : data->range == PrintRangeAdv::Odd ? IDC_PRINT_RANGE_ODD
                                                                 : IDC_PRINT_RANGE_ALL);
            CheckRadioButton(hDlg, IDC_PRINT_SCALE_SHRINK, IDC_PRINT_SCALE_NONE,
                             data->scale == PrintScaleAdv::Fit      ? IDC_PRINT_SCALE_FIT
                             : data->scale == PrintScaleAdv::Shrink ? IDC_PRINT_SCALE_SHRINK
                                                                    : IDC_PRINT_SCALE_NONE);

            return FALSE;
            //] ACCESSKEY_GROUP Advanced Print Tab

        case WM_NOTIFY:
            if (((LPNMHDR)lp)->code == PSN_APPLY) {
                data = (Print_Advanced_Data*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
                if (IsDlgButtonChecked(hDlg, IDC_PRINT_RANGE_EVEN)) {
                    data->range = PrintRangeAdv::Even;
                } else if (IsDlgButtonChecked(hDlg, IDC_PRINT_RANGE_ODD)) {
                    data->range = PrintRangeAdv::Odd;
                } else {
                    data->range = PrintRangeAdv::All;
                }
                if (IsDlgButtonChecked(hDlg, IDC_PRINT_SCALE_FIT)) {
                    data->scale = PrintScaleAdv::Fit;
                } else if (IsDlgButtonChecked(hDlg, IDC_PRINT_SCALE_SHRINK)) {
                    data->scale = PrintScaleAdv::Shrink;
                } else {
                    data->scale = PrintScaleAdv::None;
                }
                return TRUE;
            }
            break;

        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDC_PRINT_RANGE_ALL:
                case IDC_PRINT_RANGE_EVEN:
                case IDC_PRINT_RANGE_ODD:
                case IDC_PRINT_SCALE_SHRINK:
                case IDC_PRINT_SCALE_FIT:
                case IDC_PRINT_SCALE_NONE: {
                    HWND hApplyButton = GetDlgItem(GetParent(hDlg), ID_APPLY_NOW);
                    EnableWindow(hApplyButton, TRUE);
                } break;
            }
    }
    return FALSE;
}

HPROPSHEETPAGE CreatePrintAdvancedPropSheet(Print_Advanced_Data* data, ScopedMem<DLGTEMPLATE>& dlgTemplate) {
    PROPSHEETPAGE psp{};

    psp.dwSize = sizeof(PROPSHEETPAGE);
    psp.dwFlags = PSP_USETITLE | PSP_PREMATURE;
    psp.pszTemplate = MAKEINTRESOURCE(IDD_PROPSHEET_PRINT_ADVANCED);
    psp.pfnDlgProc = Sheet_Print_Advanced_Proc;
    psp.lParam = (LPARAM)data;
    auto s = _TRA("Advanced");
    psp.pszTitle = ToWStrTemp(s);

    if (IsUIRtl()) {
        dlgTemplate.Set(GetRtLDlgTemplate(IDD_PROPSHEET_PRINT_ADVANCED));
        psp.pResource = dlgTemplate.Get();
        psp.dwFlags |= PSP_DLGINDIRECT;
    }

    return CreatePropertySheetPage(&psp);
}

struct Dialog_AddFav_Data {
    char* pageNo = nullptr;
    char* favName = nullptr;
    const char* dialogTitle = nullptr;
    const char* prompt = nullptr;
    bool showSetCurrentView = false;
    bool setCurrentView = false;
    ~Dialog_AddFav_Data() {
        str::Free(pageNo);
        str::Free(favName);
    }
};

static INT_PTR CALLBACK Dialog_AddFav_Proc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp) {
    if (WM_INITDIALOG == msg) {
        Dialog_AddFav_Data* data = (Dialog_AddFav_Data*)lp;
        SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)data);
        if (UseDarkModeLib()) {
            DarkMode::setDarkWndSafe(hDlg);
        }
        UpdateWindowCaptionTheme(hDlg);
        HwndSetText(hDlg, data->dialogTitle ? data->dialogTitle : _TRA("Add Favorite"));
        TempStr s;
        const char* prompt = data->prompt;
        if (!prompt) {
            s = str::FormatTemp(_TRA("Add page %s to favorites with (optional) name:"), data->pageNo);
            prompt = s;
        }
        HwndSetDlgItemText(hDlg, IDC_ADD_PAGE_STATIC, prompt);
        HwndSetDlgItemText(hDlg, IDOK, _TRA("OK"));
        HwndSetDlgItemText(hDlg, IDCANCEL, _TRA("Cancel"));
        AppDialogUseStandardControls(hDlg);
        AppDialogApplyChrome(hDlg);
        // The application font is taller than the resource's 8-DLU label.
        // Measure it after applying the shared font and keep the edit below it.
        HWND label = GetDlgItem(hDlg, IDC_ADD_PAGE_STATIC);
        HWND edit = GetDlgItem(hDlg, IDC_FAV_NAME_EDIT);
        HDC dc = GetDC(label);
        HFONT font = (HFONT)SendMessageW(label, WM_GETFONT, 0, 0);
        HGDIOBJ oldFont = font ? SelectObject(dc, font) : nullptr;
        TEXTMETRICW metrics{};
        GetTextMetricsW(dc, &metrics);
        if (oldFont) SelectObject(dc, oldFont);
        ReleaseDC(label, dc);
        RECT labelRect{}, editRect{};
        GetWindowRect(label, &labelRect);
        GetWindowRect(edit, &editRect);
        MapWindowPoints(nullptr, hDlg, (POINT*)&labelRect, 2);
        MapWindowPoints(nullptr, hDlg, (POINT*)&editRect, 2);
        int labelHeight = std::max((int)(labelRect.bottom - labelRect.top),
                                   (int)(metrics.tmHeight + metrics.tmExternalLeading) + DpiScale(hDlg, 2));
        MoveWindow(label, labelRect.left, labelRect.top, labelRect.right - labelRect.left, labelHeight, TRUE);
        int editTop = std::max((int)editRect.top, (int)labelRect.top + labelHeight + DpiScale(hDlg, 6));
        MoveWindow(edit, editRect.left, editTop, editRect.right - editRect.left, editRect.bottom - editRect.top, TRUE);
        // Use the same native action metrics as the annotation inspector.
        // Keep the existing dialog width and right-aligned OK/Cancel order.
        HWND ok = GetDlgItem(hDlg, IDOK);
        HWND cancel = GetDlgItem(hDlg, IDCANCEL);
        Size okSize = ButtonGetIdealSize(ok);
        Size cancelSize = ButtonGetIdealSize(cancel);
        int buttonWidth = std::max(okSize.dx, cancelSize.dx);
        int buttonHeight = std::max(okSize.dy, cancelSize.dy);
        RECT client{};
        GetClientRect(hDlg, &client);
        int pad = DpiScale(hDlg, 12), gap = DpiScale(hDlg, 8);
        int y = std::max(0, (int)client.bottom - pad - buttonHeight);
        MoveWindow(cancel, client.right - pad - buttonWidth, y, buttonWidth, buttonHeight, TRUE);
        MoveWindow(ok, client.right - pad - buttonWidth * 2 - gap, y, buttonWidth, buttonHeight, TRUE);
        HWND setCurrent = GetDlgItem(hDlg, IDC_PDF_TOC_SET_CURRENT);
        if (data->showSetCurrentView) {
            HwndSetText(setCurrent, _TRA("Set target to current view"));
            Button_SetCheck(setCurrent, data->setCurrentView ? BST_CHECKED : BST_UNCHECKED);
        } else {
            ShowWindow(setCurrent, SW_HIDE);
        }
        if (data->favName) {
            HwndSetDlgItemText(hDlg, IDC_FAV_NAME_EDIT, data->favName);
            EditSelectAll(GetDlgItem(hDlg, IDC_FAV_NAME_EDIT));
        }
        CenterDialog(hDlg);
        HwndSetFocus(GetDlgItem(hDlg, IDC_FAV_NAME_EDIT));
        return FALSE;
    }

    if (WM_COMMAND == msg) {
        Dialog_AddFav_Data* data = (Dialog_AddFav_Data*)GetWindowLongPtr(hDlg, GWLP_USERDATA);
        WORD cmd = LOWORD(wp);
        if (IDOK == cmd) {
            char* name = HwndGetTextTemp(GetDlgItem(hDlg, IDC_FAV_NAME_EDIT));
            str::TrimWSInPlace(name, str::TrimOpt::Both);
            if (!str::IsEmpty(name)) {
                str::ReplaceWithCopy(&data->favName, name);
            } else {
                str::FreePtr(&data->favName);
            }
            if (data->showSetCurrentView) {
                data->setCurrentView = Button_GetCheck(GetDlgItem(hDlg, IDC_PDF_TOC_SET_CURRENT)) == BST_CHECKED;
            }
            EndDialog(hDlg, IDOK);
            return TRUE;
        } else if (IDCANCEL == cmd) {
            EndDialog(hDlg, IDCANCEL);
            return TRUE;
        }
    }

    return FALSE;
}

// pageNo is the page we're adding to favorites
// returns true if the user wants to add a favorite.
// favName is the name the user wants the favorite to have
// (passing in a non-nullptr favName will use it as default name)
// --- Change Background Color dialog ---

static const int kMaxCustomColors = 13;

struct BgColorDlgData {
    COLORREF currentColor; // current selected color
    bool isCheckered;      // true if "checkered" is selected
    bool applyToAll;       // radio: all files like this
    COLORREF customColors[kMaxCustomColors];
    bool customColorSet[kMaxCustomColors]; // true if slot has a color
    bool customColorsChanged;
    int selectedCustomIdx;     // -1 = no custom button selected
    bool previewSelected;      // true if preview button is selected
    const char* title;         // dialog title (nullptr = default)
    bool showRadioButtons;     // show "this file" / "all files" radio buttons
    const char* allFilesLabel; // label for "all files" radio button (nullptr = default)
};

// fixed preset colors: checkered, black, white
static const COLORREF kBgPresetColors[] = {
    kColorUnset,        // checkered
    RGB(0, 0, 0),       // black
    RGB(255, 255, 255), // white
};
static const int kNumPresets = 3;

static void ParseCustomColors(BgColorDlgData* data) {
    for (int i = 0; i < kMaxCustomColors; i++) {
        data->customColorSet[i] = false;
        data->customColors[i] = 0;
    }
    data->customColorsChanged = false;
    char* s = gGlobalPrefs->customColors;
    if (!s || !*s) {
        return;
    }
    int idx = 0;
    while (*s && idx < kMaxCustomColors) {
        while (*s == ' ') {
            s++;
        }
        if (!*s) {
            break;
        }
        ParsedColor parsed;
        ParseColor(parsed, s);
        if (parsed.parsedOk) {
            data->customColors[idx] = parsed.col;
            data->customColorSet[idx] = true;
            idx++;
        }
        // skip to next space or end
        while (*s && *s != ' ') {
            s++;
        }
    }
}

static void SaveCustomColors(BgColorDlgData* data) {
    StrBuilder buf;
    for (int i = 0; i < kMaxCustomColors; i++) {
        if (!data->customColorSet[i]) {
            continue;
        }
        if (buf.Size() > 0) {
            buf.AppendChar(' ');
        }
        TempStr cs = SerializeColorTemp(data->customColors[i]);
        buf.Append(cs);
    }
    str::ReplaceWithCopy(&gGlobalPrefs->customColors, buf.LendData());
    SaveSettings();
}

static void HsvToRgb(float h, float s, float v, u8& r, u8& g, u8& b) {
    float c = v * s;
    float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
    float m = v - c;
    float rf, gf, bf;
    if (h < 60) {
        rf = c;
        gf = x;
        bf = 0;
    } else if (h < 120) {
        rf = x;
        gf = c;
        bf = 0;
    } else if (h < 180) {
        rf = 0;
        gf = c;
        bf = x;
    } else if (h < 240) {
        rf = 0;
        gf = x;
        bf = c;
    } else if (h < 300) {
        rf = x;
        gf = 0;
        bf = c;
    } else {
        rf = c;
        gf = 0;
        bf = x;
    }
    r = (u8)((rf + m) * 255.0f);
    g = (u8)((gf + m) * 255.0f);
    b = (u8)((bf + m) * 255.0f);
}

static void PaintColorArea(HDC hdc, RECT* rc) {
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    if (w <= 0 || h <= 0) {
        return;
    }
    // rows must be DWORD-aligned; each pixel is 3 bytes (BGR)
    int stride = (w * 3 + 3) & ~3;
    u8* bits = (u8*)malloc(stride * h);
    if (!bits) {
        return;
    }
    for (int y = 0; y < h; y++) {
        float val = 1.0f - (float)y / (float)h;
        u8* row = bits + y * stride;
        for (int x = 0; x < w; x++) {
            float hue = (float)x / (float)w * 360.0f;
            u8 r, g, b;
            HsvToRgb(hue, 1.0f, val, r, g, b);
            row[x * 3] = b;
            row[x * 3 + 1] = g;
            row[x * 3 + 2] = r;
        }
    }
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 24;
    bmi.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(hdc, rc->left, rc->top, w, h, 0, 0, 0, h, bits, &bmi, DIB_RGB_COLORS);
    free(bits);
}

static void SelectPreviewButton(HWND hDlg, BgColorDlgData* data) {
    int prevCustom = data->selectedCustomIdx;
    bool wasPreview = data->previewSelected;
    data->selectedCustomIdx = -1;
    data->previewSelected = true;
    if (prevCustom >= 0) {
        InvalidateRect(GetDlgItem(hDlg, IDC_BGCOL_CUSTOM_FIRST + prevCustom), nullptr, TRUE);
    }
    if (!wasPreview) {
        InvalidateRect(GetDlgItem(hDlg, IDC_BGCOL_PREVIEW), nullptr, TRUE);
    }
}

static void SelectCustomButton(HWND hDlg, BgColorDlgData* data, int idx) {
    int prevCustom = data->selectedCustomIdx;
    bool wasPreview = data->previewSelected;
    data->selectedCustomIdx = idx;
    data->previewSelected = false;
    if (prevCustom >= 0 && prevCustom != idx) {
        InvalidateRect(GetDlgItem(hDlg, IDC_BGCOL_CUSTOM_FIRST + prevCustom), nullptr, TRUE);
    }
    if (wasPreview) {
        InvalidateRect(GetDlgItem(hDlg, IDC_BGCOL_PREVIEW), nullptr, TRUE);
    }
    InvalidateRect(GetDlgItem(hDlg, IDC_BGCOL_CUSTOM_FIRST + idx), nullptr, TRUE);
}

static void InvalidatePreview(HWND hDlg, BgColorDlgData* data) {
    if (data->selectedCustomIdx >= 0) {
        InvalidateRect(GetDlgItem(hDlg, IDC_BGCOL_CUSTOM_FIRST + data->selectedCustomIdx), nullptr, TRUE);
    }
    if (data->previewSelected) {
        InvalidateRect(GetDlgItem(hDlg, IDC_BGCOL_PREVIEW), nullptr, TRUE);
    }
}

static void UpdateBgColorEditFromColor(HWND hDlg, BgColorDlgData* data) {
    if (data->isCheckered) {
        HwndSetDlgItemText(hDlg, IDC_BGCOL_EDIT, data->showRadioButtons ? "checkered" : "unset");
    } else {
        TempStr s = SerializeColorTemp(data->currentColor);
        HwndSetDlgItemText(hDlg, IDC_BGCOL_EDIT, s);
    }
    // update selected custom button color and refresh preview
    if (data->selectedCustomIdx >= 0 && !data->isCheckered) {
        data->customColors[data->selectedCustomIdx] = data->currentColor;
        data->customColorSet[data->selectedCustomIdx] = true;
        data->customColorsChanged = true;
    }
    InvalidatePreview(hDlg, data);
}

static bool TryParseBgColorEdit(HWND hDlg, BgColorDlgData* data) {
    TempStr text = HwndGetTextTemp(GetDlgItem(hDlg, IDC_BGCOL_EDIT));
    if (!text || !*text) {
        return false;
    }
    ParsedColor parsed;
    ParseColor(parsed, text);
    if (!parsed.parsedOk) {
        return false;
    }
    if (parsed.col == kColorUnset) {
        data->isCheckered = true;
    } else {
        data->isCheckered = false;
        data->currentColor = parsed.col;
    }
    return true;
}

static void PickColorFromArea(HWND hwndCA, BgColorDlgData* data, HWND hDlg) {
    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(hwndCA, &pt);
    HDC hdcCA = GetDC(hwndCA);
    COLORREF picked = GetPixel(hdcCA, pt.x, pt.y);
    ReleaseDC(hwndCA, hdcCA);
    if (picked != CLR_INVALID) {
        data->isCheckered = false;
        data->currentColor = picked;
        UpdateBgColorEditFromColor(hDlg, data);
    }
}

static WNDPROC gOrigColorAreaProc = nullptr;

static LRESULT CALLBACK ColorAreaSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    HWND hDlg = GetParent(hwnd);
    BgColorDlgData* data = (BgColorDlgData*)GetWindowLongPtrW(hDlg, GWLP_USERDATA);

    switch (msg) {
        case WM_LBUTTONDOWN:
            SetCapture(hwnd);
            PickColorFromArea(hwnd, data, hDlg);
            return 0;
        case WM_MOUSEMOVE:
            if (wp & MK_LBUTTON) {
                PickColorFromArea(hwnd, data, hDlg);
            }
            return 0;
        case WM_LBUTTONUP:
            ReleaseCapture();
            return 0;
    }
    return CallWindowProcW(gOrigColorAreaProc, hwnd, msg, wp, lp);
}

static INT_PTR CALLBACK Dialog_ChangeBgColor_Proc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp) {
    BgColorDlgData* data;
    if (msg == WM_INITDIALOG) {
        data = (BgColorDlgData*)lp;
        SetWindowLongPtrW(hDlg, GWLP_USERDATA, (LONG_PTR)data);
    } else {
        data = (BgColorDlgData*)GetWindowLongPtrW(hDlg, GWLP_USERDATA);
    }

    switch (msg) {
        case WM_INITDIALOG: {
            if (UseDarkModeLib()) {
                DarkMode::setDarkWndSafe(hDlg);
            }
            UpdateWindowCaptionTheme(hDlg);
            HwndSetText(hDlg, data->title ? data->title : _TRA("Change Background Color"));
            HwndSetDlgItemText(hDlg, IDOK, _TRA("OK"));
            HwndSetDlgItemText(hDlg, IDCANCEL, _TRA("Cancel"));
            if (data->showRadioButtons) {
                if (data->allFilesLabel) {
                    HwndSetDlgItemText(hDlg, IDC_BGCOL_ALL_FILES, data->allFilesLabel);
                }
                CheckRadioButton(hDlg, IDC_BGCOL_THIS_FILE, IDC_BGCOL_ALL_FILES,
                                 data->applyToAll ? IDC_BGCOL_ALL_FILES : IDC_BGCOL_THIS_FILE);
            } else {
                ShowWindow(GetDlgItem(hDlg, IDC_BGCOL_THIS_FILE), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_BGCOL_ALL_FILES), SW_HIDE);
            }
            ParseCustomColors(data);
            UpdateBgColorEditFromColor(hDlg, data);
            // subclass color area for mouse drag tracking
            HWND hwndCA = GetDlgItem(hDlg, IDC_BGCOL_COLORAREA);
            gOrigColorAreaProc = (WNDPROC)SetWindowLongPtrW(hwndCA, GWLP_WNDPROC, (LONG_PTR)ColorAreaSubclassProc);
            CenterDialog(hDlg);
            return TRUE;
        }

        case WM_DRAWITEM: {
            DRAWITEMSTRUCT* dis = (DRAWITEMSTRUCT*)lp;
            int ctlId = (int)dis->CtlID;
            if (ctlId == IDC_BGCOL_COLORAREA) {
                PaintColorArea(dis->hDC, &dis->rcItem);
                return TRUE;
            }
            // preview button shows the currently selected color
            if (ctlId == IDC_BGCOL_PREVIEW) {
                RECT rc = dis->rcItem;
                if (data->previewSelected) {
                    ScopedGdiObj<HBRUSH> highlight(CreateSolidBrush(ThemeWindowLinkColor()));
                    FillRect(dis->hDC, &rc, highlight);
                    InflateRect(&rc, -3, -3);
                }
                if (data->isCheckered) {
                    PaintCheckerboard(dis->hDC, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top);
                } else {
                    HBRUSH br = CreateSolidBrush(data->currentColor);
                    FillRect(dis->hDC, &rc, br);
                    DeleteObject(br);
                }
                return TRUE;
            }
            // preset color buttons
            if (ctlId >= IDC_BGCOL_PRESET_FIRST && ctlId < IDC_BGCOL_PRESET_FIRST + kNumPresets) {
                int idx = ctlId - IDC_BGCOL_PRESET_FIRST;
                COLORREF col = kBgPresetColors[idx];
                if (col == kColorUnset) {
                    PaintCheckerboard(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right - dis->rcItem.left,
                                      dis->rcItem.bottom - dis->rcItem.top);
                } else {
                    HBRUSH br = CreateSolidBrush(col);
                    FillRect(dis->hDC, &dis->rcItem, br);
                    DeleteObject(br);
                }
                // draw focus rect if focused
                if (dis->itemState & ODS_FOCUS) {
                    DrawFocusRect(dis->hDC, &dis->rcItem);
                }
                return TRUE;
            }
            // custom color buttons
            if (ctlId >= IDC_BGCOL_CUSTOM_FIRST && ctlId < IDC_BGCOL_CUSTOM_FIRST + kMaxCustomColors) {
                int idx = ctlId - IDC_BGCOL_CUSTOM_FIRST;
                RECT rc = dis->rcItem;
                bool isSelected = (idx == data->selectedCustomIdx);
                if (isSelected) {
                    // draw selection outline: fill background, then inset for 2px gap
                    ScopedGdiObj<HBRUSH> highlight(CreateSolidBrush(ThemeWindowLinkColor()));
                    FillRect(dis->hDC, &rc, highlight);
                    InflateRect(&rc, -3, -3);
                }
                if (data->customColorSet[idx]) {
                    HBRUSH br = CreateSolidBrush(data->customColors[idx]);
                    FillRect(dis->hDC, &rc, br);
                    DeleteObject(br);
                } else {
                    // empty slot: window background with accent border and diagonal X
                    ScopedGdiObj<HBRUSH> empty(CreateSolidBrush(ThemeWindowControlBackgroundColor()));
                    FillRect(dis->hDC, &rc, empty);
                    HPEN pen = CreatePen(PS_SOLID, 1, ThemeWindowTextDisabledColor());
                    HPEN oldPen = (HPEN)SelectObject(dis->hDC, pen);
                    // border
                    MoveToEx(dis->hDC, rc.left, rc.top, nullptr);
                    LineTo(dis->hDC, rc.right - 1, rc.top);
                    LineTo(dis->hDC, rc.right - 1, rc.bottom - 1);
                    LineTo(dis->hDC, rc.left, rc.bottom - 1);
                    LineTo(dis->hDC, rc.left, rc.top);
                    // diagonal lines
                    MoveToEx(dis->hDC, rc.left, rc.top, nullptr);
                    LineTo(dis->hDC, rc.right - 1, rc.bottom - 1);
                    MoveToEx(dis->hDC, rc.right - 1, rc.top, nullptr);
                    LineTo(dis->hDC, rc.left, rc.bottom - 1);
                    SelectObject(dis->hDC, oldPen);
                    DeleteObject(pen);
                }
                return TRUE;
            }
            break;
        }

        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDOK:
                    TryParseBgColorEdit(hDlg, data);
                    data->applyToAll = IsDlgButtonChecked(hDlg, IDC_BGCOL_ALL_FILES) == BST_CHECKED;
                    if (data->customColorsChanged) {
                        SaveCustomColors(data);
                    }
                    EndDialog(hDlg, IDOK);
                    return TRUE;
                case IDCANCEL:
                    if (data->customColorsChanged) {
                        SaveCustomColors(data);
                    }
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;
                case IDC_BGCOL_EDIT:
                    if (HIWORD(wp) == EN_CHANGE) {
                        if (TryParseBgColorEdit(hDlg, data)) {
                            // update selected button color
                            if (data->selectedCustomIdx >= 0 && !data->isCheckered) {
                                data->customColors[data->selectedCustomIdx] = data->currentColor;
                                data->customColorSet[data->selectedCustomIdx] = true;
                                data->customColorsChanged = true;
                            }
                            InvalidatePreview(hDlg, data);
                        }
                    }
                    break;
                case IDC_BGCOL_PREVIEW:
                    SelectPreviewButton(hDlg, data);
                    break;
                default: {
                    int id = LOWORD(wp);
                    // preset buttons: select preview button
                    if (id >= IDC_BGCOL_PRESET_FIRST && id < IDC_BGCOL_PRESET_FIRST + kNumPresets) {
                        int idx = id - IDC_BGCOL_PRESET_FIRST;
                        COLORREF col = kBgPresetColors[idx];
                        if (col == kColorUnset) {
                            data->isCheckered = true;
                        } else {
                            data->isCheckered = false;
                            data->currentColor = col;
                        }
                        SelectPreviewButton(hDlg, data);
                        UpdateBgColorEditFromColor(hDlg, data);
                    }
                    // custom color buttons: select this button
                    if (id >= IDC_BGCOL_CUSTOM_FIRST && id < IDC_BGCOL_CUSTOM_FIRST + kMaxCustomColors) {
                        int idx = id - IDC_BGCOL_CUSTOM_FIRST;
                        if (data->selectedCustomIdx == idx) {
                            // clicking selected button deselects it
                            SelectPreviewButton(hDlg, data);
                        } else {
                            SelectCustomButton(hDlg, data, idx);
                            // load the button's color as current selection
                            if (data->customColorSet[idx]) {
                                data->isCheckered = false;
                                data->currentColor = data->customColors[idx];
                                UpdateBgColorEditFromColor(hDlg, data);
                            }
                        }
                    }
                } break;
            }
            break;

        case WM_CONTEXTMENU: {
            HWND hwndClicked = (HWND)wp;
            int ctlId = GetDlgCtrlID(hwndClicked);
            if (ctlId >= IDC_BGCOL_CUSTOM_FIRST && ctlId < IDC_BGCOL_CUSTOM_FIRST + kMaxCustomColors) {
                int idx = ctlId - IDC_BGCOL_CUSTOM_FIRST;
                if (data->customColorSet[idx]) {
                    data->customColorSet[idx] = false;
                    data->customColorsChanged = true;
                    if (data->selectedCustomIdx == idx) {
                        SelectPreviewButton(hDlg, data);
                    }
                    InvalidateRect(hwndClicked, nullptr, TRUE);
                }
                return TRUE;
            }
            break;
        }
    }
    return FALSE;
}

bool Dialog_ChangeBackgroundColor(HWND hwnd, COLORREF currentColor, bool isCheckered, const char* allFilesLabel,
                                  BgColorResult& result) {
    BgColorDlgData data;
    data.currentColor = currentColor;
    data.isCheckered = isCheckered;
    data.applyToAll = false;
    data.selectedCustomIdx = -1;
    data.previewSelected = true;
    data.title = nullptr;
    data.showRadioButtons = true;
    data.allFilesLabel = allFilesLabel;

    INT_PTR res = CreateAppDialogBox(IDD_DIALOG_CHANGE_BG_COLOR, hwnd, Dialog_ChangeBgColor_Proc, (LPARAM)&data);
    if (res != IDOK) {
        return false;
    }

    result.color = data.currentColor;
    result.isCheckered = data.isCheckered;
    result.applyToAllFiles = data.applyToAll;
    return true;
}

bool Dialog_SetTabColor(HWND hwnd, COLORREF currentColor, bool isUnset, COLORREF& resultColor, bool& resultIsUnset) {
    BgColorDlgData data;
    data.currentColor = currentColor;
    data.isCheckered = isUnset;
    data.applyToAll = false;
    data.selectedCustomIdx = -1;
    data.previewSelected = true;
    data.title = _TRA("Set Tab Color");
    data.showRadioButtons = false;

    INT_PTR res = CreateAppDialogBox(IDD_DIALOG_CHANGE_BG_COLOR, hwnd, Dialog_ChangeBgColor_Proc, (LPARAM)&data);
    if (res != IDOK) {
        return false;
    }

    resultColor = data.currentColor;
    resultIsUnset = data.isCheckered;
    return true;
}

bool Dialog_AddFavorite(HWND hwnd, const char* pageNo, AutoFreeStr& favName) {
    Dialog_AddFav_Data data;
    data.pageNo = str::Dup(pageNo);
    data.favName = str::Dup(favName);

    INT_PTR res = CreateAppDialogBox(IDD_DIALOG_FAV_ADD, hwnd, Dialog_AddFav_Proc, (LPARAM)&data);
    if (IDCANCEL == res) {
        return false;
    }

    favName.SetCopy(data.favName);
    return true;
}

bool Dialog_PdfTocTitle(HWND hwnd, const char* dialogTitle, const char* prompt, AutoFreeStr& title,
                        bool* setTargetToCurrentView) {
    Dialog_AddFav_Data data;
    data.favName = str::Dup(title);
    data.dialogTitle = dialogTitle;
    data.prompt = prompt;
    data.showSetCurrentView = setTargetToCurrentView != nullptr;
    data.setCurrentView = setTargetToCurrentView && *setTargetToCurrentView;
    INT_PTR res = CreateAppDialogBox(IDD_DIALOG_FAV_ADD, hwnd, Dialog_AddFav_Proc, (LPARAM)&data);
    if (res != IDOK || str::IsEmpty(data.favName)) {
        return false;
    }
    title.SetCopy(data.favName);
    if (setTargetToCurrentView) {
        *setTargetToCurrentView = data.setCurrentView;
    }
    return true;
}
