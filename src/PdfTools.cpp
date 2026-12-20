/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/Dpi.h"
#include "utils/FileUtil.h"
#include "utils/WinUtil.h"
#include "utils/Log.h"
#include "utils/ThreadUtil.h"
#include "utils/UITask.h"
#include <uxtheme.h>
#include <vsstyle.h>

#include "wingui/UIModels.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"

#include "Settings.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "DisplayMode.h"
#include "GlobalPrefs.h"
#include "SumatraPDF.h"
#include "MainWindow.h"
#include "WindowTab.h"
#include "Translations.h"
#include "ExternalViewers.h"
#include "Flags.h"
#include "DisplayModel.h"
#include "Theme.h"
#include "FloatingPopupStyle.h"
#include "AppDialogTheme.h"
#include "OverlayScrollbar.h"
#include "AppSettings.h"
#include "CaptionGlyphs.h"
#include "PdfPageAdjustment.h"
#include "PdfAdjustmentGeometry.h"
#include "PdfAdjustmentTrackbar.h"
#include "PdfDarkMode.h"
#include "RenderCache.h"
#include "SidebarThumbs.h"
#include "SvgIcons.h"
#include "Toolbar.h"
#include "EditAnnotations.h"

#include "DarkModeSubclass.h"
#include "Notifications.h"

#include <mupdf/pdf.h>
#include <mupdf/pdf/clean.h>

extern "C" int pdfbake_main(int argc, char** argv);
extern "C" int pdfclean_main(int argc, char** argv);
extern "C" int muconvert_main(int argc, char** argv);
extern "C" void fz_set_optind(int val);

// offset to align static label text with text inside an edit control
// accounts for WS_EX_CLIENTEDGE border (2px) + edit internal left margin (~2px)
constexpr int kEditTextXOffset = 4;

// DPI-scaled dialog layout metrics
struct DlgMetrics {
    int padding;
    int rowH;    // row height for edit controls and labels
    int rowGap;  // vertical gap between rows
    int btnW;    // button width
    int btnH;    // button height
    int btnGap;  // gap between buttons
    int browseW; // width of "..." browse button
    int editXOff;
};

static DlgMetrics GetDlgMetrics(HWND hwnd, HFONT hFont) {
    DlgMetrics m;
    m.padding = DpiScale(hwnd, 10);
    m.rowGap = DpiScale(hwnd, 6);
    m.editXOff = DpiScale(hwnd, kEditTextXOffset);

    // measure row height from the font
    Size textSize = HwndMeasureText(hwnd, "Xg", hFont);
    m.rowH = textSize.dy + DpiScale(hwnd, 8); // text height + border/padding

    // measure button size from a representative label
    m.btnW = DpiScale(hwnd, 75);
    m.btnH = m.rowH;
    m.btnGap = DpiScale(hwnd, 4);
    m.browseW = DpiScale(hwnd, 30);
    return m;
}

static int CalcDlgWidth(HWND hwndParent, HFONT font, const char* path, int minW, int padding) {
    HDC hdc = GetDC(nullptr);
    HFONT oldFont = (HFONT)SelectObject(hdc, font);
    TempWStr pathW = ToWStrTemp(path);
    SIZE sz{};
    GetTextExtentPoint32W(hdc, pathW, str::Leni(pathW), &sz);
    SelectObject(hdc, oldFont);
    ReleaseDC(nullptr, hdc);
    int dlgW = sz.cx + 2 * padding + DpiScale(hwndParent, 32);
    dlgW = std::max(dlgW, minW);
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    dlgW = std::min(dlgW, screenW * 80 / 100);
    return dlgW;
}

// calculate dialog height from number of rows
// extra 32 accounts for non-client area (title bar etc.)
static int CalcDlgHeight(HWND hwnd, const DlgMetrics& m, int nRows) {
    return 2 * m.padding + nRows * m.rowH + (nRows - 1) * m.rowGap + DpiScale(hwnd, 32);
}

static HFONT CreatePdfToolFont(int dpi) {
    AppDialogFonts fonts;
    fonts.CreateForDpi(dpi);
    HFONT body = fonts.body;
    fonts.body = nullptr;
    return body;
}

