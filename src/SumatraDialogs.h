/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

struct GlobalPrefs;

char* Dialog_GoToPage(HWND hwnd, const char* currentPageLabel, int pageCount, bool onlyNumeric = true);
char* Dialog_Find(HWND hwnd, const char* previousSearch, bool* matchCase);
char* Dialog_GetPassword(HWND hwnd, const char* fileName, bool* rememberPassword, bool* showPassword);
const char* Dialog_ChangeLanguge(HWND hwnd, const char* currLangCode);
bool Dialog_CustomZoom(HWND hwnd, bool forChm, float* currZoomInOut);
INT_PTR CreateAppDialogBox(int dlgId, HWND parent, DLGPROC dlgProc, LPARAM data);
// Modeless counterpart (CreateDialog*); caller DestroyWindow, not EndDialog.
HWND CreateAppDialogModeless(int dlgId, HWND parent, DLGPROC dlgProc, LPARAM data);
bool Dialog_ChangeScrollbar(HWND hwnd);
// pages in the order of the category list
constexpr int kSettingsPageInterface = 1;
constexpr int kSettingsPageReading = 2;
constexpr int kSettingsPageReadAloud = 3;
constexpr int kSettingsPageAi = 5;
constexpr int kSettingsPageSelection = 7;
INT_PTR Dialog_Settings(HWND hwnd, GlobalPrefs* prefs, int initialPage = 0);
bool TestShortcutOptions();
bool TestReadingPageLayout();
bool Dialog_AddFavorite(HWND hwnd, const char* pageNo, AutoFreeStr& favName);
bool Dialog_PdfTocTitle(HWND hwnd, const char* dialogTitle, const char* prompt, AutoFreeStr& title,
                        bool* setTargetToCurrentView);

enum class PrintRangeAdv {
    All = 0,
    Even,
    Odd
};
enum class PrintScaleAdv {
    None = 0,
    Shrink,
    Fit
};
enum class PrintRotationAdv {
    Auto = 0,
    Portrait,
    Landscape
};

struct Print_Advanced_Data {
    PrintRangeAdv range;
    PrintScaleAdv scale;
    PrintRotationAdv rotation;
    bool autoRotate;

    explicit Print_Advanced_Data(PrintRangeAdv range = PrintRangeAdv::All, PrintScaleAdv scale = PrintScaleAdv::Shrink,
                                 PrintRotationAdv rotation = PrintRotationAdv::Auto, bool autoRotate = true)
        : range(range), scale(scale), rotation(rotation), autoRotate(autoRotate) {}
};

HPROPSHEETPAGE CreatePrintAdvancedPropSheet(Print_Advanced_Data* data, ScopedMem<DLGTEMPLATE>& dlgTemplate);

struct MainWindow;

// defined in SumatraPDF.cpp
void ShowOptionsDialogAtPage(MainWindow* win, int page);

struct BgColorResult {
    COLORREF color;
    bool isCheckered;
    bool applyToAllFiles; // true = all files like this, false = this file only
};

bool Dialog_ChangeBackgroundColor(HWND hwnd, COLORREF currentColor, bool isCheckered, const char* allFilesLabel,
                                  BgColorResult& result);
bool Dialog_SetTabColor(HWND hwnd, COLORREF currentColor, bool isUnset, COLORREF& resultColor, bool& resultIsUnset);

TempStr ZoomLevelStr(float zoom);

// Reuse the searchable model picker for the conversation sidebar. Returned string is owned.
char* PickAiModel(HWND owner, Vec<char*>& models, const char* current);