// `ready` stays false until children exist, so a WM_DPICHANGED delivered
// during CreateWindow does not scale an empty window.
static void PdfToolHandleDpi(HWND hwnd, int* dpiSlot, HFONT* fontSlot, bool* fontOwned, bool ready, WPARAM wp,
                             LPARAM lp) {
    if (!ready || !dpiSlot || !fontSlot) {
        return;
    }
    int dpi = RoundUp((int)LOWORD(wp), 4);
    if (dpi < 72) {
        dpi = 96;
    }
    int old = *dpiSlot;
    if (dpi != old && old >= 72) {
        HFONT next = CreatePdfToolFont(dpi);
        if (next) {
            HFONT prev = *fontSlot;
            *fontSlot = next;
            AppDialogApplyFontToChildren(hwnd, next);
            if (fontOwned && *fontOwned && prev) {
                DeleteObject(prev);
            }
            if (fontOwned) {
                *fontOwned = true;
            }
        }
        DpiResizeChildren(hwnd, old, dpi);
        *dpiSlot = dpi;
    }
    RECT* prc = (RECT*)lp;
    if (prc) {
        SetWindowPos(hwnd, nullptr, prc->left, prc->top, prc->right - prc->left, prc->bottom - prc->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

struct PdfBakeDialog {
    HWND hwnd = nullptr;
    HWND hwndPathLabel = nullptr;
    HWND hwndDestEdit = nullptr;
    HWND hwndBrowseBtn = nullptr;
    HWND hwndBakeBtn = nullptr;
    HWND hwndCancelBtn = nullptr;
    HFONT hFont = nullptr;
    int dpi = 96;
    bool fontOwned = false;
    bool dpiReady = false;
    char* srcPath = nullptr;
    MainWindow* win = nullptr;
};

static void PdfBakeOnBrowse(PdfBakeDialog* dlg) {
    WCHAR dstFileName[MAX_PATH + 1]{};
    GetWindowTextW(dlg->hwndDestEdit, dstFileName, MAX_PATH);

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = dlg->hwnd;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = L"PDF Files\0*.pdf\0All Files\0*.*\0";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrDefExt = L"pdf";

    if (AppGetSaveFileNameW(&ofn)) {
        SetWindowTextW(dlg->hwndDestEdit, dstFileName);
    }
}

static void PdfBakeDoIt(PdfBakeDialog* dlg) {
    TempStr destPath = HwndGetTextTemp(dlg->hwndDestEdit);
    if (str::IsEmpty(destPath)) {
        return;
    }

    logf("PdfBakeDoIt: baking '%s' to '%s'\n", dlg->srcPath, destPath);

    // build argv for pdfbake_main: "bake" input output
    char* argv[] = {(char*)"bake", dlg->srcPath, destPath};
    int argc = 3;

    fz_set_optind(0);
    int res = pdfbake_main(argc, argv);
    if (res == 0) {
        logf("PdfBakeDoIt: baked successfully\n");
        MainWindow* win = dlg->win;
        TempStr path = str::DupTemp(destPath);
        DestroyWindow(dlg->hwnd);
        // open the baked file
        LoadArgs args(path, win);
        StartLoadDocument(&args);
    } else {
        logf("PdfBakeDoIt: pdfbake_main failed with %d\n", res);
        MessageBoxWarning(dlg->hwnd, _TRA("Failed to bake PDF file."), _TRA("Bake PDF"));
    }
}

static LRESULT CALLBACK PdfBakeDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PdfBakeDialog* dlg = nullptr;
    if (msg == WM_CREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        dlg = (PdfBakeDialog*)cs->lpCreateParams;
        dlg->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)dlg);
        return 0;
    }
    dlg = (PdfBakeDialog*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!dlg) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_COMMAND: {
            int code = HIWORD(wp);
            HWND ctl = (HWND)lp;
            if (ctl == dlg->hwndBrowseBtn && code == BN_CLICKED) {
                PdfBakeOnBrowse(dlg);
                return 0;
            }
            if (ctl == dlg->hwndBakeBtn && code == BN_CLICKED) {
                PdfBakeDoIt(dlg);
                return 0;
            }
            if (ctl == dlg->hwndCancelBtn && code == BN_CLICKED) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_DPICHANGED:
            PdfToolHandleDpi(hwnd, &dlg->dpi, &dlg->hFont, &dlg->fontOwned, dlg->dpiReady, wp, lp);
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            if (dlg->fontOwned && dlg->hFont) {
                DeleteObject(dlg->hFont);
                dlg->hFont = nullptr;
            }
            return DefWindowProc(hwnd, msg, wp, lp);
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static constexpr const WCHAR* kPdfBakeWinClassName = L"SUMATRA_PDF_BAKE";
static bool gPdfBakeWinClassRegistered = false;

void ShowPdfBakeDialog(MainWindow* win) {
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->filePath) {
        return;
    }
    if (!CouldBePDFDoc(tab)) {
        return;
    }
    logf("ShowPdfBakeDialog: opening for '%s'\n", tab->filePath);

    if (!gPdfBakeWinClassRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = PdfBakeDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kPdfBakeWinClassName;
        RegisterClassExW(&wc);
        gPdfBakeWinClassRegistered = true;
    }

    PdfBakeDialog* dlg = new PdfBakeDialog();
    dlg->srcPath = str::Dup(tab->filePath);
    dlg->win = win;
    dlg->dpi = DpiGet(win->hwndFrame);
    if (dlg->dpi < 72) {
        dlg->dpi = 96;
    }
    dlg->hFont = CreatePdfToolFont(dlg->dpi);
    dlg->fontOwned = dlg->hFont != nullptr;
    if (!dlg->hFont) {
        dlg->hFont = GetDefaultGuiFont();
    }

    DlgMetrics m = GetDlgMetrics(win->hwndFrame, dlg->hFont);
    int minW = DpiScale(win->hwndFrame, 500);
    int dlgW = CalcDlgWidth(win->hwndFrame, dlg->hFont, tab->filePath, minW, m.padding);
    int dlgH = CalcDlgHeight(win->hwndFrame, m, 3);

    HINSTANCE h = GetModuleHandleW(nullptr);
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kPdfBakeWinClassName, _TRW("Bake PDF"),
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                dlgW, dlgH, win->hwndFrame, nullptr, h, dlg);
    if (!hwnd) {
        str::Free(dlg->srcPath);
        delete dlg;
        return;
    }

    int x = m.padding;
    int y = m.padding;
    int w = dlgW - 2 * m.padding - DpiScale(hwnd, 16);

    // row 1: source path label (offset to align with text inside edit control)
    dlg->hwndPathLabel =
        CreateWindowExW(0, L"STATIC", ToWStrTemp(tab->filePath), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_PATHELLIPSIS,
                        x + m.editXOff, y, w - m.editXOff, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPathLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 2: dest edit + browse button
    TempStr destPath = MakeUniqueFilePathTemp(tab->filePath);
    dlg->hwndDestEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, ToWStrTemp(destPath), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, x, y,
                        w - m.browseW - m.btnGap, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDestEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndBrowseBtn = CreateWindowExW(0, L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, x + w - m.browseW,
                                         y, m.browseW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndBrowseBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 3: Bake + Cancel buttons (right-aligned)
    int bx = x + w - m.btnW;
    dlg->hwndCancelBtn = CreateWindowExW(0, L"BUTTON", _TRW("Cancel"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, bx, y,
                                         m.btnW, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndCancelBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    bx -= m.btnW + m.btnGap;
    dlg->hwndBakeBtn = CreateWindowExW(0, L"BUTTON", _TRW("Bake PDF"), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, bx, y,
                                       m.btnW, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndBakeBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    CenterDialog(hwnd, win->hwndFrame);
    if (UseDarkModeLib()) {
        DarkMode::setDarkWndSafe(hwnd);
        DarkMode::setWindowEraseBgSubclass(hwnd);
    }
    AppDialogUseStandardControls(hwnd);
    AppDialogApplyChrome(hwnd);
    dlg->dpiReady = true;
    ShowWindow(hwnd, SW_SHOW);
}

// --- Extract PDF Text dialog ---

struct PdfExtractTextDialog {
    HWND hwnd = nullptr;
    HWND hwndPathLabel = nullptr;
    HWND hwndDestEdit = nullptr;
    HWND hwndBrowseBtn = nullptr;
    HWND hwndPagesLabel = nullptr;
    HWND hwndPagesEdit = nullptr;
    HWND hwndExtractBtn = nullptr;
    HWND hwndCancelBtn = nullptr;
    HFONT hFont = nullptr;
    int dpi = 96;
    bool fontOwned = false;
    bool dpiReady = false;
    char* srcPath = nullptr;
    MainWindow* win = nullptr;
};

static void PdfExtractTextOnBrowse(PdfExtractTextDialog* dlg) {
    WCHAR dstFileName[MAX_PATH + 1]{};
    GetWindowTextW(dlg->hwndDestEdit, dstFileName, MAX_PATH);

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = dlg->hwnd;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = L"Text Files\0*.txt\0All Files\0*.*\0";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrDefExt = L"txt";

    if (AppGetSaveFileNameW(&ofn)) {
        SetWindowTextW(dlg->hwndDestEdit, dstFileName);
    }
}

static bool ExtractTextViaEngine(PdfExtractTextDialog* dlg, const char* destPath, const char* pages) {
    MainWindow* win = dlg->win;
    if (!win || !win->ctrl) {
        return false;
    }
    DisplayModel* dm = win->ctrl->AsFixed();
    if (!dm) {
        return false;
    }
    EngineBase* engine = dm->GetEngine();
    if (!engine) {
        return false;
    }
    int pageCount = engine->PageCount();
    Vec<PageRange> ranges;
    if (!ParsePageRanges(pages, ranges)) {
        return false;
    }
    StrBuilder text;
    for (auto& range : ranges) {
        int start = std::max(range.start, 1);
        int end = std::min(range.end, pageCount);
        for (int pageNo = start; pageNo <= end; pageNo++) {
            PageTextUtf8 pt = engine->ExtractPageTextUtf8(pageNo);
            if (pt.text) {
                text.Append(pt.text);
                text.AppendChar('\n');
            }
            FreePageTextUtf8(&pt);
        }
    }
    return file::WriteFile(destPath, text.AsByteSlice());
}

static void PdfExtractTextDoIt(PdfExtractTextDialog* dlg) {
    TempStr destPath = HwndGetTextTemp(dlg->hwndDestEdit);
    if (str::IsEmpty(destPath)) {
        return;
    }

    char pages[256]{};
    GetWindowTextA(dlg->hwndPagesEdit, pages, dimof(pages) - 1);
    if (str::IsEmpty(pages)) {
        return;
    }

    logf("PdfExtractTextDoIt: extracting text from '%s' to '%s', pages: %s\n", dlg->srcPath, destPath, pages);

    bool ok = false;
    WindowTab* tab = dlg->win ? dlg->win->CurrentTab() : nullptr;
    bool isPdf = tab && CouldBePDFDoc(tab);
    if (isPdf) {
        // use muconvert for PDF
        char* argv[] = {(char*)"convert", (char*)"-o", destPath, dlg->srcPath, pages};
        int argc = 5;
        fz_set_optind(0);
        ok = muconvert_main(argc, argv) == 0;
    } else {
        // use engine text extraction for other formats (DjVu, etc.)
        ok = ExtractTextViaEngine(dlg, destPath, pages);
    }

    if (ok) {
        logf("PdfExtractTextDoIt: extracted successfully\n");
        DestroyWindow(dlg->hwnd);
        OpenPathInDefaultFileManager(destPath);
    } else {
        logf("PdfExtractTextDoIt: failed to extract text, isPdf: %d\n", (int)isPdf);
        MessageBoxWarning(dlg->hwnd, _TRA("Failed to extract text."), _TRA("Extract Text"));
    }
}

static LRESULT CALLBACK PdfExtractTextDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PdfExtractTextDialog* dlg = nullptr;
    if (msg == WM_CREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        dlg = (PdfExtractTextDialog*)cs->lpCreateParams;
        dlg->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)dlg);
        return 0;
    }
    dlg = (PdfExtractTextDialog*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!dlg) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_COMMAND: {
            int code = HIWORD(wp);
            HWND ctl = (HWND)lp;
            if (ctl == dlg->hwndBrowseBtn && code == BN_CLICKED) {
                PdfExtractTextOnBrowse(dlg);
                return 0;
            }
            if (ctl == dlg->hwndExtractBtn && code == BN_CLICKED) {
                PdfExtractTextDoIt(dlg);
                return 0;
            }
            if (ctl == dlg->hwndCancelBtn && code == BN_CLICKED) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_DPICHANGED:
            PdfToolHandleDpi(hwnd, &dlg->dpi, &dlg->hFont, &dlg->fontOwned, dlg->dpiReady, wp, lp);
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            if (dlg->fontOwned && dlg->hFont) {
                DeleteObject(dlg->hFont);
                dlg->hFont = nullptr;
            }
            return DefWindowProc(hwnd, msg, wp, lp);
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static constexpr const WCHAR* kPdfExtractTextWinClassName = L"SUMATRA_PDF_EXTRACT_TEXT";
static bool gPdfExtractTextWinClassRegistered = false;

void ShowPdfExtractTextDialog(MainWindow* win) {
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->filePath) {
        return;
    }
    logf("ShowPdfExtractTextDialog: opening for '%s'\n", tab->filePath);

    if (!gPdfExtractTextWinClassRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = PdfExtractTextDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kPdfExtractTextWinClassName;
        RegisterClassExW(&wc);
        gPdfExtractTextWinClassRegistered = true;
    }

    PdfExtractTextDialog* dlg = new PdfExtractTextDialog();
    dlg->srcPath = str::Dup(tab->filePath);
    dlg->win = win;
    dlg->dpi = DpiGet(win->hwndFrame);
    if (dlg->dpi < 72) {
        dlg->dpi = 96;
    }
    dlg->hFont = CreatePdfToolFont(dlg->dpi);
    dlg->fontOwned = dlg->hFont != nullptr;
    if (!dlg->hFont) {
        dlg->hFont = GetDefaultGuiFont();
    }

    DlgMetrics m = GetDlgMetrics(win->hwndFrame, dlg->hFont);
    int minW = DpiScale(win->hwndFrame, 500);
    int dlgW = CalcDlgWidth(win->hwndFrame, dlg->hFont, tab->filePath, minW, m.padding);
    int dlgH = CalcDlgHeight(win->hwndFrame, m, 4);

    HINSTANCE h = GetModuleHandleW(nullptr);
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kPdfExtractTextWinClassName, _TRW("Extract Text"),
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                dlgW, dlgH, win->hwndFrame, nullptr, h, dlg);
    if (!hwnd) {
        str::Free(dlg->srcPath);
        delete dlg;
        return;
    }

    int x = m.padding;
    int y = m.padding;
    int w = dlgW - 2 * m.padding - DpiScale(hwnd, 16);

    // row 1: source path label (offset to align with text inside edit control)
    dlg->hwndPathLabel =
        CreateWindowExW(0, L"STATIC", ToWStrTemp(tab->filePath), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_PATHELLIPSIS,
                        x + m.editXOff, y, w - m.editXOff, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPathLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 2: dest edit + browse button
    TempStr noExt = path::GetPathNoExtTemp(tab->filePath);
    TempStr txtPath = str::JoinTemp(noExt, ".txt");
    TempStr destPath = MakeUniqueFilePathTemp(txtPath);
    dlg->hwndDestEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, ToWStrTemp(destPath), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, x, y,
                        w - m.browseW - m.btnGap, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDestEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndBrowseBtn = CreateWindowExW(0, L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, x + w - m.browseW,
                                         y, m.browseW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndBrowseBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 3: "Pages:" label + pages edit
    WCHAR* pagesLabelText = _TRW("Pages:");
    Size labelSize = HwndMeasureText(hwnd, ToUtf8Temp(pagesLabelText), dlg->hFont);
    int labelW = labelSize.dx + DpiScale(hwnd, 4);
    dlg->hwndPagesLabel = CreateWindowExW(0, L"STATIC", pagesLabelText, WS_CHILD | WS_VISIBLE | SS_LEFT, x + m.editXOff,
                                          y + m.editXOff, labelW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPagesLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    int pageCount = win->ctrl ? win->ctrl->PageCount() : 1;
    TempStr pagesStr = str::FormatTemp("1-%d", pageCount);
    int editX = x + m.editXOff + labelW + DpiScale(hwnd, 4);
    dlg->hwndPagesEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, ToWStrTemp(pagesStr), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, editX,
                        y, x + w - editX, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPagesEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 4: Extract Text + Cancel buttons (right-aligned)
    int bx = x + w - m.btnW;
    dlg->hwndCancelBtn = CreateWindowExW(0, L"BUTTON", _TRW("Cancel"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, bx, y,
                                         m.btnW, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndCancelBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    bx -= m.btnW + m.btnGap;
    dlg->hwndExtractBtn = CreateWindowExW(0, L"BUTTON", _TRW("Extract Text"), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                          bx, y, m.btnW, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndExtractBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    CenterDialog(hwnd, win->hwndFrame);
    if (UseDarkModeLib()) {
        DarkMode::setDarkWndSafe(hwnd);
        DarkMode::setWindowEraseBgSubclass(hwnd);
    }
    AppDialogUseStandardControls(hwnd);
    AppDialogApplyChrome(hwnd);
    dlg->dpiReady = true;
    ShowWindow(hwnd, SW_SHOW);
}

// --- Compress PDF dialog ---

enum PdfCompressMode {
    PdfCompressFitSize = 0,
    PdfCompressStandard = 1,
    PdfCompressSmaller = 2,
    PdfCompressStructure = 3,
};

struct PdfCompressDialog {
    HWND hwnd = nullptr;
    HWND hwndPathLabel = nullptr;
    HWND hwndSizeLabel = nullptr;
    HWND hwndDestEdit = nullptr;
    HWND hwndBrowseBtn = nullptr;
    HWND hwndModeLabel = nullptr;
    HWND hwndModeCombo = nullptr;
    HWND hwndTargetLabel = nullptr;
    HWND hwndTargetEdit = nullptr;
    HWND hwndProgress = nullptr;
    HWND hwndStatus = nullptr;
    HWND hwndCompressBtn = nullptr;
    HWND hwndCancelBtn = nullptr;
    HFONT hFont = nullptr;
    HBRUSH brBg = nullptr;
    HBRUSH brCtrl = nullptr;
    int dpi = 96;
    bool fontOwned = false;
    bool dpiReady = false;
    bool running = false;
    char* srcPath = nullptr;
    MainWindow* win = nullptr;
};

static void PdfCompressPlace(HWND hwnd, int x, int y, int dx, int dy) {
    if (hwnd) {
        SetWindowPos(hwnd, nullptr, x, y, dx, dy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static void PdfCompressLayout(PdfCompressDialog* dlg) {
    if (!dlg || !dlg->hwnd || !dlg->hFont) {
        return;
    }
    HWND hwnd = dlg->hwnd;
    RECT client{};
    GetClientRect(hwnd, &client);
    DlgMetrics m = GetDlgMetrics(hwnd, dlg->hFont);
    int pad = m.padding;
    int rowH = m.rowH;
    int gap = m.rowGap;
    int x = pad;
    int w = (int)client.right - pad * 2;
    if (w < DpiScale(hwnd, 240)) {
        w = DpiScale(hwnd, 240);
    }
    int y = pad;

    PdfCompressPlace(dlg->hwndPathLabel, x, y, w, rowH);
    y += rowH + gap;
    PdfCompressPlace(dlg->hwndSizeLabel, x, y, w, rowH);
    y += rowH + gap;

    int browseW = std::max(m.browseW, DpiScale(hwnd, 40));
    int destW = w - browseW - m.btnGap;
    if (destW < DpiScale(hwnd, 80)) {
        destW = DpiScale(hwnd, 80);
    }
    PdfCompressPlace(dlg->hwndDestEdit, x, y, destW, rowH);
    PdfCompressPlace(dlg->hwndBrowseBtn, x + destW + m.btnGap, y, browseW, rowH);
    y += rowH + gap;

    Size modeSz = HwndMeasureText(hwnd, _TRA("Compression:"), dlg->hFont);
    Size targetSz = HwndMeasureText(hwnd, _TRA("Target size (MB):"), dlg->hFont);
    int labelW = std::max(modeSz.dx, targetSz.dx) + DpiScale(hwnd, 4);
    int fieldGap = DpiScale(hwnd, 10);
    int fieldX = x + labelW + fieldGap;
    int fieldW = x + w - fieldX;
    if (fieldW < DpiScale(hwnd, 120)) {
        fieldW = DpiScale(hwnd, 120);
    }
    PdfCompressPlace(dlg->hwndModeLabel, x, y, labelW, rowH);
    PdfCompressPlace(dlg->hwndModeCombo, fieldX, y, fieldW, rowH);
    y += rowH + gap;

    PdfCompressPlace(dlg->hwndTargetLabel, x, y, labelW, rowH);
    PdfCompressPlace(dlg->hwndTargetEdit, fieldX, y, DpiScale(hwnd, 88), rowH);
    y += rowH + gap;

    int progressH = std::max(DpiScale(hwnd, 16), rowH / 2);
    PdfCompressPlace(dlg->hwndProgress, x, y + (rowH - progressH) / 2, w, progressH);
    y += rowH + gap;

    Size compressSz = HwndMeasureText(hwnd, _TRA("Compress PDF"), dlg->hFont);
    Size cancelSz = HwndMeasureText(hwnd, _TRA("Cancel"), dlg->hFont);
    int compressW = std::max(m.btnW, compressSz.dx + DpiScale(hwnd, 28));
    int cancelW = std::max(m.btnW, cancelSz.dx + DpiScale(hwnd, 28));
    int btnH = std::max(m.btnH, rowH);
    int statusW = x + w - cancelW - compressW - m.btnGap * 2 - x;
    if (statusW < DpiScale(hwnd, 80)) {
        statusW = DpiScale(hwnd, 80);
    }
    PdfCompressPlace(dlg->hwndStatus, x, y, statusW, btnH);
    PdfCompressPlace(dlg->hwndCancelBtn, x + w - cancelW, y, cancelW, btnH);
    PdfCompressPlace(dlg->hwndCompressBtn, x + w - cancelW - m.btnGap - compressW, y, compressW, btnH);
}

static SIZE PdfCompressWindowSize(HWND hwnd, int clientW, int clientH) {
    RECT rc{0, 0, clientW, clientH};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    DWORD exStyle = WS_EX_DLGMODALFRAME;
    UINT dpi = hwnd ? (UINT)DpiGet(hwnd) : 96;
    using SigAdjust = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
    static SigAdjust pfnAdjust = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32) {
            pfnAdjust = (SigAdjust)GetProcAddress(user32, "AdjustWindowRectExForDpi");
        }
    }
    BOOL ok = FALSE;
    if (pfnAdjust && dpi > 0) {
        ok = pfnAdjust(&rc, style, FALSE, exStyle, dpi);
    }
    if (!ok) {
        AdjustWindowRectEx(&rc, style, FALSE, exStyle);
    }
    return {rc.right - rc.left, rc.bottom - rc.top};
}

struct PdfCompressJob {
    HWND hwnd = nullptr;
    MainWindow* win = nullptr;
    char* srcPath = nullptr;
    char* destPath = nullptr;
    int mode = PdfCompressFitSize;
    int targetMb = 100;
    bool ok = false;
    bool metTarget = false;
    i64 srcSize = -1;
    i64 destSize = -1;
    int step = 0;
    int steps = 1;
    int lastPercent = -1;
};

struct PdfCompressProgressNote {
    HWND hwnd = nullptr;
    int percent = 0;
};

struct PdfCompressNote {
    HWND hwnd = nullptr;
    char* text = nullptr;
};

static TempStr PdfCompressFormatSizeTemp(i64 bytes) {
    if (bytes < 0) {
        return str::DupTemp("?");
    }
    double mb = (double)bytes / (1024.0 * 1024.0);
    if (mb >= 10.0) {
        return str::FormatTemp("%.1f MB", mb);
    }
    return str::FormatTemp("%.2f MB", mb);
}

static void PdfCompressSyncMode(PdfCompressDialog* dlg);

static void PdfCompressApplyNote(PdfCompressNote* note) {
    if (note && IsWindow(note->hwnd)) {
        auto* dlg = (PdfCompressDialog*)GetWindowLongPtrW(note->hwnd, GWLP_USERDATA);
        if (dlg && dlg->hwndStatus && note->text) {
            SetWindowTextW(dlg->hwndStatus, ToWStrTemp(note->text));
        }
    }
    if (note) {
        str::Free(note->text);
        delete note;
    }
}

static void PdfCompressPostStatus(HWND hwnd, const char* text) {
    auto* note = new PdfCompressNote();
    note->hwnd = hwnd;
    note->text = str::Dup(text);
    uitask::Post(MkFunc0<PdfCompressNote>(PdfCompressApplyNote, note), "PdfCompressStatus");
}

static void PdfCompressApplyProgress(PdfCompressProgressNote* note) {
    if (note && IsWindow(note->hwnd)) {
        auto* dlg = (PdfCompressDialog*)GetWindowLongPtrW(note->hwnd, GWLP_USERDATA);
        if (dlg && dlg->hwndProgress) {
            SendMessageW(dlg->hwndProgress, PBM_SETPOS, (WPARAM)note->percent, 0);
        }
    }
    delete note;
}

static void PdfCompressPostProgress(PdfCompressJob* job, int done, int total) {
    if (!job || !job->hwnd || total <= 0) {
        return;
    }
    int steps = job->steps > 0 ? job->steps : 1;
    int step = job->step;
    if (step < 0) {
        step = 0;
    }
    if (step >= steps) {
        step = steps - 1;
    }
    int within = (int)((i64)limitValue(done, 0, total) * 100 / total);
    int percent = (step * 100 + within) / steps;
    if (percent > 99) {
        percent = 99;
    }
    if (percent == job->lastPercent) {
        return;
    }
    job->lastPercent = percent;
    auto* note = new PdfCompressProgressNote();
    note->hwnd = job->hwnd;
    note->percent = percent;
    uitask::Post(MkFunc0<PdfCompressProgressNote>(PdfCompressApplyProgress, note), "PdfCompressProgress");
}

static void PdfCompressCleanProgress(fz_context*, void* opaque, int done, int total) {
    PdfCompressPostProgress((PdfCompressJob*)opaque, done, total);
}

static void PdfCompressFillWriteOpts(pdf_clean_options* opts, bool rewriteImages, int bitonalDpi, int photoDpi,
                                     const char* jpegQuality) {
    *opts = {};
    opts->write = pdf_default_write_options;
    opts->write.do_garbage = 4;
    opts->write.do_compress = 1;
    opts->write.do_compress_fonts = 1;
    opts->write.do_compress_images = 1;
    opts->write.compression_effort = 100;
    opts->write.do_use_objstms = 1;
    opts->write.dont_regenerate_id = 1;
    opts->structure = PDF_CLEAN_STRUCTURE_KEEP;
    if (!rewriteImages) {
        return;
    }
    opts->image.recompress_when = FZ_RECOMPRESS_WHEN_SMALLER;
    /* Average keeps fax pixels black or white. Ask for just under half of
     * 300 dpi so a 300 dpi scan actually drops to about 150 dpi. */
    opts->image.bitonal_image_subsample_method = FZ_SUBSAMPLE_AVERAGE;
    opts->image.bitonal_image_subsample_threshold = bitonalDpi;
    opts->image.bitonal_image_subsample_to = bitonalDpi;
    opts->image.bitonal_image_recompress_method = FZ_RECOMPRESS_FAX;

    opts->image.gray_lossy_image_subsample_method = FZ_SUBSAMPLE_BICUBIC;
    opts->image.gray_lossless_image_subsample_method = FZ_SUBSAMPLE_BICUBIC;
    opts->image.gray_lossy_image_subsample_threshold = photoDpi;
    opts->image.gray_lossless_image_subsample_threshold = photoDpi;
    opts->image.gray_lossy_image_subsample_to = photoDpi;
    opts->image.gray_lossless_image_subsample_to = photoDpi;
    opts->image.gray_lossy_image_recompress_method = FZ_RECOMPRESS_JPEG;
    opts->image.gray_lossless_image_recompress_method = FZ_RECOMPRESS_JPEG;
    opts->image.gray_lossy_image_recompress_quality = (char*)jpegQuality;
    opts->image.gray_lossless_image_recompress_quality = (char*)jpegQuality;

    opts->image.color_lossy_image_subsample_method = FZ_SUBSAMPLE_BICUBIC;
    opts->image.color_lossless_image_subsample_method = FZ_SUBSAMPLE_BICUBIC;
    opts->image.color_lossy_image_subsample_threshold = photoDpi;
    opts->image.color_lossless_image_subsample_threshold = photoDpi;
    opts->image.color_lossy_image_subsample_to = photoDpi;
    opts->image.color_lossless_image_subsample_to = photoDpi;
    opts->image.color_lossy_image_recompress_method = FZ_RECOMPRESS_JPEG;
    opts->image.color_lossless_image_recompress_method = FZ_RECOMPRESS_JPEG;
    opts->image.color_lossy_image_recompress_quality = (char*)jpegQuality;
    opts->image.color_lossless_image_recompress_quality = (char*)jpegQuality;
}

static bool PdfCompressWriteFile(const char* src, const char* dst, bool rewriteImages, int bitonalDpi, int photoDpi,
                                 int jpegQuality, PdfCompressJob* job) {
    fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
    if (!ctx) {
        return false;
    }
    bool ok = false;
    char* in = str::Dup(src);
    char* out = str::Dup(dst);
    char quality[16];
    snprintf(quality, sizeof(quality), "%d", jpegQuality);
    char password[] = "";
    fz_try(ctx) {
        pdf_clean_options opts;
        PdfCompressFillWriteOpts(&opts, rewriteImages, bitonalDpi, photoDpi, quality);
        opts.progress = PdfCompressCleanProgress;
        opts.progress_opaque = job;
        pdf_clean_file(ctx, in, out, password, &opts, 0, nullptr);
        ok = true;
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        ok = false;
    }
    str::Free(in);
    str::Free(out);
    fz_drop_context(ctx);
    if (!ok) {
        file::Delete(dst);
        return false;
    }
    return file::GetSize(dst) > 0;
}

struct PdfCompressStep {
    bool rewriteImages;
    int bitonalDpi;
    int photoDpi;
    int jpegQuality;
};

static bool PdfCompressRunJob(PdfCompressJob* job) {
    PdfCompressStep steps[6];
    int nSteps = 0;
    if (job->mode == PdfCompressStructure) {
        steps[nSteps++] = {false, 0, 0, 0};
    } else if (job->mode == PdfCompressStandard) {
        steps[nSteps++] = {true, 149, 150, 70};
    } else if (job->mode == PdfCompressSmaller) {
        steps[nSteps++] = {true, 74, 110, 55};
    } else {
        steps[nSteps++] = {false, 0, 0, 0};
        steps[nSteps++] = {true, 149, 160, 72};
        steps[nSteps++] = {true, 120, 130, 62};
        steps[nSteps++] = {true, 74, 110, 52};
        steps[nSteps++] = {true, 74, 90, 42};
    }

    i64 targetBytes = (i64)job->targetMb * 1024 * 1024;
    i64 bestSize = -1;
    AutoFreeStr bestPath = str::Dup(GetTempFilePathTemp("smp"));
    if (!bestPath) {
        return false;
    }

    for (int i = 0; i < nSteps; i++) {
        AutoFreeStr attempt = str::Dup(GetTempFilePathTemp("smp"));
        if (!attempt) {
            break;
        }
        job->step = i;
        job->steps = nSteps;
        PdfCompressPostStatus(job->hwnd, _TRA("Compressing..."));
        PdfCompressPostProgress(job, 0, 1);
        bool wrote = PdfCompressWriteFile(job->srcPath, attempt, steps[i].rewriteImages, steps[i].bitonalDpi,
                                          steps[i].photoDpi, steps[i].jpegQuality, job);
        i64 size = wrote ? file::GetSize(attempt) : -1;
        logf("PdfCompress: step %d ok=%d size=%lld\n", i, (int)wrote, size);
        if (wrote && size > 0 && (bestSize < 0 || size < bestSize)) {
            file::Delete(bestPath);
            if (!file::Copy(bestPath, attempt, false)) {
                file::Delete(attempt);
                continue;
            }
            bestSize = size;
        }
        file::Delete(attempt);
        if (job->mode == PdfCompressFitSize && bestSize > 0 && bestSize <= targetBytes) {
            break;
        }
        if (job->mode != PdfCompressFitSize) {
            break;
        }
    }

    if (bestSize <= 0) {
        file::Delete(bestPath);
        return false;
    }
    file::Delete(job->destPath);
    bool copied = file::Copy(job->destPath, bestPath, false);
    file::Delete(bestPath);
    if (!copied) {
        return false;
    }
    job->destSize = file::GetSize(job->destPath);
    job->metTarget = job->mode != PdfCompressFitSize || job->destSize <= targetBytes;
    return job->destSize > 0;
}

static void PdfCompressFinished(PdfCompressJob* job) {
    PdfCompressDialog* dlg = nullptr;
    if (job->hwnd && IsWindow(job->hwnd)) {
        dlg = (PdfCompressDialog*)GetWindowLongPtrW(job->hwnd, GWLP_USERDATA);
    }
    if (dlg) {
        dlg->running = false;
        EnableWindow(dlg->hwndCompressBtn, TRUE);
        EnableWindow(dlg->hwndCancelBtn, TRUE);
        EnableWindow(dlg->hwndBrowseBtn, TRUE);
        EnableWindow(dlg->hwndDestEdit, TRUE);
        EnableWindow(dlg->hwndModeCombo, TRUE);
        PdfCompressSyncMode(dlg);
    }
    HWND frame = (job->win && job->win->hwndFrame && IsWindow(job->win->hwndFrame)) ? job->win->hwndFrame : nullptr;
    if (!job->ok) {
        if (dlg) {
            SetWindowTextW(dlg->hwndStatus, L"");
            if (dlg->hwndProgress) {
                SendMessageW(dlg->hwndProgress, PBM_SETPOS, 0, 0);
            }
            MessageBoxWarning(frame ? frame : dlg->hwnd, _TRA("Failed to compress PDF file."), _TRA("Compress PDF"));
        }
    } else {
        TempStr srcSize = PdfCompressFormatSizeTemp(job->srcSize);
        TempStr destSize = PdfCompressFormatSizeTemp(job->destSize);
        TempStr msg;
        if (job->mode == PdfCompressFitSize && !job->metTarget) {
            TempStr target = str::FormatTemp("%d MB", job->targetMb);
            msg = str::FormatTemp(_TRA("Could not get the PDF under %s. Saved the smallest result, %s."), target,
                                  destSize);
        } else {
            msg = str::FormatTemp(_TRA("Compressed from %s to %s."), srcSize, destSize);
        }
        if (dlg) {
            if (dlg->hwndProgress) {
                SendMessageW(dlg->hwndProgress, PBM_SETPOS, 100, 0);
            }
            MessageBoxWarning(frame ? frame : dlg->hwnd, msg, _TRA("Compress PDF"));
            DestroyWindow(dlg->hwnd);
        }
        // Closing the result box used to leave the frame behind other windows.
        // Restore it if it was minimized, and bring it back in front before the
        // compressed file opens. SW_SHOW on a maximized frame can minimize it.
        if (frame && IsWindow(frame)) {
            if (IsIconic(frame)) {
                ShowWindow(frame, SW_RESTORE);
            }
            if (job->win) {
                job->win->Focus();
            } else {
                HwndToForeground(frame);
            }
        }
        LoadArgs args(job->destPath, job->win);
        StartLoadDocument(&args);
        if (frame && IsWindow(frame) && job->win) {
            job->win->Focus();
        }
    }
    str::Free(job->srcPath);
    str::Free(job->destPath);
    delete job;
}

static void PdfCompressWorker(PdfCompressJob* job) {
    job->ok = PdfCompressRunJob(job);
    uitask::Post(MkFunc0<PdfCompressJob>(PdfCompressFinished, job), "PdfCompressFinished");
}

static void PdfCompressSyncMode(PdfCompressDialog* dlg) {
    if (!dlg || !dlg->hwndModeCombo) {
        return;
    }
    int mode = (int)SendMessageW(dlg->hwndModeCombo, CB_GETCURSEL, 0, 0);
    EnableWindow(dlg->hwndTargetEdit, !dlg->running && mode == PdfCompressFitSize);
}

static void PdfCompressOnBrowse(PdfCompressDialog* dlg) {
    WCHAR dstFileName[MAX_PATH + 1]{};
    GetWindowTextW(dlg->hwndDestEdit, dstFileName, MAX_PATH);

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = dlg->hwnd;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = L"PDF Files\0*.pdf\0All Files\0*.*\0";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrDefExt = L"pdf";

    if (AppGetSaveFileNameW(&ofn)) {
        SetWindowTextW(dlg->hwndDestEdit, dstFileName);
    }
}

static void PdfCompressDoIt(PdfCompressDialog* dlg) {
    if (!dlg || dlg->running) {
        return;
    }
    TempStr destPath = HwndGetTextTemp(dlg->hwndDestEdit);
    if (str::IsEmpty(destPath)) {
        return;
    }
    if (path::IsSame(dlg->srcPath, destPath)) {
        MessageBoxWarning(dlg->hwnd, _TRA("Choose a different output file."), _TRA("Compress PDF"));
        return;
    }

    int mode = (int)SendMessageW(dlg->hwndModeCombo, CB_GETCURSEL, 0, 0);
    if (mode < PdfCompressFitSize || mode > PdfCompressStructure) {
        mode = PdfCompressFitSize;
    }
    int targetMb = 100;
    if (mode == PdfCompressFitSize) {
        TempStr targetText = HwndGetTextTemp(dlg->hwndTargetEdit);
        targetMb = targetText ? atoi(targetText) : 100;
        if (targetMb < 1) {
            targetMb = 1;
        }
        if (targetMb > 2048) {
            targetMb = 2048;
        }
    }

    logf("PdfCompressDoIt: compressing '%s' to '%s' mode=%d target=%d\n", dlg->srcPath, destPath, mode, targetMb);

    auto* job = new PdfCompressJob();
    job->hwnd = dlg->hwnd;
    job->win = dlg->win;
    job->srcPath = str::Dup(dlg->srcPath);
    job->destPath = str::Dup(destPath);
    job->mode = mode;
    job->targetMb = targetMb;
    job->srcSize = file::GetSize(dlg->srcPath);

    dlg->running = true;
    EnableWindow(dlg->hwndCompressBtn, FALSE);
    EnableWindow(dlg->hwndCancelBtn, FALSE);
    EnableWindow(dlg->hwndBrowseBtn, FALSE);
    EnableWindow(dlg->hwndDestEdit, FALSE);
    EnableWindow(dlg->hwndModeCombo, FALSE);
    EnableWindow(dlg->hwndTargetEdit, FALSE);
    SetWindowTextW(dlg->hwndStatus, _TRW("Compressing..."));
    if (dlg->hwndProgress) {
        SendMessageW(dlg->hwndProgress, PBM_SETPOS, 0, 0);
    }
    RunAsync(MkFunc0<PdfCompressJob>(PdfCompressWorker, job), "PdfCompress");
}

static LRESULT CALLBACK PdfCompressDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PdfCompressDialog* dlg = nullptr;
    if (msg == WM_CREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        dlg = (PdfCompressDialog*)cs->lpCreateParams;
        dlg->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)dlg);
        return 0;
    }
    dlg = (PdfCompressDialog*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!dlg) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_COMMAND: {
            int code = HIWORD(wp);
            HWND ctl = (HWND)lp;
            if (ctl == dlg->hwndBrowseBtn && code == BN_CLICKED) {
                PdfCompressOnBrowse(dlg);
                return 0;
            }
            if (ctl == dlg->hwndCompressBtn && code == BN_CLICKED) {
                PdfCompressDoIt(dlg);
                return 0;
            }
            if (ctl == dlg->hwndCancelBtn && code == BN_CLICKED) {
                if (!dlg->running) {
                    DestroyWindow(hwnd);
                }
                return 0;
            }
            if (ctl == dlg->hwndModeCombo && code == CBN_SELCHANGE) {
                PdfCompressSyncMode(dlg);
                return 0;
            }
            break;
        }
        case WM_DPICHANGED:
            PdfToolHandleDpi(hwnd, &dlg->dpi, &dlg->hFont, &dlg->fontOwned, dlg->dpiReady, wp, lp);
            PdfCompressLayout(dlg);
            return 0;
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
            if (!dlg->running) {
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_NCDESTROY:
            if (dlg->fontOwned && dlg->hFont) {
                DeleteObject(dlg->hFont);
                dlg->hFont = nullptr;
            }
            if (dlg->brBg) {
                DeleteObject(dlg->brBg);
                dlg->brBg = nullptr;
            }
            if (dlg->brCtrl) {
                DeleteObject(dlg->brCtrl);
                dlg->brCtrl = nullptr;
            }
            str::Free(dlg->srcPath);
            delete dlg;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            return DefWindowProc(hwnd, msg, wp, lp);
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static constexpr const WCHAR* kPdfCompressWinClassName = L"SUMATRA_PDF_COMPRESS";
static bool gPdfCompressWinClassRegistered = false;

void ShowPdfCompressDialog(MainWindow* win) {
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->filePath) {
        return;
    }
    if (!CouldBePDFDoc(tab)) {
        return;
    }
    logf("ShowPdfCompressDialog: opening for '%s'\n", tab->filePath);

    if (!gPdfCompressWinClassRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = PdfCompressDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kPdfCompressWinClassName;
        RegisterClassExW(&wc);
        gPdfCompressWinClassRegistered = true;
    }

    PdfCompressDialog* dlg = new PdfCompressDialog();
    dlg->srcPath = str::Dup(tab->filePath);
    dlg->win = win;
    dlg->dpi = DpiGet(win->hwndFrame);
    if (dlg->dpi < 72) {
        dlg->dpi = 96;
    }
    dlg->hFont = CreatePdfToolFont(dlg->dpi);
    dlg->fontOwned = dlg->hFont != nullptr;
    if (!dlg->hFont) {
        dlg->hFont = GetDefaultGuiFont();
    }

    DlgMetrics m = GetDlgMetrics(win->hwndFrame, dlg->hFont);
    int minW = DpiScale(win->hwndFrame, 560);
    int clientW = CalcDlgWidth(win->hwndFrame, dlg->hFont, tab->filePath, minW, m.padding);
    int clientH = m.padding * 2 + 7 * m.rowH + 6 * m.rowGap + DpiScale(win->hwndFrame, 8);
    SIZE winSz = PdfCompressWindowSize(win->hwndFrame, clientW, clientH);

    HINSTANCE h = GetModuleHandleW(nullptr);
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kPdfCompressWinClassName, _TRW("Compress PDF"),
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                winSz.cx, winSz.cy, win->hwndFrame, nullptr, h, dlg);
    if (!hwnd) {
        str::Free(dlg->srcPath);
        delete dlg;
        return;
    }

    i64 srcSize = file::GetSize(tab->filePath);
    dlg->hwndPathLabel = CreateWindowExW(0, L"STATIC", ToWStrTemp(tab->filePath),
                                         WS_CHILD | WS_VISIBLE | SS_LEFT | SS_PATHELLIPSIS | SS_CENTERIMAGE, 0, 0, 10,
                                         10, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPathLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    TempStr sizeText = str::FormatTemp("%s %s", _TRA("Current size:"), PdfCompressFormatSizeTemp(srcSize));
    dlg->hwndSizeLabel =
        CreateWindowExW(0, L"STATIC", ToWStrTemp(sizeText), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE, 0, 0, 10,
                        10, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndSizeLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    TempStr destPath = MakeUniqueFilePathTemp(tab->filePath);
    dlg->hwndDestEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, ToWStrTemp(destPath),
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDestEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndBrowseBtn = CreateWindowExW(0, L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0,
                                         10, 10, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndBrowseBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndModeLabel =
        CreateWindowExW(0, L"STATIC", _TRW("Compression:"), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE, 0, 0, 10,
                        10, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndModeLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    dlg->hwndModeCombo =
        CreateWindowExW(0, RegisterCustomComboBox(), L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST, 0, 0,
                        10, 10, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndModeCombo, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    SendMessageW(dlg->hwndModeCombo, CB_ADDSTRING, 0, (LPARAM)_TRW("Fit under size"));
    SendMessageW(dlg->hwndModeCombo, CB_ADDSTRING, 0, (LPARAM)_TRW("Standard"));
    SendMessageW(dlg->hwndModeCombo, CB_ADDSTRING, 0, (LPARAM)_TRW("Smaller file"));
    SendMessageW(dlg->hwndModeCombo, CB_ADDSTRING, 0, (LPARAM)_TRW("Structure only"));
    SendMessageW(dlg->hwndModeCombo, CB_SETCURSEL, PdfCompressFitSize, 0);

    dlg->hwndTargetLabel =
        CreateWindowExW(0, L"STATIC", _TRW("Target size (MB):"), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE, 0, 0,
                        10, 10, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndTargetLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    dlg->hwndTargetEdit = CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, L"100",
                                          WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_NUMBER, 0, 0, 10, 10,
                                          hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndTargetEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndProgress = CreateWindowExW(0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | PBS_SMOOTH, 0, 0, 10, 10,
                                        hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndProgress, PBM_SETRANGE32, 0, 100);
    SendMessageW(dlg->hwndProgress, PBM_SETPOS, 0, 0);

    dlg->hwndStatus = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE, 0, 0, 10, 10,
                                      hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndStatus, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndCancelBtn =
        CreateWindowExW(0, L"BUTTON", _TRW("Cancel"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 10, 10,
                        hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndCancelBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    dlg->hwndCompressBtn =
        CreateWindowExW(0, L"BUTTON", _TRW("Compress PDF"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, 0,
                        10, 10, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndCompressBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    PdfCompressSyncMode(dlg);

    if (UseDarkModeLib()) {
        DarkMode::setDarkWndSafe(hwnd);
        DarkMode::setWindowEraseBgSubclass(hwnd);
    }
    AppDialogUseStandardControls(hwnd);
    AppDialogApplyChrome(hwnd);
    dlg->brBg = CreateSolidBrush(AppDialogPanelBackgroundColor());
    dlg->brCtrl = CreateSolidBrush(ThemeWindowControlBackgroundColor());
    PdfCompressLayout(dlg);
    CenterDialog(hwnd, win->hwndFrame);
    dlg->dpiReady = true;
    ShowWindow(hwnd, SW_SHOW);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

// --- Decompress PDF dialog ---

struct PdfDecompressDialog {
    HWND hwnd = nullptr;
    HWND hwndPathLabel = nullptr;
    HWND hwndDestEdit = nullptr;
    HWND hwndBrowseBtn = nullptr;
    HWND hwndDecompressBtn = nullptr;
    HWND hwndCancelBtn = nullptr;
    HFONT hFont = nullptr;
    int dpi = 96;
    bool fontOwned = false;
    bool dpiReady = false;
    char* srcPath = nullptr;
    MainWindow* win = nullptr;
};

static void PdfDecompressOnBrowse(PdfDecompressDialog* dlg) {
    WCHAR dstFileName[MAX_PATH + 1]{};
    GetWindowTextW(dlg->hwndDestEdit, dstFileName, MAX_PATH);

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = dlg->hwnd;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = L"PDF Files\0*.pdf\0All Files\0*.*\0";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrDefExt = L"pdf";

    if (AppGetSaveFileNameW(&ofn)) {
        SetWindowTextW(dlg->hwndDestEdit, dstFileName);
    }
}

static void PdfDecompressDoIt(PdfDecompressDialog* dlg) {
    TempStr destPath = HwndGetTextTemp(dlg->hwndDestEdit);
    if (str::IsEmpty(destPath)) {
        return;
    }

    logf("PdfDecompressDoIt: decompressing '%s' to '%s'\n", dlg->srcPath, destPath);

    // equivalent of: clean -d input output
    char* argv[] = {(char*)"clean", (char*)"-d", dlg->srcPath, destPath};
    int argc = 4;

    fz_set_optind(0);
    int res = pdfclean_main(argc, argv);
    if (res == 0) {
        logf("PdfDecompressDoIt: decompressed successfully\n");
        MainWindow* win = dlg->win;
        TempStr path = str::DupTemp(destPath);
        DestroyWindow(dlg->hwnd);
        LoadArgs args(path, win);
        StartLoadDocument(&args);
    } else {
        logf("PdfDecompressDoIt: pdfclean_main failed with %d\n", res);
        MessageBoxWarning(dlg->hwnd, _TRA("Failed to decompress PDF file."), _TRA("Decompress PDF"));
    }
}

static LRESULT CALLBACK PdfDecompressDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PdfDecompressDialog* dlg = nullptr;
    if (msg == WM_CREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        dlg = (PdfDecompressDialog*)cs->lpCreateParams;
        dlg->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)dlg);
        return 0;
    }
    dlg = (PdfDecompressDialog*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!dlg) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_COMMAND: {
            int code = HIWORD(wp);
            HWND ctl = (HWND)lp;
            if (ctl == dlg->hwndBrowseBtn && code == BN_CLICKED) {
                PdfDecompressOnBrowse(dlg);
                return 0;
            }
            if (ctl == dlg->hwndDecompressBtn && code == BN_CLICKED) {
                PdfDecompressDoIt(dlg);
                return 0;
            }
            if (ctl == dlg->hwndCancelBtn && code == BN_CLICKED) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_DPICHANGED:
            PdfToolHandleDpi(hwnd, &dlg->dpi, &dlg->hFont, &dlg->fontOwned, dlg->dpiReady, wp, lp);
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            if (dlg->fontOwned && dlg->hFont) {
                DeleteObject(dlg->hFont);
                dlg->hFont = nullptr;
            }
            return DefWindowProc(hwnd, msg, wp, lp);
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static constexpr const WCHAR* kPdfDecompressWinClassName = L"SUMATRA_PDF_DECOMPRESS";
static bool gPdfDecompressWinClassRegistered = false;

void ShowPdfDecompressDialog(MainWindow* win) {
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->filePath) {
        return;
    }
    if (!CouldBePDFDoc(tab)) {
        return;
    }
    logf("ShowPdfDecompressDialog: opening for '%s'\n", tab->filePath);

    if (!gPdfDecompressWinClassRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = PdfDecompressDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kPdfDecompressWinClassName;
        RegisterClassExW(&wc);
        gPdfDecompressWinClassRegistered = true;
    }

    PdfDecompressDialog* dlg = new PdfDecompressDialog();
    dlg->srcPath = str::Dup(tab->filePath);
    dlg->win = win;
    dlg->dpi = DpiGet(win->hwndFrame);
    if (dlg->dpi < 72) {
        dlg->dpi = 96;
    }
    dlg->hFont = CreatePdfToolFont(dlg->dpi);
    dlg->fontOwned = dlg->hFont != nullptr;
    if (!dlg->hFont) {
        dlg->hFont = GetDefaultGuiFont();
    }

    DlgMetrics m = GetDlgMetrics(win->hwndFrame, dlg->hFont);
    int minW = DpiScale(win->hwndFrame, 500);
    int dlgW = CalcDlgWidth(win->hwndFrame, dlg->hFont, tab->filePath, minW, m.padding);
    int dlgH = CalcDlgHeight(win->hwndFrame, m, 3);

    HINSTANCE h = GetModuleHandleW(nullptr);
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kPdfDecompressWinClassName, _TRW("Decompress PDF"),
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                dlgW, dlgH, win->hwndFrame, nullptr, h, dlg);
    if (!hwnd) {
        str::Free(dlg->srcPath);
        delete dlg;
        return;
    }

    int x = m.padding;
    int y = m.padding;
    int w = dlgW - 2 * m.padding - DpiScale(hwnd, 16);

    // source path label (offset to align with text inside edit control)
    dlg->hwndPathLabel =
        CreateWindowExW(0, L"STATIC", ToWStrTemp(tab->filePath), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_PATHELLIPSIS,
                        x + m.editXOff, y, w - m.editXOff, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPathLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    TempStr destPath = MakeUniqueFilePathTemp(tab->filePath);
    dlg->hwndDestEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, ToWStrTemp(destPath), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, x, y,
                        w - m.browseW - m.btnGap, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDestEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndBrowseBtn = CreateWindowExW(0, L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, x + w - m.browseW,
                                         y, m.browseW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndBrowseBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    int bx = x + w - m.btnW;
    dlg->hwndCancelBtn = CreateWindowExW(0, L"BUTTON", _TRW("Cancel"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, bx, y,
                                         m.btnW, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndCancelBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    bx -= m.btnW + m.btnGap;
    dlg->hwndDecompressBtn =
        CreateWindowExW(0, L"BUTTON", _TRW("Decompress PDF"), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, bx, y, m.btnW,
                        m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDecompressBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    CenterDialog(hwnd, win->hwndFrame);
    if (UseDarkModeLib()) {
        DarkMode::setDarkWndSafe(hwnd);
        DarkMode::setWindowEraseBgSubclass(hwnd);
    }
    AppDialogUseStandardControls(hwnd);
    AppDialogApplyChrome(hwnd);
    dlg->dpiReady = true;
    ShowWindow(hwnd, SW_SHOW);
}

// --- Delete Pages From PDF dialog ---

struct PdfDeletePageDialog {
    HWND hwnd = nullptr;
    HWND hwndPathLabel = nullptr;
    HWND hwndDestEdit = nullptr;
    HWND hwndBrowseBtn = nullptr;
    HWND hwndPagesLabel = nullptr;
    HWND hwndPagesEdit = nullptr;
    HWND hwndTotalLabel = nullptr;
    HWND hwndDeleteBtn = nullptr; // also used as "Extract Pages" button
    HWND hwndCancelBtn = nullptr;
    HFONT hFont = nullptr;
    int dpi = 96;
    bool fontOwned = false;
    bool dpiReady = false;
    char* srcPath = nullptr;
    bool isExtract = false;
    MainWindow* win = nullptr;
    int pageCount = 0;
};

// Parse delete page ranges like "1,3-8,13-N" where N means last page.
// Returns a sorted list of unique 1-based page numbers to delete.
// Returns false if the syntax is invalid or any page is out of range.
static bool ParseDeletePages(const char* s, int pageCount, Vec<int>& pagesToDelete) {
    if (!s || !*s) {
        return false;
    }
    StrVec parts;
    Split(&parts, s, ",", true);
    if (parts.Size() == 0) {
        return false;
    }
    for (char* part : parts) {
        str::TrimWSInPlace(part, str::TrimOpt::Both);
        if (str::IsEmpty(part)) {
            return false;
        }
        // check for range "A-B" where A/B can be a number or "N"
        char* dash = (char*)str::FindChar(part, '-');
        if (dash) {
            *dash = 0;
            char* startStr = part;
            char* endStr = dash + 1;
            str::TrimWSInPlace(startStr, str::TrimOpt::Both);
            str::TrimWSInPlace(endStr, str::TrimOpt::Both);
            if (str::IsEmpty(startStr)) {
                return false;
            }
            // "8-" means "8-N" (from page 8 to the last page)
            bool endIsEmpty = str::IsEmpty(endStr);
            int start, end;
            if (str::EqI(startStr, "N")) {
                start = pageCount;
            } else {
                start = str::Parse(startStr, "%d%$", &start) ? start : -1;
            }
            if (endIsEmpty || str::EqI(endStr, "N")) {
                end = pageCount;
            } else {
                end = str::Parse(endStr, "%d%$", &end) ? end : -1;
            }
            if (start < 1 || start > pageCount || end < 1 || end > pageCount || start > end) {
                return false;
            }
            for (int i = start; i <= end; i++) {
                pagesToDelete.Append(i);
            }
        } else {
            // single page
            int page;
            if (str::EqI(part, "N")) {
                page = pageCount;
            } else {
                page = str::Parse(part, "%d%$", &page) ? page : -1;
            }
            if (page < 1 || page > pageCount) {
                return false;
            }
            pagesToDelete.Append(page);
        }
    }
    if (pagesToDelete.Size() == 0) {
        return false;
    }
    // sort and deduplicate
    pagesToDelete.SortTyped([](const int* a, const int* b) -> int { return *a - *b; });
    int prev = -1;
    Vec<int> unique;
    for (int p : pagesToDelete) {
        if (p != prev) {
            unique.Append(p);
            prev = p;
        }
    }
    pagesToDelete = unique;
    return true;
}

// Build the page range string of pages to KEEP (complement of pagesToDelete).
static TempStr BuildKeepPagesRange(int pageCount, const Vec<int>& pagesToDelete) {
    StrBuilder s;
    int delIdx = 0;
    int rangeStart = -1;
    int rangeEnd = -1;
    for (int p = 1; p <= pageCount; p++) {
        bool shouldDelete = (delIdx < pagesToDelete.Size() && pagesToDelete[delIdx] == p);
        if (shouldDelete) {
            delIdx++;
            if (rangeStart != -1) {
                if (s.Size() > 0) {
                    s.AppendChar(',');
                }
                if (rangeStart == rangeEnd) {
                    s.AppendFmt("%d", rangeStart);
                } else {
                    s.AppendFmt("%d-%d", rangeStart, rangeEnd);
                }
                rangeStart = -1;
            }
        } else {
            if (rangeStart == -1) {
                rangeStart = p;
            }
            rangeEnd = p;
        }
    }
    if (rangeStart != -1) {
        if (s.Size() > 0) {
            s.AppendChar(',');
        }
        if (rangeStart == rangeEnd) {
            s.AppendFmt("%d", rangeStart);
        } else {
            s.AppendFmt("%d-%d", rangeStart, rangeEnd);
        }
    }
    return str::DupTemp(s.Get());
}

// Format a sorted list of page numbers as a compact range string (e.g. "1-3,5,7-10").
static TempStr FormatPageRange(const Vec<int>& pages) {
    StrBuilder s;
    int i = 0;
    int n = pages.Size();
    while (i < n) {
        int start = pages[i];
        int end = start;
        while (i + 1 < n && pages[i + 1] == end + 1) {
            end = pages[++i];
        }
        if (s.Size() > 0) {
            s.AppendChar(',');
        }
        if (start == end) {
            s.AppendFmt("%d", start);
        } else {
            s.AppendFmt("%d-%d", start, end);
        }
        i++;
    }
    return str::DupTemp(s.Get());
}

static void PdfDeletePageUpdateButton(PdfDeletePageDialog* dlg) {
    char pages[256]{};
    GetWindowTextA(dlg->hwndPagesEdit, pages, dimof(pages) - 1);
    Vec<int> parsedPages;
    bool valid = ParseDeletePages(pages, dlg->pageCount, parsedPages);
    // for delete mode, can't delete all pages
    if (valid && !dlg->isExtract && parsedPages.Size() >= dlg->pageCount) {
        valid = false;
    }
    EnableWindow(dlg->hwndDeleteBtn, valid);
}

static void PdfDeletePageOnBrowse(PdfDeletePageDialog* dlg) {
    WCHAR dstFileName[MAX_PATH + 1]{};
    GetWindowTextW(dlg->hwndDestEdit, dstFileName, MAX_PATH);

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = dlg->hwnd;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = L"PDF Files\0*.pdf\0All Files\0*.*\0";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrDefExt = L"pdf";

    if (AppGetSaveFileNameW(&ofn)) {
        SetWindowTextW(dlg->hwndDestEdit, dstFileName);
    }
}

static void PdfDeletePageDoIt(PdfDeletePageDialog* dlg) {
    TempStr destPath = HwndGetTextTemp(dlg->hwndDestEdit);
    if (str::IsEmpty(destPath)) {
        return;
    }

    char pages[256]{};
    GetWindowTextA(dlg->hwndPagesEdit, pages, dimof(pages) - 1);

    Vec<int> parsedPages;
    if (!ParseDeletePages(pages, dlg->pageCount, parsedPages)) {
        return;
    }
    if (!dlg->isExtract && parsedPages.Size() >= dlg->pageCount) {
        return;
    }

    TempStr pageRange;
    if (dlg->isExtract) {
        // for extract: pass the specified pages directly to pdfclean
        pageRange = FormatPageRange(parsedPages);
    } else {
        // for delete: pass the complement (pages to keep) to pdfclean
        pageRange = BuildKeepPagesRange(dlg->pageCount, parsedPages);
    }

    const char* op = dlg->isExtract ? "extract" : "delete";
    logf("PdfDeletePageDoIt: %s pages '%s' from '%s' to '%s', range for pdfclean: %s\n", op, pages, dlg->srcPath,
         destPath, pageRange);

    // equivalent of: clean input.pdf output.pdf <page-range>
    char* argv[] = {(char*)"clean", dlg->srcPath, destPath, pageRange};
    int argc = 4;

    fz_set_optind(0);
    int res = pdfclean_main(argc, argv);
    if (res == 0) {
        logf("PdfDeletePageDoIt: %s pages successfully\n", op);
        MainWindow* win = dlg->win;
        TempStr path = str::DupTemp(destPath);
        DestroyWindow(dlg->hwnd);
        LoadArgs args(path, win);
        StartLoadDocument(&args);
    } else {
        logf("PdfDeletePageDoIt: pdfclean_main failed with %d for %s\n", res, op);
        const char* msg =
            dlg->isExtract ? "Failed to extract pages from PDF file." : "Failed to delete pages from PDF file.";
        const char* title = dlg->isExtract ? _TRA("Extract Pages From PDF") : _TRA("Delete Pages From PDF");
        MessageBoxWarning(dlg->hwnd, msg, title);
    }
}

static LRESULT CALLBACK PdfDeletePageDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PdfDeletePageDialog* dlg = nullptr;
    if (msg == WM_CREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        dlg = (PdfDeletePageDialog*)cs->lpCreateParams;
        dlg->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)dlg);
        return 0;
    }
    dlg = (PdfDeletePageDialog*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!dlg) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_COMMAND: {
            int code = HIWORD(wp);
            HWND ctl = (HWND)lp;
            if (ctl == dlg->hwndBrowseBtn && code == BN_CLICKED) {
                PdfDeletePageOnBrowse(dlg);
                return 0;
            }
            if (ctl == dlg->hwndDeleteBtn && code == BN_CLICKED) {
                PdfDeletePageDoIt(dlg);
                return 0;
            }
            if (ctl == dlg->hwndCancelBtn && code == BN_CLICKED) {
                DestroyWindow(hwnd);
                return 0;
            }
            if (ctl == dlg->hwndPagesEdit && code == EN_CHANGE) {
                PdfDeletePageUpdateButton(dlg);
                return 0;
            }
            break;
        }
        case WM_DPICHANGED:
            PdfToolHandleDpi(hwnd, &dlg->dpi, &dlg->hFont, &dlg->fontOwned, dlg->dpiReady, wp, lp);
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            if (dlg->fontOwned && dlg->hFont) {
                DeleteObject(dlg->hFont);
                dlg->hFont = nullptr;
            }
            return DefWindowProc(hwnd, msg, wp, lp);
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static constexpr const WCHAR* kPdfDeletePageWinClassName = L"SUMATRA_PDF_DELETE_PAGE";
static bool gPdfDeletePageWinClassRegistered = false;

static void ShowPdfPageRangeDialog(MainWindow* win, bool isExtract) {
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->filePath) {
        return;
    }
    if (!CouldBePDFDoc(tab)) {
        return;
    }

    int pageCount = win->ctrl ? win->ctrl->PageCount() : 0;
    if (pageCount < 2) {
        return;
    }
    logf("ShowPdfPageRangeDialog: opening %s dialog for '%s', %d pages\n", isExtract ? "extract" : "delete",
         tab->filePath, pageCount);

    if (!gPdfDeletePageWinClassRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = PdfDeletePageDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kPdfDeletePageWinClassName;
        RegisterClassExW(&wc);
        gPdfDeletePageWinClassRegistered = true;
    }

    PdfDeletePageDialog* dlg = new PdfDeletePageDialog();
    dlg->srcPath = str::Dup(tab->filePath);
    dlg->win = win;
    dlg->dpi = DpiGet(win->hwndFrame);
    if (dlg->dpi < 72) {
        dlg->dpi = 96;
    }
    dlg->hFont = CreatePdfToolFont(dlg->dpi);
    dlg->fontOwned = dlg->hFont != nullptr;
    if (!dlg->hFont) {
        dlg->hFont = GetDefaultGuiFont();
    }
    dlg->pageCount = pageCount;
    dlg->isExtract = isExtract;

    DlgMetrics m = GetDlgMetrics(win->hwndFrame, dlg->hFont);
    int minW = DpiScale(win->hwndFrame, 500);
    int dlgW = CalcDlgWidth(win->hwndFrame, dlg->hFont, tab->filePath, minW, m.padding);
    int dlgH = CalcDlgHeight(win->hwndFrame, m, 4);

    HINSTANCE h = GetModuleHandleW(nullptr);
    WCHAR* dlgTitle = isExtract ? _TRW("Extract Pages From PDF") : _TRW("Delete Pages From PDF");
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kPdfDeletePageWinClassName, dlgTitle,
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                dlgW, dlgH, win->hwndFrame, nullptr, h, dlg);
    if (!hwnd) {
        str::Free(dlg->srcPath);
        delete dlg;
        return;
    }

    int x = m.padding;
    int y = m.padding;
    int w = dlgW - 2 * m.padding - DpiScale(hwnd, 16);

    // row 1: source path label (offset to align with text inside edit control)
    dlg->hwndPathLabel =
        CreateWindowExW(0, L"STATIC", ToWStrTemp(tab->filePath), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_PATHELLIPSIS,
                        x + m.editXOff, y, w - m.editXOff, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPathLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 2: dest edit + browse button
    TempStr destPath = MakeUniqueFilePathTemp(tab->filePath);
    dlg->hwndDestEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, ToWStrTemp(destPath), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, x, y,
                        w - m.browseW - m.btnGap, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDestEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndBrowseBtn = CreateWindowExW(0, L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, x + w - m.browseW,
                                         y, m.browseW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndBrowseBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 3: pages label + pages edit + total pages label
    // offset static labels to align with text inside edit control (same as input path label)
    int labelX = x + m.editXOff;
    WCHAR* pagesLabelText = isExtract ? _TRW("Pages To Extract:") : _TRW("Pages To Delete:");
    Size labelSize = HwndMeasureText(hwnd, ToUtf8Temp(pagesLabelText), dlg->hFont);
    int labelW = labelSize.dx + DpiScale(hwnd, 4);
    dlg->hwndPagesLabel = CreateWindowExW(0, L"STATIC", pagesLabelText, WS_CHILD | WS_VISIBLE | SS_LEFT, labelX,
                                          y + m.editXOff, labelW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPagesLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    TempStr totalStr = str::FormatTemp("of %d", pageCount);
    Size totalSize = HwndMeasureText(hwnd, totalStr, dlg->hFont);
    int totalW = totalSize.dx + DpiScale(hwnd, 4);
    int editX = labelX + labelW + DpiScale(hwnd, 8);
    int editW = x + w - editX - totalW - m.btnGap;
    int currentPage = win->ctrl ? win->ctrl->CurrentPageNo() : 1;
    TempStr pagesStr = str::FormatTemp("%d", currentPage);
    dlg->hwndPagesEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, ToWStrTemp(pagesStr), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, editX,
                        y, editW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPagesEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndTotalLabel =
        CreateWindowExW(0, L"STATIC", ToWStrTemp(totalStr), WS_CHILD | WS_VISIBLE | SS_LEFT, editX + editW + m.btnGap,
                        y + m.editXOff, totalW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndTotalLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 4: syntax hint (left) + action + Cancel buttons (right)

    // syntax hint label, x-aligned with pages label and baseline-aligned with button text
    HWND hwndSyntax = CreateWindowExW(0, L"STATIC", L"Syntax: 2,5-7,13-", WS_CHILD | WS_VISIBLE | SS_LEFT, labelX,
                                      y + m.editXOff, w / 2, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(hwndSyntax, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    int bx = x + w - m.btnW;
    dlg->hwndCancelBtn = CreateWindowExW(0, L"BUTTON", _TRW("Cancel"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, bx, y,
                                         m.btnW, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndCancelBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    bx -= m.btnW + m.btnGap;
    WCHAR* actionBtnText = isExtract ? _TRW("Extract Pages") : _TRW("Delete Pages");
    dlg->hwndDeleteBtn = CreateWindowExW(0, L"BUTTON", actionBtnText, WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, bx, y,
                                         m.btnW, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDeleteBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    // validate initial state
    PdfDeletePageUpdateButton(dlg);

    CenterDialog(hwnd, win->hwndFrame);
    if (UseDarkModeLib()) {
        DarkMode::setDarkWndSafe(hwnd);
        DarkMode::setWindowEraseBgSubclass(hwnd);
    }
    AppDialogUseStandardControls(hwnd);
    AppDialogApplyChrome(hwnd);
    dlg->dpiReady = true;
    ShowWindow(hwnd, SW_SHOW);
}

void ShowPdfDeletePageDialog(MainWindow* win) {
    ShowPdfPageRangeDialog(win, false);
}

void ShowPdfExtractPagesDialog(MainWindow* win) {
    ShowPdfPageRangeDialog(win, true);
}

// --- Rotate PDF pages dialog ---

// child control ids; Enter/Esc reach the window proc as WM_COMMAND
// IDOK/IDCANCEL because the main loop runs IsDialogMessage on the
// registered modeless dialog (see WM_ACTIVATE handling below)
enum PdfRotatePagesCtl {
    idRotateApplyToCurrent = 100,
    idRotateApplyToAll = 101,
    idRotateApplyToSpecified = 102,
    idRotatePagesEdit = 103,
    idRotateAny = 110,
    idRotateLeft90 = 111,
    idRotateRight90 = 112,
    idRotate180 = 113,
    idRotateAngleEdit = 114,
    idRotateFlipH = 115,
    idRotateFlipV = 116,
    idRotateAutoCrop = 117,
    idRotateAngleMinus = 118,
    idRotateAnglePlus = 119,
    idRotateZoomIn = 120,
    idRotateZoomOut = 121,
    idRotateMinimize = 123,
    idRotateMaximize = 124,
    idRotateClose = 125,
    idRotateAngleSpin = 129,
    idRotateManualCrop = 130,
    idRotateCropRatio = 131,
    idRotateIndividual = 132,
    idRotatePreviewPrev = 133,
    idRotatePreviewNext = 134,
    idRotatePreviewPage = 135,
    idRotateApply = IDOK,
    idRotateCancel = IDCANCEL,
};

struct PdfRotatePageSettings {
    PdfPageAdjustment angle;
    PdfRotateCropState crop;
    bool flipH = false;
    bool flipV = false;
    bool autoCrop = false;
    bool manualCrop = false;
};

struct PdfRotatePagesDialog {
    HWND hwnd = nullptr;
    bool applying = false;
    HWND hwndApplyToLabel = nullptr;
    HWND hwndCurrentPage = nullptr;
    HWND hwndAllPages = nullptr;
    HWND hwndSpecified = nullptr;
    HWND hwndPagesEdit = nullptr;
    HWND hwndAny = nullptr;
    HWND hwndSlider = nullptr;
    HWND hwndAngleEdit = nullptr;
    HWND hwndAngleMinus = nullptr;
    HWND hwndAnglePlus = nullptr;
    HWND hwndAngleSpin = nullptr;
    HWND hwndManualCrop = nullptr;
    HWND hwndCropRatio = nullptr;
    HWND hwndIndividual = nullptr;
    HWND hwndPreviewPrev = nullptr;
    HWND hwndPreviewNext = nullptr;
    HWND hwndPreviewPage = nullptr;
    HWND hwndPreviewStatus = nullptr;
    int originalPageNo = 1;
    int previewCachedPage = 0;
    bool cropUiSync = false;
    HWND hwndZoomIn = nullptr;
    HWND hwndZoomOut = nullptr;
    HWND hwndMinimize = nullptr;
    HWND hwndMaximize = nullptr;
    HWND hwndClose = nullptr;
    HWND hwndSidebarScroll = nullptr;
    HWND hwndSidebarPanel = nullptr;
    RECT previewPageRc{};
    HWND hwndRotationTitle = nullptr;
    HWND hwndFlipTitle = nullptr;
    HWND hwndCropTitle = nullptr;
    HWND hwndAngleHint = nullptr;
    Tooltip* tooltip = nullptr;
    HBITMAP iconCache[4][4]{};
    int iconCacheDpi = 0;
    int iconCacheEpoch = -1;
    HWND hwndDegLabel = nullptr;
    HWND hwndLeft90 = nullptr;
    HWND hwndRight90 = nullptr;
    HWND hwnd180 = nullptr;
    HWND hwndFlipH = nullptr;
    HWND hwndFlipV = nullptr;
    HWND hwndAutoCrop = nullptr;
    HWND hwndRotateBtn = nullptr;
    HWND hwndCancelBtn = nullptr;
    HFONT hFont = nullptr;
    HFONT hFontBold = nullptr;
    // theme-adaptive painting (all four themes), mirrors AiTocDialog
    HBRUSH bgBrush = nullptr;   // ThemeWindowBackgroundColor
    HBRUSH ctrlBrush = nullptr; // ThemeWindowControlBackgroundColor
    MainWindow* win = nullptr;
    int pageCount = 0;
    int currentPageNo = 1;
    Vec<PdfRotatePageSettings> perPage;
    PdfRotatePageSettings shared;
    bool individual = true;
    bool useShared = false; // Single-page scopes always edit the page's own settings.
    bool angleValid = true;
    WindowTab* sourceTab = nullptr;
    EngineBase* sourceEngine = nullptr;
    u32 sourcePageStructureVersion = 0;
    HWND holdButton = nullptr;
    int holdDirection = 0;
    ULONGLONG holdStart = 0;
    double holdBase = 0;
    int separatorY[3]{};
    int angleTickX[3]{};
    bool syncing = false;
    RECT previewRc{};
    Gdiplus::Bitmap* gdiPreview = nullptr;
    int previewRenderSide = 0;
    int previewColorEpoch = -1;
    RectF previewSourceBox{};
    float previewDeskew = 0;
    RECT angleGroupRc{};
    Size minWindowSize;
    RECT sidebarRc{};
    int sidebarPos = 0;
    int sidebarMax = 0;
    int wheelRemainder = 0;
    int previewWheelRemainder = 0;
    float previewZoom = 1.f;
    float panX = 0;
    float panY = 0;
    int cropDrag = 0;
    RectF cropBefore{};
    RectF crop{0, 0, 1, 1};
    Gdiplus::RectF previewOutput{};
    bool dragging = false;
    POINT dragStart{};
    DoubleBuffer* paintBuffer = nullptr;
    Size paintBufferSize;
};

static PdfRotatePageSettings& PdfRotateSettings(PdfRotatePagesDialog* dlg, int pageNo) {
    return dlg->useShared ? dlg->shared : dlg->perPage[pageNo - 1];
}

static PdfRotatePageSettings& PdfRotateSettings(PdfRotatePagesDialog* dlg) {
    return PdfRotateSettings(dlg, dlg->currentPageNo);
}

static bool PdfRotateSourceIsCurrent(PdfRotatePagesDialog* dlg) {
    return dlg && IsMainWindowValid(dlg->win) && dlg->win->CurrentTab() == dlg->sourceTab &&
           dlg->sourceTab->GetEngine() == dlg->sourceEngine &&
           EngineMupdfPageStructureVersion(dlg->sourceEngine) == dlg->sourcePageStructureVersion;
}

static bool PdfRotateUsesAutoCrop(const PdfRotatePageSettings& settings, float existingDeskew) {
    float angle = (float)settings.angle.TotalAngle();
    float visualAngle = angle + (settings.flipH != settings.flipV ? -existingDeskew : existingDeskew);
    return settings.autoCrop && fabsf(remainderf(visualAngle, 90.f)) > 0.00001f;
}

static bool PdfRotatePageSize(PdfRotatePagesDialog* dlg, int pageNo, float* w, float* h) {
    if (!PdfRotateSourceIsCurrent(dlg)) return false;
    RectF box{};
    if (!EngineMupdfGetPageAdjustmentSource(dlg->sourceEngine, pageNo, &box)) return false;
    const auto& settings = PdfRotateSettings(dlg, pageNo);
    float deskew = EngineMupdfGetPageDeskewDeg(dlg->sourceEngine, pageNo);
    PdfAdjustmentOutputSize(box.dx, box.dy, (float)settings.angle.TotalAngle(), deskew, settings.flipH, settings.flipV,
                            PdfRotateUsesAutoCrop(settings, deskew), w, h);
    return *w >= 1 && *h >= 1;
}

static void PdfRotateSyncCrop(PdfRotatePagesDialog* dlg) {
    auto& settings = PdfRotateSettings(dlg);
    if (!settings.manualCrop) return;
    float w, h;
    if (!PdfRotatePageSize(dlg, dlg->currentPageNo, &w, &h)) return;
    auto& crop = settings.crop;
    if (!crop.initialized) {
        crop.box = {0, 0, w, h};
        crop.initialized = true;
    }
    dlg->crop = {crop.box.x / w, crop.box.y / h, crop.box.w / w, crop.box.h / h};
}

static bool PdfRotateCropChangesPage(const PdfAdjustmentCropBounds& box, float w, float h) {
    return !PdfAdjustmentCropFits(box, w, h) || box.x > .001f || box.y > .001f || fabsf(box.w - w) > .001f ||
           fabsf(box.h - h) > .001f;
}

static bool PdfRotateHasChanges(PdfRotatePagesDialog* dlg, int pageNo) {
    const auto& settings = PdfRotateSettings(dlg, pageNo);
    if (fabs(settings.angle.TotalAngle()) >= 0.00001 || settings.flipH || settings.flipV) return true;
    if (settings.autoCrop && PdfRotateUsesAutoCrop(settings, EngineMupdfGetPageDeskewDeg(dlg->sourceEngine, pageNo)))
        return true;
    if (!settings.manualCrop || !settings.crop.initialized) return false;
    float w, h;
    if (!PdfRotatePageSize(dlg, pageNo, &w, &h)) return true;
    return PdfRotateCropChangesPage(settings.crop.box, w, h);
}

static bool PdfRotateTargetPages(PdfRotatePagesDialog* dlg, Vec<int>& pages) {
    if (SendMessageW(dlg->hwndSpecified, BM_GETCHECK, 0, 0) == BST_CHECKED) {
        TempStr text = HwndGetTextTemp(dlg->hwndPagesEdit);
        return ParseDeletePages(text, dlg->pageCount, pages) && pages.Size() > 0;
    }
    if (SendMessageW(dlg->hwndAllPages, BM_GETCHECK, 0, 0) == BST_CHECKED) {
        for (int i = 1; i <= dlg->pageCount; i++) pages.Append(i);
    } else
        pages.Append(dlg->originalPageNo);
    return true;
}

// Share hit testing between hover feedback and the actual drag operation.
static int PdfRotateCropHitTest(PdfRotatePagesDialog* dlg, POINT pt) {
    auto o = dlg->previewOutput;
    if (o.Width <= 0 || o.Height <= 0) return 32;
    float nx = (pt.x - o.X) / o.Width, ny = (pt.y - o.Y) / o.Height;
    float tx = DpiScale(dlg->hwnd, 8) / o.Width, ty = DpiScale(dlg->hwnd, 8) / o.Height;
    auto c = dlg->crop;
    int hit = 0;
    if (ny >= c.y - ty && ny <= c.y + c.dy + ty) {
        if (fabsf(nx - c.x) < tx) hit |= 1;
        if (fabsf(nx - c.x - c.dx) < tx) hit |= 2;
    }
    if (nx >= c.x - tx && nx <= c.x + c.dx + tx) {
        if (fabsf(ny - c.y) < ty) hit |= 4;
        if (fabsf(ny - c.y - c.dy) < ty) hit |= 8;
    }
    if (hit) return hit;
    if ((c.dx < .999f || c.dy < .999f) && nx > c.x && nx < c.x + c.dx && ny > c.y && ny < c.y + c.dy) return 16;
    return 32;
}

static LPCWSTR PdfRotateCropCursor(int hit) {
    switch (hit) {
        case 1:
        case 2:
            return IDC_SIZEWE;
        case 4:
        case 8:
            return IDC_SIZENS;
        case 5:
        case 10:
            return IDC_SIZENWSE;
        case 6:
        case 9:
            return IDC_SIZENESW;
        case 16:
            return IDC_SIZEALL;
        default:
            return IDC_CROSS;
    }
}

static void PdfRotateInvalidatePreview(PdfRotatePagesDialog* dlg) {
    if (!dlg || !dlg->hwnd) {
        return;
    }
    if (dlg->previewRc.right > dlg->previewRc.left) {
        InvalidateRect(dlg->hwnd, &dlg->previewRc, FALSE);
    } else {
        InvalidateRect(dlg->hwnd, nullptr, FALSE);
    }
}

static void PdfRotateSetAngle(PdfRotatePagesDialog* dlg, double deg, bool updateEdit, bool updateSlider) {
    if (!dlg) {
        return;
    }
    PdfRotateSettings(dlg).angle.SetDeskew(deg);
    deg = PdfRotateSettings(dlg).angle.deskew;
    dlg->angleValid = true;
    dlg->syncing = true;
    if (updateSlider && dlg->hwndSlider) {
        int ticks = limitValue((int)round(deg * 100.0), -500, 500);
        SendMessageW(dlg->hwndSlider, TBM_SETPOS, TRUE, ticks);
    }
    if (updateEdit && dlg->hwndAngleEdit) {
        TempStr text = str::FormatTemp("%.2f", deg);
        SetWindowTextA(dlg->hwndAngleEdit, text);
    }
    dlg->syncing = false;
    HwndSetText(dlg->hwndAngleHint, "");
    InvalidateRect(dlg->hwndAngleHint, nullptr, FALSE);
    PdfRotateInvalidatePreview(dlg);
}

static void PdfRotateLoadPreview(PdfRotatePagesDialog* dlg) {
    if (!dlg) {
        return;
    }
    int renderSide = std::max(
        900, (int)std::max(dlg->previewRc.right - dlg->previewRc.left, dlg->previewRc.bottom - dlg->previewRc.top));
    renderSide = std::min((int)(renderSide * dlg->previewZoom), 4096);
    int colorEpoch = gRenderCache ? gRenderCache->darkModeEpoch : ThemeEpoch();
    if (dlg->gdiPreview && dlg->previewCachedPage == dlg->currentPageNo && dlg->previewRenderSide >= renderSide &&
        dlg->previewColorEpoch == colorEpoch) {
        return;
    }
    delete dlg->gdiPreview;
    dlg->gdiPreview = nullptr;
    dlg->previewOutput = {};
    dlg->previewCachedPage = 0;
    if (!PdfRotateSourceIsCurrent(dlg)) return;
    WindowTab* tab = dlg->sourceTab;
    DisplayModel* dm = tab ? tab->AsFixed() : nullptr;
    EngineBase* engine = dm ? dm->GetEngine() : nullptr;
    if (!engine) {
        return;
    }
    RectF sourceBox{};
    if (!EngineMupdfGetPageAdjustmentSource(engine, dlg->currentPageNo, &sourceBox)) return;
    RectF mb = engine->PageMediabox(dlg->currentPageNo);
    float side = mb.dx > mb.dy ? mb.dx : mb.dy;
    if (side < 1.f) {
        side = 1.f;
    }
    float zoom = (float)renderSide / side;
    RenderPageArgs args(dlg->currentPageNo, zoom, 0, nullptr, RenderTarget::View);
    args.useDeskewOverride = true;
    args.deskewDegOverride = 0;
    DarkModeProfile profile;
    BuildViewDarkModeProfile(engine, &profile);
    if (profile.mode != PageColorMode::Normal) args.darkProfile = &profile;
    RenderedBitmap* rendered = engine->RenderPage(args);
    if (!rendered || !rendered->IsValid()) {
        delete rendered;
        return;
    }
    ApplyRenderThemePostColors(engine, rendered, dlg->currentPageNo, zoom, nullptr, args.darkProfile);
    Size sz = rendered->GetSize();
    if (sz.dx < 2 || sz.dy < 2) {
        delete rendered;
        return;
    }
    auto* bmp = new Gdiplus::Bitmap(sz.dx, sz.dy, PixelFormat24bppRGB);
    if (bmp->GetLastStatus() != Gdiplus::Ok) {
        delete bmp;
        delete rendered;
        return;
    }
    Gdiplus::Graphics gg(bmp);
    HDC hdc = gg.GetHDC();
    bool blitted = false;
    if (hdc) {
        blitted = BlitHBITMAP(rendered->GetBitmap(), hdc, Rect(0, 0, sz.dx, sz.dy));
        gg.ReleaseHDC(hdc);
    }
    delete rendered;
    if (!blitted) {
        delete bmp;
        return;
    }
    delete dlg->gdiPreview;
    dlg->gdiPreview = bmp;
    dlg->previewCachedPage = dlg->currentPageNo;
    dlg->previewRenderSide = renderSide;
    dlg->previewColorEpoch = colorEpoch;
    dlg->previewSourceBox = sourceBox;
    dlg->previewDeskew = EngineMupdfGetPageDeskewDeg(engine, dlg->currentPageNo);
}

static COLORREF PdfRotateWorkspaceColor() {
    COLORREF paper = 0;
    ThemePageRenderColors(paper, true);
    // Scale RGB directly: AccentColor adapts its sign to the input luminance.
    // The canvas must always be quieter and darker than the current paper.
    int factor = GetRValue(paper) + GetGValue(paper) + GetBValue(paper) > 384 ? 84 : 65;
    return RGB(GetRValue(paper) * factor / 100, GetGValue(paper) * factor / 100, GetBValue(paper) * factor / 100);
}

static void PdfRotatePaintPreview(PdfRotatePagesDialog* dlg, HDC hdc, POINT origin = {}) {
    RECT rc = dlg->previewRc;
    int rw = rc.right - rc.left;
    int rh = rc.bottom - rc.top;
    if (rw < 4 || rh < 4) {
        return;
    }
    Gdiplus::Graphics g(hdc);
    g.TranslateTransform((float)-origin.x, (float)-origin.y);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    g.SetClip(Gdiplus::Rect(rc.left, rc.top, rw, rh));
    COLORREF workspace = PdfRotateWorkspaceColor();
    Gdiplus::SolidBrush bg(Gdiplus::Color(255, GetRValue(workspace), GetGValue(workspace), GetBValue(workspace)));
    g.FillRectangle(&bg, rc.left, rc.top, rw, rh);
    if (dlg->gdiPreview) {
        float w = dlg->previewSourceBox.dx;
        float h = dlg->previewSourceBox.dy;
        if (w < 1 || h < 1) return;
        const auto& settings = PdfRotateSettings(dlg);
        float angle = (float)settings.angle.TotalAngle();
        bool flipH = settings.flipH, flipV = settings.flipV;
        float outW, outH;
        PdfAdjustmentOutputSize(w, h, angle, dlg->previewDeskew, flipH, flipV,
                                PdfRotateUsesAutoCrop(settings, dlg->previewDeskew), &outW, &outH);
        int margin = DpiScale(dlg->hwnd, 20);
        float scale = std::max(0.01f, std::min((rw - 2.f * margin) / w, (rh - 2.f * margin) / h));
        scale *= dlg->previewZoom;
        float cx = (rc.left + rc.right) * 0.5f + dlg->panX;
        float cy = (rc.top + rc.bottom) * 0.5f + dlg->panY;
        Gdiplus::RectF output(cx - outW * scale * .5f, cy - outH * scale * .5f, outW * scale, outH * scale);
        dlg->previewOutput = output;
        COLORREF paper = 0;
        ThemePageRenderColors(paper, true);
        Gdiplus::SolidBrush pagePaper(Gdiplus::Color(255, GetRValue(paper), GetGValue(paper), GetBValue(paper)));
        g.FillRectangle(&pagePaper, output);
        g.SetClip(output, Gdiplus::CombineModeIntersect);
        // Apply order: session deskew, flips, then pending clockwise turn.
        g.TranslateTransform(cx, cy);
        g.RotateTransform(angle);
        g.ScaleTransform(flipH ? -1.f : 1.f, flipV ? -1.f : 1.f);
        g.RotateTransform(dlg->previewDeskew);
        g.TranslateTransform(-w * scale * .5f, -h * scale * .5f);
        g.DrawImage(dlg->gdiPreview, 0.f, 0.f, w * scale, h * scale);
        g.ResetTransform();
        g.TranslateTransform((float)-origin.x, (float)-origin.y);
        g.ResetClip();
        g.SetClip(Gdiplus::Rect(rc.left, rc.top, rw, rh));
        COLORREF edge = ThemeWindowTextDisabledColor();
        Gdiplus::Pen pageEdge(Gdiplus::Color(155, GetRValue(edge), GetGValue(edge), GetBValue(edge)), 1.f);
        g.DrawRectangle(&pageEdge, output);
    }
    if (PdfRotateSettings(dlg).manualCrop && dlg->previewOutput.Width > 0) {
        auto o = dlg->previewOutput;
        PdfAdjustmentCropBounds mapped{};
        mapped = {o.X + dlg->crop.x * o.Width, o.Y + dlg->crop.y * o.Height, dlg->crop.dx * o.Width,
                  dlg->crop.dy * o.Height};
        Gdiplus::RectF c(mapped.x, mapped.y, mapped.w, mapped.h);
        Gdiplus::SolidBrush shade(Gdiplus::Color(110, 0, 0, 0));
        Gdiplus::Region outside(o);
        outside.Exclude(c);
        g.FillRegion(&shade, &outside);
        float pw, ph;
        bool fits = PdfRotatePageSize(dlg, dlg->currentPageNo, &pw, &ph) &&
                    PdfAdjustmentCropFits(PdfRotateSettings(dlg).crop.box, pw, ph);
        Gdiplus::Pen border(fits ? Gdiplus::Color(255, 255, 255, 255) : Gdiplus::Color(255, 220, 55, 45), 1.f);
        g.DrawRectangle(&border, c);
        Gdiplus::SolidBrush handle(Gdiplus::Color(255, 255, 255, 255));
        float size = (float)DpiScale(dlg->hwnd, 6);
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) {
                if (i == 1 && j == 1) continue;
                g.FillRectangle(&handle, c.X + c.Width * i / 2 - size / 2, c.Y + c.Height * j / 2 - size / 2, size,
                                size);
            }
    }
    // Keep the reference grid fixed while the page rotates, zooms, or pans.
    COLORREF gridInk = ThemeWindowTextDisabledColor();
    Gdiplus::Pen grid(Gdiplus::Color(55, GetRValue(gridInk), GetGValue(gridInk), GetBValue(gridInk)), 1.f);
    Gdiplus::Pen majorGrid(Gdiplus::Color(90, GetRValue(gridInk), GetGValue(gridInk), GetBValue(gridInk)), 1.f);
    Gdiplus::Pen underlay(Gdiplus::Color(20, 0, 0, 0), 1.f);
    Gdiplus::Pen verticalGrid(Gdiplus::Color(38, GetRValue(gridInk), GetGValue(gridInk), GetBValue(gridInk)), 1.f);
    Gdiplus::Pen verticalMajor(Gdiplus::Color(65, GetRValue(gridInk), GetGValue(gridInk), GetBValue(gridInk)), 1.f);
    int step = DpiScale(dlg->hwnd, 20);
    g.SetSmoothingMode(Gdiplus::SmoothingModeNone);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeNone);
    for (int x = rc.left; x < rc.right; x += step) {
        g.DrawLine(&underlay, (float)x + 1, (float)rc.top, (float)x + 1, (float)rc.bottom);
        g.DrawLine((x - rc.left) / step % 5 == 0 ? &verticalMajor : &verticalGrid, (float)x, (float)rc.top, (float)x,
                   (float)rc.bottom);
    }
    for (int y = rc.top; y < rc.bottom; y += step) {
        g.DrawLine(&underlay, (float)rc.left, (float)y + 1, (float)rc.right, (float)y + 1);
        g.DrawLine((y - rc.top) / step % 5 == 0 ? &majorGrid : &grid, (float)rc.left, (float)y, (float)rc.right,
                   (float)y);
    }
}

static Size PdfRotatePagesLayout(PdfRotatePagesDialog* dlg, int dpi, bool fitClient);
static void PdfRotateStopHold(PdfRotatePagesDialog* dlg);

static void PdfRotateSyncDirectionChecks(PdfRotatePagesDialog* dlg) {
    int direction = PdfRotateSettings(dlg).angle.direction;
    SendMessageW(dlg->hwndLeft90, BM_SETCHECK, direction == -90 ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(dlg->hwndRight90, BM_SETCHECK, direction == 90 ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(dlg->hwnd180, BM_SETCHECK, abs(direction) == 180 ? BST_CHECKED : BST_UNCHECKED, 0);
}

static void PdfRotateSyncControls(PdfRotatePagesDialog* dlg) {
    const auto& settings = PdfRotateSettings(dlg);
    bool hadAngleError = !dlg->angleValid;
    PdfRotateSetAngle(dlg, settings.angle.deskew, true, true);
    if (hadAngleError) PdfRotatePagesLayout(dlg, DpiGet(dlg->hwnd), true);
    SendMessageW(dlg->hwndAutoCrop, BM_SETCHECK, settings.autoCrop ? BST_CHECKED : BST_UNCHECKED, 0);
    PdfRotateSyncDirectionChecks(dlg);
    SendMessageW(dlg->hwndFlipH, BM_SETCHECK, settings.flipH ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(dlg->hwndFlipV, BM_SETCHECK, settings.flipV ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(dlg->hwndManualCrop, BM_SETCHECK, settings.manualCrop ? BST_CHECKED : BST_UNCHECKED, 0);
    dlg->cropUiSync = true;
    SendMessageW(dlg->hwndCropRatio, CB_SETCURSEL, settings.crop.ratioMode, 0);
    dlg->cropUiSync = false;
    PdfRotateSyncCrop(dlg);
}

static void PdfRotateNavigate(PdfRotatePagesDialog* dlg, int step, int requested = 0) {
    Vec<int> pages;
    if (!PdfRotateTargetPages(dlg, pages)) return;
    int index = -1;
    for (int i = 0; i < pages.Size(); i++) {
        if (pages[i] == dlg->currentPageNo) index = i;
    }
    int next = requested ? requested : pages[limitValue(index < 0 ? 0 : index + step, 0, pages.Size() - 1)];
    if (next == dlg->currentPageNo || !pages.Contains(next)) return;
    PdfRotateStopHold(dlg);
    if (dlg->dragging) {
        dlg->dragging = false;
        ReleaseCapture();
    }
    dlg->currentPageNo = next;
    dlg->panX = dlg->panY = 0;
    PdfRotateLoadPreview(dlg);
    PdfRotateSyncControls(dlg);
}

static void PdfRotatePagesUpdateUi(PdfRotatePagesDialog* dlg) {
    Vec<int> targets;
    bool rangeValid = PdfRotateTargetPages(dlg, targets);
    bool specified = SendMessageW(dlg->hwndSpecified, BM_GETCHECK, 0, 0) == BST_CHECKED;
    TempStr rangeText = specified ? HwndGetTextTemp(dlg->hwndPagesEdit) : nullptr;
    if (rangeText) str::TrimWSInPlace(rangeText, str::TrimOpt::Both);
    bool awaitingRange = specified && str::IsEmpty(rangeText);
    bool useShared = rangeValid && targets.Size() > 1 && !dlg->individual;
    bool modeChanged = useShared != dlg->useShared;
    dlg->useShared = useShared;
    int previewIndex = -1;
    for (int i = 0; i < targets.Size(); i++)
        if (targets[i] == dlg->currentPageNo) previewIndex = i;
    if (rangeValid && previewIndex < 0) {
        PdfRotateNavigate(dlg, 0);
        previewIndex = 0;
    }
    if (modeChanged) PdfRotateSyncControls(dlg);
    PdfRotateSyncCrop(dlg);
    EnableWindow(dlg->hwndPreviewPrev, rangeValid && previewIndex > 0);
    EnableWindow(dlg->hwndPreviewNext, rangeValid && previewIndex + 1 < targets.Size());
    EnableWindow(dlg->hwndPreviewPage, rangeValid);
    EnableWindow(dlg->hwndCropRatio, PdfRotateSettings(dlg).manualCrop && dlg->gdiPreview);
    EnableWindow(dlg->hwndIndividual, rangeValid && targets.Size() > 1);
    dlg->cropUiSync = true;
    if (GetFocus() != dlg->hwndPreviewPage)
        SetWindowTextA(dlg->hwndPreviewPage, str::FormatTemp("%d", dlg->currentPageNo));
    bool allPages = SendMessageW(dlg->hwndAllPages, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const char* scope = allPages ? _TRA("All pages") : specified ? _TRA("Specified Pages") : _TRA("Single page");
    const char* status = awaitingRange      ? ""
                         : !rangeValid      ? _TRA("Invalid page range.")
                         : !dlg->gdiPreview ? _TRA("Unable to load page.")
                                            : str::FormatTemp(_TRA("Preview  %d / %d   -   %s"), previewIndex + 1,
                                                              targets.Size(), scope);
    HwndSetText(dlg->hwndPreviewStatus, status);
    dlg->cropUiSync = false;

    EnableWindow(dlg->hwndPagesEdit, specified);
    bool changed = false;
    if (rangeValid && dlg->angleValid && PdfRotateSourceIsCurrent(dlg)) {
        for (int pageNo : targets) {
            if (PdfRotateHasChanges(dlg, pageNo)) {
                changed = true;
                break;
            }
        }
    }
    EnableWindow(dlg->hwndRotateBtn, changed);
}

static void PdfRotateCloseDialog(PdfRotatePagesDialog* dlg) {
    HWND hwnd = dlg->hwnd;
    HWND owner = IsMainWindowValid(dlg->win) ? dlg->win->hwndFrame : nullptr;
    HWND canvas = owner ? dlg->win->hwndCanvas : nullptr;
    bool restoreFocus = GetForegroundWindow() == hwnd && owner && IsWindowVisible(owner) && IsWindowEnabled(owner);
    // Activate the owner before destroying its active popup, so Windows does not
    // choose another application's window as the next foreground window.
    if (restoreFocus) {
        SetForegroundWindow(owner);
        SetActiveWindow(owner);
    }
    DestroyWindow(hwnd);
    if (restoreFocus && GetForegroundWindow() == owner && IsWindow(canvas)) {
        SetFocus(canvas);
    }
}

struct PdfRotatePageEdit {
    int pageNo;
    float angle;
    bool flipH = false;
    bool flipV = false;
    bool autoCrop = false;
    bool manualCrop = false;
    RectF crop;
};

struct PdfRotateApplyJob {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    bool ownerWasEnabled = false;
    bool wasPaused = false;
    MainWindow* win = nullptr;
    WindowTab* tab = nullptr;
    DisplayModel* dm = nullptr;
    EngineBase* engine = nullptr;
    Vec<PdfRotatePageEdit> edits;
    ScrollState scroll;
    int changed = 0;
    ~PdfRotateApplyJob() { engine->Release(); }
};

static void PdfRotateApplyFinished(PdfRotateApplyJob* job) {
    AutoDelete cleanup(job);
    if (!IsMainWindowValid(job->win)) return;
    MainWindow* win = job->win;
    WindowTab* tab = win->CurrentTab();
    if (tab != job->tab || tab->AsFixed() != job->dm) return;
    DisplayModel* dm = job->dm;
    EngineBase* engine = job->engine;
    auto* dlg = IsWindow(job->hwnd) ? (PdfRotatePagesDialog*)GetWindowLongPtrW(job->hwnd, GWLP_USERDATA) : nullptr;
    dm->pauseRendering = job->wasPaused;
    if (job->ownerWasEnabled) EnableWindow(job->owner, TRUE);
    if (dlg) {
        dlg->applying = false;
        EnableWindow(job->hwnd, TRUE);
    }
    if (!job->changed) {
        if (dlg) {
            PdfRotatePagesUpdateUi(dlg);
            MessageBoxWarning(job->hwnd, _TRA("Nothing to change."), _TRA("Manually Adjust Pages"));
        } else {
            MessageBoxWarning(job->owner, _TRA("Nothing to change."), _TRA("Manually Adjust Pages"));
        }
        dm->RenderVisibleParts();
        return;
    }
    // Keep the PDF changes in the live engine. The normal save/close pipeline
    // owns writing them to disk and offers Save / Discard / Cancel on close.
    EngineMupdfSetPdfTocModified(engine, true);
    tab->askedToSaveAnnotations = false;
    if (gRenderCache) {
        gRenderCache->FreeForDisplayModel(dm);
    }
    for (const auto& edit : job->edits) {
        PageInfo* pi = dm->GetPageInfo(edit.pageNo);
        if (pi) {
            pi->state = PageInfoState::Unknown;
            pi->_mediaBox = {};
            pi->contentBox = {};
            pi->failedToRender = false;
            pi->renderFailCount = 0;
        }
    }
    dm->Relayout(dm->GetZoomVirtual(), dm->GetRotation());
    dm->SetScrollState(job->scroll);
    if (dlg) PdfRotateCloseDialog(dlg);
    SidebarThumbsOnPageGeometryChanged(win);
    win->RedrawAll(true);
    ToolbarUpdateStateForWindow(win, false);
}

static void PdfRotateApplyWorker(PdfRotateApplyJob* job) {
    if (gRenderCache) gRenderCache->WaitForRenderingComplete(job->dm);
    for (const auto& edit : job->edits) {
        if (EngineMupdfAdjustPageView(job->engine, edit.pageNo, edit.angle, edit.flipH, edit.flipV, edit.autoCrop,
                                      edit.manualCrop ? &edit.crop : nullptr)) {
            job->changed++;
        }
    }
    uitask::Post(MkFunc0<PdfRotateApplyJob>(PdfRotateApplyFinished, job), "PdfRotateApplyFinished");
}

static PdfRotateApplyJob* NewPdfRotateApplyJob(MainWindow* win, WindowTab* tab, DisplayModel* dm) {
    // Release UI references to page annotations before the engine resets its cache.
    EndFreeTextInPlaceEditForTab(tab, true);
    CloseAndDeleteEditAnnotationsWindow(tab);
    tab->selectedAnnotation = nullptr;
    tab->didScrollToSelectedAnnotation = false;
    ClearPdfMarkupOverlays(tab);
    win->DeleteToolTip();

    auto* job = new PdfRotateApplyJob;
    job->owner = win->hwndFrame;
    job->ownerWasEnabled = IsWindowEnabled(job->owner);
    job->win = win;
    job->tab = tab;
    job->dm = dm;
    job->engine = dm->GetEngine();
    job->engine->AddRef();
    job->scroll = dm->GetScrollState();
    job->wasPaused = dm->pauseRendering;
    return job;
}

static void StartPdfRotateApply(PdfRotateApplyJob* job) {
    job->dm->pauseRendering = true;
    EnableWindow(job->owner, FALSE);
    if (job->hwnd) EnableWindow(job->hwnd, FALSE);
    if (gRenderCache) gRenderCache->CancelRendering(job->dm);
    HANDLE worker = StartThread(MkFunc0<PdfRotateApplyJob>(PdfRotateApplyWorker, job), "PdfRotateApply");
    if (worker) {
        CloseHandle(worker);
    } else {
        PdfRotateApplyFinished(job);
    }
}

static void RotatePdfPagesBy(MainWindow* win, const Vec<int>& selectedPages, float angle) {
    WindowTab* tab = win->CurrentTab();
    DisplayModel* dm = tab ? tab->AsFixed() : nullptr;
    if (!dm || !EngineMupdfCanAdjustPageView(dm->GetEngine())) return;
    Vec<int> pages;
    for (int pageNo : selectedPages) {
        if (dm->ValidPageNo(pageNo)) pages.Append(pageNo);
    }
    if (pages.IsEmpty() && dm->ValidPageNo(dm->CurrentPageNo())) pages.Append(dm->CurrentPageNo());
    if (pages.IsEmpty()) return;

    auto* job = NewPdfRotateApplyJob(win, tab, dm);
    for (int pageNo : pages) job->edits.Append({pageNo, angle});
    StartPdfRotateApply(job);
}

void RotatePdfPagesLeft(MainWindow* win, const Vec<int>& selectedPages) {
    RotatePdfPagesBy(win, selectedPages, -90.f);
}

void RotatePdfPagesRight(MainWindow* win, const Vec<int>& selectedPages) {
    RotatePdfPagesBy(win, selectedPages, 90.f);
}

static void PdfRotatePagesDoIt(PdfRotatePagesDialog* dlg) {
    if (dlg->applying) return;
    if (!dlg->angleValid || !PdfRotateSourceIsCurrent(dlg)) {
        MessageBoxWarning(dlg->hwnd, _TRA("Check the angle and reopen this dialog if the document has changed."),
                          _TRA("Manually Adjust Pages"));
        return;
    }
    Vec<int> pageNos;
    if (!PdfRotateTargetPages(dlg, pageNos)) {
        MessageBoxWarning(dlg->hwnd, _TRA("Invalid page range."), _TRA("Manually Adjust Pages"));
        return;
    }
    Vec<PdfRotatePageEdit> edits;
    StrBuilder badPages;
    bool changed = false;
    for (int pageNo : pageNos) {
        bool pageChanged = PdfRotateHasChanges(dlg, pageNo);
        if (!dlg->useShared && !pageChanged) continue;
        changed |= pageChanged;
        const auto& settings = PdfRotateSettings(dlg, pageNo);
        PdfRotatePageEdit edit{pageNo, (float)settings.angle.TotalAngle(), settings.flipH, settings.flipV};
        edit.autoCrop = PdfRotateUsesAutoCrop(settings, EngineMupdfGetPageDeskewDeg(dlg->sourceEngine, pageNo));
        edit.manualCrop = settings.manualCrop && settings.crop.initialized;
        if (edit.manualCrop) {
            float w, h;
            if (!PdfRotatePageSize(dlg, pageNo, &w, &h)) {
                MessageBoxWarning(dlg->hwnd, _TRA("Unable to load page."), _TRA("Manually Adjust Pages"));
                return;
            }
            const auto& box = settings.crop.box;
            edit.crop = {box.x / w, box.y / h, box.w / w, box.h / h};
            PdfAdjustmentCropBounds normalized{};
            if (!PdfAdjustmentCropFits(box, w, h) ||
                !PdfAdjustmentManualCrop(0, 0, 1, 1, edit.crop.x, edit.crop.y, edit.crop.dx, edit.crop.dy,
                                         &normalized)) {
                if (badPages.Size()) badPages.Append(", ");
                badPages.Append(str::FormatTemp("%d", pageNo));
            }
            edit.manualCrop = PdfRotateCropChangesPage(box, w, h);
        }
        edits.Append(edit);
    }
    if (badPages.Size()) {
        MessageBoxWarning(dlg->hwnd, str::FormatTemp(_TRA("Crop area outside page: %s"), badPages.Get()),
                          _TRA("Manually Adjust Pages"));
        return;
    }
    if (!changed) return;

    MainWindow* win = dlg->win;
    WindowTab* tab = win->CurrentTab();
    DisplayModel* dm = tab ? tab->AsFixed() : nullptr;
    if (!dm || !dm->GetEngine()) {
        return;
    }

    auto* job = NewPdfRotateApplyJob(win, tab, dm);
    job->hwnd = dlg->hwnd;
    job->edits = edits;
    dlg->applying = true;
    HwndSetText(dlg->hwndPreviewStatus, _TRA("Applying changes…"));
    StartPdfRotateApply(job);
}

// 96-DPI logical pixels -> this window's DPI. Do not call DpiScale(hwnd): during
// WM_DPICHANGED, GetDpiForWindow / the monitor under the window can still be the old one.
static int PdfRotatePx(int logicalPx, int dpi) {
    if (dpi <= 0) {
        dpi = 96;
    }
    return MulDiv(logicalPx, dpi, 96);
}

static void PdfRotatePagesMoveChild(HWND hwnd, int x, int y, int dx, int dy) {
    if (!hwnd) {
        return;
    }
    SetWindowPos(hwnd, nullptr, x, y, dx, dy, SWP_NOZORDER | SWP_NOACTIVATE);
}

// Client size in, outer size out. Caption + frame change with DPI; a fixed
// +32px fudge is shorter than the real non-client area on many monitors.
static Size PdfRotatePagesOuterSize(HWND hwnd, int dpi, int clientDx, int clientDy) {
    RECT rc = {0, 0, clientDx, clientDy};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    DWORD exStyle = WS_EX_DLGMODALFRAME;
    if (hwnd) {
        style = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE);
        exStyle = (DWORD)GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | WS_EX_DLGMODALFRAME;
    }
    // The caption is drawn inside the client area; retain only resize borders.
    style &= ~WS_CAPTION;

    using SigAdjustWindowRectExForDpi = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
    static SigAdjustWindowRectExForDpi pfnAdjust = nullptr;
    static bool triedAdjust = false;
    if (!triedAdjust) {
        triedAdjust = true;
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32) {
            pfnAdjust = (SigAdjustWindowRectExForDpi)GetProcAddress(user32, "AdjustWindowRectExForDpi");
        }
    }
    BOOL ok = FALSE;
    if (pfnAdjust && dpi > 0) {
        ok = pfnAdjust(&rc, style, FALSE, exStyle, (UINT)dpi);
    }
    if (!ok) {
        AdjustWindowRectEx(&rc, style, FALSE, exStyle);
    }
    return {rc.right - rc.left, rc.bottom - rc.top};
}

// One layout at every window size: preview on the left, scrollable controls on the right.
static LRESULT CALLBACK PdfRotateSidebarProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto* dlg = (PdfRotatePagesDialog*)data;
    switch (msg) {
        case WM_COMMAND:
        case WM_NOTIFY:
        case WM_DRAWITEM:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORLISTBOX:
        case WM_MOUSEWHEEL:
            return SendMessageW(dlg->hwnd, msg, wp, lp);
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(dc, &rc, dlg->bgBrush);
            COLORREF panel = AppDialogPanelBackgroundColor();
            COLORREF text = ThemeWindowTextColor();
            auto subtle = [](int bg, int fg) { return (bg * 88 + fg * 12) / 100; };
            COLORREF divider = RGB(subtle(GetRValue(panel), GetRValue(text)), subtle(GetGValue(panel), GetGValue(text)),
                                   subtle(GetBValue(panel), GetBValue(text)));
            HPEN pen = CreatePen(PS_SOLID, 1, divider);
            HGDIOBJ old = SelectObject(dc, pen);
            for (int y : dlg->separatorY) {
                y -= dlg->sidebarRc.top;
                MoveToEx(dc, 0, y, nullptr);
                LineTo(dc, rc.right, y);
            }
            SelectObject(dc, old);
            DeleteObject(pen);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, PdfRotateSidebarProc, id);
            break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static Size PdfRotatePagesLayout(PdfRotatePagesDialog* dlg, int dpi, bool fitClient = false) {
    if (!dlg || !dlg->hwnd) return {};
    HWND hwnd = dlg->hwnd;
    int pad = PdfRotatePx(16, dpi);
    int gap = PdfRotatePx(5, dpi);
    int titleH = PdfRotatePx(32, dpi);
    int sideW = PdfRotatePx(350, dpi);
    int clientW = PdfRotatePx(1040, dpi);
    int clientH = PdfRotatePx(680, dpi);
    if (fitClient) {
        Rect client = ClientRect(hwnd);
        clientW = client.dx;
        clientH = client.dy;
    }
    int rowH = std::max(PdfRotatePx(28, dpi), HwndMeasureText(hwnd, "Xg", dlg->hFont).dy + gap);
    int buttonW = PdfRotatePx(46, dpi);
    PdfRotatePagesMoveChild(dlg->hwndMinimize, clientW - buttonW * 3, 0, buttonW, titleH);
    PdfRotatePagesMoveChild(dlg->hwndMaximize, clientW - buttonW * 2, 0, buttonW, titleH);
    PdfRotatePagesMoveChild(dlg->hwndClose, clientW - buttonW, 0, buttonW, titleH);
    int x = clientW - sideW - pad;
    int top = titleH + pad;
    int footer = clientH - pad - rowH;
    dlg->previewRc = {pad, top, x - pad, clientH - pad - rowH - gap};
    int navY = clientH - pad - rowH;
    int navW = PdfRotatePx(32, dpi), pageW = PdfRotatePx(52, dpi);
    int navGap = PdfRotatePx(8, dpi);
    int navH = HwndMeasureText(hwnd, "Xg", dlg->hFont).dy + PdfRotatePx(8, dpi);
    int controlY = navY + (rowH - navH) / 2;
    PdfRotatePagesMoveChild(dlg->hwndPreviewPrev, pad, controlY, navW, navH);
    dlg->previewPageRc = {pad + navW + navGap, controlY, pad + navW + navGap + pageW, controlY + navH};
    int fieldInset = PdfRotatePx(4, dpi);
    int textH = HwndMeasureText(hwnd, "Xg", dlg->hFont).dy;
    PdfRotatePagesMoveChild(dlg->hwndPreviewPage, pad + navW + navGap + fieldInset, controlY + (navH - textH) / 2,
                            pageW - fieldInset * 2, textH);
    PdfRotatePagesMoveChild(dlg->hwndPreviewNext, pad + navW + pageW + 2 * navGap, controlY, navW, navH);
    int statusX = pad + 2 * navW + pageW + 2 * navGap + PdfRotatePx(16, dpi);
    PdfRotatePagesMoveChild(dlg->hwndPreviewStatus, statusX, navY, std::max(1, x - pad - statusX), rowH);
    int tool = PdfRotatePx(32, dpi);
    PdfRotatePagesMoveChild(dlg->hwndZoomIn, pad + gap, top + gap, tool, tool);
    PdfRotatePagesMoveChild(dlg->hwndZoomOut, pad + gap * 2 + tool, top + gap, tool, tool);
    // Deskew stays fixed above the scrollable auxiliary settings.
    int fixedY = top;
    PdfRotatePagesMoveChild(dlg->hwndAny, x, fixedY, sideW, rowH);
    fixedY += rowH + gap;
    int editW = PdfRotatePx(82, dpi), spinW = PdfRotatePx(18, dpi);
    int groupX = x + sideW - editW - spinW;
    int editH = HwndMeasureText(hwnd, "Xg", dlg->hFont).dy + PdfRotatePx(6, dpi);
    PdfRotatePagesMoveChild(dlg->hwndSlider, x, fixedY, sideW - editW - spinW - gap, rowH);
    // The native track sits above the slider window's vertical midpoint.
    // Align the field and spinner to the actual track, including at higher DPI.
    RECT channel{};
    SendMessageW(dlg->hwndSlider, TBM_GETCHANNELRECT, 0, (LPARAM)&channel);
    int trackY = channel.bottom > channel.top ? (channel.top + channel.bottom) / 2 : rowH / 2;
    int editY = fixedY + trackY - editH / 2;
    dlg->angleGroupRc = {groupX, editY, groupX + editW, editY + editH};
    int inset = std::max(1, PdfRotatePx(2, dpi));
    PdfRotatePagesMoveChild(dlg->hwndAngleEdit, groupX + inset, editY + inset, editW - inset * 2, editH - inset * 2);
    PdfRotatePagesMoveChild(dlg->hwndAngleSpin, groupX + editW, editY, spinW, editH);
    ShowWindow(dlg->hwndAngleMinus, SW_HIDE);
    ShowWindow(dlg->hwndAnglePlus, SW_HIDE);
    ShowWindow(dlg->hwndDegLabel, SW_HIDE);
    fixedY += rowH + gap;
    int hintH = dlg->angleValid ? 0 : rowH;
    PdfRotatePagesMoveChild(dlg->hwndAngleHint, x, fixedY, sideW, hintH);
    fixedY += hintH + gap;
    auto autoCropText = HwndGetTextTemp(dlg->hwndAutoCrop);
    int autoCropH = HwndMeasureTextWrapped(hwnd, autoCropText, dlg->hFont, sideW - PdfRotatePx(28, dpi)).dy;
    autoCropH = std::max(rowH, autoCropH + gap);
    PdfRotatePagesMoveChild(dlg->hwndAutoCrop, x, fixedY, sideW, autoCropH);
    top = fixedY + autoCropH + gap * 2;
    int contentH = 12 * (rowH + gap) + gap * 3;
    int viewportH = std::max(1, footer - gap - top);
    dlg->sidebarRc = {x, top, x + sideW, top + viewportH};
    dlg->sidebarMax = std::max(0, contentH - viewportH);
    dlg->sidebarPos = limitValue(dlg->sidebarPos, 0, dlg->sidebarMax);
    int barW = PdfRotatePx(16, dpi);
    int w = sideW - (dlg->sidebarMax ? barW + gap : 0);
    int y = top - dlg->sidebarPos;
    PdfRotatePagesMoveChild(dlg->hwndSidebarPanel, x, top, w, viewportH);
    auto move = [&](HWND child, int px, int py, int width, int height) {
        SetWindowPos(child, nullptr, px - x, py - top, width,
                     child == dlg->hwndCropRatio ? PdfRotatePx(180, dpi) : height,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOREDRAW);
    };
    move(dlg->hwndRotationTitle, x, y, w, rowH);
    y += rowH + gap;
    int third = w / 3;
    move(dlg->hwndLeft90, x, y, third - gap / 2, rowH);
    move(dlg->hwndRight90, x + third, y, third - gap / 2, rowH);
    move(dlg->hwnd180, x + third * 2, y, w - third * 2, rowH);
    y += rowH + gap * 2;
    dlg->separatorY[0] = y - gap;
    move(dlg->hwndFlipTitle, x, y, w, rowH);
    y += rowH + gap;
    move(dlg->hwndFlipH, x, y, w / 2, rowH);
    move(dlg->hwndFlipV, x + w / 2, y, w - w / 2, rowH);
    y += rowH + gap * 2;
    dlg->separatorY[1] = y - gap;
    move(dlg->hwndCropTitle, x, y, w, rowH);
    y += rowH + gap;
    move(dlg->hwndManualCrop, x, y, w, rowH);
    y += rowH + gap;
    move(dlg->hwndCropRatio, x, y, w, rowH);
    y += rowH + gap * 2;
    dlg->separatorY[2] = y - gap;
    move(dlg->hwndApplyToLabel, x, y, w, rowH);
    y += rowH + gap;
    move(dlg->hwndIndividual, x, y, w, rowH);
    y += rowH + gap;
    move(dlg->hwndCurrentPage, x, y, w, rowH);
    y += rowH + gap;
    move(dlg->hwndAllPages, x, y, w, rowH);
    y += rowH + gap;
    int specifiedW = std::max(PdfRotatePx(90, dpi), ButtonGetIdealSize(dlg->hwndSpecified).dx);
    move(dlg->hwndSpecified, x, y, specifiedW, rowH);
    move(dlg->hwndPagesEdit, x + specifiedW + gap, y, std::max(1, w - specifiedW - gap), rowH);
    int applyW = std::max(PdfRotatePx(82, dpi), ButtonGetIdealSize(dlg->hwndRotateBtn).dx);
    int cancelW = std::max(PdfRotatePx(82, dpi), ButtonGetIdealSize(dlg->hwndCancelBtn).dx);
    // Windows commit row, left to right: Apply, then Cancel at the right edge.
    int right = x + sideW;
    PdfRotatePagesMoveChild(dlg->hwndCancelBtn, right - cancelW, footer, cancelW, rowH);
    PdfRotatePagesMoveChild(dlg->hwndRotateBtn, right - cancelW - gap - applyW, footer, applyW, rowH);
    PdfRotatePagesMoveChild(dlg->hwndSidebarScroll, clientW - pad - barW, top, barW, viewportH);
    SCROLLINFO si{sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS};
    si.nMax = contentH - 1;
    si.nPage = viewportH;
    si.nPos = dlg->sidebarPos;
    SetScrollInfo(dlg->hwndSidebarScroll, SB_CTL, &si, TRUE);
    ShowWindow(dlg->hwndSidebarScroll, dlg->sidebarMax ? SW_SHOWNA : SW_HIDE);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    return PdfRotatePagesOuterSize(hwnd, dpi, clientW, clientH);
}

// theme-adaptive control colors: the brush returned here fills the control
// background, so statics/radios sit on the window background while the pages
// edit gets the recessed control background. darkmodelib subclasses (dark
// themes) intercept these messages first and fall through when disabled,
// so this is the single source of truth for the light themes.
static LRESULT PdfRotatePagesColorControl(PdfRotatePagesDialog* dlg, HDC dc, HWND control) {
    bool edit = control == dlg->hwndPreviewPage || control == dlg->hwndPagesEdit || control == dlg->hwndAngleEdit ||
                control == dlg->hwndDegLabel;
    if (control == dlg->hwndPreviewPage) {
        SetTextColor(dc, IsWindowEnabled(control) ? ThemeWindowTextColor() : ThemeWindowTextDisabledColor());
        SetBkColor(dc, ThemeChromeBackgroundColor());
        SetDCBrushColor(dc, ThemeChromeBackgroundColor());
        return (LRESULT)GetStockObject(DC_BRUSH);
    }
    COLORREF text = ThemeWindowTextColor();
    if (!IsWindowEnabled(control)) {
        text = ThemeWindowTextDisabledColor();
    }
    SetTextColor(dc, text);
    bool controlFill = edit && IsWindowEnabled(control);
    SetBkColor(dc, controlFill ? ThemeWindowControlBackgroundColor() : AppDialogPanelBackgroundColor());
    return (LRESULT)(controlFill ? dlg->ctrlBrush : dlg->bgBrush);
}

static void PdfRotatePreviewZoom(PdfRotatePagesDialog* dlg, float factor, POINT anchor) {
    float next = limitValue(dlg->previewZoom * factor, 0.25f, 16.f);
    float ratio = next / dlg->previewZoom;
    float x = anchor.x - (dlg->previewRc.left + dlg->previewRc.right) * 0.5f;
    float y = anchor.y - (dlg->previewRc.top + dlg->previewRc.bottom) * 0.5f;
    dlg->panX = x - (x - dlg->panX) * ratio;
    dlg->panY = y - (y - dlg->panY) * ratio;
    dlg->previewZoom = next;
    EnableWindow(dlg->hwndZoomIn, next < 16.f);
    EnableWindow(dlg->hwndZoomOut, next > .25f);
    PdfRotatePagesLayout(dlg, DpiGet(dlg->hwnd), true);
    PdfRotateInvalidatePreview(dlg);
    SetTimer(dlg->hwnd, 1, 150, nullptr);
}

static void PdfRotateStopHold(PdfRotatePagesDialog* dlg) {
    HWND button = dlg->holdButton;
    dlg->holdButton = nullptr;
    KillTimer(dlg->hwnd, 2);
    if (button) {
        SendMessageW(button, BM_SETSTATE, FALSE, 0);
        if (GetCapture() == button) ReleaseCapture();
    }
}

static LRESULT CALLBACK PdfRotateFineButtonProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                                DWORD_PTR data) {
    auto* dlg = (PdfRotatePagesDialog*)data;
    if (msg == WM_LBUTTONDOWN && IsWindowEnabled(hwnd)) {
        PdfRotateStopHold(dlg);
        SetFocus(hwnd);
        if (!dlg->angleValid || !PdfRotateSourceIsCurrent(dlg)) return 0;
        dlg->holdDirection = GetDlgCtrlID(hwnd) == idRotateAnglePlus ? 1 : -1;
        PdfRotateSetAngle(dlg, PdfRotateSettings(dlg).angle.deskew + dlg->holdDirection * 0.05, true, true);
        PdfRotatePagesUpdateUi(dlg);
        dlg->holdBase = PdfRotateSettings(dlg).angle.deskew;
        dlg->holdStart = GetTickCount64();
        dlg->holdButton = hwnd;
        SetCapture(hwnd);
        SendMessageW(hwnd, BM_SETSTATE, TRUE, 0);
        SetTimer(dlg->hwnd, 2, 16, nullptr);
        return 0;
    }
    if (msg == WM_MOUSEMOVE && dlg->holdButton == hwnd) {
        POINT pt{(short)LOWORD(lp), (short)HIWORD(lp)};
        RECT client{};
        GetClientRect(hwnd, &client);
        // Moving outside cancels this press; reentry requires another press.
        if (!PtInRect(&client, pt)) PdfRotateStopHold(dlg);
        return 0;
    }
    if (msg == WM_LBUTTONUP && dlg->holdButton == hwnd) {
        PdfRotateStopHold(dlg);
        return 0;
    }
    if (msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE || msg == WM_KILLFOCUS || (msg == WM_ENABLE && !wp) ||
        msg == WM_NCDESTROY) {
        if (dlg->holdButton == hwnd) PdfRotateStopHold(dlg);
        if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, PdfRotateFineButtonProc, id);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void PdfRotateClearIconCache(PdfRotatePagesDialog* dlg) {
    for (auto& icons : dlg->iconCache) {
        for (auto& bitmap : icons) {
            DeleteObject(bitmap);
            bitmap = nullptr;
        }
    }
}

static LRESULT CALLBACK PdfRotateIconButtonProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEMOVE) {
        if (!GetPropW(hwnd, L"PdfRotateHot")) {
            SetPropW(hwnd, L"PdfRotateHot", (HANDLE)1);
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&track);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    } else if (msg == WM_MOUSELEAVE || msg == WM_NCDESTROY) {
        RemovePropW(hwnd, L"PdfRotateHot");
        InvalidateRect(hwnd, nullptr, FALSE);
        if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, PdfRotateIconButtonProc, id);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void PdfRotateDrawIconButtonContent(PdfRotatePagesDialog* dlg, DRAWITEMSTRUCT* item) {
    int id = item->CtlID;
    Rect r(item->rcItem.left, item->rcItem.top, item->rcItem.right - item->rcItem.left,
           item->rcItem.bottom - item->rcItem.top);
    bool hot = GetPropW(item->hwndItem, L"PdfRotateHot") != nullptr;
    bool pressed = (item->itemState & ODS_SELECTED) != 0;
    if (id >= idRotateMinimize && id <= idRotateClose) {
        CaptionSysButtonKind kind = id == idRotateMinimize ? CaptionSysButtonKind::Minimize
                                    : id == idRotateClose  ? CaptionSysButtonKind::Close
                                    : IsZoomed(dlg->hwnd)  ? CaptionSysButtonKind::Restore
                                                           : CaptionSysButtonKind::Maximize;
        DrawCaptionSysButton(item->hDC, kind, r, ThemeChromeBackgroundColor(), ThemeWindowTextColor(),
                             DpiScale(dlg->hwnd, 10), hot, pressed, GetActiveWindow() == dlg->hwnd);
        return;
    }
    bool disabled = (item->itemState & ODS_DISABLED) != 0;
    COLORREF color = disabled ? ThemeWindowTextDisabledColor() : ThemeWindowTextColor();
    bool navigation = id == idRotatePreviewPrev || id == idRotatePreviewNext;
    COLORREF base = navigation ? AppDialogPanelBackgroundColor() : PdfRotateWorkspaceColor();
    bool zoom = id == idRotateZoomIn || id == idRotateZoomOut;
    if (zoom) {
        // Render clean preview pixels directly; never copy a buffer that could
        // already contain an alpha-blended icon from a previous frame.
        POINT origin{};
        MapWindowPoints(item->hwndItem, dlg->hwnd, &origin, 1);
        HDC background = CreateCompatibleDC(item->hDC);
        HBITMAP pixels = CreateCompatibleBitmap(item->hDC, r.dx, r.dy);
        if (background && pixels) {
            HGDIOBJ old = SelectObject(background, pixels);
            PdfRotatePaintPreview(dlg, background, origin);
            BitBlt(item->hDC, 0, 0, r.dx, r.dy, background, 0, 0, SRCCOPY);
            SelectObject(background, old);
        }
        DeleteObject(pixels);
        DeleteDC(background);
    } else {
        HBRUSH clear = CreateSolidBrush(base);
        FillRect(item->hDC, &item->rcItem, clear);
        DeleteObject(clear);
    }
    if (!zoom && !disabled && (hot || pressed)) {
        HBRUSH brush = CreateSolidBrush(AccentColor(base, pressed ? 12 : 6));
        HGDIOBJ oldBrush = SelectObject(item->hDC, brush);
        HGDIOBJ oldPen = SelectObject(item->hDC, GetStockObject(NULL_PEN));
        int radius = DpiScale(dlg->hwnd, 6);
        RoundRect(item->hDC, r.x, r.y, r.Right(), r.Bottom(), radius, radius);
        SelectObject(item->hDC, oldBrush);
        SelectObject(item->hDC, oldPen);
        DeleteObject(brush);
    }
    int dpi = DpiGet(dlg->hwnd);
    if (dlg->iconCacheDpi != dpi || dlg->iconCacheEpoch != ThemeEpoch()) {
        PdfRotateClearIconCache(dlg);
        dlg->iconCacheDpi = dpi;
        dlg->iconCacheEpoch = ThemeEpoch();
    }
    int index = id == idRotateZoomIn ? 0 : id == idRotateZoomOut ? 1 : id == idRotatePreviewPrev ? 2 : 3;
    int state = disabled ? 3 : pressed ? 2 : hot ? 1 : 0;
    int size = DpiScale(dlg->hwnd, 18);
    HDC memory = CreateCompatibleDC(item->hDC);
    HBITMAP& bitmap = dlg->iconCache[index][state];
    const TbIcon icons[] = {TbIcon::ZoomIn, TbIcon::ZoomOut, TbIcon::PagePrev, TbIcon::PageNext};
    if (!bitmap) bitmap = CreateSvgIconAlphaBitmap(size, icons[index], color);
    int ix = (r.dx - size) / 2;
    if (bitmap && memory) {
        HGDIOBJ old = SelectObject(memory, bitmap);
        BLENDFUNCTION blend{AC_SRC_OVER, 0, (BYTE)(zoom && pressed ? 150 : zoom && hot ? 210 : 255), AC_SRC_ALPHA};
        int offset = 0;
        AlphaBlend(item->hDC, ix + offset, (r.dy - size) / 2 + offset, size, size, memory, 0, 0, size, size, blend);
        SelectObject(memory, old);
    }
    DeleteDC(memory);
}

// Render a complete slider frame independently of transparent-parent custom
// draw. The native control still owns geometry, hit testing and input handling.
// Present the background, icon and label together, without exposing the clear
// between frames when the scroll container invalidates its children.
static void PdfRotateDrawIconButton(PdfRotatePagesDialog* dlg, DRAWITEMSTRUCT* item) {
    int w = item->rcItem.right - item->rcItem.left, h = item->rcItem.bottom - item->rcItem.top;
    HDC dc = CreateCompatibleDC(item->hDC);
    HBITMAP bitmap = CreateCompatibleBitmap(item->hDC, w, h);
    if (!dc || !bitmap) {
        DeleteDC(dc);
        DeleteObject(bitmap);
        PdfRotateDrawIconButtonContent(dlg, item);
        return;
    }
    HGDIOBJ old = SelectObject(dc, bitmap);
    DRAWITEMSTRUCT frame = *item;
    frame.hDC = dc;
    frame.rcItem = {0, 0, w, h};
    PdfRotateDrawIconButtonContent(dlg, &frame);
    BitBlt(item->hDC, item->rcItem.left, item->rcItem.top, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

static void PdfRotatePaintSlider(HWND hwnd, HDC dc, PdfRotatePagesDialog* dlg) {
    RECT client{}, channel{}, thumb{};
    GetClientRect(hwnd, &client);
    SendMessageW(hwnd, TBM_GETCHANNELRECT, 0, (LPARAM)&channel);
    SendMessageW(hwnd, TBM_GETTHUMBRECT, 0, (LPARAM)&thumb);
    FillRect(dc, &client, dlg->bgBrush);
    int inset = DpiScale(hwnd, 2);
    InflateRect(&thumb, -inset, -inset);
    int centerY = (channel.top + channel.bottom) / 2;
    channel.top = centerY - DpiScale(hwnd, 1);
    channel.bottom = centerY + DpiScale(hwnd, 1);
    COLORREF panel = AppDialogPanelBackgroundColor();
    ScopedGdiObj<HBRUSH> rail(CreateSolidBrush(AccentColor(panel, 30)));
    FillRect(dc, &channel, rail);
    POINT pt{};
    GetCursorPos(&pt);
    ScreenToClient(hwnd, &pt);
    int state = !IsWindowEnabled(hwnd) ? TUS_DISABLED
                : GetCapture() == hwnd ? TUS_PRESSED
                : PtInRect(&thumb, pt) ? TUS_HOT
                : GetFocus() == hwnd   ? TUS_FOCUSED
                                       : TUS_NORMAL;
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
static LRESULT CALLBACK PdfRotateSliderProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto* dlg = (PdfRotatePagesDialog*)data;
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        Rect client = ClientRect(hwnd);
        if (client.dx > 0 && client.dy > 0) {
            DoubleBuffer buffer(hwnd, client);
            PdfRotatePaintSlider(hwnd, buffer.GetDC(), dlg);
            buffer.Flush(dc, &ps.rcPaint);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_PRINTCLIENT) {
        PdfRotatePaintSlider(hwnd, (HDC)wp, dlg);
        return 0;
    }
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == WM_SIZE || msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
        msg == WM_CAPTURECHANGED || msg == WM_SETFOCUS || msg == WM_KILLFOCUS || msg == WM_THEMECHANGED ||
        msg == WM_ENABLE || msg == WM_UPDATEUISTATE || msg == TBM_SETPOS)
        InvalidateRect(hwnd, nullptr, FALSE);
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, PdfRotateSliderProc, 1);
    return result;
}

static LRESULT CALLBACK PdfRotateSpinProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto* dlg = (PdfRotatePagesDialog*)data;
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        RECT r{};
        GetClientRect(hwnd, &r);
        HBRUSH bg = CreateSolidBrush(ThemeWindowControlBackgroundColor());
        FillRect(dc, &r, bg);
        DeleteObject(bg);
        POINT pt{};
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        int mid = (r.top + r.bottom) / 2;
        if (GetCapture() == hwnd && (GetKeyState(VK_LBUTTON) & 0x8000)) {
            RECT pressed = r;
            if (pt.y < mid)
                pressed.bottom = mid;
            else
                pressed.top = mid;
            bg = CreateSolidBrush(ThemeInspectorSelectedBackgroundColor());
            FillRect(dc, &pressed, bg);
            DeleteObject(bg);
        }
        HPEN edge = CreatePen(PS_SOLID, 1, AccentColor(AppDialogPanelBackgroundColor(), 30));
        HGDIOBJ old = SelectObject(dc, edge);
        MoveToEx(dc, r.left, mid, nullptr);
        LineTo(dc, r.right, mid);
        MoveToEx(dc, r.left, r.top, nullptr);
        LineTo(dc, r.left, r.bottom);
        SelectObject(dc, old);
        DeleteObject(edge);
        // Up-down controls do not reliably implement WM_GETFONT. Use the
        // dialog font explicitly, as the combo box does, rather than a stock font.
        HDC glyphDc = CreateCompatibleDC(dc);
        HGDIOBJ oldFont = SelectObject(glyphDc, dlg->hFont);
        TEXTMETRICW tm{};
        GetTextMetricsW(glyphDc, &tm);
        int width = r.right - r.left;
        int height = std::max((int)tm.tmHeight + DpiScale(hwnd, 4), (int)r.bottom - mid);
        HBITMAP glyph = CreateCompatibleBitmap(dc, width, height);
        HGDIOBJ oldBitmap = SelectObject(glyphDc, glyph);
        SetBkMode(glyphDc, TRANSPARENT);
        SetTextColor(glyphDc, ThemeWindowTextColor());
        for (int i = 0; i < 2; i++) {
            RECT arrow = r;
            if (i == 0)
                arrow.bottom = mid;
            else
                arrow.top = mid;
            bool pressed = GetCapture() == hwnd && (GetKeyState(VK_LBUTTON) & 0x8000) && ((pt.y < mid) == (i == 0));
            HBRUSH fill = CreateSolidBrush(pressed ? ThemeInspectorSelectedBackgroundColor()
                                                   : ThemeWindowControlBackgroundColor());
            RECT source{0, 0, width, height};
            FillRect(glyphDc, &source, fill);
            DeleteObject(fill);
            DrawTextW(glyphDc, L"\u02c5", -1, &source, DT_NOPREFIX | DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            // Crop the font cell to the actual glyph ink. Scaling the entire
            // cell into a half-height button made the chevron unnecessarily tiny.
            COLORREF background =
                pressed ? ThemeInspectorSelectedBackgroundColor() : ThemeWindowControlBackgroundColor();
            RECT ink{width, height, 0, 0};
            for (int y = 0; y < height; y++)
                for (int x = 0; x < width; x++) {
                    if (GetPixel(glyphDc, x, y) == background) continue;
                    ink.left = std::min(ink.left, (LONG)x);
                    ink.top = std::min(ink.top, (LONG)y);
                    ink.right = std::max(ink.right, (LONG)x + 1);
                    ink.bottom = std::max(ink.bottom, (LONG)y + 1);
                }
            int sourceW = ink.right - ink.left, sourceH = ink.bottom - ink.top;
            if (sourceW > 0 && sourceH > 0) {
                int targetW = std::min(sourceW, width - DpiScale(hwnd, 4));
                int targetH = std::min(sourceH, (int)(arrow.bottom - arrow.top) - DpiScale(hwnd, 2));
                int x = arrow.left + (width - targetW) / 2;
                int y = arrow.top + (arrow.bottom - arrow.top - targetH) / 2;
                SetStretchBltMode(dc, HALFTONE);
                SetBrushOrgEx(dc, 0, 0, nullptr);
                StretchBlt(dc, x, i == 0 ? y + targetH - 1 : y, targetW, i == 0 ? -targetH : targetH, glyphDc, ink.left,
                           ink.top, sourceW, sourceH, SRCCOPY);
            }
        }
        SelectObject(glyphDc, oldBitmap);
        SelectObject(glyphDc, oldFont);
        DeleteObject(glyph);
        DeleteDC(glyphDc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_MOUSEMOVE || msg == WM_CAPTURECHANGED)
        InvalidateRect(hwnd, nullptr, FALSE);
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, PdfRotateSpinProc, 1);
    return result;
}

static LRESULT CALLBACK PdfRotatePagesDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PdfRotatePagesDialog* dlg = nullptr;
    if (msg == WM_CREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        dlg = (PdfRotatePagesDialog*)cs->lpCreateParams;
        dlg->hwnd = hwnd;
        dlg->bgBrush = CreateSolidBrush(AppDialogPanelBackgroundColor());
        dlg->ctrlBrush = CreateSolidBrush(ThemeWindowControlBackgroundColor());
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)dlg);
        return 0;
    }
    dlg = (PdfRotatePagesDialog*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!dlg) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    if (msg == WM_ERASEBKGND) {
        // WM_PAINT presents a complete buffered frame, including background.
        // Erasing the visible canvas first exposes a dark flash while dragging.
        return 1;
    }
    if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORBTN || msg == WM_CTLCOLORLISTBOX) {
        return PdfRotatePagesColorControl(dlg, (HDC)wp, (HWND)lp);
    }

    // A disabled popup can still receive posted commands and activation
    // messages; never let those touch the engine while the worker edits it.
    if (dlg && dlg->applying && (msg == WM_COMMAND || msg == WM_ACTIVATE || msg == WM_CLOSE)) return 0;
    switch (msg) {
        case WM_NCCALCSIZE: {
            RECT* rect = wp ? &((NCCALCSIZE_PARAMS*)lp)->rgrc[0] : (RECT*)lp;
            LONG top = rect->top;
            LRESULT result = DefWindowProc(hwnd, msg, wp, lp);
            rect->top = top + DpiScale(hwnd, 8);
            return result;
        }
        case WM_NCHITTEST: {
            LRESULT result = DefWindowProc(hwnd, msg, wp, lp);
            if (result != HTCLIENT && result != HTCAPTION) return result;
            POINT pt{(short)LOWORD(lp), (short)HIWORD(lp)};
            ScreenToClient(hwnd, &pt);
            if (pt.y < DpiScale(hwnd, 32)) {
                if (pt.x >= ClientRect(hwnd).dx - DpiScale(hwnd, 46 * 3)) return HTCLIENT;
                return HTCAPTION;
            }
            return HTCLIENT;
        }
        case WM_NCACTIVATE:
            InvalidateRect(hwnd, nullptr, FALSE);
            InvalidateRect(dlg->hwndMinimize, nullptr, FALSE);
            InvalidateRect(dlg->hwndMaximize, nullptr, FALSE);
            InvalidateRect(dlg->hwndClose, nullptr, FALSE);
            return DefWindowProc(hwnd, msg, wp, -1);
        case WM_DRAWITEM:
            if (((DRAWITEMSTRUCT*)lp)->CtlID == idRotateAngleMinus ||
                ((DRAWITEMSTRUCT*)lp)->CtlID == idRotateAnglePlus) {
                auto item = (DRAWITEMSTRUCT*)lp;
                bool pressed = (item->itemState & ODS_SELECTED) != 0;
                bool hot = GetPropW(item->hwndItem, L"PdfRotateHot") != nullptr;
                COLORREF bg = ThemeWindowControlBackgroundColor();
                if (pressed || hot) bg = AccentColor(bg, pressed ? 12 : 6);
                HBRUSH brush = CreateSolidBrush(bg);
                FillRect(item->hDC, &item->rcItem, brush);
                DeleteObject(brush);
                SetBkMode(item->hDC, TRANSPARENT);
                SetTextColor(item->hDC,
                             IsWindowEnabled(item->hwndItem) ? ThemeWindowTextColor() : ThemeWindowTextDisabledColor());
                ScopedSelectObject font(item->hDC, dlg->hFont);
                DrawTextW(item->hDC, item->CtlID == idRotateAngleMinus ? L"−" : L"+", -1, &item->rcItem,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                if (item->itemState & ODS_FOCUS) DrawFocusRect(item->hDC, &item->rcItem);
                return TRUE;
            }
            if ((((DRAWITEMSTRUCT*)lp)->CtlID >= idRotateZoomIn && ((DRAWITEMSTRUCT*)lp)->CtlID <= idRotateClose) ||
                ((DRAWITEMSTRUCT*)lp)->CtlID == idRotatePreviewPrev ||
                ((DRAWITEMSTRUCT*)lp)->CtlID == idRotatePreviewNext) {
                PdfRotateDrawIconButton(dlg, (DRAWITEMSTRUCT*)lp);
                return TRUE;
            }
            break;
        case WM_NOTIFY: {
            auto hdr = (NMHDR*)lp;
            if (hdr->hwndFrom == dlg->hwndAngleSpin && hdr->code == UDN_DELTAPOS) {
                auto delta = (NMUPDOWN*)lp;
                if (dlg->angleValid) {
                    PdfRotateSetAngle(dlg, PdfRotateSettings(dlg).angle.deskew + delta->iDelta * 0.05, true, true);
                    PdfRotatePagesUpdateUi(dlg);
                }
                return TRUE;
            }

            break;
        }
        case WM_MOUSEWHEEL: {
            POINT pt{(short)LOWORD(lp), (short)HIWORD(lp)};
            ScreenToClient(hwnd, &pt);
            if (PtInRect(&dlg->previewRc, pt)) {
                if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
                    PdfRotatePreviewZoom(dlg, powf(1.2f, (float)GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA), pt);
                    return 0;
                }
                if (!dlg->applying) {
                    dlg->previewWheelRemainder += GET_WHEEL_DELTA_WPARAM(wp);
                    int steps = dlg->previewWheelRemainder / WHEEL_DELTA;
                    dlg->previewWheelRemainder -= steps * WHEEL_DELTA;
                    // Wheel up moves to the previous page in the current range.
                    if (steps != 0) {
                        PdfRotateNavigate(dlg, -steps);
                        PdfRotatePagesUpdateUi(dlg);
                    }
                }
                return 0;
            }
            if (PtInRect(&dlg->sidebarRc, pt)) {
                dlg->wheelRemainder += GET_WHEEL_DELTA_WPARAM(wp);
                int steps = dlg->wheelRemainder / WHEEL_DELTA;
                dlg->wheelRemainder %= WHEEL_DELTA;
                int next = limitValue(dlg->sidebarPos - steps * DpiScale(hwnd, 72), 0, dlg->sidebarMax);
                if (next == dlg->sidebarPos) return 0;
                if (dlg->tooltip) SendMessageW(dlg->tooltip->hwnd, TTM_POP, 0, 0);
                dlg->sidebarPos = next;
                PdfRotatePagesLayout(dlg, DpiGet(hwnd), true);
                return 0;
            }
            break;
        }
        case WM_VSCROLL:
            if ((HWND)lp == dlg->hwndSidebarScroll) {
                SCROLLINFO si{sizeof(si), SIF_ALL};
                GetScrollInfo(dlg->hwndSidebarScroll, SB_CTL, &si);
                switch (LOWORD(wp)) {
                    case SB_LINEUP:
                        dlg->sidebarPos -= DpiScale(hwnd, 28);
                        break;
                    case SB_LINEDOWN:
                        dlg->sidebarPos += DpiScale(hwnd, 28);
                        break;
                    case SB_PAGEUP:
                        dlg->sidebarPos -= si.nPage;
                        break;
                    case SB_PAGEDOWN:
                        dlg->sidebarPos += si.nPage;
                        break;
                    case SB_THUMBTRACK:
                        dlg->sidebarPos = si.nTrackPos;
                        break;
                }
                PdfRotatePagesLayout(dlg, DpiGet(hwnd), true);
                return 0;
            }
            break;
        case WM_LBUTTONDOWN: {
            POINT pt{(short)LOWORD(lp), (short)HIWORD(lp)};
            if (PtInRect(&dlg->previewRc, pt) && dlg->gdiPreview) {
                PdfRotateSyncCrop(dlg);
                dlg->cropDrag = PdfRotateSettings(dlg).manualCrop ? PdfRotateCropHitTest(dlg, pt) : 32;
                dlg->cropBefore = dlg->crop;
                dlg->dragging = true;
                dlg->dragStart = pt;
                SetCapture(hwnd);
                SetCursor(LoadCursorW(
                    nullptr, PdfRotateSettings(dlg).manualCrop ? PdfRotateCropCursor(dlg->cropDrag) : IDC_SIZEALL));
                return 0;
            }
            break;
        }
        case WM_MOUSEMOVE:
            if (dlg->dragging) {
                POINT pt{(short)LOWORD(lp), (short)HIWORD(lp)};
                if (PdfRotateSettings(dlg).manualCrop && dlg->previewOutput.Width > 0) {
                    SetCursor(LoadCursorW(nullptr, PdfRotateCropCursor(dlg->cropDrag)));
                    auto o = dlg->previewOutput;
                    float pw, ph;
                    if (!PdfRotatePageSize(dlg, dlg->currentPageNo, &pw, &ph)) return 0;
                    auto* state = &PdfRotateSettings(dlg).crop;
                    auto before = dlg->cropBefore;
                    PdfAdjustmentCropBounds c{before.x * pw, before.y * ph, before.dx * pw, before.dy * ph};
                    auto clampX = [&](float x) { return limitValue((x - o.X) / o.Width * pw, 0.f, pw); };
                    auto clampY = [&](float y) { return limitValue((y - o.Y) / o.Height * ph, 0.f, ph); };
                    auto next = PdfAdjustmentDragCrop(c, dlg->cropDrag, (pt.x - dlg->dragStart.x) / o.Width * pw,
                                                      (pt.y - dlg->dragStart.y) / o.Height * ph,
                                                      clampX((float)dlg->dragStart.x), clampY((float)dlg->dragStart.y),
                                                      clampX((float)pt.x), clampY((float)pt.y), state->ratio, pw, ph);
                    if (next.w >= 1 && next.h >= 1) state->box = next;
                    PdfRotateSyncCrop(dlg);
                    PdfRotatePagesUpdateUi(dlg);
                    PdfRotateInvalidatePreview(dlg);
                    return 0;
                }
                dlg->panX += pt.x - dlg->dragStart.x;
                dlg->panY += pt.y - dlg->dragStart.y;
                dlg->dragStart = pt;
                PdfRotateInvalidatePreview(dlg);
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (dlg->dragging) {
                dlg->dragging = false;
                ReleaseCapture();
                return 0;
            }
            break;
        case WM_CAPTURECHANGED:
            dlg->dragging = false;
            return 0;
        case WM_SETCURSOR: {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            if (LOWORD(lp) == HTCLIENT && PtInRect(&dlg->previewRc, pt)) {
                LPCWSTR cursor =
                    PdfRotateSettings(dlg).manualCrop
                        ? PdfRotateCropCursor(dlg->dragging ? dlg->cropDrag : PdfRotateCropHitTest(dlg, pt))
                    : dlg->dragging ? IDC_SIZEALL
                                    : IDC_HAND;
                SetCursor(LoadCursorW(nullptr, cursor));
                return TRUE;
            }
            break;
        }
        case WM_GETMINMAXINFO:
            if (!dlg->minWindowSize.IsEmpty()) {
                auto info = (MINMAXINFO*)lp;
                info->ptMinTrackSize = {dlg->minWindowSize.dx, dlg->minWindowSize.dy};
            }
            return 0;
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED && dlg->hwndCancelBtn) {
                PdfRotatePagesLayout(dlg, DpiGet(hwnd), true);
                RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
                SetTimer(hwnd, 1, 150, nullptr);
            }
            return 0;
        case WM_TIMER:
            if (wp == 3) {
                if (!PdfRotateSourceIsCurrent(dlg)) {
                    PdfRotateStopHold(dlg);
                    delete dlg->gdiPreview;
                    dlg->gdiPreview = nullptr;
                    PdfRotatePagesUpdateUi(dlg);
                    PdfRotateInvalidatePreview(dlg);
                } else if (dlg->previewColorEpoch != (int)gRenderCache->darkModeEpoch) {
                    PdfRotateStopHold(dlg);
                    PdfRotateLoadPreview(dlg);
                    PdfRotatePagesUpdateUi(dlg);
                    PdfRotateInvalidatePreview(dlg);
                }
                return 0;
            }
            if (wp == 2 && dlg->holdButton) {
                if (GetCapture() != dlg->holdButton || !PdfRotateSourceIsCurrent(dlg) || GetActiveWindow() != hwnd ||
                    !IsWindowEnabled(dlg->holdButton)) {
                    PdfRotateStopHold(dlg);
                    PdfRotatePagesUpdateUi(dlg);
                    return 0;
                }
                double elapsed = (GetTickCount64() - dlg->holdStart) / 1000.0;
                PdfRotateSetAngle(dlg, dlg->holdBase + dlg->holdDirection * PdfAdjustmentHoldTravel(elapsed), true,
                                  true);
                PdfRotatePagesUpdateUi(dlg);
                return 0;
            }
            if (wp == 1) {
                if (dlg->holdButton) return 0;
                KillTimer(hwnd, 1);
                PdfRotateLoadPreview(dlg);
                PdfRotatePagesUpdateUi(dlg);
                PdfRotateInvalidatePreview(dlg);
                return 0;
            }
            break;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            switch (id) {
                case idRotateMinimize:
                    ShowWindow(hwnd, SW_MINIMIZE);
                    return 0;
                case idRotateMaximize:
                    ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
                    return 0;
                case idRotateClose:
                    SendMessageW(hwnd, WM_CLOSE, 0, 0);
                    return 0;
                case idRotateZoomIn:
                case idRotateZoomOut: {
                    POINT center{(dlg->previewRc.left + dlg->previewRc.right) / 2,
                                 (dlg->previewRc.top + dlg->previewRc.bottom) / 2};
                    PdfRotatePreviewZoom(dlg, id == idRotateZoomIn ? 1.2f : 1.f / 1.2f, center);
                    return 0;
                }
                case idRotateAngleMinus:
                case idRotateAnglePlus:
                    if (code == BN_CLICKED) {
                        if (!dlg->angleValid) return 0;
                        double step = id == idRotateAnglePlus ? 0.05 : -0.05;
                        PdfRotateSetAngle(dlg, PdfRotateSettings(dlg).angle.deskew + step, true, true);
                        PdfRotatePagesUpdateUi(dlg);
                        return 0;
                    }
                    break;
                case idRotateApply:
                    if (code == BN_CLICKED) {
                        PdfRotateStopHold(dlg);
                        PdfRotatePagesDoIt(dlg);
                        return 0;
                    }
                    break;
                case idRotateCancel:
                    if (code == BN_CLICKED) {
                        PdfRotateCloseDialog(dlg);
                        return 0;
                    }
                    break;
                case idRotatePreviewPrev:
                case idRotatePreviewNext:
                    if (code == BN_CLICKED) {
                        PdfRotateNavigate(dlg, id == idRotatePreviewPrev ? -1 : 1);
                        PdfRotatePagesUpdateUi(dlg);
                        return 0;
                    }
                    break;
                case idRotatePreviewPage:
                    if (code == EN_KILLFOCUS && !dlg->cropUiSync) {
                        BOOL valid = FALSE;
                        int page = (int)GetDlgItemInt(hwnd, idRotatePreviewPage, &valid, FALSE);
                        if (valid) PdfRotateNavigate(dlg, 0, page);
                        PdfRotatePagesUpdateUi(dlg);
                        return 0;
                    }
                    break;
                case idRotateIndividual:
                    if (code == BN_CLICKED) {
                        bool individual = SendMessageW(dlg->hwndIndividual, BM_GETCHECK, 0, 0) == BST_CHECKED;
                        if (individual == dlg->individual) return 0;
                        auto& page = dlg->perPage[dlg->currentPageNo - 1];
                        if (individual) {
                            page = dlg->shared;
                        } else {
                            dlg->shared = page;
                        }
                        dlg->individual = individual;
                        PdfRotatePagesUpdateUi(dlg);
                        PdfRotateInvalidatePreview(dlg);
                        return 0;
                    }
                    break;
                case idRotateCropRatio:
                    if (code == CBN_SELCHANGE && !dlg->cropUiSync) {
                        float w, h;
                        if (!PdfRotatePageSize(dlg, dlg->currentPageNo, &w, &h)) return 0;
                        auto* c = &PdfRotateSettings(dlg).crop;
                        c->ratioMode = (int)SendMessageW(dlg->hwndCropRatio, CB_GETCURSEL, 0, 0);
                        const float preset[] = {0, 0, 0, 210.f / 297.f, 297.f / 210.f, 1, 4.f / 3.f, 3.f / 4.f};
                        c->ratio = c->ratioMode == 1   ? c->box.w / c->box.h
                                   : c->ratioMode == 2 ? dlg->previewSourceBox.dx / dlg->previewSourceBox.dy
                                                       : preset[limitValue(c->ratioMode, 0, 7)];
                        if (c->ratio > 0) c->box = PdfAdjustmentFitRatio(c->box, c->ratio, w, h);
                        PdfRotatePagesUpdateUi(dlg);
                        PdfRotateInvalidatePreview(dlg);
                        return 0;
                    }
                    break;
                case idRotateApplyToCurrent:
                case idRotateApplyToAll:
                case idRotateApplyToSpecified:
                    if (code == BN_CLICKED) {
                        // The controls live in a custom scroll container rather
                        // than a dialog manager-owned radio group.
                        SendMessageW(dlg->hwndCurrentPage, BM_SETCHECK,
                                     id == idRotateApplyToCurrent ? BST_CHECKED : BST_UNCHECKED, 0);
                        SendMessageW(dlg->hwndAllPages, BM_SETCHECK,
                                     id == idRotateApplyToAll ? BST_CHECKED : BST_UNCHECKED, 0);
                        SendMessageW(dlg->hwndSpecified, BM_SETCHECK,
                                     id == idRotateApplyToSpecified ? BST_CHECKED : BST_UNCHECKED, 0);
                        PdfRotatePagesUpdateUi(dlg);
                        if (id == idRotateApplyToSpecified) {
                            SetFocus(dlg->hwndPagesEdit);
                        }
                        return 0;
                    }
                    break;
                case idRotatePagesEdit:
                    if (code == EN_CHANGE) {
                        PdfRotatePagesUpdateUi(dlg);
                        return 0;
                    }
                    break;
                case idRotateLeft90:
                case idRotateRight90:
                case idRotate180:
                    if (code == BN_CLICKED) {
                        if (!dlg->angleValid) return 0;
                        int direction = id == idRotateLeft90 ? -90 : id == idRotateRight90 ? 90 : 180;
                        auto& angle = PdfRotateSettings(dlg).angle;
                        bool checked = angle.direction == direction || (direction == 180 && angle.direction == -180);
                        angle.direction = checked ? 0 : direction;
                        PdfRotateSyncDirectionChecks(dlg);
                        PdfRotateInvalidatePreview(dlg);
                        PdfRotatePagesUpdateUi(dlg);
                        return 0;
                    }
                    break;
                case idRotateAngleEdit:
                    if (code == EN_CHANGE) {
                        if (dlg->syncing) {
                            return 0;
                        }
                        char text[128]{};
                        GetWindowTextA(dlg->hwndAngleEdit, text, dimof(text));
                        double angle;
                        dlg->angleValid = PdfParseAdjustmentAngle(text, &angle);
                        if (dlg->angleValid) {
                            PdfRotateSetAngle(dlg, angle, false, true);
                        } else {
                            HwndSetText(dlg->hwndAngleHint, _TRA("Enter an angle from -180° to +180°."));
                        }
                        PdfRotatePagesLayout(dlg, DpiGet(hwnd), true);
                        PdfRotatePagesUpdateUi(dlg);
                        return 0;
                    }
                    break;
                case idRotateManualCrop:
                case idRotateFlipH:
                case idRotateFlipV:
                case idRotateAutoCrop:
                    if (code == BN_CLICKED) {
                        auto& settings = PdfRotateSettings(dlg);
                        bool checked = SendMessageW((HWND)lp, BM_GETCHECK, 0, 0) == BST_CHECKED;
                        switch (id) {
                            case idRotateManualCrop:
                                settings.manualCrop = checked;
                                if (checked) {
                                    settings.autoCrop = false;
                                    SendMessageW(dlg->hwndAutoCrop, BM_SETCHECK, BST_UNCHECKED, 0);
                                }
                                break;
                            case idRotateAutoCrop:
                                settings.autoCrop = checked;
                                if (checked) {
                                    settings.manualCrop = false;
                                    SendMessageW(dlg->hwndManualCrop, BM_SETCHECK, BST_UNCHECKED, 0);
                                }
                                break;
                            case idRotateFlipH:
                                settings.flipH = checked;
                                break;
                            case idRotateFlipV:
                                settings.flipV = checked;
                                break;
                        }
                        PdfRotatePagesUpdateUi(dlg);
                        PdfRotateInvalidatePreview(dlg);
                        return 0;
                    }
                    break;
            }
            break;
        }
        case WM_HSCROLL:
            if ((HWND)lp == dlg->hwndSlider && !dlg->syncing) {
                int pos = (int)SendMessageW(dlg->hwndSlider, TBM_GETPOS, 0, 0);
                PdfRotateSetAngle(dlg, pos / 100.0, true, false);
                PdfRotatePagesUpdateUi(dlg);
                return 0;
            }
            break;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC targetDc = BeginPaint(hwnd, &ps);
            Rect client = ClientRect(hwnd);
            if (!dlg->paintBuffer || dlg->paintBufferSize.dx != client.dx || dlg->paintBufferSize.dy != client.dy) {
                delete dlg->paintBuffer;
                dlg->paintBuffer = new DoubleBuffer(hwnd, client);
                dlg->paintBufferSize = {client.dx, client.dy};
            }
            HDC paintDc = dlg->paintBuffer->GetDC();
            RECT background{0, 0, client.dx, client.dy};
            FillRect(paintDc, &background, dlg->bgBrush);
            RECT caption{0, 0, client.dx, DpiScale(hwnd, 32)};
            HBRUSH brush = CreateSolidBrush(ThemeChromeBackgroundColor());
            FillRect(paintDc, &caption, brush);
            DeleteObject(brush);
            caption.left += DpiScale(hwnd, 12);
            caption.right -= DpiScale(hwnd, 46 * 3);
            SetBkMode(paintDc, TRANSPARENT);
            SetTextColor(paintDc, ThemeWindowTextColor());
            HGDIOBJ font = SelectObject(paintDc, dlg->hFont);
            DrawTextW(paintDc, _TRW("Manually Adjust Pages"), -1, &caption,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(paintDc, font);
            PdfRotatePaintPreview(dlg, paintDc);
            int savedDc = SaveDC(paintDc);
            IntersectClipRect(paintDc, dlg->sidebarRc.left, dlg->sidebarRc.top, dlg->sidebarRc.right,
                              dlg->sidebarRc.bottom);
            COLORREF panel = AppDialogPanelBackgroundColor();
            COLORREF text = ThemeWindowTextColor();
            auto subtle = [](int bg, int fg) { return (bg * 88 + fg * 12) / 100; };
            COLORREF divider = RGB(subtle(GetRValue(panel), GetRValue(text)), subtle(GetGValue(panel), GetGValue(text)),
                                   subtle(GetBValue(panel), GetBValue(text)));
            HPEN separatorPen = CreatePen(PS_SOLID, 1, divider);
            HGDIOBJ oldPen = SelectObject(paintDc, separatorPen);
            for (int y : dlg->separatorY) {
                MoveToEx(paintDc, dlg->sidebarRc.left, y, nullptr);
                LineTo(paintDc, dlg->sidebarRc.right, y);
            }
            SelectObject(paintDc, oldPen);
            DeleteObject(separatorPen);
            RestoreDC(paintDc, savedDc);
            dlg->paintBuffer->Flush(targetDc, &ps.rcPaint);
            EndPaint(hwnd, &ps);
            RECT previewDamage{};
            if (IntersectRect(&previewDamage, &ps.rcPaint, &dlg->previewRc)) {
                InvalidateRect(dlg->hwndZoomIn, nullptr, FALSE);
                InvalidateRect(dlg->hwndZoomOut, nullptr, FALSE);
            }
            return 0;
        }
        case DM_GETDEFID:
            return MAKELRESULT(GetFocus() == dlg->hwndPreviewPage ? idRotatePreviewPage : idRotateApply, DC_HASDEFID);
        case WM_DPICHANGED: {
            PdfRotateStopHold(dlg);
            // Trust LOWORD(wParam). GetDpiForWindow and monitor queries lag while
            // the window is crossing displays (see OnMainWindowDpiChanged).
            int dpi = (int)LOWORD(wp);
            if (dpi <= 0) {
                dpi = 96;
            }
            RECT* prc = (RECT*)lp;
            AppDialogFonts fonts;
            fonts.CreateForDpi(dpi);
            if (fonts.body) {
                DeleteObject(dlg->hFont);
                DeleteObject(dlg->hFontBold);
                dlg->hFont = fonts.body;
                dlg->hFontBold = fonts.semibold;
                fonts.body = fonts.semibold = nullptr;
                AppDialogApplyFontToChildren(hwnd, dlg->hFont);
                HFONT title = dlg->hFontBold ? dlg->hFontBold : dlg->hFont;
                if (dlg->hwndApplyToLabel) {
                    SendMessageW(dlg->hwndApplyToLabel, WM_SETFONT, (WPARAM)title, TRUE);
                }
                for (HWND heading : {dlg->hwndAny, dlg->hwndRotationTitle, dlg->hwndFlipTitle, dlg->hwndCropTitle}) {
                    SendMessageW(heading, WM_SETFONT, (WPARAM)title, TRUE);
                }
                if (dlg->tooltip) SendMessageW(dlg->tooltip->hwnd, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
            }
            // Keep the user's enlarged size when moving between monitors;
            // recompute the minimum and child geometry for the new DPI.
            dlg->minWindowSize = PdfRotatePagesOuterSize(hwnd, dpi, PdfRotatePx(780, dpi), PdfRotatePx(480, dpi));
            UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
            int x = 0;
            int y = 0;
            if (prc) {
                x = prc->left;
                y = prc->top;
            } else {
                flags |= SWP_NOMOVE;
            }
            if (prc) {
                SetWindowPos(hwnd, nullptr, x, y, prc->right - prc->left, prc->bottom - prc->top, flags);
            }
            PdfRotatePagesLayout(dlg, dpi, true);
            return 0;
        }
        case WM_ACTIVATE:
            // track focus so the main loop routes Enter/Esc/Tab through
            // IsDialogMessage only while this window is the active one
            SetCurrentModelessDialog(LOWORD(wp) == WA_INACTIVE ? nullptr : hwnd);
            if (LOWORD(wp) == WA_INACTIVE) PdfRotateStopHold(dlg);
            PdfRotatePagesUpdateUi(dlg);
            return 0;
        case WM_CANCELMODE:
            PdfRotateStopHold(dlg);
            return 0;
        case WM_CLOSE:
            if (dlg->applying) return 0;
            PdfRotateStopHold(dlg);
            PdfRotateCloseDialog(dlg);
            return 0;
        case WM_NCDESTROY:
            KillTimer(hwnd, 1);
            KillTimer(hwnd, 3);
            PdfRotateStopHold(dlg);
            PdfRotateClearIconCache(dlg);
            delete dlg->tooltip;
            dlg->tooltip = nullptr;
            UnregisterAppDialogForTheme(hwnd);
            if (GetCurrentModelessDialog() == hwnd) {
                SetCurrentModelessDialog(nullptr);
            }
            DeleteObject(dlg->hFontBold);
            DeleteObject(dlg->hFont);
            dlg->hFontBold = dlg->hFont = nullptr;
            DeleteObject(dlg->bgBrush);
            DeleteObject(dlg->ctrlBrush);
            dlg->bgBrush = dlg->ctrlBrush = nullptr;
            delete dlg->gdiPreview;
            dlg->gdiPreview = nullptr;
            delete dlg->paintBuffer;
            dlg->paintBuffer = nullptr;
            return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK PdfRotatePageInputProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
        auto* dlg = (PdfRotatePagesDialog*)data;
        InvalidateRect(dlg->hwnd, &dlg->previewPageRc, FALSE);
    }
    if (msg == WM_GETDLGCODE && lp && ((MSG*)lp)->message == WM_KEYDOWN && ((MSG*)lp)->wParam == VK_RETURN)
        return DLGC_WANTMESSAGE;
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        auto* dlg = (PdfRotatePagesDialog*)data;
        BOOL valid = FALSE;
        int page = (int)GetDlgItemInt(dlg->hwnd, idRotatePreviewPage, &valid, FALSE);
        if (valid) PdfRotateNavigate(dlg, 0, page);
        SetWindowTextA(hwnd, str::FormatTemp("%d", dlg->currentPageNo));
        SendMessageW(hwnd, EM_SETSEL, 0, -1);
        PdfRotatePagesUpdateUi(dlg);
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, PdfRotatePageInputProc, id);
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static constexpr const WCHAR* kPdfRotatePagesWinClassName = L"SUMATRA_PDF_ROTATE_PAGES";
static bool gPdfRotatePagesWinClassRegistered = false;

static void PdfRotatePagesThemeRefreshCb(HWND hwnd, void* ctx);

// compact, one-purpose dialog: apply-to scope, rotation direction, buttons
void ShowPdfRotatePagesDialog(MainWindow* win, const Vec<int>* selectedPages) {
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->filePath) {
        return;
    }
    if (!EngineMupdfCanAdjustPageView(tab->GetEngine())) {
        return;
    }

    int pageCount = win->ctrl ? win->ctrl->PageCount() : 0;
    int currentPageNo = win->ctrl ? win->ctrl->CurrentPageNo() : 1;
    if (pageCount < 1) {
        return;
    }
    Vec<int> pages;
    if (selectedPages) {
        for (int page : *selectedPages) {
            if (page >= 1 && page <= pageCount) pages.Append(page);
        }
    }
    pages.SortTyped([](const int* a, const int* b) { return *a - *b; });
    if (!pages.IsEmpty() && !pages.Contains(currentPageNo)) currentPageNo = pages[0];
    bool useSpecified = pages.Size() > 1;
    logf("ShowPdfRotatePagesDialog: page %d of %d\n", currentPageNo, pageCount);

    if (!gPdfRotatePagesWinClassRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = PdfRotatePagesDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kPdfRotatePagesWinClassName;
        RegisterClassExW(&wc);
        gPdfRotatePagesWinClassRegistered = true;
    }

    PdfRotatePagesDialog* dlg = new PdfRotatePagesDialog();
    dlg->win = win;
    dlg->pageCount = pageCount;
    for (int i = 0; i < pageCount; i++) dlg->perPage.Append(PdfRotatePageSettings{});
    dlg->currentPageNo = currentPageNo;
    dlg->originalPageNo = currentPageNo;
    dlg->sourceTab = tab;
    dlg->sourceEngine = tab->GetEngine();
    dlg->sourcePageStructureVersion = EngineMupdfPageStructureVersion(dlg->sourceEngine);

    HINSTANCE h = GetModuleHandleW(nullptr);
    HWND hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME, kPdfRotatePagesWinClassName, _TRW("Manually Adjust Pages"),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, win->hwndFrame, nullptr, h, dlg);
    if (!hwnd) {
        delete dlg;
        return;
    }

    int dpi = DpiGet(hwnd);
    if (dpi <= 0) {
        dpi = DpiGet(win->hwndFrame);
    }
    AppDialogFonts fonts;
    fonts.CreateForDpi(dpi);
    if (!fonts.body) {
        DestroyWindow(hwnd);
        delete dlg;
        return;
    }
    dlg->hFont = fonts.body;
    dlg->hFontBold = fonts.semibold;
    fonts.body = fonts.semibold = nullptr;
    HFONT hfontTitle = dlg->hFontBold ? dlg->hFontBold : dlg->hFont;

    // group: apply to. Positions come from PdfRotatePagesLayout so creation
    // and WM_DPICHANGED cannot drift.
    dlg->hwndApplyToLabel = CreateWindowExW(0, L"STATIC", _TRW("Apply To"), WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0,
                                            hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndApplyToLabel, WM_SETFONT, (WPARAM)hfontTitle, TRUE);

    WCHAR* curTxt = ToWStrTemp(str::FormatTemp(_TRA("Current Page (Page %d)"), dlg->currentPageNo));
    dlg->hwndCurrentPage =
        CreateWindowExW(0, L"BUTTON", curTxt, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON, 0, 0,
                        0, 0, hwnd, (HMENU)(INT_PTR)idRotateApplyToCurrent, h, nullptr);
    SendMessageW(dlg->hwndCurrentPage, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    SendMessageW(dlg->hwndCurrentPage, BM_SETCHECK, useSpecified ? BST_UNCHECKED : BST_CHECKED, 0);

    WCHAR* allTxt = ToWStrTemp(str::FormatTemp(_TRA("All Pages (%d)"), dlg->pageCount));
    dlg->hwndAllPages = CreateWindowExW(0, L"BUTTON", allTxt, WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON, 0, 0, 0, 0,
                                        hwnd, (HMENU)(INT_PTR)idRotateApplyToAll, h, nullptr);
    SendMessageW(dlg->hwndAllPages, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndSpecified =
        CreateWindowExW(0, L"BUTTON", _TRW("Specified Pages"), WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON, 0, 0, 0, 0,
                        hwnd, (HMENU)(INT_PTR)idRotateApplyToSpecified, h, nullptr);
    SendMessageW(dlg->hwndSpecified, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    SendMessageW(dlg->hwndSpecified, BM_SETCHECK, useSpecified ? BST_CHECKED : BST_UNCHECKED, 0);

    const WCHAR* selectedRange = useSpecified ? ToWStrTemp(FormatPageRange(pages)) : L"";
    dlg->hwndPagesEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, selectedRange, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)idRotatePagesEdit, h, nullptr);
    SendMessageW(dlg->hwndPagesEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    SendMessageW(dlg->hwndPagesEdit, EM_SETCUEBANNER, TRUE, (LPARAM)_TRW("e.g. 2, 5-7, 13-"));

    dlg->hwndAny = CreateWindowExW(0, L"STATIC", _TRW("Deskew"), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE, 0, 0,
                                   0, 0, hwnd, (HMENU)(INT_PTR)idRotateAny, h, nullptr);
    SendMessageW(dlg->hwndAny, WM_SETFONT, (WPARAM)hfontTitle, TRUE);

    dlg->hwndSlider = CreateWindowExW(0, TRACKBAR_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ, 0, 0, 0, 0,
                                      hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndSlider, TBM_SETRANGEMIN, FALSE, (LPARAM)-500);
    SendMessageW(dlg->hwndSlider, TBM_SETRANGEMAX, TRUE, (LPARAM)500);
    SendMessageW(dlg->hwndSlider, TBM_SETTICFREQ, 50, 0);
    SendMessageW(dlg->hwndSlider, TBM_SETTIC, 0, 0);
    SendMessageW(dlg->hwndSlider, TBM_SETLINESIZE, 0, 1);
    SendMessageW(dlg->hwndSlider, TBM_SETPAGESIZE, 0, 100);
    SendMessageW(dlg->hwndSlider, TBM_SETPOS, TRUE, 0);

    dlg->syncing = true;
    dlg->hwndAngleEdit = CreateWindowExW(0, WC_EDITW, L"0.00", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0,
                                         0, 0, 0, hwnd, (HMENU)(INT_PTR)idRotateAngleEdit, h, nullptr);
    SendMessageW(dlg->hwndAngleEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    dlg->syncing = false;
    dlg->hwndAngleSpin = CreateWindowExW(0, UPDOWN_CLASSW, L"", WS_CHILD | WS_VISIBLE | UDS_ARROWKEYS, 0, 0, 0, 0, hwnd,
                                         (HMENU)(INT_PTR)idRotateAngleSpin, h, nullptr);
    SendMessageW(dlg->hwndAngleSpin, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    SendMessageW(dlg->hwndAngleSpin, UDM_SETBUDDY, (WPARAM)dlg->hwndAngleEdit, 0);
    SendMessageW(dlg->hwndAngleSpin, UDM_SETRANGE32, (WPARAM)-3600, 3600);

    dlg->hwndAngleMinus = CreateWindowExW(0, L"BUTTON", L"\u2212", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0,
                                          0, 0, 0, hwnd, (HMENU)(INT_PTR)idRotateAngleMinus, h, nullptr);
    dlg->hwndAnglePlus = CreateWindowExW(0, L"BUTTON", L"+", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0,
                                         0, hwnd, (HMENU)(INT_PTR)idRotateAnglePlus, h, nullptr);
    SendMessageW(dlg->hwndAngleMinus, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    SendMessageW(dlg->hwndAnglePlus, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    SetWindowSubclass(dlg->hwndAngleMinus, PdfRotateFineButtonProc, 1, (DWORD_PTR)dlg);
    SetWindowSubclass(dlg->hwndAnglePlus, PdfRotateFineButtonProc, 1, (DWORD_PTR)dlg);
    SetWindowSubclass(dlg->hwndAngleMinus, PdfRotateIconButtonProc, 2, 0);
    SetWindowSubclass(dlg->hwndAnglePlus, PdfRotateIconButtonProc, 2, 0);

    dlg->hwndDegLabel = CreateWindowExW(0, L"STATIC", L"°", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE, 0, 0, 0,
                                        0, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDegLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndFlipH = CreateWindowExW(0, L"BUTTON", _TRW("Flip Horizontal"),
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_GROUP | BS_AUTOCHECKBOX, 0, 0, 0, 0, hwnd,
                                     (HMENU)(INT_PTR)idRotateFlipH, h, nullptr);
    SendMessageW(dlg->hwndFlipH, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    dlg->hwndFlipV = CreateWindowExW(0, L"BUTTON", _TRW("Flip Vertical"), WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0,
                                     0, 0, hwnd, (HMENU)(INT_PTR)idRotateFlipV, h, nullptr);
    SendMessageW(dlg->hwndFlipV, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    dlg->hwndAutoCrop = CreateWindowExW(0, L"BUTTON", _TRW("Automatically crop blank corners after deskewing"),
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_GROUP | BS_AUTOCHECKBOX | BS_MULTILINE,
                                        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)idRotateAutoCrop, h, nullptr);
    SendMessageW(dlg->hwndAutoCrop, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    SendMessageW(dlg->hwndAutoCrop, BM_SETCHECK, BST_UNCHECKED, 0);
    dlg->hwndManualCrop =
        CreateWindowExW(0, L"BUTTON", _TRW("Crop"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0,
                        hwnd, (HMENU)(INT_PTR)idRotateManualCrop, h, nullptr);
    SendMessageW(dlg->hwndManualCrop, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndCropRatio =
        CreateWindowExW(0, RegisterCustomComboBox(), L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST, 0, 0,
                        0, 0, hwnd, (HMENU)(INT_PTR)idRotateCropRatio, h, nullptr);
    const char* ratios[] = {
        "Free", "Lock current ratio", "Original page ratio", "A4 Portrait", "A4 Landscape", "1:1", "4:3", "3:4"};
    for (auto text : ratios) SendMessageW(dlg->hwndCropRatio, CB_ADDSTRING, 0, (LPARAM)ToWStrTemp(_TRA(text)));
    SendMessageW(dlg->hwndCropRatio, CB_SETCURSEL, 0, 0);
    dlg->hwndIndividual = CreateWindowExW(0, L"BUTTON", _TRW("Adjust each page separately"),
                                          WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0, hwnd,
                                          (HMENU)(INT_PTR)idRotateIndividual, h, nullptr);
    SendMessageW(dlg->hwndIndividual, BM_SETCHECK, BST_CHECKED, 0);
    dlg->hwndPreviewPrev = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0,
                                           0, 0, hwnd, (HMENU)(INT_PTR)idRotatePreviewPrev, h, nullptr);
    dlg->hwndPreviewNext = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0,
                                           0, 0, hwnd, (HMENU)(INT_PTR)idRotatePreviewNext, h, nullptr);
    SetWindowSubclass(dlg->hwndPreviewPrev, PdfRotateIconButtonProc, 1, 0);
    SetWindowSubclass(dlg->hwndPreviewNext, PdfRotateIconButtonProc, 1, 0);
    dlg->hwndPreviewPage =
        CreateWindowExW(0, WC_EDITW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_AUTOHSCROLL | ES_CENTER,
                        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)idRotatePreviewPage, h, nullptr);
    SetWindowSubclass(dlg->hwndPreviewPage, PdfRotatePageInputProc, 1, (DWORD_PTR)dlg);
    dlg->hwndPreviewStatus =
        CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, 0, 0, 0,
                        0, hwnd, nullptr, h, nullptr);
    HWND cropControls[] = {dlg->hwndCropRatio,   dlg->hwndIndividual,  dlg->hwndPreviewPrev,
                           dlg->hwndPreviewNext, dlg->hwndPreviewPage, dlg->hwndPreviewStatus};
    for (auto child : cropControls) SendMessageW(child, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    WCHAR* applyTxt = _TRW("Apply");
    dlg->hwndRotateBtn = CreateWindowExW(0, L"BUTTON", applyTxt, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                         0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)idRotateApply, h, nullptr);
    SendMessageW(dlg->hwndRotateBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    WCHAR* cancelTxt = _TRW("Cancel");
    dlg->hwndCancelBtn = CreateWindowExW(0, L"BUTTON", cancelTxt, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0,
                                         0, 0, 0, hwnd, (HMENU)(INT_PTR)idRotateCancel, h, nullptr);
    SendMessageW(dlg->hwndCancelBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    auto label = [&](const WCHAR* text, bool bold = true) {
        HWND control = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE, 0, 0, 0, 0,
                                       hwnd, nullptr, h, nullptr);
        SendMessageW(control, WM_SETFONT, (WPARAM)(bold ? hfontTitle : dlg->hFont), TRUE);
        return control;
    };
    dlg->hwndRotationTitle = label(_TRW("Page Rotation"));
    dlg->hwndFlipTitle = label(_TRW("Flip"));
    dlg->hwndCropTitle = label(_TRW("Crop"));
    dlg->hwndAngleHint = label(L"", false);

    dlg->tooltip = new Tooltip();
    Tooltip::CreateArgs tooltipArgs;
    tooltipArgs.parent = hwnd;
    tooltipArgs.font = dlg->hFont;
    dlg->tooltip->Create(tooltipArgs);
    auto addTip = [&](HWND control, const WCHAR* text) {
        TOOLINFOW info{sizeof(info)};
        info.hwnd = hwnd;
        info.uId = (UINT_PTR)control;
        info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        info.lpszText = (WCHAR*)text;
        SendMessageW(dlg->tooltip->hwnd, TTM_ADDTOOLW, 0, (LPARAM)&info);
    };
    addTip(dlg->hwndCropRatio, _TRW("Crop aspect ratio"));
    addTip(
        dlg->hwndIndividual,
        _TRW(
            "Check to keep separate adjustments per page. Uncheck to apply the current settings to the entire range."));
    addTip(dlg->hwndPreviewPrev, _TRW("Previous page"));
    addTip(dlg->hwndPreviewNext, _TRW("Next page"));
    addTip(dlg->hwndPreviewPage, _TRW("Page number within the selected range; press Enter to preview."));
    addTip(dlg->hwndManualCrop, _TRW("Drag to select a crop area; drag its edges to resize or its inside to move."));

    auto iconButton = [&](int id, const WCHAR* name) {
        HWND button = CreateWindowExW(0, L"BUTTON", name, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                      hwnd, (HMENU)(INT_PTR)id, h, nullptr);
        SendMessageW(button, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
        SetWindowSubclass(button, PdfRotateIconButtonProc, 1, 0);
        TOOLINFOW info{sizeof(info)};
        info.hwnd = hwnd;
        info.uId = (UINT_PTR)button;
        info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        info.lpszText = (WCHAR*)name;
        SendMessageW(dlg->tooltip->hwnd, TTM_ADDTOOLW, 0, (LPARAM)&info);
        return button;
    };
    auto rotationCheck = [&](int id, const WCHAR* text) {
        HWND button = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_CHECKBOX, 0, 0, 0, 0,
                                      hwnd, (HMENU)(INT_PTR)id, h, nullptr);
        SendMessageW(button, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
        return button;
    };
    dlg->hwndLeft90 = rotationCheck(idRotateLeft90, _TRW("Left 90°"));
    dlg->hwndRight90 = rotationCheck(idRotateRight90, _TRW("Right 90°"));
    dlg->hwnd180 = rotationCheck(idRotate180, L"180°");

    dlg->hwndSidebarPanel =
        CreateWindowExW(WS_EX_CONTROLPARENT, WC_STATICW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                        0, 0, 0, 0, hwnd, nullptr, h, nullptr);
    SetWindowSubclass(dlg->hwndSidebarPanel, PdfRotateSidebarProc, 1, (DWORD_PTR)dlg);
    SetPropW(dlg->hwndSidebarPanel, L"SumatraAppDialogPanel", (HANDLE)1);
    SetPropW(hwnd, L"SumatraAppDialogPanel", (HANDLE)1);
    HWND sidebarControls[] = {dlg->hwndRotationTitle, dlg->hwndLeft90,    dlg->hwndRight90,      dlg->hwnd180,
                              dlg->hwndFlipTitle,     dlg->hwndFlipH,     dlg->hwndFlipV,        dlg->hwndCropTitle,
                              dlg->hwndManualCrop,    dlg->hwndCropRatio, dlg->hwndApplyToLabel, dlg->hwndIndividual,
                              dlg->hwndCurrentPage,   dlg->hwndAllPages,  dlg->hwndSpecified,    dlg->hwndPagesEdit};
    for (HWND child : sidebarControls) SetParent(child, dlg->hwndSidebarPanel);
    dlg->hwndMinimize = iconButton(idRotateMinimize, _TRW("Minimize"));
    dlg->hwndMaximize = iconButton(idRotateMaximize, _TRW("Maximize"));
    dlg->hwndClose = iconButton(idRotateClose, _TRW("Close"));
    dlg->hwndZoomIn = iconButton(idRotateZoomIn, _TRW("Zoom In"));
    dlg->hwndZoomOut = iconButton(idRotateZoomOut, _TRW("Zoom Out"));
    dlg->hwndSidebarScroll =
        CreateWindowExW(0, RegisterCustomScrollbar(), L"", WS_CHILD | SBS_VERT, 0, 0, 0, 0, hwnd, nullptr, h, nullptr);

    Size outer = PdfRotatePagesLayout(dlg, dpi);
    dlg->minWindowSize = PdfRotatePagesOuterSize(hwnd, dpi, PdfRotatePx(780, dpi), PdfRotatePx(480, dpi));
    MONITORINFO monitor{sizeof(monitor)};
    if (GetMonitorInfoW(MonitorFromWindow(win->hwndFrame, MONITOR_DEFAULTTONEAREST), &monitor)) {
        outer.dx = std::min(outer.dx, (int)(monitor.rcWork.right - monitor.rcWork.left));
        outer.dy = std::min(outer.dy, (int)(monitor.rcWork.bottom - monitor.rcWork.top));
    }
    if (!outer.IsEmpty()) {
        SetWindowPos(hwnd, nullptr, 0, 0, outer.dx, outer.dy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    PdfRotateLoadPreview(dlg);
    PdfRotateSyncControls(dlg);
    PdfRotatePagesUpdateUi(dlg);

    CenterDialog(hwnd, win->hwndFrame);
    AppDialogApplyChrome(hwnd);
    SetWindowTheme(dlg->hwndAngleEdit, L"", L"");
    SetWindowTheme(dlg->hwndPreviewPage, L"", L"");
    SetWindowSubclass(dlg->hwndSlider, PdfRotateSliderProc, 1, (DWORD_PTR)dlg);
    SetWindowSubclass(dlg->hwndAngleSpin, PdfRotateSpinProc, 1, (DWORD_PTR)dlg);
    RegisterAppDialogForTheme(hwnd, PdfRotatePagesThemeRefreshCb, dlg);
    SetTimer(hwnd, 3, 250, nullptr);
    ShowWindow(hwnd, SW_SHOW);
}

static void PdfRotatePagesThemeRefreshCb(HWND hwnd, void* ctx) {
    auto* dlg = (PdfRotatePagesDialog*)ctx;
    if (!dlg) {
        return;
    }
    PdfRotateStopHold(dlg);
    if (gWarmColorPreview) {
        DeleteObject(dlg->bgBrush);
        DeleteObject(dlg->ctrlBrush);
        dlg->bgBrush = CreateSolidBrush(AppDialogPanelBackgroundColor());
        dlg->ctrlBrush = CreateSolidBrush(ThemeWindowControlBackgroundColor());
        AppDialogRefreshPalette(hwnd);
        if (dlg->tooltip) dlg->tooltip->UpdateTheme();
        dlg->previewColorEpoch = -1;
        PdfRotateLoadPreview(dlg);
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
        return;
    }
    // Theme hooks may invalidate/update native child controls synchronously.
    // Suspend the whole subtree until brushes, chrome and display cache agree.
    SendMessageW(hwnd, WM_SETREDRAW, FALSE, 0);
    EnumChildWindows(
        hwnd,
        [](HWND child, LPARAM) -> BOOL {
            // Preserve intentionally hidden controls (e.g. a non-overflow scrollbar).
            if (GetWindowLongW(child, GWL_STYLE) & WS_VISIBLE) {
                SetPropW(child, L"PdfAdjustResumeRedraw", (HANDLE)1);
                SendMessageW(child, WM_SETREDRAW, FALSE, 0);
            }
            return TRUE;
        },
        0);
    PdfRotateClearIconCache(dlg);
    DeleteObject(dlg->bgBrush);
    DeleteObject(dlg->ctrlBrush);
    dlg->bgBrush = CreateSolidBrush(AppDialogPanelBackgroundColor());
    dlg->ctrlBrush = CreateSolidBrush(ThemeWindowControlBackgroundColor());
    AppDialogApplyChrome(hwnd);
    SetWindowTheme(dlg->hwndAngleEdit, L"", L"");
    SetWindowTheme(dlg->hwndPreviewPage, L"", L"");
    if (dlg->tooltip) dlg->tooltip->UpdateTheme();
    dlg->previewColorEpoch = -1;
    PdfRotateLoadPreview(dlg);
    PdfRotatePagesUpdateUi(dlg);
    EnumChildWindows(
        hwnd,
        [](HWND child, LPARAM) -> BOOL {
            if (GetPropW(child, L"PdfAdjustResumeRedraw")) {
                RemovePropW(child, L"PdfAdjustResumeRedraw");
                SendMessageW(child, WM_SETREDRAW, TRUE, 0);
            }
            return TRUE;
        },
        0);
    SendMessageW(hwnd, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

// theme switch while the modeless dialog is open: rebuild the theme brushes
// and repaint (light and dark). Also registered via AppDialogTheme.
void RefreshPdfRotatePagesTheme() {
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND hwnd, LPARAM) -> BOOL {
            WCHAR cls[64]{};
            GetClassNameW(hwnd, cls, dimof(cls));
            if (!wcscmp(cls, kPdfRotatePagesWinClassName)) {
                auto* dlg = (PdfRotatePagesDialog*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
                PdfRotatePagesThemeRefreshCb(hwnd, dlg);
            }
            return TRUE;
        },
        0);
}

// --- Encrypt PDF dialog ---

struct PdfEncryptDialog {
    HWND hwnd = nullptr;
    HWND hwndPathLabel = nullptr;
    HWND hwndDestEdit = nullptr;
    HWND hwndBrowseBtn = nullptr;
    HWND hwndPasswordLabel = nullptr;
    HWND hwndPasswordEdit = nullptr;
    HWND hwndEncryptBtn = nullptr;
    HWND hwndCancelBtn = nullptr;
    HFONT hFont = nullptr;
    int dpi = 96;
    bool fontOwned = false;
    bool dpiReady = false;
    char* srcPath = nullptr;
    MainWindow* win = nullptr;
};

static void PdfEncryptUpdateButton(PdfEncryptDialog* dlg) {
    char pwd[256]{};
    GetWindowTextA(dlg->hwndPasswordEdit, pwd, dimof(pwd));
    BOOL enable = !str::IsEmpty(pwd);
    EnableWindow(dlg->hwndEncryptBtn, enable);
}

static void PdfEncryptOnBrowse(PdfEncryptDialog* dlg) {
    WCHAR dstFileName[MAX_PATH + 1]{};
    GetWindowTextW(dlg->hwndDestEdit, dstFileName, MAX_PATH);

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = dlg->hwnd;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = L"PDF Files\0*.pdf\0All Files\0*.*\0";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrDefExt = L"pdf";

    if (AppGetSaveFileNameW(&ofn)) {
        SetWindowTextW(dlg->hwndDestEdit, dstFileName);
    }
}

static void PdfEncryptDoIt(PdfEncryptDialog* dlg) {
    TempStr destPath = HwndGetTextTemp(dlg->hwndDestEdit);
    if (str::IsEmpty(destPath)) {
        return;
    }

    char pwd[256]{};
    GetWindowTextA(dlg->hwndPasswordEdit, pwd, dimof(pwd));
    if (str::IsEmpty(pwd)) {
        return;
    }

    logf("PdfEncryptDoIt: encrypting '%s' to '%s' with AES-256\n", dlg->srcPath, destPath);

    // equivalent of: clean -E aes-256 -U <pwd> -O <pwd> input output
    char* argv[] = {
        (char*)"clean", (char*)"-E", (char*)"aes-256", (char*)"-U", pwd, (char*)"-O", pwd, dlg->srcPath, destPath,
    };
    int argc = 9;

    fz_set_optind(0);
    int res = pdfclean_main(argc, argv);
    if (res == 0) {
        logf("PdfEncryptDoIt: encrypted successfully\n");
        MainWindow* win = dlg->win;
        TempStr path = str::DupTemp(destPath);
        DestroyWindow(dlg->hwnd);
        LoadArgs args(path, win);
        StartLoadDocument(&args);
    } else {
        logf("PdfEncryptDoIt: pdfclean_main failed with %d\n", res);
        MessageBoxWarning(dlg->hwnd, _TRA("Failed to encrypt PDF file."), _TRA("Encrypt PDF"));
    }
}

static LRESULT CALLBACK PdfEncryptDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PdfEncryptDialog* dlg = nullptr;
    if (msg == WM_CREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        dlg = (PdfEncryptDialog*)cs->lpCreateParams;
        dlg->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)dlg);
        return 0;
    }
    dlg = (PdfEncryptDialog*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!dlg) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_COMMAND: {
            int code = HIWORD(wp);
            HWND ctl = (HWND)lp;
            if (ctl == dlg->hwndBrowseBtn && code == BN_CLICKED) {
                PdfEncryptOnBrowse(dlg);
                return 0;
            }
            if (ctl == dlg->hwndEncryptBtn && code == BN_CLICKED) {
                PdfEncryptDoIt(dlg);
                return 0;
            }
            if (ctl == dlg->hwndCancelBtn && code == BN_CLICKED) {
                DestroyWindow(hwnd);
                return 0;
            }
            if (ctl == dlg->hwndPasswordEdit && code == EN_CHANGE) {
                PdfEncryptUpdateButton(dlg);
                return 0;
            }
            break;
        }
        case WM_DPICHANGED:
            PdfToolHandleDpi(hwnd, &dlg->dpi, &dlg->hFont, &dlg->fontOwned, dlg->dpiReady, wp, lp);
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            if (dlg->fontOwned && dlg->hFont) {
                DeleteObject(dlg->hFont);
                dlg->hFont = nullptr;
            }
            return DefWindowProc(hwnd, msg, wp, lp);
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static constexpr const WCHAR* kPdfEncryptWinClassName = L"SUMATRA_PDF_ENCRYPT";
static bool gPdfEncryptWinClassRegistered = false;

void ShowPdfEncryptDialog(MainWindow* win) {
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->filePath) {
        return;
    }
    if (!CouldBePDFDoc(tab)) {
        return;
    }
    EngineBase* engine = tab->GetEngine();
    if (EngineMupdfIsEncrypted(engine)) {
        logf("ShowPdfEncryptDialog: '%s' is already encrypted, skipping\n", tab->filePath);
        return;
    }
    logf("ShowPdfEncryptDialog: opening for '%s'\n", tab->filePath);

    if (!gPdfEncryptWinClassRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = PdfEncryptDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kPdfEncryptWinClassName;
        RegisterClassExW(&wc);
        gPdfEncryptWinClassRegistered = true;
    }

    PdfEncryptDialog* dlg = new PdfEncryptDialog();
    dlg->srcPath = str::Dup(tab->filePath);
    dlg->win = win;
    dlg->dpi = DpiGet(win->hwndFrame);
    if (dlg->dpi < 72) {
        dlg->dpi = 96;
    }
    dlg->hFont = CreatePdfToolFont(dlg->dpi);
    dlg->fontOwned = dlg->hFont != nullptr;
    if (!dlg->hFont) {
        dlg->hFont = GetDefaultGuiFont();
    }

    DlgMetrics m = GetDlgMetrics(win->hwndFrame, dlg->hFont);
    int minW = DpiScale(win->hwndFrame, 500);
    int dlgW = CalcDlgWidth(win->hwndFrame, dlg->hFont, tab->filePath, minW, m.padding);
    int dlgH = CalcDlgHeight(win->hwndFrame, m, 4);

    HINSTANCE h = GetModuleHandleW(nullptr);
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kPdfEncryptWinClassName, _TRW("Encrypt PDF"),
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                dlgW, dlgH, win->hwndFrame, nullptr, h, dlg);
    if (!hwnd) {
        str::Free(dlg->srcPath);
        delete dlg;
        return;
    }

    int x = m.padding;
    int y = m.padding;
    int w = dlgW - 2 * m.padding - DpiScale(hwnd, 16);

    // row 1: source path label (offset to align with text inside edit control)
    dlg->hwndPathLabel =
        CreateWindowExW(0, L"STATIC", ToWStrTemp(tab->filePath), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_PATHELLIPSIS,
                        x + m.editXOff, y, w - m.editXOff, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPathLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 2: dest edit + browse button
    TempStr destPath = MakeUniqueFilePathTemp(tab->filePath);
    dlg->hwndDestEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, ToWStrTemp(destPath), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, x, y,
                        w - m.browseW - m.btnGap, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDestEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndBrowseBtn = CreateWindowExW(0, L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, x + w - m.browseW,
                                         y, m.browseW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndBrowseBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 3: password label + password edit
    const WCHAR* pwdLabel = _TRW("Password:");
    Size labelSize = HwndMeasureText(hwnd, ToUtf8Temp(pwdLabel), dlg->hFont);
    int labelW = labelSize.dx + DpiScale(hwnd, 4);

    dlg->hwndPasswordLabel = CreateWindowExW(0, L"STATIC", pwdLabel, WS_CHILD | WS_VISIBLE | SS_LEFT, x + m.editXOff,
                                             y + m.editXOff, labelW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPasswordLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndPasswordEdit = CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                            x + labelW, y, w - labelW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPasswordEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 4: Encrypt PDF + Cancel buttons (right-aligned)
    int bx = x + w - m.btnW;
    dlg->hwndCancelBtn = CreateWindowExW(0, L"BUTTON", _TRW("Cancel"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, bx, y,
                                         m.btnW, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndCancelBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    bx -= m.btnW + m.btnGap;
    dlg->hwndEncryptBtn = CreateWindowExW(0, L"BUTTON", _TRW("Encrypt PDF"), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                          bx, y, m.btnW, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndEncryptBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    // disable encrypt button until password is entered
    EnableWindow(dlg->hwndEncryptBtn, FALSE);

    CenterDialog(hwnd, win->hwndFrame);
    if (UseDarkModeLib()) {
        DarkMode::setDarkWndSafe(hwnd);
        DarkMode::setWindowEraseBgSubclass(hwnd);
    }
    AppDialogUseStandardControls(hwnd);
    AppDialogApplyChrome(hwnd);
    dlg->dpiReady = true;
    ShowWindow(hwnd, SW_SHOW);
    SetFocus(dlg->hwndPasswordEdit);
}

// --- Decrypt PDF dialog ---

struct PdfDecryptDialog {
    HWND hwnd = nullptr;
    HWND hwndPathLabel = nullptr;
    HWND hwndDestEdit = nullptr;
    HWND hwndBrowseBtn = nullptr;
    HWND hwndDecryptBtn = nullptr;
    HWND hwndCancelBtn = nullptr;
    HFONT hFont = nullptr;
    HBRUSH brBg = nullptr;
    HBRUSH brCtrl = nullptr;
    int dpi = 96;
    bool fontOwned = false;
    bool dpiReady = false;
    bool removePermissions = false;
    char* srcPath = nullptr;
    char* password = nullptr;
    MainWindow* win = nullptr;
};

static void PdfDecryptOnBrowse(PdfDecryptDialog* dlg) {
    WCHAR dstFileName[MAX_PATH + 1]{};
    GetWindowTextW(dlg->hwndDestEdit, dstFileName, MAX_PATH);

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = dlg->hwnd;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = L"PDF Files\0*.pdf\0All Files\0*.*\0";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrDefExt = L"pdf";

    if (AppGetSaveFileNameW(&ofn)) {
        SetWindowTextW(dlg->hwndDestEdit, dstFileName);
    }
}

static const char* PdfDecryptCaption(PdfDecryptDialog* dlg) {
    return dlg->removePermissions ? _TRA("Remove PDF Permissions") : _TRA("Decrypt PDF");
}

static void PdfDecryptDoIt(PdfDecryptDialog* dlg) {
    TempStr destPath = HwndGetTextTemp(dlg->hwndDestEdit);
    if (str::IsEmpty(destPath)) {
        return;
    }

    // Owner-password PDFs open with an empty user password. pdfclean still
    // needs -p, so pass an empty string rather than skipping the rewrite.
    char* password = dlg->password ? dlg->password : (char*)"";

    logf("PdfDecryptDoIt: decrypting '%s' to '%s', password len: %d, permissions: %d\n", dlg->srcPath, destPath,
         (int)str::Len(password), dlg->removePermissions ? 1 : 0);

    // equivalent of: clean -p <pwd> -D input output
    // -p provides the password to open the encrypted input, -D removes encryption from output
    char* argv[] = {
        (char*)"clean", (char*)"-p", password, (char*)"-D", dlg->srcPath, destPath,
    };
    int argc = 6;

    fz_set_optind(0);
    int res = pdfclean_main(argc, argv);
    if (res == 0) {
        logf("PdfDecryptDoIt: decrypted successfully\n");
        MainWindow* win = dlg->win;
        TempStr path = str::DupTemp(destPath);
        DestroyWindow(dlg->hwnd);
        LoadArgs args(path, win);
        StartLoadDocument(&args);
    } else {
        logf("PdfDecryptDoIt: pdfclean_main failed with %d, src: '%s', password len: %d\n", res, dlg->srcPath,
             (int)str::Len(password));
        const char* fail =
            dlg->removePermissions ? _TRA("Failed to remove PDF permissions.") : _TRA("Failed to decrypt PDF file.");
        MessageBoxWarning(dlg->hwnd, fail, PdfDecryptCaption(dlg));
    }
}

static LRESULT CALLBACK PdfDecryptDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PdfDecryptDialog* dlg = nullptr;
    if (msg == WM_CREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        dlg = (PdfDecryptDialog*)cs->lpCreateParams;
        dlg->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)dlg);
        return 0;
    }
    dlg = (PdfDecryptDialog*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!dlg) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_COMMAND: {
            int code = HIWORD(wp);
            HWND ctl = (HWND)lp;
            if (ctl == dlg->hwndBrowseBtn && code == BN_CLICKED) {
                PdfDecryptOnBrowse(dlg);
                return 0;
            }
            if (ctl == dlg->hwndDecryptBtn && code == BN_CLICKED) {
                PdfDecryptDoIt(dlg);
                return 0;
            }
            if (ctl == dlg->hwndCancelBtn && code == BN_CLICKED) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_DPICHANGED:
            PdfToolHandleDpi(hwnd, &dlg->dpi, &dlg->hFont, &dlg->fontOwned, dlg->dpiReady, wp, lp);
            return 0;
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
                dlg->hFont = nullptr;
            }
            if (dlg->brBg) {
                DeleteObject(dlg->brBg);
                dlg->brBg = nullptr;
            }
            if (dlg->brCtrl) {
                DeleteObject(dlg->brCtrl);
                dlg->brCtrl = nullptr;
            }
            return DefWindowProc(hwnd, msg, wp, lp);
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static constexpr const WCHAR* kPdfDecryptWinClassName = L"SUMATRA_PDF_DECRYPT";
static bool gPdfDecryptWinClassRegistered = false;

static void ShowPdfDecryptDialogEx(MainWindow* win, bool removePermissions) {
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->filePath) {
        return;
    }
    if (!CouldBePDFDoc(tab)) {
        return;
    }
    EngineBase* engine = tab->GetEngine();
    if (!EngineMupdfIsEncrypted(engine)) {
        logf("ShowPdfDecryptDialog: '%s' is not encrypted, skipping\n", tab->filePath);
        return;
    }
    const char* pwd = EngineMupdfGetPassword(engine);
    if (!pwd) {
        pwd = "";
    }
    logf("ShowPdfDecryptDialog: opening for '%s', password len: %d, permissions: %d\n", tab->filePath,
         (int)str::Len(pwd), removePermissions ? 1 : 0);

    if (!gPdfDecryptWinClassRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = PdfDecryptDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kPdfDecryptWinClassName;
        RegisterClassExW(&wc);
        gPdfDecryptWinClassRegistered = true;
    }

    PdfDecryptDialog* dlg = new PdfDecryptDialog();
    dlg->srcPath = str::Dup(tab->filePath);
    dlg->password = str::Dup(pwd);
    dlg->win = win;
    dlg->removePermissions = removePermissions;
    dlg->dpi = DpiGet(win->hwndFrame);
    if (dlg->dpi < 72) {
        dlg->dpi = 96;
    }
    dlg->hFont = CreatePdfToolFont(dlg->dpi);
    dlg->fontOwned = dlg->hFont != nullptr;
    if (!dlg->hFont) {
        dlg->hFont = GetDefaultGuiFont();
    }

    DlgMetrics m = GetDlgMetrics(win->hwndFrame, dlg->hFont);
    int minW = DpiScale(win->hwndFrame, 500);
    int dlgW = CalcDlgWidth(win->hwndFrame, dlg->hFont, tab->filePath, minW, m.padding);
    int dlgH = CalcDlgHeight(win->hwndFrame, m, 3);

    HINSTANCE h = GetModuleHandleW(nullptr);
    const WCHAR* title = removePermissions ? _TRW("Remove PDF Permissions") : _TRW("Decrypt PDF");
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kPdfDecryptWinClassName, title,
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                dlgW, dlgH, win->hwndFrame, nullptr, h, dlg);
    if (!hwnd) {
        str::Free(dlg->srcPath);
        str::Free(dlg->password);
        delete dlg;
        return;
    }

    int x = m.padding;
    int y = m.padding;
    int w = dlgW - 2 * m.padding - DpiScale(hwnd, 16);

    // row 1: source path label (offset to align with text inside edit control)
    dlg->hwndPathLabel =
        CreateWindowExW(0, L"STATIC", ToWStrTemp(tab->filePath), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_PATHELLIPSIS,
                        x + m.editXOff, y, w - m.editXOff, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndPathLabel, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 2: dest edit + browse button
    TempStr destPath = MakeUniqueFilePathTemp(tab->filePath);
    dlg->hwndDestEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, ToWStrTemp(destPath), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, x, y,
                        w - m.browseW - m.btnGap, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDestEdit, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    dlg->hwndBrowseBtn = CreateWindowExW(0, L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, x + w - m.browseW,
                                         y, m.browseW, m.rowH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndBrowseBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    y += m.rowH + m.rowGap;

    // row 3: action + Cancel buttons (right-aligned)
    const char* actionA = removePermissions ? _TRA("Remove PDF Permissions") : _TRA("Decrypt PDF");
    const WCHAR* action = removePermissions ? _TRW("Remove PDF Permissions") : _TRW("Decrypt PDF");
    Size actionSz = HwndMeasureText(hwnd, actionA, dlg->hFont);
    int actionW = std::max(m.btnW, actionSz.dx + DpiScale(hwnd, 28));
    int bx = x + w - m.btnW;
    dlg->hwndCancelBtn = CreateWindowExW(0, L"BUTTON", _TRW("Cancel"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, bx, y,
                                         m.btnW, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndCancelBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);
    bx -= actionW + m.btnGap;
    dlg->hwndDecryptBtn = CreateWindowExW(0, L"BUTTON", action, WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, bx, y,
                                          actionW, m.btnH, hwnd, nullptr, h, nullptr);
    SendMessageW(dlg->hwndDecryptBtn, WM_SETFONT, (WPARAM)dlg->hFont, TRUE);

    CenterDialog(hwnd, win->hwndFrame);
    if (UseDarkModeLib()) {
        DarkMode::setDarkWndSafe(hwnd);
        DarkMode::setWindowEraseBgSubclass(hwnd);
    }
    AppDialogUseStandardControls(hwnd);
    AppDialogApplyChrome(hwnd);
    dlg->brBg = CreateSolidBrush(AppDialogPanelBackgroundColor());
    dlg->brCtrl = CreateSolidBrush(ThemeWindowControlBackgroundColor());
    dlg->dpiReady = true;
    ShowWindow(hwnd, SW_SHOW);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

void ShowPdfDecryptDialog(MainWindow* win) {
    ShowPdfDecryptDialogEx(win, false);
}

void ShowPdfRemovePermissionsDialog(MainWindow* win) {
    ShowPdfDecryptDialogEx(win, true);
}
