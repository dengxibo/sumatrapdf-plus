/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/CmdLineArgsIter.h"
#include "utils/FileUtil.h"
#include "utils/BitManip.h"
#include "utils/Dpi.h"
#include "utils/GdiPlusUtil.h"
#include "mui/Mui.h"
#include "utils/WinDynCalls.h"
#include "utils/WinUtil.h"

#include "wingui/UIModels.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"

#include "Settings.h"
#include "AppSettings.h"
#include "DisplayMode.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "DisplayModel.h"
#include "FileHistory.h"
#include "Theme.h"
#include "DarkModeSubclass.h"
#include "../ext/darkmodelib/src/UAHMenuBar.h"
#include "GlobalPrefs.h"
#include "Annotation.h"
#include "SumatraConfig.h"
#include "SumatraPDF.h"
#include "SumatraDialogs.h"
#include "MainWindow.h"
#include "WindowTab.h"
#include "ChmModel.h"
#include "resource.h"
#include "Commands.h"
#include "CommandAvailability.h"
#include "ExternalViewers.h"
#include "Favorites.h"
#include "SidebarThumbs.h"
#include "TableOfContents.h"
#include "FileThumbnails.h"
#include "Selection.h"
#include "WordLookup.h"
#include "Tabs.h"
#include "HomePage.h"
#include "Translations.h"
#include "EbookFontMenu.h"
#include "Toolbar.h"
#include "EditAnnotations.h"
#include "EbookAnnotations.h"
#include "Accelerators.h"
#include "ImageSaveCropResize.h"
#include "Menu.h"
#include "ReadAloudHighlight.h"
#include "MediaOverlayPlayer.h"
#include "PdfPageAudio.h"
#include "TextToSpeech.h"

#include "utils/Log.h"

struct BuildMenuCtx {
    WindowTab* tab = nullptr;
    Point cursorPos = {};
    bool isCbx = false;
    bool isImageCollection = false;
    bool hasSelection = false;
    bool supportsAnnotations = false;
    bool supportsEbookAnnotations = false;
    Annotation* annotationUnderCursor = nullptr;
    EbookAnnotation* ebookAnnotationUnderCursor = nullptr;
    bool hasUnsavedAnnotations = false;
    bool isCursorOnPage = false;
    bool canSendEmail = false;
    bool isPdf = false;
    bool isPdfEncrypted = false;
    bool hasToc = false;
    int pageCount = 0;
    bool isReflowableEbook = false;
    // Home-page file menu. These commands have no open document, so the
    // usual "hide when nothing is loaded" filter must not drop them.
    bool homeFileMenu = false;
    BuildMenuCtx() = default;
    ~BuildMenuCtx() = default;
};

// value associated with menu item for owner-drawn purposes
struct MenuOwnerDrawInfo {
    const char* text = nullptr;
    // copy of MENUITEMINFO fields
    uint fType = 0;
    uint fState = 0;
    bool hasSubMenu = false;
    HBITMAP hbmpChecked = nullptr;
    HBITMAP hbmpUnchecked = nullptr;
    HBITMAP hbmpItem = nullptr;
    bool iconUsesItemColor = false;
};

constexpr UINT kMenuSeparatorID = (UINT)-13;

static bool gAddCrashMeMenu = false;

// note: IDM_VIEW_SINGLE_PAGE - IDM_VIEW_CONTINUOUS and also
//       CmdZoomFIT_PAGE - CmdZoomCUSTOM must be in a continuous range!
static_assert(CmdViewLayoutLast - CmdViewLayoutFirst == 4, "view layout ids are not in a continuous range");
static_assert(CmdZoomLast - CmdZoomFirst == 18, "zoom ids are not in a continuous range");

// clang-format off
//[ ACCESSKEY_GROUP File Menu
static MenuDef menuDefFile[] = {
    {
        _TRN("New &window"),
        CmdNewWindow,
    },
    {
        _TRN("&Open..."),
        CmdOpenFile,
    },
    {
        _TRN("&Close"),
        CmdClose,
    },
    {
        _TRN("Show in &folder"),
        CmdShowInFolder,
    },
    {
        _TRN("Open Next File In Folder"),
        CmdOpenNextFileInFolder,
    },
    {
        _TRN("Open Previous File In Folder"),
        CmdOpenPrevFileInFolder,
    },
    {
        _TRN("&Save As..."),
        CmdSaveAs,
    },
    {
        _TRN("Change Password..."),
        CmdOfficeChangePassword,
    },
    {
        _TRN("Remove Password..."),
        CmdOfficeRemovePassword,
    },
    {
        _TRN("Compress PDF..."),
        CmdPdfCompress,
    },
    {
        _TRN("Scan Enhance PDF..."),
        CmdPdfScanEnhance,
    },
    {
        _TRN("Remove PDF Permissions..."),
        CmdPdfRemovePermissions,
    },
    {
        _TRN("Export pages as images..."),
        CmdExportPageImages,
    },
    {
        _TRN("Save changes to existing PDF"),
        CmdSaveAnnotations,
    },
//[ ACCESSKEY_ALTERNATIVE // only one of these two will be shown
#ifdef ENABLE_SAVE_SHORTCUT
    {
        _TRN("Save S&hortcut..."),
        CmdCreateShortcutToFile,
    },
//| ACCESSKEY_ALTERNATIVE
#else
    {
        _TRN("Re&name..."),
        CmdRenameFile,
    },
    #endif
    //] ACCESSKEY_ALTERNATIVE
    {
        _TRN("Delete"),
        CmdDeleteFile,
    },
    {
        _TRN("&Print..."),
        CmdPrint,
    },
    {
        kMenuSeparator,
        0,
    },
    //[ ACCESSKEY_ALTERNATIVE // PDF/XPS/CHM specific items are dynamically removed in RebuildFileMenu
    {
        _TRN("Open Directory in &Explorer"),
        CmdOpenWithExplorer,
    },
    {
        _TRN("Open Directory in Directory &Opus"),
        CmdOpenWithDirectoryOpus,
    },
    {
        _TRN("Open Directory in &Total Commander"),
        CmdOpenWithTotalCommander,
    },
    {
        _TRN("Open Directory in &Double Commander"),
        CmdOpenWithDoubleCommander,
    },
    {
        _TRN("Open in &Adobe Reader"),
        CmdOpenWithAcrobat,
    },
    {
        _TRN("Open in &Foxit Reader"),
        CmdOpenWithFoxIt,
    },
    {
        _TRN("Open &in PDF-XChange"),
        CmdOpenWithPdfXchange,
    },
    //| ACCESSKEY_ALTERNATIVE
    {
        _TRN("Open in &Microsoft XPS-Viewer"),
        CmdOpenWithXpsViewer,
    },
    //| ACCESSKEY_ALTERNATIVE
    {
        _TRN("Open in Microsoft &HTML Help"),
        CmdOpenWithHtmlHelp,
    },
    //] ACCESSKEY_ALTERNATIVE
    // further entries are added if specified in gGlobalPrefs.vecCommandLine
    {
        _TRN("Send by &E-mail..."),
        CmdSendByEmail,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("P&roperties"),
        CmdProperties,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("E&xit"),
        CmdExit,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP File Menu

//[ ACCESSKEY_GROUP View Menu
static MenuDef menuDefView[] = {
    {
        _TRN("Command Palette"),
        CmdCommandPalette,
    },
    {
        _TRN("&Single Page"),
        CmdSinglePageView,
    },
    {
        _TRN("&Facing"),
        CmdFacingView,
    },
    {
        _TRN("&Book View"),
        CmdBookView,
    },
    {
        _TRN("Show &Pages Continuously"),
        CmdToggleContinuousView,
    },
    {
        _TRN("Split Left and Right"),
        CmdTogglePdfSplit,
    }, {
        _TRN("Split Top and Bottom"),
        CmdToggleStackedSplit,
    },
    // TODO: "&Inverse Reading Direction" (since some Mangas might be read left-to-right)?
    {
        _TRN("Man&ga Mode"),
        CmdToggleMangaMode,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("Rotate &Left"),
        CmdRotateLeft,
    },
    {
        _TRN("Rotate &Right"),
        CmdRotateRight,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("Pr&esentation"),
        CmdTogglePresentationMode,
    },
    {
        _TRN("F&ullscreen"),
        CmdToggleFullscreen,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("Show Book&marks"),
        CmdToggleBookmarks,
    },
    {
        _TRN("Locate Current Chapter"),
        CmdTocLocateCurrentChapter,
    },
    {
        _TRN("Show &Thumbnails"),
        CmdToggleThumbnails,
    },
    {
        _TRN("Show &Menu"),
        CmdToggleMenuBar,
    },
    {
        _TRN("Show &Toolbar"),
        CmdToggleToolbar,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP View Menu

//[ ACCESSKEY_GROUP GoTo Menu
static MenuDef menuDefGoTo[] = {
    {
        _TRN("&Next Page"),
        CmdGoToNextPage,
    },
    {
        _TRN("&Previous Page"),
        CmdGoToPrevPage,
    },
    {
        _TRN("&First Page"),
        CmdGoToFirstPage,
    },
    {
        _TRN("&Last Page"),
        CmdGoToLastPage,
    },
    {
        _TRN("Pa&ge..."),
        CmdGoToPage,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("&Back"),
        CmdNavigateBack,
    },
    {
        _TRN("F&orward"),
        CmdNavigateForward,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("Fin&d..."),
        CmdFindFirst,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP GoTo Menu

static MenuDef menuDefZoomShort[] = {
    {
        _TRN("Fit &Page"),
        CmdZoomFitPage,
    },
    {
        _TRN("&Actual Size"),
        CmdZoomActualSize,
    },
    {
        _TRN("Fit &Width"),
        CmdZoomFitWidth,
    },
    {
        _TRN("Fit &Content"),
        CmdZoomFitContent,
    },
    {
        _TRN("&Shrink To Fit"),
        CmdZoomShrinkToFit,
    },
    {
        _TRN("Custom &Zoom..."),
        CmdZoomCustom,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        nullptr,
        0,
    },
};

//[ ACCESSKEY_GROUP Zoom Menu
static MenuDef menuDefZoom[] = {
    {
        _TRN("Fit &Page"),
        CmdZoomFitPage,
    },
    {
        _TRN("&Actual Size"),
        CmdZoomActualSize,
    },
    {
        _TRN("Fit &Width"),
        CmdZoomFitWidth,
    },
    {
        _TRN("Fit &Content"),
        CmdZoomFitContent,
    },
    {
        _TRN("&Shrink To Fit"),
        CmdZoomShrinkToFit,
    },
    {
        _TRN("Custom &Zoom..."),
        CmdZoomCustom,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        "6400%",
        CmdZoom6400,
    },
    {
        "3200%",
        CmdZoom3200,
    },
    {
        "1600%",
        CmdZoom1600,
    },
    {
        "800%",
        CmdZoom800,
    },
    {
        "400%",
        CmdZoom400,
    },
    {
        "200%",
        CmdZoom200,
    },
    {
        "150%",
        CmdZoom150,
    },
    {
        "125%",
        CmdZoom125,
    },
    {
        "100%",
        CmdZoom100,
    },
    {
        "50%",
        CmdZoom50,
    },
    {
        "25%",
        CmdZoom25,
    },
    {
        "12.5%",
        CmdZoom12_5,
    },
    {
        "8.33%",
        CmdZoom8_33,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Zoom Menu

// TODO: replace with CmdetTheme
MenuDef menuDefThemes[] = {
    {
        nullptr,
        0,
    },
};

//[ ACCESSKEY_GROUP Settings Menu
static MenuDef menuDefSettings[] = {
#if 0
    { _TRN("Contribute Translation"),       CmdContributeTranslation },
    { kMenuSeparator,                             0                  },
#endif
    {
        _TRN("&Theme"),
        (UINT_PTR)menuDefThemes,
    },
    {
        _TRN("&Options..."),
        CmdOptions,
    },
    {
        _TRN("Change Language"),
        CmdChangeLanguage,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("Associate Common Document Formats..."),
        CmdAssociateCommonFileTypes,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Settings Menu

//[ ACCESSKEY_GROUP Favorites Menu
static MenuDef menuDefTabGroups[] = {
    {
        _TRN("Save Tab Group"),
        CmdTabGroupSave,
    },
    {
        _TRN("Restore Tab Group"),
        CmdTabGroupRestore,
    },
    {
        nullptr,
        0,
    },
};

MenuDef menuDefFavorites[] = {
    {
        _TRN("Add to favorites"),
        CmdFavoriteAdd,
    },
    {
        _TRN("Remove from favorites"),
        CmdFavoriteDel,
    },
    {
        _TRN("Show Favorites"),
        CmdFavoriteToggle,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("Tab Groups"),
        (UINT_PTR)menuDefTabGroups,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Favorites Menu


//[ ACCESSKEY_GROUP Help Menu
static MenuDef menuDefHelp[] = {
    {
        _TRN("&Manual"),
        CmdHelpOpenManual,
    },
    {
        _TRN("&Keyboard Shortcuts"),
        CmdHelpOpenKeyboardShortcuts
    },
    {
        _TRN("Manual On Website"),
        CmdHelpOpenManualOnWebsite,
    },
    {
        _TRN("Visit &Website"),
        CmdHelpVisitWebsite,
    },
    {
        _TRN("Check for &Updates"),
        CmdCheckUpdate,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("&About"),
        CmdHelpAbout,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Help Menu

//[ ACCESSKEY_GROUP Context Menu (Selection)
static MenuDef menuDefSelection[] = {
    {
        _TRN("&Translate"),
        CmdTranslateSelection,
    },
    {
        _TRN("Ask &AI"),
        CmdAnalyzeSelectionWithDoubao,
    },
    {
        _TRN("Look Up &Selection"),
        CmdLookupSelection,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("Select &All"),
        CmdSelectAll,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Context Menu (Selection)

//[ ACCESSKEY_GROUP Menu (Selection)
static MenuDef menuDefMainSelection[] = {
    {
        _TRN("&Copy To Clipboard"),
        CmdCopySelection,
    },
    {
        _TRN("Select &All"),
        CmdSelectAll,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Menu (Selection)

//[ ACCESSKEY_GROUP Menubar
// Read Aloud stays on the canvas context menu and Settings; not a menubar top-level.
static MenuDef menuDefMenubar[] = {
    {
        _TRN("&File"),
        (UINT_PTR)menuDefFile,
    },
    {
        _TRN("&View"),
        (UINT_PTR)menuDefView,
    },
    {
        _TRN("&Go To"),
        (UINT_PTR)menuDefGoTo,
    },
    {
        _TRN("&Zoom"),
        (UINT_PTR)menuDefZoom,
    },
    {
        _TRN("S&election"),
        (UINT_PTR)menuDefMainSelection,
    },
    {
        _TRN("F&avorites"),
        (UINT_PTR)menuDefFavorites,
    },
    {
        _TRN("&Settings"),
        (UINT_PTR)menuDefSettings,
    },
    {
        _TRN("&Help"),
        (UINT_PTR)menuDefHelp,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Menubar

//[ ACCESSKEY_GROUP Context Menu (Create annot from selection)
static MenuDef menuDefCreateAnnotFromSelection[] = {
    {_TRN("Cover Selection"), CmdCreateCover},
    {
        _TRN("&Highlight"),
        CmdCreateAnnotHighlight,
    },
    {
        _TRN("&Underline"),
        CmdCreateAnnotUnderline,
    },
    {
        _TRN("&Strike Out"),
        CmdCreateAnnotStrikeOut,
    },
    {
        _TRN("S&quiggly"),
        CmdCreateAnnotSquiggly,
    },
    //{ _TRN("Redact"), CmdCreateAnnotRedact, },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Context Menu (Create annot from selection)

//[ ACCESSKEY_GROUP Context Menu (Create annot under cursor)
static MenuDef menuDefCreateAnnotUnderCursor[] = {
    {
        _TRN("&Text"),
        CmdCreateAnnotText,
    },
    {
        _TRN("&Free Text"),
        CmdCreateAnnotFreeText,
    },
    {
        _TRN("&Stamp"),
        CmdCreateAnnotStamp,
    },
    {
        _TRN("Si&gnature..."),
        CmdAddHandwrittenSignature,
    },
    {
        _TRN("Line"),
        CmdCreateAnnotLine,
    },
    {
        _TRN("Rectangle Outline"),
        CmdCreateAnnotSquareOutline,
    },
    {
        _TRN("Rectangle Area"),
        CmdCreateAnnotSquare,
    },
    {
        _TRN("Circle"),
        CmdCreateAnnotCircle,
    },
    //{
    //    _TRN("Polygon"),
    //    CmdCreateAnnotPolygon,
    //},
    {
        _TRN("Poly Line"),
        CmdCreateAnnotPolyLine,
    },
    //{ _TRN("Ink"), CmdCreateAnnotInk, },
    //{ _TRN("File Attachment"), CmdCreateAnnotFileAttachment, },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Context Menu (Create annot under cursor)

//[ ACCESSKEY_GROUP Context Menu (Image)
static MenuDef menuDefContextImage[] = {
    {
        _TRN("View Image"),
        CmdViewImage,
    },
    {
        _TRN("C&opy To Clipboard"),
        CmdCopyImage,
    },
    {
        _TRN("&Save"),
        CmdSaveImage,
    },
    {
        _TRN("C&rop"),
        CmdCropImage,
    },
    {
        _TRN("R&esize"),
        CmdResizeImage,
    },
    {
        _TRN("Convert to &PDF"),
        CmdConvertImageToPdf,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Context Menu (Image)

// Page repair and OCR. Not about the spot that was clicked, so they stay
// behind one item instead of four rows on the page menu.
//[ ACCESSKEY_GROUP Context Menu (Page tools)
static MenuDef menuDefContextPage[] = {
    {
        _TRN("OCR region"),
        CmdOcrRegion,
    },
    {
        _TRN("Recognize Current Page"),
        CmdOcrCurrentPage,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("Deskew &Page"),
        CmdDeskewPage,
    },
    {
        _TRN("Manually Adjust Pages..."),
        CmdPdfRotatePages,
    },
    {
        _TRN("Set TOC Item to Current Page"),
        CmdPdfTocSetCurrentPage,
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Context Menu (Page tools)

//[ ACCESSKEY_GROUP Context Menu (Main)
static MenuDef menuDefContext[] = {
    {
        _TRN("Start Reading From Cursor Position"),
        CmdReadAloudFromCursor,
    },
    {
        _TRN("Pause Reading"),
        CmdPauseReadAloud,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("&Copy Selection"),
        CmdCopySelection,
    },
    {
        _TRN("Copy as One Paragraph"),
        CmdCopySelectionAsSingleParagraph,
    },
    {
        _TRN("Ask &AI"),
        CmdAnalyzeSelectionWithDoubao,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("Copy &Link Address"),
        CmdCopyLinkTarget,
    },
    {
        _TRN("Copy Co&mment"),
        CmdCopyComment,
    },
    {
        _TRN("Save Attachment"),
        CmdSaveAttachment,
    },
    {
        _TRN("&Image"),
        (UINT_PTR)menuDefContextImage,
    },
    // note: strings cannot be "" or else items are not there
    {
        "Add to favorites",
        CmdFavoriteAdd,
    },
    {
        "Remove from favorites",
        CmdFavoriteDel,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("&Page Tools"),
        (UINT_PTR)menuDefContextPage,
    },
    {
        kMenuSeparator,
        kMenuSeparatorID,
    },
    {
        _TRN("Create Annotation From Selection"),
        (UINT_PTR)menuDefCreateAnnotFromSelection,
    },
    {
        _TRN("Create Annotation &Under Cursor"),
        (UINT_PTR)menuDefCreateAnnotUnderCursor,
    },
    {
        _TRN("Edit Annotations"),
        CmdEditAnnotations,
    },
    {
        _TRN("Delete Annotation"),
        CmdDeleteAnnotation,
    },
    {
        _TRN("Save changes to existing PDF"),
        CmdSaveAnnotations,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("Reveal All Covers"),
        CmdToggleCovers,
    },
    {
        _TRN("Change Cover Color..."),
        CmdChangeCoverColor,
    },
    {
        _TRN("Delete Cover"),
        CmdDeleteCover,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("Show Errors"),
        CmdShowErrors,
    },
    {
        _TRN("Show &Toolbar"),
        CmdToggleToolbar,
    },
    {
        _TRN("E&xit Fullscreen"),
        CmdToggleFullscreen, // only seen in full-screen mode
    },
    {
        nullptr,
        0,
    },
};
//] ACCESSKEY_GROUP Context Menu (Main)

//[ ACCESSKEY_GROUP Context Menu (Start)
static MenuDef menuDefContextStart[] = {
    {
        _TRN("&Open Document"),
        CmdOpenSelectedDocument,
    },
    {
        _TRN("Show in folder"),
        CmdShowInFolder,
    },
    {
        _TRN("&Pin Document"),
        CmdPinSelectedDocument,
    },
    {
        kMenuSeparator,
        0,
    },
    {
        _TRN("&Remove From History\tDel"),
        CmdForgetSelectedDocument,
    },
    {
        _TRN("Delete File"),
        CmdDeleteFile,
    },
    {
        nullptr,
        0,
    },
};

//] ACCESSKEY_GROUP Context Menu (Start)
// clang-format on

// clang-format off
// those menu items will be disabled if no document is opened, enabled otherwise
static UINT_PTR disableIfNoDocument[] = {
    CmdRotateLeft,
    CmdRotateRight,
    CmdDeskewPage,
    CmdDeskewAllScannedPages,
    CmdPdfRotatePages,
    CmdGoToNextPage,
    CmdGoToPrevPage,
    CmdGoToFirstPage,
    CmdGoToLastPage,
    CmdNavigateBack,
    CmdNavigateForward,
    CmdGoToPage,
    CmdFindFirst,
    CmdSaveAs,
    CmdCreateShortcutToFile,
    CmdSendByEmail,
    CmdSelectAll,
    CmdProperties,
    CmdTogglePresentationMode,
    CmdRenameFile,
    CmdDeleteFile,
    CmdShowInFolder,
    CmdOpenNextFileInFolder,
    CmdOpenPrevFileInFolder,
    CmdToggleInverseSearch,
    CmdInvokeInverseSearch,
    // IDM_VIEW_WITH_XPS_VIEWER and IDM_VIEW_WITH_HTML_HELP
    // are removed instead of disabled (and can remain enabled
    // for broken XPS/CHM documents)
};

static UINT_PTR disableIfDirectoryOrBrokenPDF[] = {
    CmdRenameFile,
    CmdDeleteFile,
    CmdSendByEmail,
    CmdOpenWithAcrobat,
    CmdOpenWithFoxIt,
    CmdOpenWithPdfXchange,
    CmdShowInFolder, // TODO: why?
};

UINT_PTR disableIfNoSelection[] = {
    CmdCopySelection,
    CmdCopySelectionAsSingleParagraph,
    CmdTranslateSelection,
    CmdAnalyzeSelectionWithDoubao,
    CmdLookupSelection,
    CmdCreateAnnotHighlight,
    CmdCreateAnnotSquiggly,
    CmdCreateAnnotStrikeOut,
    CmdCreateAnnotUnderline,
    0,
};

static UINT_PTR menusNoTranslate[] = {
    CmdZoom6400,
    CmdZoom3200,
    CmdZoom1600,
    CmdZoom800,
    CmdZoom400,
    CmdZoom200,
    CmdZoom150,
    CmdZoom125,
    CmdZoom100,
    CmdZoom50,
    CmdZoom25,
    CmdZoom12_5,
    CmdZoom8_33,
};

UINT_PTR removeIfNoInternetPerms[] = {
    CmdCheckUpdate,
    CmdTranslateSelection,
    CmdAnalyzeSelectionWithDoubao,
    CmdOpenAskAi,
    CmdCaptureRegionForAskAi,
    CmdHelpVisitWebsite,
    CmdHelpOpenManualOnWebsite,
    CmdHelpOpenKeyboardShortcuts,
    CmdContributeTranslation,
    0,
};

UINT_PTR removeIfNoFullscreenPerms[] = {
    CmdTogglePresentationMode,
    CmdToggleFullscreen,
    0,
};

UINT_PTR removeIfNoPrefsPerms[] = {
    CmdOptions,
    CmdAdvancedOptions,
    CmdPinSelectedDocument,
    CmdForgetSelectedDocument,
    CmdFavoriteAdd,
    CmdFavoriteDel,
    CmdFavoriteToggle,
    0,
};

UINT_PTR removeIfNoCopyPerms[] = {
    CmdTranslateSelection,
    CmdAnalyzeSelectionWithDoubao,
    CmdLookupSelection,
    CmdSelectAll,

    CmdCopySelection,
    CmdCopySelectionAsSingleParagraph,
    CmdCopyLinkTarget,
    CmdCopyComment,
    CmdCopyImage,
    (UINT_PTR)menuDefSelection,
    (UINT_PTR)menuDefMainSelection,
    0,
};

// TODO: all prefs params also fall under disk access
// also CanViewExternally()
UINT_PTR removeIfNoDiskAccessPerm[] = {
    CmdNewWindow, // ???
    CmdOpenFile,
    CmdOpenNextFileInFolder,
    CmdOpenPrevFileInFolder,
    CmdClose, // ???
    CmdShowInFolder,
    CmdSaveAs,
    CmdRenameFile,
    CmdDeleteFile,
    CmdSendByEmail, // ???
    CmdContributeTranslation, // ???
    CmdAdvancedOptions,
    CmdAdvancedSettings,
    CmdFavoriteAdd,
    CmdFavoriteDel,
    CmdFavoriteToggle,
    CmdOpenSelectedDocument,
    CmdPinSelectedDocument,
    CmdForgetSelectedDocument,
    CmdInvokeInverseSearch,
    CmdCreateShortcutToFile,
    CmdSaveEmbeddedFile,
    CmdShowLog,
    0,
};

UINT_PTR removeIfAnnotsNotSupported[] = {
    CmdSaveAnnotations,
    CmdSaveAnnotationsNewFile,
    CmdEditAnnotations,
    CmdDeleteAnnotation,
    CmdShowAnnotations,
    CmdHideAnnotations,
    CmdToggleShowAnnotations,
    (UINT_PTR)menuDefCreateAnnotFromSelection,
    (UINT_PTR)menuDefCreateAnnotUnderCursor,
    CmdAddHandwrittenSignature,
    0,
};

UINT_PTR removeIfChm[] = {
    CmdSinglePageView,
    CmdFacingView,
    CmdBookView,
    CmdToggleContinuousView,
    CmdRotateLeft,
    CmdRotateRight,
    CmdDeskewPage,
    CmdDeskewAllScannedPages,
    CmdTogglePresentationMode,
    CmdZoomFitPage,
    CmdZoomActualSize,
    CmdZoomFitWidth,
    CmdZoomFitContent,
    CmdZoomShrinkToFit,
    CmdZoom6400,
    CmdZoom3200,
    CmdZoom1600,
    CmdZoom800,
    CmdZoom12_5,
    CmdZoom8_33,
    CmdInvokeInverseSearch,
    (UINT_PTR)menuDefContext,
    0,
};
// clang-format on

static bool __cmdIdInList(UINT_PTR cmdId, UINT_PTR* idsList, int n) {
    for (int i = 0; i < n; i++) {
        UINT_PTR id = idsList[i];
        if (id == cmdId) {
            return true;
        }
    }
    return false;
}

#define cmdIdInList(name) __cmdIdInList(cmdId, name, dimof(name))

static void AddFileMenuItem(HMENU menuFile, const char* filePath, int index) {
    ReportIf(!filePath || !menuFile);
    if (!filePath || !menuFile) {
        return;
    }

    TempStr menuString = path::GetBaseNameTemp(filePath);
    // shorten very long file names so that menu isn't too wide
    const size_t kMaxRunes = 70;
    menuString = ShortenStringUtf8InTheMiddleTemp(menuString, kMaxRunes);

    TempStr fileName = MenuToSafeStringTemp(menuString);
    int menuIdx = (int)((index + 1) % 10);
    menuString = str::FormatTemp("&%d) %s", menuIdx, fileName);
    uint menuId = CmdFileHistoryFirst + index;
    uint flags = MF_BYCOMMAND | MF_ENABLED | MF_STRING;
    InsertMenuW(menuFile, CmdExit, flags, menuId, ToWStrTemp(menuString));
}

static void AppendRecentFilesToMenu(HMENU m) {
    if (!CanAccessDisk()) {
        return;
    }

    int i;
    for (i = 0; i < kFileHistoryMaxRecent; i++) {
        FileState* fs = gFileHistory.Get(i);
        if (!fs || fs->isMissing) {
            break;
        }
        const char* fp = fs->filePath;
        if (!fp) {
            // comes from settings file so can be missing due to user modifications
            continue;
        }
        AddFileMenuItem(m, fp, i);
    }
#if 0
    AddFileMenuItem(
        m,
        "\xf0\x9f\xa4\xa3\xf0\x9f\x98\x8a\xf0\x9f\x98\x82\xe2\x9d\xa4\xf0\x9f\x98\x8d\xf0\x9f\x98\x92\xf0\x9f\x91\x8c"
        "\xf0\x9f\x98\x98\xf0\x9f\x92\x95\xf0\x9f\x98\x81\xf0\x9f\x91\x8d\xf0\x9f\x99\x8c\xf0\x9f\xa4\xa6\xe2\x80\x8d"
        "\xe2\x99\x80\xef\xb8\x8f\xf0\x9f\xa4\xa6\xe2\x80\x8d\xe2\x99\x82\xef\xb8\x8f\xf0\x9f\xa4\xb7\xe2\x80\x8d\xe2"
        "\x99\x80\xef\xb8\x8f\xf0\x9f\xa4\xb7\xe2\x80\x8d\xe2\x99\x82\xef\xb8\x8f\x2e\x70\x64\x66",
        i++);
#endif

    if (i > 0) {
        InsertMenuW(m, CmdExit, MF_BYCOMMAND | MF_SEPARATOR, 0, nullptr);
    }
}

// In single-page view the canvas beside the sheet still belongs to that page.
// A right-click there should offer the same menu as a click on the paper.
static int PageNoForCanvasContextMenu(DisplayModel* dm, Point pt) {
    if (!dm) {
        return -1;
    }
    int pageNo = dm->GetPageNoByPoint(pt);
    if (pageNo > 0) {
        return pageNo;
    }
    if (dm->GetDisplayMode() != DisplayMode::SinglePage) {
        return pageNo;
    }
    int cur = dm->CurrentPageNo();
    return cur > 0 ? cur : pageNo;
}

// A click in the single-page margin is not inside the sheet. Pull it onto the
// page edge so "create annotation under cursor" still has a page point.
static Point ClampCanvasPointOntoPage(DisplayModel* dm, Point pt, int pageNo) {
    if (!dm || pageNo <= 0 || dm->GetPageNoByPoint(pt) > 0) {
        return pt;
    }
    PageInfo* pi = dm->GetPageInfo(pageNo);
    if (!pi || pi->pageOnScreen.IsEmpty()) {
        return pt;
    }
    Rect r = pi->pageOnScreen;
    int right = r.x + r.dx - 1;
    int bottom = r.y + r.dy - 1;
    if (right < r.x) {
        right = r.x;
    }
    if (bottom < r.y) {
        bottom = r.y;
    }
    int x = pt.x;
    int y = pt.y;
    if (x < r.x) {
        x = r.x;
    } else if (x > right) {
        x = right;
    }
    if (y < r.y) {
        y = r.y;
    } else if (y > bottom) {
        y = bottom;
    }
    return Point{x, y};
}

BuildMenuCtx* NewBuildMenuCtx(WindowTab* tab, Point pt) {
    auto ctx = new BuildMenuCtx;
    if (!tab) {
        return ctx;
    }
    ctx->tab = tab;
    ctx->cursorPos = pt;
    EngineBase* engine = tab->GetEngine();
    if (engine && (engine->kind == kindEngineComicBooks)) {
        ctx->isCbx = true;
    }
    if (engine && engine->IsImageCollection()) {
        ctx->isImageCollection = true;
    }
    ctx->supportsAnnotations = EngineSupportsAnnotations(engine) && !tab->win->isFullScreen;
    ctx->supportsEbookAnnotations = EbookAnnotationsSupported(tab) && !tab->win->isFullScreen;
    ctx->hasUnsavedAnnotations = EngineHasUnsavedAnnotations(engine);
    ctx->canSendEmail = CanSendAsEmailAttachment(tab);
    ctx->isPdf = CouldBePDFDoc(tab);
    if (ctx->isPdf) {
        ctx->isPdfEncrypted = EngineMupdfIsEncrypted(engine);
    }

    DisplayModel* dm = tab->AsFixed();
    if (dm) {
        int pageNoUnderCursor = PageNoForCanvasContextMenu(dm, pt);
        if (pageNoUnderCursor > 0) {
            ctx->isCursorOnPage = true;
        }
    }
    if (dm && ctx->supportsAnnotations) {
        ctx->annotationUnderCursor = dm->GetAnnotationAtPos(pt, nullptr);
    }
    if (dm && ctx->supportsEbookAnnotations) {
        ctx->ebookAnnotationUnderCursor = EbookAnnotationsGetAt(tab, dm, pt);
    }
    ctx->hasSelection = tab->win->showSelection && tab->selectionOnPage;
    ctx->hasToc = tab->ctrl && tab->ctrl->HasToc();
    ctx->pageCount = tab->ctrl ? tab->ctrl->PageCount() : 0;
    ctx->isReflowableEbook = IsReflowableEbookTabForFontMenu(tab);
    return ctx;
}

void DeleteBuildMenuCtx(BuildMenuCtx* ctx) {
    delete ctx;
}

static void AppendCommandsToMenu(HMENU m, const Vec<CustomCommand*>& cmds, bool isEnabled) {
    for (CustomCommand* cmd : cmds) {
        if (!cmd->name) {
            continue;
        }
        TempStr menuString = (TempStr)cmd->name;
        int cmdId = cmd->id;
        menuString = AppendAccelKeyToMenuStringTemp(menuString, cmdId);
        UINT flags = MF_STRING;
        flags |= isEnabled ? MF_ENABLED : MF_DISABLED;
        WCHAR* ws = ToWStrTemp(menuString);
        AppendMenuW(m, flags, (UINT_PTR)cmd->id, ws);
    }
}

static void AppendThemesToMenu(HMENU m) {
    Vec<CustomCommand*> cmds;
    GetCommandsWithOrigId(cmds, CmdSetTheme);
    AppendCommandsToMenu(m, cmds, true);
    // The native menubar refreshes state from WM_INITMENUPOPUP, but the
    // titlebar/rebar popup can display these freshly built submenus without
    // going through that window path. Initialize the radio state here so both
    // menu presentations consistently show the active theme.
    if (gFirstSetThemeCmdId > 0 && gLastSetThemeCmdId >= gFirstSetThemeCmdId &&
        gCurrSetThemeCmdId >= gFirstSetThemeCmdId && gCurrSetThemeCmdId <= gLastSetThemeCmdId) {
        CheckMenuRadioItem(m, gFirstSetThemeCmdId, gLastSetThemeCmdId, gCurrSetThemeCmdId, MF_BYCOMMAND);
    }
}

static void AppendExternalViewersToMenu(HMENU menuFile, const char* filePath) {
    if (!CanAccessDisk() || (filePath && !file::Exists(filePath))) {
        return;
    }
    Vec<CustomCommand*> cmds;
    GetCommandsWithOrigId(cmds, CmdViewWithExternalViewer);
    for (CustomCommand* cmd : cmds) {
        const char* commandLine = GetCommandStringArg(cmd, kCmdArgCommandLine, nullptr);
        const char* filter = GetCommandStringArg(cmd, kCmdArgFilter, nullptr);
        if (str::IsEmptyOrWhiteSpace(commandLine)) {
            continue;
        }
        if (filter && !(filePath && PathMatchFilter(filePath, filter))) {
            continue;
        }
        char* name = (char*)cmd->name;
        if (str::IsEmptyOrWhiteSpace(cmd->name)) {
            if (str::IsEmptyOrWhiteSpace(name)) {
                CmdLineArgsIter args(ToWStrTemp(commandLine));
                int nArgs = args.nArgs - 2;
                if (nArgs <= 0) {
                    continue;
                }
                char* arg0 = args.at(2 + 0);
                name = str::DupTemp(path::GetBaseNameTemp(arg0));
                char* pos = str::FindChar(name, '.');
                if (pos) {
                    *pos = 0;
                }
            }
        }
        // TempStr menuString = str::FormatTemp(_TRA("Open in %s"), name);
        TempStr menuString = name;
        int cmdId = cmd->id;
        menuString = AppendAccelKeyToMenuStringTemp(menuString, cmdId);
        TempWStr ws = ToWStrTemp(menuString);
        InsertMenuW(menuFile, cmdId, MF_BYCOMMAND | MF_ENABLED | MF_STRING, (UINT_PTR)cmdId, ws);
        if (!filePath) {
            MenuSetEnabled(menuFile, cmdId, false);
        }
    }
}

// shows duplicate separator if no external viewers
static void DynamicPartOfFileMenu(HMENU menu, BuildMenuCtx* ctx) {
    AppendRecentFilesToMenu(menu);

    // Suppress menu items that depend on specific software being installed:
    // e-mail client, Adobe Reader, Foxit, PDF-XChange
    // Don't hide items here that won't always be hidden
    // (MenuUpdateStateForWindow() is for that)
    WindowTab* tab = ctx->tab;

    int idFirst = CmdOpenWithKnownExternalViewerFirst + 1;
    int idLast = CmdOpenWithKnownExternalViewerLast;
    for (int cmdId = idFirst; cmdId < idLast; cmdId++) {
        auto [remove, disable] = GetCommandIdState(ctx, cmdId);
        if (remove || disable) {
            MenuRemove(menu, cmdId);
        }
    }
}

void RemoveBadMenuSeparators(HMENU menu);

// MF_BYCOMMAND on the top popup does not always see items that live in a submenu.
static HMENU MenuContainingItem(HMENU menu, UINT id) {
    if (!menu) {
        return nullptr;
    }
    if (MenuHasItem(menu, (int)id)) {
        return menu;
    }
    int n = GetMenuItemCount(menu);
    for (int i = 0; i < n; i++) {
        HMENU sub = GetSubMenu(menu, i);
        if (!sub) {
            continue;
        }
        if (HMENU found = MenuContainingItem(sub, id)) {
            return found;
        }
    }
    return nullptr;
}

static void RemoveEmptySubmenus(HMENU menu) {
    if (!menu) {
        return;
    }
    for (int i = GetMenuItemCount(menu) - 1; i >= 0; --i) {
        HMENU sub = GetSubMenu(menu, i);
        if (!sub) {
            continue;
        }
        RemoveBadMenuSeparators(sub);
        RemoveEmptySubmenus(sub);
        if (GetMenuItemCount(sub) == 0) {
            RemoveMenu(menu, (UINT)i, MF_BYPOSITION);
            DestroyMenu(sub);
        }
    }
}

void RemoveBadMenuSeparators(HMENU menu) {
    int nMenus;
    // remove separator items at the beginning
again1:
    nMenus = GetMenuItemCount(menu);
    if (nMenus == 0) {
        return;
    }
    UINT id = GetMenuItemID(menu, 0);
    if (id == kMenuSeparatorID) {
        RemoveMenu(menu, 0, MF_BYPOSITION);
        goto again1;
    }
    // remove separator items at the end
again2:
    nMenus = GetMenuItemCount(menu);
    if (nMenus == 0) {
        return;
    }
    id = GetMenuItemID(menu, nMenus - 1);
    if (id == kMenuSeparatorID) {
        RemoveMenu(menu, nMenus - 1, MF_BYPOSITION);
        goto again2;
    }
    // remove 2 or more consequitive separator items
again3:
    nMenus = GetMenuItemCount(menu);
    for (int i = 1; i < nMenus; i++) {
        id = GetMenuItemID(menu, i);
        UINT idPrev = GetMenuItemID(menu, i - 1);
        if ((id == idPrev) && (id == kMenuSeparatorID)) {
            RemoveMenu(menu, i, MF_BYPOSITION);
            goto again3;
        }
    }
}

// returns true if the command only makes sense when a document is open
// https://github.com/sumatrapdfreader/sumatrapdf/issues/5657
bool CmdRequiresDocument(int cmdId) {
    if (cmdIdInList(disableIfNoDocument)) {
        return true;
    }
    if (cmdId >= CmdZoomFirst && cmdId <= CmdZoomLast) {
        return true;
    }
    switch (cmdId) {
        case CmdPrint:
        case CmdFindNext:
        case CmdFindPrev:
        case CmdFindNextSel:
        case CmdFindPrevSel:
        case CmdFindToggleMatchCase:
        case CmdFindToggleMatchWholeWord:
        case CmdZoomIn:
        case CmdZoomOut:
        case CmdZoomFitWidthAndContinuous:
        case CmdZoomFitPageAndSinglePage:
            return true;
    }
    return false;
}

// returns [remove, disable] state of the command
std::pair<bool, bool> GetCommandIdState(BuildMenuCtx* ctx, UINT_PTR cmdId) {
    // MenuDef submenu templates (pointers) are not commands; don't filter them
    // through command visibility (would drop the whole menubar on the home tab).
    if (cmdId > (UINT_PTR)CmdLast + 10000) {
        return {false, false};
    }
    if (ctx && ctx->homeFileMenu &&
        (cmdId == CmdOpenSelectedDocument || cmdId == CmdShowInFolder || cmdId == CmdPinSelectedDocument ||
         cmdId == CmdForgetSelectedDocument || cmdId == CmdDeleteFile)) {
        return {false, false};
    }
    AppCommandCtx appCtx;
    if (ctx && ctx->tab && ctx->tab->win) {
        appCtx = NewAppCommandCtx(ctx->tab->win, ctx->cursorPos);
        appCtx.hasSelection = ctx->hasSelection;
        appCtx.supportsAnnots = ctx->supportsAnnotations || ctx->supportsEbookAnnotations;
        appCtx.annotationUnderCursor = ctx->annotationUnderCursor;
        appCtx.hasUnsavedAnnotations = ctx->hasUnsavedAnnotations;
        appCtx.isCursorOnPage = ctx->isCursorOnPage;
        appCtx.canSendEmail = ctx->canSendEmail;
        appCtx.isPdf = ctx->isPdf;
        appCtx.isPdfEncrypted = ctx->isPdfEncrypted;
        appCtx.hasToc = ctx->hasToc;
        appCtx.pageCount = ctx->pageCount;
        appCtx.isCbx = ctx->isCbx;
        appCtx.isImageCollection = ctx->isImageCollection;
    }
    CommandVisibility visibility = GetCommandVisibility((int)cmdId, appCtx, CommandSurface::Menu);
    bool centralizedRemove = CommandShouldRemove(visibility);
    bool centralizedDisable = CommandShouldDisable(visibility);
    if (!gGlobalPrefs->enableAskAI && (cmdId == CmdAnalyzeSelectionWithDoubao || cmdId == CmdOpenAskAi)) {
        centralizedRemove = true;
    }
    if (cmdId == CmdOpenAskAi && !HasPermission(Perm::InternetAccess)) {
        centralizedRemove = true;
    }
    if (!gGlobalPrefs->enableInlineTranslate && cmdId == CmdTranslateSelection) {
        centralizedRemove = true;
    }
    if (ctx && ctx->supportsEbookAnnotations) {
        if (cmdId == CmdDeleteAnnotation && ctx->ebookAnnotationUnderCursor) {
            centralizedDisable = false;
        }
        bool isEbookAnnotationCommand =
            cmdId == CmdEditAnnotations || cmdId == CmdDeleteAnnotation || cmdId == CmdShowAnnotations ||
            cmdId == CmdHideAnnotations || cmdId == CmdToggleShowAnnotations || cmdId == CmdCreateAnnotHighlight ||
            cmdId == CmdCreateAnnotUnderline || cmdId == CmdCreateAnnotSquiggly || cmdId == CmdCreateAnnotStrikeOut ||
            cmdId == CmdCreateAnnotText || cmdId == CmdCreateAnnotFreeText || cmdId == CmdCreateAnnotStamp ||
            cmdId == CmdCreateAnnotCaret || cmdId == CmdCreateAnnotLine || cmdId == CmdCreateAnnotSquare ||
            cmdId == CmdCreateAnnotSquareOutline || cmdId == CmdCreateAnnotCircle || cmdId == CmdCreateAnnotPolyLine ||
            cmdId == CmdCreateAnnotInk || cmdId == CmdAddHandwrittenSignature ||
            cmdId == (UINT_PTR)menuDefCreateAnnotFromSelection || cmdId == (UINT_PTR)menuDefCreateAnnotUnderCursor;
        if (isEbookAnnotationCommand) {
            centralizedRemove = false;
        }
    }
    return {centralizedRemove, centralizedDisable};

#if 0
    bool remove = false;
    bool disable = false;
    if (!HasPermission(Perm::InternetAccess)) {
        remove |= cmdIdInList(removeIfNoInternetPerms);
    }
    if (!gGlobalPrefs->enableAskAI && cmdId == CmdAnalyzeSelectionWithDoubao) {
        remove = true;
    }
    if (!gGlobalPrefs->enableInlineTranslate && cmdId == CmdTranslateSelection) {
        remove = true;
    }
    if (!HasPermission(Perm::FullscreenAccess)) {
        remove |= cmdIdInList(removeIfNoFullscreenPerms);
    }
    if (!HasPermission(Perm::SavePreferences)) {
        remove |= cmdIdInList(removeIfNoPrefsPerms);
    }
    if (!HasPermission(Perm::PrinterAccess)) {
        remove |= (cmdId == CmdPrint);
    }
    if (!CanAccessDisk()) {
        remove |= cmdIdInList(removeIfNoDiskAccessPerm);
        // editing annotations also requires disk access
        remove |= cmdIdInList(removeIfAnnotsNotSupported);
        if (cmdId >= CmdOpenWithKnownExternalViewerFirst && cmdId <= CmdOpenWithKnownExternalViewerLast) {
            remove = true;
        }
    }
    if (!HasPermission(Perm::CopySelection)) {
        remove |= cmdIdInList(removeIfNoCopyPerms);
    }
    if ((cmdId == CmdCheckUpdate) && gIsStoreBuild) {
        remove = true;
    }

    if (!ctx) {
        return {remove, disable};
    }

    {
        int idFirst = CmdOpenWithKnownExternalViewerFirst + 1;
        int idLast = CmdOpenWithKnownExternalViewerLast;
        int cmd = (int)cmdId;
        if (cmd >= idFirst && cmd <= idLast) {
            remove = !CanViewWithKnownExternalViewer(ctx->tab, cmd);
            return {remove, disable};
        }
    }

    remove |= (ctx->tab && ctx->tab->AsChm() && cmdIdInList(removeIfChm));
    remove |= (!ctx->isCbx && (cmdId == CmdToggleMangaMode));
    remove |= (ctx->isImageCollection && (cmdId == CmdDocumentExtractText));
    bool isEbookAnnotationCommand =
        ctx->supportsEbookAnnotations &&
        (cmdId == CmdEditAnnotations || cmdId == CmdDeleteAnnotation || cmdId == CmdShowAnnotations ||
         cmdId == CmdHideAnnotations || cmdId == CmdToggleShowAnnotations ||
         cmdId == CmdCreateAnnotHighlight || cmdId == CmdCreateAnnotUnderline || cmdId == CmdCreateAnnotSquiggly ||
         cmdId == CmdCreateAnnotStrikeOut || cmdId == CmdCreateAnnotText || cmdId == CmdCreateAnnotFreeText ||
         cmdId == CmdCreateAnnotStamp || cmdId == CmdCreateAnnotCaret || cmdId == CmdCreateAnnotLine ||
         cmdId == CmdCreateAnnotSquare || cmdId == CmdCreateAnnotCircle || cmdId == (UINT_PTR)menuDefCreateAnnotFromSelection ||
         cmdId == (UINT_PTR)menuDefCreateAnnotUnderCursor);
    remove |= (!ctx->supportsAnnotations && !isEbookAnnotationCommand && cmdIdInList(removeIfAnnotsNotSupported));
    remove |= !ctx->canSendEmail && (cmdId == CmdSendByEmail);

    remove |= cmdId == CmdCopySelectionAsSingleParagraph && (!ctx->tab || !ctx->tab->AsFixed());
    disable |= (!ctx->hasSelection && cmdIdInList(disableIfNoSelection));
    if (cmdId == CmdLookupSelection) {
        disable |= !ctx->hasSelection || !CanLookupSelectionInTab(ctx->tab);
    }
    disable |= (!ctx->annotationUnderCursor && !ctx->ebookAnnotationUnderCursor && (cmdId == CmdDeleteAnnotation));
    disable |= !ctx->hasUnsavedAnnotations && (cmdId == CmdSaveAnnotations);

    if (!ctx->isPdf) {
        remove |= (cmdId == CmdPdfEncrypt);
        remove |= (cmdId == CmdPdfDecrypt);
        remove |= (cmdId == CmdPdfRemovePermissions);
        remove |= (cmdId == CmdPdfCompress);
        remove |= (cmdId == CmdPdfScanEnhance);
        remove |= (cmdId == CmdPdfDecompress);
        remove |= (cmdId == CmdPdfDeletePages);
        remove |= (cmdId == CmdDeleteCurrentPage);
        remove |= (cmdId == CmdPdfExtractPages);
        remove |= (cmdId == CmdPdfRotatePages);
        remove |= (cmdId == CmdPdShowInfo);
        remove |= (cmdId == CmdPdfBake);
    }
    if (ctx->pageCount < 2) {
        remove |= (cmdId == CmdPdfDeletePages);
        remove |= (cmdId == CmdDeleteCurrentPage);
        remove |= (cmdId == CmdPdfExtractPages);
    }
    if (ctx->isPdf && ctx->isPdfEncrypted) {
        remove |= (cmdId == CmdPdfEncrypt);
    }
    if (ctx->isPdf && !ctx->isPdfEncrypted) {
        remove |= (cmdId == CmdPdfDecrypt);
        remove |= (cmdId == CmdPdfRemovePermissions);
    }

    remove |= (!ctx->hasToc && cmdId == CmdDocumentShowOutline);

    if (cmdId == CmdTabGroupSave) {
        disable |= !ctx->tab || !ctx->tab->win || !HasOpenedDocuments(ctx->tab->win);
    }

    return {remove, disable};
#endif
}

HMENU BuildMenuFromDef(MenuDef* menuDef, HMENU menu, BuildMenuCtx* ctx) {
    ReportIf(!menu);

    int i = 0;

    if (menuDef == menuDefThemes) {
        AppendThemesToMenu(menu);
    }
    bool addExternalViewersNext = false;
    while (true) {
        MenuDef md = menuDef[i];
        if (md.title == nullptr) { // sentinel
            break;
        }
        i++;

        if (addExternalViewersNext && ctx) {
            // append user external viewers after menu item with CmdOpenWithHtmlHelp
            WindowTab* tab = ctx->tab;
            const char* path = tab ? tab->filePath : nullptr;
            AppendExternalViewersToMenu(menu, path);
            addExternalViewersNext = false;
            continue;
        }

        int cmdId = (int)md.idOrSubmenu;

        if (cmdId == CmdOpenWithHtmlHelp) {
            addExternalViewersNext = true;
        }

        MenuDef* subMenuDef = (MenuDef*)md.idOrSubmenu;
        // hacky but works: small number is command id, large is submenu (a pointer)
        bool isSubMenu = md.idOrSubmenu > CmdLast + 10000;

        // handle separators before command state checks
        // (separators have idOrSubmenu=0 which would match the 0 sentinel in removal lists)
        if (str::Eq(md.title, kMenuSeparator)) {
            AppendMenuW(menu, MF_SEPARATOR, kMenuSeparatorID, nullptr);
            continue;
        }

        auto [removeMenu, disableMenu] = GetCommandIdState(ctx, md.idOrSubmenu);
        if (ctx) {
            removeMenu |= !ctx->isCursorOnPage && (subMenuDef == menuDefCreateAnnotUnderCursor);
            removeMenu |= !ctx->hasSelection && (subMenuDef == menuDefCreateAnnotFromSelection);
        }
        if (ctx && (cmdId == CmdCreateCover || cmdId == CmdToggleCovers || cmdId == CmdDeleteCover ||
                    cmdId == CmdChangeCoverColor)) {
            removeMenu |= !CoverAnnotationsSupported(ctx->tab);
            if (cmdId == CmdCreateCover) removeMenu |= !ctx->hasSelection;
            if (cmdId == CmdDeleteCover || cmdId == CmdChangeCoverColor) {
                removeMenu |=
                    !ctx->tab || !CoverAnnotationsHitTest(ctx->tab, HwndGetCursorPos(ctx->tab->win->hwndCanvas));
            }
        }
        if (removeMenu) {
            continue;
        }

        bool noTranslate = cmdIdInList(menusNoTranslate);
        const char* title = md.title;
        if (cmdId == CmdToggleCovers && ctx && ctx->tab && ctx->tab->revealAllCovers) {
            title = _TRN("Restore All Covers");
        }
        if (cmdId == CmdSaveAnnotations && ctx && ctx->tab && EbookAnnotationsSupported(ctx->tab)) {
            title = _TRN("Save Annotations");
        }
        if (!noTranslate) {
            title = trans::GetTranslation(title);
        }

        if (isSubMenu) {
            HMENU subMenu = BuildMenuFromDef(subMenuDef, CreatePopupMenu(), ctx);
            // A submenu whose commands were all filtered out (ebook with no page
            // tools, image menu when the cursor is not on a picture) is noise.
            if (GetMenuItemCount(subMenu) == 0) {
                DestroyMenu(subMenu);
                continue;
            }
            UINT flags = MF_POPUP | (disableMenu ? MF_DISABLED : MF_ENABLED);
            if (subMenuDef == menuDefFile) {
                DynamicPartOfFileMenu(subMenu, ctx);
            }
            TempWStr ws = ToWStrTemp(title);
            AppendMenuW(menu, flags, (UINT_PTR)subMenu, ws);
        } else {
            title = (TempStr)AppendAccelKeyToMenuStringTemp((TempStr)title, cmdId);
            UINT flags = MF_STRING | (disableMenu ? MF_DISABLED : MF_ENABLED);
            TempWStr ws = ToWStrTemp(title);
            AppendMenuW(menu, flags, md.idOrSubmenu, ws);
        }
    }
    RemoveBadMenuSeparators(menu);
    return menu;
}

// clang-format off
static struct {
    int cmdId;
    float zoom;
} gZoomMenuIds[] = {
    { CmdZoom6400,        6400.0 },
    { CmdZoom3200,        3200.0 },
    { CmdZoom1600,        1600.0 },
    { CmdZoom800,         800.0  },
    { CmdZoom400,         400.0  },
    { CmdZoom200,         200.0  },
    { CmdZoom150,         150.0  },
    { CmdZoom125,         125.0  },
    { CmdZoom100,         100.0  },
    { CmdZoom50,          50.0   },
    { CmdZoom25,          25.0   },
    { CmdZoom12_5,        12.5   },
    { CmdZoom8_33,        8.33f  },
    { CmdZoomCustom,      0      },
    { CmdZoomFitPage,    kZoomFitPage    },
    { CmdZoomFitWidth,   kZoomFitWidth   },
    { CmdZoomFitContent, kZoomFitContent },
    { CmdZoomShrinkToFit, kZoomShrinkToFit },
    { CmdZoomActualSize, kZoomActualSize },
};
// clang-format on

static void BuildMenuZoom(HMENU m) {
    auto prefs = gGlobalPrefs;
    auto customZoomLevels = prefs->zoomLevels;
    int n = customZoomLevels->Size();
    if (n <= 0) {
        return;
    }
    MenuEmpty(m);
    TempStr title;
    int cmdId;
    BuildMenuFromDef(menuDefZoomShort, m, nullptr);
    for (int i = 0; i < n; i++) {
        int idx = n - i - 1; // largest first
        float zl = customZoomLevels->At(idx);
        cmdId = prefs->zoomLevelsCmdIds->At(idx);
        title = ZoomLevelStr(zl);
        title = (TempStr)AppendAccelKeyToMenuStringTemp((TempStr)title, cmdId);
        UINT flags = MF_STRING | MF_ENABLED;
        TempWStr ws = ToWStrTemp(title);
        AppendMenuW(m, flags, cmdId, ws);
    }
}

int CmdIdFromVirtualZoom(float virtualZoom) {
    for (auto&& it : gZoomMenuIds) {
        if (virtualZoom == it.zoom) {
            return it.cmdId;
        }
    }
    return CmdZoomCustom;
}

float ZoomMenuItemToZoom(int cmdId) {
    for (auto&& it : gZoomMenuIds) {
        if (cmdId == it.cmdId) {
            return it.zoom;
        }
    }
    ReportIf(true);
    return 100.0;
}

static void ZoomMenuItemCheck(HMENU m, int cmdId, bool canZoom) {
    ReportIf((CmdZoomFirst > cmdId) || (cmdId > CmdZoomLast));

    for (auto&& it : gZoomMenuIds) {
        MenuSetEnabled(m, it.cmdId, canZoom);
    }

    if (CmdZoom100 == cmdId) {
        cmdId = CmdZoomActualSize;
    }
    CheckMenuRadioItem(m, CmdZoomFirst, CmdZoomLast, cmdId, MF_BYCOMMAND);
    if (CmdZoomActualSize == cmdId) {
        CheckMenuRadioItem(m, CmdZoom100, CmdZoom100, CmdZoom100, MF_BYCOMMAND);
    }
}

void MenuUpdateZoom(MainWindow* win) {
    float zoomVirtual = gGlobalPrefs->defaultZoomFloat;
    if (win->IsDocLoaded()) {
        zoomVirtual = win->ctrl->GetZoomVirtual();
    }
    int menuId = CmdIdFromVirtualZoom(zoomVirtual);
    ZoomMenuItemCheck(win->menu, menuId, win->IsDocLoaded());
}

void MenuUpdatePrintItem(MainWindow* win, HMENU menu, bool disableOnly = false) {
    bool filePrintEnabled = win->IsDocLoaded();
#if defined(DISABLE_DOCUMENT_RESTRICTIONS)
    bool filePrintAllowed = true;
#else
    bool filePrintAllowed = !filePrintEnabled || !win->AsFixed() || win->AsFixed()->GetEngine()->AllowsPrinting();
#endif

    for (auto& def : menuDefFile) {
        if (def.idOrSubmenu != CmdPrint) {
            continue;
        }
        TempStr printItem = (TempStr)trans::GetTranslation(def.title);
        if (!filePrintAllowed) {
            printItem = (TempStr)_TRA("&Print... (denied)");
        } else {
            printItem = AppendAccelKeyToMenuStringTemp(printItem, CmdPrint);
        }
        if (!filePrintAllowed || !disableOnly) {
            TempWStr ws = ToWStrTemp(printItem);
            ModifyMenuW(menu, CmdPrint, MF_BYCOMMAND | MF_STRING, (UINT_PTR)CmdPrint, ws);
        }
        MenuSetEnabled(menu, CmdPrint, filePrintEnabled && filePrintAllowed);
    }
}

static void RebuildFileMenu(WindowTab* tab, HMENU menu) {
    MenuEmpty(menu);
    auto ctx = NewBuildMenuCtx(tab, Point{0, 0});
    AutoDelete delCtx(ctx);
    BuildMenuFromDef(menuDefFile, menu, ctx);
    DynamicPartOfFileMenu(menu, ctx);
    RemoveBadMenuSeparators(menu);
}

static bool IsFileCloseMenuEnabled() {
    for (size_t i = 0; i < gWindows.size(); i++) {
        if (gWindows.at(i)->IsDocLoaded()) {
            return true;
        }
    }
    return false;
}

static void SetMenuStateForSelection(WindowTab* tab, HMENU menu) {
    bool isTextSelected = tab && tab->win && tab->win->showSelection && tab->selectionOnPage;
    for (int id : disableIfNoSelection) {
        if (id == CmdLookupSelection) {
            MenuSetEnabled(menu, id, isTextSelected && CanLookupSelectionInTab(tab));
        } else {
            MenuSetEnabled(menu, id, isTextSelected);
        }
    }
    auto curr = gFirstCustomCommand;
    while (curr) {
        if (curr->origId == CmdSelectionHandler) {
            MenuSetEnabled(menu, curr->id, isTextSelected);
        }
        curr = curr->next;
    }
}

void MenuUpdateDisplayMode(MainWindow* win) {
    bool enabled = win->IsDocLoaded();
    DisplayMode displayMode = gGlobalPrefs->defaultDisplayModeEnum;
    if (enabled) {
        displayMode = win->ctrl->GetDisplayMode();
    }

    for (int id = CmdViewLayoutFirst; id <= CmdViewLayoutLast; id++) {
        MenuSetEnabled(win->menu, id, enabled);
    }

    int id = 0;
    if (IsSingle(displayMode)) {
        id = CmdSinglePageView;
    } else if (IsFacing(displayMode)) {
        id = CmdFacingView;
    } else if (IsBookView(displayMode)) {
        id = CmdBookView;
    } else {
        ReportIf(win->ctrl || DisplayMode::Automatic != displayMode);
    }

    CheckMenuRadioItem(win->menu, CmdViewLayoutFirst, CmdViewLayoutLast, id, MF_BYCOMMAND);
    MenuSetChecked(win->menu, CmdToggleContinuousView, IsContinuous(displayMode));

    DisplayModel* dm = win->AsFixed();
    MenuSetEnabled(win->menu, CmdTogglePdfSplit, dm != nullptr || win->AsChm());
    MenuSetChecked(win->menu, CmdTogglePdfSplit, IsReadingSplitChecked(win, CmdTogglePdfSplit));
    MenuSetEnabled(win->menu, CmdToggleStackedSplit, dm != nullptr || win->AsChm());
    MenuSetChecked(win->menu, CmdToggleStackedSplit, IsReadingSplitChecked(win, CmdToggleStackedSplit));
    if (dm && win->CurrentTab()) {
        bool mangaMode = dm->GetDisplayR2L();
        MenuSetChecked(win->menu, CmdToggleMangaMode, mangaMode);
        MenuSetEnabled(win->menu, CmdToggleMangaMode, !IsSingle(displayMode));
    }
}

static void MenuUpdateStateForWindow(MainWindow* win) {
    WindowTab* tab = win->CurrentTab();

    bool hasDocument = tab && tab->IsDocLoaded();
    for (UINT_PTR id = CmdOpenWithKnownExternalViewerFirst; id < CmdOpenWithKnownExternalViewerLast; id++) {
        MenuSetEnabled(win->menu, id, hasDocument);
    }
    for (int id : disableIfNoDocument) {
        MenuSetEnabled(win->menu, id, hasDocument);
    }

    SetMenuStateForSelection(tab, win->menu);
    MenuSetEnabled(win->menu, CmdClose, IsFileCloseMenuEnabled());

    MenuUpdatePrintItem(win, win->menu);

    bool enabled = win->IsDocLoaded() && tab && tab->ctrl &&
                   (tab->ctrl->HasToc() || (tab->AsChm() && tab->AsChm()->HasHtmlSidebar()));
    MenuSetEnabled(win->menu, CmdToggleBookmarks, enabled);
    MenuSetEnabled(win->menu, CmdTocLocateCurrentChapter, CanLocateCurrentTocItem(win));
    MenuSetEnabled(win->menu, CmdToggleThumbnails, SidebarViewAvailable(win, SidebarView::Thumbnails));

    bool documentSpecific = win->IsDocLoaded();
    SidebarView sideView = CurrentSidebarView(win);
    bool column = documentSpecific && win->tocVisible;
    bool bookmarksChecked = column && sideView == SidebarView::Bookmarks;
    if (tab && tab->AsChm() && tab->AsChm()->HasHtmlSidebar()) {
        bookmarksChecked = tab->AsChm()->IsHtmlSidebarVisible();
    }
    MenuSetChecked(win->menu, CmdToggleBookmarks, bookmarksChecked);
    MenuSetChecked(win->menu, CmdToggleThumbnails, column && sideView == SidebarView::Thumbnails);
    MenuSetChecked(win->menu, CmdFavoriteToggle, column && sideView == SidebarView::Favorites);
    bool toolbarChecked = gGlobalPrefs->showToolbar;
    if (win->isFullScreen && !win->presentation) {
        toolbarChecked = toolbarChecked && GetFullscreenToolbarMode() == FullscreenToolbarMode::Always;
    }
    MenuSetChecked(win->menu, CmdToggleToolbar, toolbarChecked);
    MenuSetChecked(win->menu, CmdToggleMenuBar, gGlobalPrefs->showMenubar);
    // CmdChangeScrollbar doesn't need a check mark - it opens a dialog
    MenuUpdateDisplayMode(win);
    MenuUpdateZoom(win);

    if (win->IsDocLoaded() && tab) {
        MenuSetEnabled(win->menu, CmdNavigateBack, tab->ctrl->CanNavigate(-1));
        MenuSetEnabled(win->menu, CmdNavigateForward, tab->ctrl->CanNavigate(1));
    }

    // TODO: is this check too expensive?
    bool fileExists = tab && file::Exists(tab->filePath);

    if (tab && tab->ctrl && !fileExists && dir::Exists(tab->filePath)) {
        for (int id : disableIfDirectoryOrBrokenPDF) {
            MenuSetEnabled(win->menu, id, false);
        }
    } else if (fileExists && CouldBePDFDoc(tab)) {
        for (int id : disableIfDirectoryOrBrokenPDF) {
            MenuSetEnabled(win->menu, id, true);
        }
    }

    DisplayModel* dm = tab ? tab->AsFixed() : nullptr;
    EngineBase* engine = dm ? dm->GetEngine() : nullptr;
    if (engine) {
        MenuSetEnabled(win->menu, CmdFindFirst, !engine->IsImageCollection());
    }

    if (win->IsDocLoaded() && !fileExists) {
        MenuSetEnabled(win->menu, CmdRenameFile, false);
        MenuSetEnabled(win->menu, CmdDeleteFile, false);
    }

    CheckMenuRadioItem(win->menu, gFirstSetThemeCmdId, gLastSetThemeCmdId, gCurrSetThemeCmdId, MF_BYCOMMAND);

    MenuSetChecked(win->menu, CmdToggleLinks, gGlobalPrefs->showLinks);
    MenuSetEnabled(win->menu, CmdTabGroupSave, HasOpenedDocuments(win));
}

void OnAboutContextMenu(MainWindow* win, int x, int y) {
    if (!HasPermission(Perm::SavePreferences | Perm::DiskAccess) || !SettingsRememberOpenedFiles() ||
        !gGlobalPrefs->showStartPage) {
        return;
    }

    char* path = GetStaticLinkAtTemp(win->staticLinks, x, y, nullptr);
    if (path && str::StartsWith(path, kLinkHomePageRemoveFile)) {
        path = path + str::Len(kLinkHomePageRemoveFile);
    } else if (path && str::StartsWith(path, kLinkHomePagePinFile)) {
        path = path + str::Len(kLinkHomePagePinFile);
    }

    FileState* fs = nullptr;
    if (path && *path != '<' && !str::StartsWith(path, "http://") && !str::StartsWith(path, "https://")) {
        fs = gFileHistory.FindByPath(path);
    }
    if (!fs) {
        HMENU emptyPopup = CreatePopupMenu();
        AppendMenuW(emptyPopup, MF_STRING, CmdHomePageRemoveMissingFiles,
                    ToWStrTemp(_TRA("Remove missing files from home")));
        POINT emptyPt = {x, y};
        MapWindowPoints(win->hwndCanvas, HWND_DESKTOP, &emptyPt, 1);
        MarkMenuOwnerDraw(emptyPopup);
        SetForegroundWindow(win->hwndFrame);
        INT emptyCmd = TrackPopupMenu(emptyPopup, TPM_RETURNCMD | TPM_RIGHTBUTTON, emptyPt.x, emptyPt.y, 0,
                                      win->hwndFrame, nullptr);
        FreeMenuOwnerDrawInfoData(emptyPopup);
        DestroyMenu(emptyPopup);
        if (CmdHomePageRemoveMissingFiles == emptyCmd) {
            HomePageRemoveMissingFiles(win);
        }
        return;
    }

    TempStr ownedPath = str::DupTemp(fs->filePath);
    bool multi = HomePagePathIsSelected(win, ownedPath) && HomePageSelectedCount(win) > 1;
    if (!multi) {
        HomePageSelectOnly(win, ownedPath);
    }

    auto menuCtx = new BuildMenuCtx;
    menuCtx->homeFileMenu = true;
    HMENU popup = BuildMenuFromDef(menuDefContextStart, CreatePopupMenu(), menuCtx);
    DeleteBuildMenuCtx(menuCtx);
    MenuSetChecked(popup, CmdPinSelectedDocument, fs->isPinned);
    POINT pt = {x, y};
    MapWindowPoints(win->hwndCanvas, HWND_DESKTOP, &pt, 1);
    MarkMenuOwnerDraw(popup);
    SetForegroundWindow(win->hwndFrame);
    INT cmd = TrackPopupMenu(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, win->hwndFrame, nullptr);
    FreeMenuOwnerDrawInfoData(popup);
    DestroyMenu(popup);

    if (CmdOpenSelectedDocument == cmd) {
        if (multi) {
            HomePageOpenSelection(win);
        } else {
            LoadArgs args(ownedPath, win);
            SetUserOpenActivateExisting(args);
            LoadDocument(&args);
        }
        return;
    }

    if (CmdShowInFolder == cmd) {
        SumatraOpenPathInDefaultFileManager(ownedPath);
        return;
    }

    if (CmdPinSelectedDocument == cmd) {
        fs->isPinned = !fs->isPinned;
        SaveSettings();
        win->DeleteToolTip();
        HomePageInvalidateScrollCache(win);
        win->RedrawAll(true);
        return;
    }

    if (CmdForgetSelectedDocument == cmd) {
        if (multi) {
            HomePageRemoveSelectionFromHistory(win);
        } else {
            HomePageRemovePathFromHistory(win, ownedPath);
            HomePageClearSelection(win);
            SaveSettings();
            win->DeleteToolTip();
            HomePageInvalidateScrollCache(win);
            win->RedrawAll(true);
        }
        return;
    }

    if (CmdDeleteFile == cmd) {
        HomePageDeleteSelectionToTrash(win);
        return;
    }
}

// s could be in format "file://path.pdf#page=1" or "mailto:foo@bar.com"
// We only want the "path.pdf" / "foo@bar.com"
static TempStr CleanupURLForClipbardCopyTemp(const char* s) {
    str::Skip(s, "file:");
    str::Skip(s, "mailto:");
    return str::DupTemp(s);
}

void OnWindowContextMenu(MainWindow* win, int x, int y) {
    DisplayModel* dm = win->AsFixed();
    ReportIf(!dm);
    if (!dm) {
        return;
    }

    Point cursorPos{x, y};
    WindowTab* tab = win->CurrentTab();
    int pageNoUnderEl = 0;
    IPageElement* pageEl = dm->GetElementAtPos(cursorPos, &pageNoUnderEl, true);

    char* value = nullptr;
    if (pageEl) {
        value = pageEl->GetValue();
    }

    auto ctx = NewBuildMenuCtx(tab, cursorPos);
    AutoDelete delCtx(ctx);

    win->contextMenuPt = cursorPos;
    win->contextMenuPtValid = ReadAloudCanReadFromCursor(dm, cursorPos);
    win->readAloudMenuFromContext = true;
    if (win->contextMenuPtValid) {
        win->readAloudLastTextPt = cursorPos;
        win->readAloudLastTextPtValid = true;
    }

    HMENU popup = BuildMenuFromDef(menuDefContext, CreatePopupMenu(), ctx);

    // Selected text already has Ask AI on the selection toolbar. The right-click
    // item stays only when that toolbar is turned off (or this view has no toolbar).
    if (gGlobalPrefs->annotations.selectionToolbar && dm) {
        MenuRemove(popup, CmdAnalyzeSelectionWithDoubao);
    }

    // Presentation has no toolbar, so the right-click menu still carries the
    // menu bar. Fullscreen already has the toolbar.
    bool isFullScreen = win->isFullScreen || win->presentation;
    if (win->presentation) {
        HMENU menuBarCopy = BuildMenuFromDef(menuDefMenubar, CreatePopupMenu(), ctx);
        TempWStr menuLabel = ToWStrTemp(_TRA("Menu"));
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_STRING | MIIM_SUBMENU;
        mii.hSubMenu = menuBarCopy;
        mii.dwTypeData = menuLabel;
        InsertMenuItemW(popup, 0, TRUE, &mii);
    }

    int pageNoUnderCursor = PageNoForCanvasContextMenu(dm, cursorPos);
    PointF ptOnPage = dm->CvtFromScreen(cursorPos, pageNoUnderCursor);
    EngineBase* engine = dm->GetEngine();

    if (!pageEl || !pageEl->Is(kindPageElementDest) || !value) {
        MenuRemove(popup, CmdCopyLinkTarget);
    }
    if (!pageEl || !pageEl->Is(kindPageElementComment) || !value) {
        MenuRemove(popup, CmdCopyComment);
    }
    // show "Save Attachment" only for file attachment annotations
    {
        bool isFileAttachment = false;
        if (pageEl && pageEl->Is(kindPageElementDest)) {
            IPageDestination* elDest = pageEl->AsLink();
            if (elDest && elDest->GetKind() == kindDestinationLaunchEmbedded) {
                isFileAttachment = true;
            }
        }
        if (!isFileAttachment) {
            MenuRemove(popup, CmdSaveAttachment);
        }
    }
    {
        bool onImage = pageEl && pageEl->Is(kindPageElementImage);
        bool isImageEngine = tab && tab->GetEngineType() == kindEngineImage;
        if (!onImage && !isImageEngine) {
            MenuRemove(popup, CmdCopyImage);
        }
        if (!onImage) {
            MenuRemove(popup, CmdViewImage);
            MenuRemove(popup, CmdSaveImage);
        }
        if (!isImageEngine && !onImage) {
            MenuRemove(popup, CmdCropImage);
            MenuRemove(popup, CmdResizeImage);
            MenuRemove(popup, CmdConvertImageToPdf);
        }
        // remove the Image submenu entirely if no items left
        if (!onImage && !isImageEngine) {
            // find and remove the submenu by scanning top-level items
            int n = GetMenuItemCount(popup);
            for (int j = 0; j < n; j++) {
                HMENU sub = GetSubMenu(popup, j);
                if (sub && GetMenuItemCount(sub) == 0) {
                    RemoveMenu(popup, j, MF_BYPOSITION);
                    break;
                }
            }
        }
    }

    if (!engine || engine->errors.Size() == 0) {
        MenuRemove(popup, CmdShowErrors);
    }

    if (!isFullScreen) {
        MenuRemove(popup, CmdToggleFullscreen);
    }
    SetMenuStateForSelection(tab, popup);

    MenuSetEnabled(popup, CmdReadAloudFromCursor, win->contextMenuPtValid);

    bool isSpeaking = TtsIsSpeaking() || MediaOverlayIsPlayingInTab(tab) || PdfPageAudioIsPlayingInTab(tab);
    bool canContinue =
        PdfPageAudioCanContinueInTab(tab) ||
        (!PdfPageAudioVisiblePageHas(tab) && (CanContinueReadAloud(tab) || MediaOverlayHasSessionInTab(tab)));
    if (isSpeaking) {
        ModifyMenuW(popup, CmdPauseReadAloud, MF_BYCOMMAND | MF_STRING, (UINT_PTR)CmdPauseReadAloud,
                    ToWStrTemp(_TRA("Pause Reading")));
        MenuSetEnabled(popup, CmdPauseReadAloud, true);
    } else if (canContinue) {
        ModifyMenuW(popup, CmdPauseReadAloud, MF_BYCOMMAND | MF_STRING, (UINT_PTR)CmdContinueReadAloud,
                    ToWStrTemp(_TRA("Continue Reading")));
        MenuSetEnabled(popup, CmdContinueReadAloud, true);
    } else {
        ModifyMenuW(popup, CmdPauseReadAloud, MF_BYCOMMAND | MF_STRING, (UINT_PTR)CmdPauseReadAloud,
                    ToWStrTemp(_TRA("Pause Reading")));
        MenuSetEnabled(popup, CmdPauseReadAloud, false);
    }

    MenuUpdatePrintItem(win, popup, true);
    bool chmSidebar = win->AsChm() && win->AsChm()->HasHtmlSidebar();
    MenuSetEnabled(popup, CmdToggleBookmarks, win->ctrl->HasToc() || chmSidebar);
    MenuSetChecked(popup, CmdToggleBookmarks,
                   chmSidebar ? win->AsChm()->IsHtmlSidebarVisible()
                              : win->tocVisible && CurrentSidebarView(win) == SidebarView::Bookmarks);
    MenuSetEnabled(popup, CmdToggleThumbnails, SidebarViewAvailable(win, SidebarView::Thumbnails));
    MenuSetChecked(popup, CmdToggleThumbnails, win->tocVisible && CurrentSidebarView(win) == SidebarView::Thumbnails);
    bool canLinkTocPage = !GetCommandIdState(ctx, CmdPdfTocSetCurrentPage).first;
    HMENU tocItemMenu = MenuContainingItem(popup, CmdPdfTocSetCurrentPage);
    if (tocItemMenu) {
        if (win->tocSelectedIds.Size() != 1 || !canLinkTocPage) {
            MenuRemove(tocItemMenu, CmdPdfTocSetCurrentPage);
        } else if (pageNoUnderCursor > 0) {
            TempStr pageLabel = win->ctrl->GetPageLabeTemp(pageNoUnderCursor);
            MenuSetText(tocItemMenu, CmdPdfTocSetCurrentPage,
                        str::FormatTemp(_TRA("Link page %s to selected bookmark"), pageLabel));
        }
    }
    // Nothing under the cursor to delete, and nothing unsaved to write.
    // A grayed row on every click is why the annotation block looked long.
    if (!ctx->annotationUnderCursor && !ctx->ebookAnnotationUnderCursor) {
        MenuRemove(popup, CmdDeleteAnnotation);
    }
    if (!ctx->hasUnsavedAnnotations) {
        MenuRemove(popup, CmdSaveAnnotations);
    }

    MenuSetEnabled(popup, CmdFavoriteToggle, SidebarViewAvailable(win, SidebarView::Favorites));
    MenuSetChecked(popup, CmdFavoriteToggle, win->tocVisible && CurrentSidebarView(win) == SidebarView::Favorites);

    // removed for documents that don't support annotations
    bool hasEditAnnots = MenuHasItem(popup, CmdEditAnnotations);
    if (hasEditAnnots && ctx->annotationUnderCursor) {
        // change from generic "Edit Annotations" to more specific
        // "Edit ${annotType} Annotation"
        TempStr t = AnnotationReadableNameTemp(ctx->annotationUnderCursor->type);
        TempStr s = str::FormatTemp(_TRA("Edit %s Annotation"), t);
        MenuSetText(popup, CmdEditAnnotations, s);
    } else if (hasEditAnnots && ctx->ebookAnnotationUnderCursor) {
        TempStr type = AnnotationReadableNameTemp(EbookAnnotationGetType(ctx->ebookAnnotationUnderCursor));
        MenuSetText(popup, CmdEditAnnotations,
                    str::FormatTemp(_TRA("Edit %s Annotation"), trans::GetTranslation(type)));
    }

    const char* filePath = win->ctrl->GetFilePath();
    bool favsSupported = HasPermission(Perm::SavePreferences) && CanAccessDisk();
    if (favsSupported) {
        if (pageNoUnderCursor > 0) {
            TempStr pageLabel = win->ctrl->GetPageLabeTemp(pageNoUnderCursor);
            bool isBookmarked = IsPageInFavorites(filePath, pageNoUnderCursor);
            if (isBookmarked) {
                MenuRemove(popup, CmdFavoriteAdd);

                // %s and not %d because re-using translation from RebuildFavMenu()
                const char* tr = _TRA("Remove page %s from favorites");
                TempStr s = str::FormatTemp(tr, pageLabel);
                MenuSetText(popup, CmdFavoriteDel, s);
            } else {
                MenuRemove(popup, CmdFavoriteDel);

                // %s and not %d because re-using translation from RebuildFavMenu()
                TempStr s = str::FormatTemp(_TRA("Add page %s to favorites"), pageLabel);
                s = AppendAccelKeyToMenuStringTemp(s, CmdFavoriteAdd);
                MenuSetText(popup, CmdFavoriteAdd, s);
            }
        } else {
            MenuRemove(popup, CmdFavoriteAdd);
            MenuRemove(popup, CmdFavoriteDel);
        }
    }

    // if toolbar is not shown, add option to show it
    if (gGlobalPrefs->showToolbar) {
        MenuRemove(popup, CmdToggleToolbar);
    }
    RemoveEmptySubmenus(popup);
    RemoveBadMenuSeparators(popup);

    // highlight the element under cursor while context menu is open
    if (pageEl && pageNoUnderEl > 0) {
        win->contextMenuHighlightRect = pageEl->GetRect();
        win->contextMenuHighlightPageNo = pageNoUnderEl;
        HwndRepaintNow(win->hwndCanvas);
    }

    POINT pt = {x, y};
    MapWindowPoints(win->hwndCanvas, HWND_DESKTOP, &pt, 1);
    MarkMenuOwnerDraw(popup);
    UINT flags = TPM_RETURNCMD | TPM_RIGHTBUTTON;
    int cmdId = TrackPopupMenu(popup, flags, pt.x, pt.y, 0, win->hwndFrame, nullptr);
    FreeMenuOwnerDrawInfoData(popup);
    DestroyMenu(popup);

    // TrackPopupMenu runs a nested message loop; during that time the window
    // can be force-closed (e.g. by a plugin host destroying the parent).
    // If that happened, all our cached pointers (win, dm, pageEl, etc.) are dangling.
    if (!IsMainWindowValid(win)) {
        return;
    }

    // clear the highlight after context menu closes
    if (win->contextMenuHighlightPageNo > 0) {
        win->contextMenuHighlightPageNo = 0;
        HwndRepaintNow(win->hwndCanvas);
    }

    auto cmd = FindCustomCommand(cmdId);
    if (cmd && cmd->origId == CmdSelectionHandler) {
        HwndSendCommand(win->hwndFrame, cmd->id);
        return;
    }

    // handle in FrameOnCommand() in SumatraPDF.cpp
    LPARAM lpArg = MAKELPARAM(x, y);
    AnnotationType annotType = CmdIdToAnnotationType(cmdId);
    if (annotType != AnnotationType::Unknown) {
        Point onPage = ClampCanvasPointOntoPage(dm, cursorPos, pageNoUnderCursor);
        HwndSendCommand(win->hwndFrame, cmdId, MAKELPARAM(onPage.x, onPage.y));
        return;
    }
    switch (cmdId) {
        case CmdChangeCoverColor:
        case CmdDeleteCover:
        case CmdEditAnnotations:
        case CmdDeleteAnnotation: {
            HwndSendCommand(win->hwndFrame, cmdId, lpArg);
            return;
        }
    }

    switch (cmdId) {
        case CmdSaveImage:
        case CmdCropImage:
        case CmdResizeImage:
        case CmdConvertImageToPdf: {
            if (pageEl && pageEl->Is(kindPageElementImage)) {
                RenderedBitmap* bmp = dm->GetEngine()->GetImageForPageElement(pageEl);
                if (bmp) {
                    TempStr dir = path::GetDirTemp(filePath);
                    TempStr base = path::GetBaseNameTemp(filePath);
                    TempStr noExt = path::GetPathNoExtTemp(base);
                    TempStr destPath = path::JoinTemp(dir, str::FormatTemp("%s_page_%d.png", noExt, pageNoUnderCursor));
                    ImageEditMode m = ImageEditMode::Save;
                    bool selectPdf = false;
                    if (cmdId == CmdCropImage) {
                        m = ImageEditMode::Crop;
                    } else if (cmdId == CmdResizeImage) {
                        m = ImageEditMode::Resize;
                    } else if (cmdId == CmdConvertImageToPdf) {
                        selectPdf = true;
                    }
                    ShowImageEditWindow(win, m, destPath, bmp, selectPdf);
                    delete bmp;
                }
            } else {
                HwndSendCommand(win->hwndFrame, cmdId);
            }
            return;
        };

        case CmdCopyLinkTarget: {
            if (!str::IsEmpty(value)) {
                TempStr tmp = CleanupURLForClipbardCopyTemp(value);
                CopyTextToClipboard(tmp);
            }
            return;
        };
        case CmdCopyComment: {
            if (!str::IsEmpty(value)) {
                CopyTextToClipboard(value);
            }
            return;
        }

        case CmdSaveAttachment: {
            if (pageEl && pageEl->Is(kindPageElementDest)) {
                IPageDestination* elDest = pageEl->AsLink();
                PageDestination* pd = (PageDestination*)elDest;
                if (pd && pd->embedObjNum > 0) {
                    ByteSlice data = EngineMupdfLoadAnnotAttachment(engine, pd->embedObjNum);
                    if (!data.empty()) {
                        const char* fileName = pd->GetValue2();
                        TempStr dir = path::GetDirTemp(filePath);
                        fileName = path::GetBaseNameTemp(fileName);
                        TempStr dstPath = path::JoinTemp(dir, fileName);
                        SaveDataToFile(win->hwndFrame, dstPath, data);
                        str::Free(data.data());
                    }
                }
            }
            return;
        }

        case CmdViewImage:
            ShowPageImagePreview(win, pageEl, pageNoUnderCursor);
            return;
        case CmdCopyImage: {
            if (pageEl) {
                RenderedBitmap* bmp = dm->GetEngine()->GetImageForPageElement(pageEl);
                if (bmp) {
                    CopyImageToClipboard(bmp->GetBitmap(), false);
                }
                delete bmp;
            }
            return;
        }
        case CmdFavoriteDel: {
            DelFavorite(filePath, pageNoUnderCursor);
            return;
        }
    }
    // everything else we forward to FrameOnCommand() in SumatraPDF.cpp
    HwndSendCommand(win->hwndFrame, cmdId);
}

// so that we can do free everything at exit
Vec<MenuOwnerDrawInfo*> g_menuDrawInfos;

void FreeAllMenuDrawInfos() {
    while (g_menuDrawInfos.size() != 0) {
        // Note: could be faster
        FreeMenuOwnerDrawInfo(g_menuDrawInfos[0]);
    }
}

void FreeMenuOwnerDrawInfo(MenuOwnerDrawInfo* modi) {
    g_menuDrawInfos.Remove(modi);
    str::Free(modi->text);
    free(modi);
}

// menu text consists of potentially 2 parts:
// - text of the menu item
// - text for the keyboard shortcut
// They are separated with \t
static char* ParseMenuTextTemp(const char* sIn, char** shortcutOut) {
    *shortcutOut = nullptr;
    auto tabPos = str::FindChar(sIn, '\t');
    if (!tabPos) {
        return (char*)sIn;
    }
    int n = tabPos - sIn;
    char* s = str::DupTemp(sIn);
    s[n] = 0;
    *shortcutOut = s + n + 1;
    return s;
}

void FreeMenuOwnerDrawInfoData(HMENU hmenu, bool recurseSubmenus) {
    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(MENUITEMINFOW);

    int n = GetMenuItemCount(hmenu);
    for (int i = 0; i < n; i++) {
        mii.fMask = MIIM_DATA | MIIM_FTYPE | MIIM_SUBMENU;
        BOOL ok = GetMenuItemInfoW(hmenu, (uint)i, TRUE /* by position */, &mii);
        ReportIf(!ok);
        auto modi = (MenuOwnerDrawInfo*)mii.dwItemData;
        if (modi != nullptr) {
            FreeMenuOwnerDrawInfo(modi);
            mii.dwItemData = 0;
            mii.fType &= ~MFT_OWNERDRAW;
            SetMenuItemInfoW(hmenu, (uint)i, TRUE /* by position */, &mii);
        }
        if (recurseSubmenus && mii.hSubMenu != nullptr) {
            FreeMenuOwnerDrawInfoData(mii.hSubMenu, true);
        }
    };
}

static bool UseComposedPopupMenus() {
    return ThemeUsesDarkChrome() || ThemeUsesEyeCareChrome();
}

bool ShouldOwnerDrawMenus() {
    return ThemeColorizeControls() || ThemeUsesDarkChrome() || ThemeUsesEyeCareChrome();
}

// Warm and dark popups share one buffered painter for text and chevrons.
// Native HMENU retains layout/input; White retains its native painting path.
void MarkMenuOwnerDraw(HMENU menu, bool isMenuBar, bool recurseSubmenus) {
    if (!(ThemeUsesDarkChrome() || ThemeUsesEyeCareChrome()) || !menu) return;
    static HBRUSH background = nullptr;
    static COLORREF backgroundColor = kColorUnset;
    COLORREF color = ThemeUsesDarkChrome() ? ThemeMenuColors().surface : ThemeChromeBackgroundColor();
    if (!background || color != backgroundColor) {
        if (background) DeleteObject(background);
        background = CreateSolidBrush(color);
        backgroundColor = color;
    }
    if (!isMenuBar) {
        MENUINFO info{sizeof(info)};
        info.fMask = MIM_BACKGROUND | MIM_STYLE;
        GetMenuInfo(menu, &info);
        info.hbrBack = background;
        info.dwStyle |= MNS_NOCHECK;
        SetMenuInfo(menu, &info);
    }
    for (int i = 0; i < GetMenuItemCount(menu); i++) {
        WCHAR text[1024]{};
        MENUITEMINFOW item{sizeof(item)};
        item.fMask = MIIM_STRING | MIIM_FTYPE | MIIM_STATE | MIIM_DATA | MIIM_SUBMENU;
        item.dwTypeData = text;
        item.cch = dimof(text);
        if (!GetMenuItemInfoW(menu, i, TRUE, &item)) continue;
        if (!isMenuBar && !(item.fType & MFT_OWNERDRAW)) {
            // Preserve foreign item data instead of claiming another owner's item.
            if (!item.dwItemData) {
                auto data = AllocStruct<MenuOwnerDrawInfo>();
                data->text = str::Leni(text) ? ToUtf8(text) : nullptr;
                data->fState = item.fState;
                data->fType = item.fType | MFT_OWNERDRAW;
                data->hasSubMenu = item.hSubMenu != nullptr;
                g_menuDrawInfos.Append(data);
                item.fMask = MIIM_FTYPE | MIIM_DATA;
                item.fType |= MFT_OWNERDRAW;
                item.dwItemData = (ULONG_PTR)data;
                SetMenuItemInfoW(menu, i, TRUE, &item);
            }
        }
        if (recurseSubmenus && item.hSubMenu) MarkMenuOwnerDraw(item.hSubMenu, false, true);
    }
}

#if 0
static bool MenuItemIsOwnerDrawn(const MENUITEMINFOW& mii) {
    return (mii.fType & MFT_OWNERDRAW) != 0 && mii.dwItemData != 0;
}

void MarkMenuOwnerDraw(HMENU hmenu, bool isMenuBar, bool recurseSubmenus) {
    if (!ThemeUsesEyeCareChrome() || !hmenu) {
        return;
    }
    // darkmodelib handles the menu bar via setWindowMenuBarSubclass
    // but doesn't handle popup/context menus, so we owner-draw those
    if (isMenuBar && UseDarkModeLib() && DarkMode::isEnabled()) {
        if (!ShouldOwnerDrawMenus()) {
            return;
        }
        int n = GetMenuItemCount(hmenu);
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(MENUITEMINFOW);
        for (int i = 0; i < n; i++) {
            mii.fMask = MIIM_SUBMENU;
            if (GetMenuItemInfoW(hmenu, (uint)i, TRUE, &mii) && mii.hSubMenu && recurseSubmenus) {
                MarkMenuOwnerDraw(mii.hSubMenu, false, true);
            }
        }
        return;
    }
    if (!ShouldOwnerDrawMenus()) {
        return;
    }

    // https://stackoverflow.com/questions/30353644/cmenu-border-color-on-mfc
    static HBRUSH hbrBrush = nullptr;
    static COLORREF bgCol = (COLORREF)-1;
    COLORREF col = ThemeChromeBackgroundColor();
    if (!hbrBrush) {
        bgCol = col;
        hbrBrush = ::CreateSolidBrush(col);
    } else {
        if (col != bgCol) {
            // in case theme changed
            DeleteBrush(hbrBrush);
            bgCol = col;
            hbrBrush = ::CreateSolidBrush(col);
        }
    }

    MENUINFO mi{};
    mi.cbSize = sizeof(MENUINFO);
    GetMenuInfo(hmenu, &mi);
    mi.hbrBack = hbrBrush;
    // Owner-drawn items paint their own check mark. Keep Windows from
    // reserving its native check-mark gutter, whose background is not themed
    // for nested popup menus and otherwise shows up as a white strip.
    mi.dwStyle |= MNS_NOCHECK;
    mi.fMask = MIM_BACKGROUND | MIM_STYLE;
    // Never MIM_APPLYTOSUBMENUS here: nested popups get their own
    // WM_INITMENUPOPUP / MarkMenuOwnerDraw. Applying to the whole tree while a
    // popup is live (and re-freeing itemData) has hung the UI before.
    SetMenuInfo(hmenu, &mi);

    WCHAR buf[1024];

    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(MENUITEMINFOW);

    int n = GetMenuItemCount(hmenu);

    for (int i = 0; i < n; i++) {
        buf[0] = 0;
        // Ask for the label on its own. Combining MIIM_STRING with MIIM_BITMAP
        // makes GetMenuItemInfo drop the text, so the row collapses to the icon.
        mii.fMask = MIIM_STRING;
        mii.dwTypeData = &(buf[0]);
        mii.cch = dimof(buf);
        GetMenuItemInfoW(hmenu, (uint)i, TRUE /* by position */, &mii);
        mii.fMask = MIIM_BITMAP | MIIM_CHECKMARKS | MIIM_DATA | MIIM_FTYPE | MIIM_STATE | MIIM_SUBMENU;
        mii.dwTypeData = nullptr;
        mii.cch = 0;
        BOOL ok = GetMenuItemInfoW(hmenu, (uint)i, TRUE /* by position */, &mii);
        ReportIf(!ok);

        // Already owner-drawn: refresh cached state only. Re-allocating itemData
        // (or recursing into huge font lists) while a menu is open freezes the UI.
        if (MenuItemIsOwnerDrawn(mii)) {
            auto modi = (MenuOwnerDrawInfo*)mii.dwItemData;
            modi->fState = mii.fState;
            modi->fType = mii.fType | MFT_OWNERDRAW;
            modi->hasSubMenu = mii.hSubMenu != nullptr;
            modi->hbmpItem = mii.hbmpItem;
            modi->hbmpChecked = mii.hbmpChecked;
            modi->hbmpUnchecked = mii.hbmpUnchecked;
            if (recurseSubmenus && mii.hSubMenu != nullptr) {
                MarkMenuOwnerDraw(mii.hSubMenu, false, true);
            }
            continue;
        }

        // Keep MIIM_SUBMENU: setting only FTYPE/DATA has cleared hSubMenu on
        // some hosts so flyouts (Go / Zoom / Selection) never open.
        HMENU hSubMenu = mii.hSubMenu;
        mii.fMask = MIIM_FTYPE | MIIM_DATA | MIIM_SUBMENU;
        mii.fType |= MFT_OWNERDRAW;
        mii.hSubMenu = hSubMenu;
        auto modi = AllocStruct<MenuOwnerDrawInfo>();
        g_menuDrawInfos.Append(modi);
        modi->fState = mii.fState;
        modi->fType = mii.fType;
        modi->hasSubMenu = hSubMenu != nullptr;
        modi->hbmpItem = mii.hbmpItem;
        modi->hbmpChecked = mii.hbmpChecked;
        modi->hbmpUnchecked = mii.hbmpUnchecked;
        if (str::Leni(buf) > 0) {
            modi->text = ToUtf8(buf);
        }
        mii.dwItemData = (ULONG_PTR)modi;
        SetMenuItemInfoW(hmenu, (uint)i, TRUE /* by position */, &mii);

        if (recurseSubmenus && mii.hSubMenu != nullptr) {
            MarkMenuOwnerDraw(mii.hSubMenu, false, true);
        }
    }
}
#endif

static int GetMenuCheckMarkCx(HWND hwnd) {
    int cx = DpiScale(hwnd, GetSystemMetrics(SM_CXMENUCHECK));
    if (!IsMenuFontSizeDefault()) {
        cx = GetAppMenuFontSizeForHwnd(hwnd);
        // this applies scaling for default values on my win 11 i.e.:
        // font size is 12, menu checkmark is 15
        cx = (cx * 15) / 12;
        cx = DpiScale(hwnd, cx);
    }
    return cx;
}

static void DrawMenuCheckMark(HWND hwnd, HDC hdc, const RECT& rcItem, int cxCheckMark) {
    RECT rcCheck = rcItem;
    rcCheck.right = rcCheck.left + cxCheckMark;

    int prevBk = SetBkMode(hdc, TRANSPARENT);
    defer {
        SetBkMode(hdc, prevBk);
    };

    HFONT font = GetAppMenuFontForHwnd(hwnd);
    ScopedSelectFont restoreFont(hdc, font);

    // Same check glyph style as standard menus (Segoe UI check mark).
    WCHAR check[] = L"\u2713";
    DrawTextW(hdc, check, 1, &rcCheck, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
}

constexpr int kMenuPaddingY = 4;
constexpr int kMenuPaddingX = 8;

void MenuCustomDrawMesureItem(HWND hwnd, MEASUREITEMSTRUCT* mis) {
    if (ODT_MENU != mis->CtlType) {
        return;
    }
    auto modi = (MenuOwnerDrawInfo*)mis->itemData;
    if (!modi) {
        mis->itemHeight = DpiScale(hwnd, 20);
        mis->itemWidth = DpiScale(hwnd, 100);
        return;
    }

    bool isSeparator = bit::IsMaskSet(modi->fType, (uint)MFT_SEPARATOR);
    if (isSeparator) {
        mis->itemHeight = DpiScale(hwnd, 7);
        mis->itemWidth = DpiScale(hwnd, 33);
        return;
    }

    auto text = modi && modi->text ? modi->text : "Dummy";
    HFONT font = GetAppMenuFontForHwnd(hwnd);
    char* shortcutText = nullptr;
    char* menuText = ParseMenuTextTemp(text, &shortcutText);

    auto size = HwndMeasureText(hwnd, menuText, font);
    mis->itemHeight = size.dy;
    int dx = size.dx;
    if (shortcutText != nullptr) {
        // add space betweeen menu text and shortcut
        size = HwndMeasureText(hwnd, "    ", font);
        dx += size.dx;
        size = HwndMeasureText(hwnd, shortcutText, font);
        dx += size.dx;
    }
    auto padX = DpiScale(hwnd, kMenuPaddingX);
    auto padY = DpiScale(hwnd, kMenuPaddingY);

    int cxMenuCheckMark = GetMenuCheckMarkCx(hwnd);
    mis->itemHeight += padY * 2;
    if (modi->hbmpItem && (UINT_PTR)modi->hbmpItem > 12) {
        BITMAP bitmap{};
        if (GetObjectW(modi->hbmpItem, sizeof(bitmap), &bitmap)) {
            int need = bitmap.bmHeight + padY;
            if ((int)mis->itemHeight < need) {
                mis->itemHeight = (UINT)need;
            }
        }
    }
    if (modi->hasSubMenu) {
        dx += DpiScale(hwnd, 16);
    }
    int iconSlack = 0;
    if (modi->hbmpItem && (UINT_PTR)modi->hbmpItem > 12) {
        // Room between the label and the submenu chevron.
        iconSlack = DpiScale(hwnd, 12);
    }
    if (UseComposedPopupMenus()) {
        // Match PaintDarkMenuPopup's fixed check gutter and right inset.
        // Native owner-draw measurement does not add our custom gutters.
        mis->itemWidth = uint(dx + cxMenuCheckMark + DpiScale(hwnd, 12) + padX + iconSlack);
    } else {
        mis->itemWidth = uint(dx + cxMenuCheckMark + (padX * 2) + iconSlack);
    }
}

bool SetMenuOwnerDrawIcon(HMENU menu, int pos, HBITMAP bmp) {
    if (!menu || !bmp) {
        return false;
    }
    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_DATA | MIIM_FTYPE;
    if (!GetMenuItemInfoW(menu, (UINT)pos, TRUE, &mii) || !(mii.fType & MFT_OWNERDRAW) || !mii.dwItemData) {
        return false;
    }
    auto* info = (MenuOwnerDrawInfo*)mii.dwItemData;
    info->hbmpItem = bmp;
    info->iconUsesItemColor = true;
    return true;
}

static void DrawPopupMenuIcon(HDC dc, const RECT& row, int gutter, HBITMAP icon, bool dim) {
    BITMAP bitmap{};
    if (!icon || (UINT_PTR)icon <= 12 || !GetObjectW(icon, sizeof(bitmap), &bitmap)) {
        return;
    }
    int x = row.left + (gutter - bitmap.bmWidth) / 2;
    int y = row.top + (RectDy(row) - bitmap.bmHeight) / 2;
    if (bitmap.bmBitsPixel != 32) {
        DrawStateW(dc, nullptr, nullptr, (LPARAM)icon, 0, x, y, bitmap.bmWidth, bitmap.bmHeight,
                   DST_BITMAP | (dim ? DSS_DISABLED : DSS_NORMAL));
        return;
    }
    HDC mem = CreateCompatibleDC(dc);
    if (mem) {
        HGDIOBJ old = SelectObject(mem, icon);
        BLENDFUNCTION blend{AC_SRC_OVER, 0, (BYTE)(dim ? 110 : 255), AC_SRC_ALPHA};
        AlphaBlend(dc, x, y, bitmap.bmWidth, bitmap.bmHeight, mem, 0, 0, bitmap.bmWidth, bitmap.bmHeight, blend);
        SelectObject(mem, old);
        DeleteDC(mem);
    }
}

static void DrawMenuChevron(HWND hwnd, HDC hdc, const RECT& rcItem, COLORREF col) {
    int arm = std::max(3, DpiScale(hwnd, 4));
    int x = rcItem.right - DpiScale(hwnd, 12);
    int midY = rcItem.top + RectDy(rcItem) / 2;
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ old = SelectObject(hdc, pen);
    // LineTo excludes its endpoint. Draw both arms outwards so their outer
    // endpoints are treated equally and the chevron stays vertically symmetric.
    MoveToEx(hdc, x, midY, nullptr);
    LineTo(hdc, x - arm, midY - arm);
    MoveToEx(hdc, x, midY, nullptr);
    LineTo(hdc, x - arm, midY + arm);
    SelectObject(hdc, old);
    DeleteObject(pen);
}

void ApplyEyeCarePopupMenuTheme() {}

static LRESULT CALLBACK DarkMenuBarProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, DarkMenuBarProc, id);
    }
    if (!ThemeUsesDarkChrome()) {
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    auto colors = ThemeMenuColors();
    if (msg == WM_UAHDRAWMENU) {
        auto menu = (UAHMENU*)lp;
        MENUBARINFO info{sizeof(info)};
        RECT window{};
        if (GetMenuBarInfo(hwnd, OBJID_MENU, 0, &info) && GetWindowRect(hwnd, &window)) {
            OffsetRect(&info.rcBar, -window.left, -window.top);
            info.rcBar.top--;
            HBRUSH brush = CreateSolidBrush(ThemeChromeBackgroundColor());
            FillRect(menu->hdc, &info.rcBar, brush);
            DeleteObject(brush);
            return 0;
        }
    } else if (msg == WM_UAHDRAWMENUITEM) {
        auto menu = (UAHDRAWMENUITEM*)lp;
        auto& item = menu->dis;
        bool disabled = (item.itemState & (ODS_DISABLED | ODS_GRAYED | ODS_INACTIVE)) != 0;
        COLORREF bg = ThemeChromeBackgroundColor();
        if (item.itemState & ODS_SELECTED) {
            bg = colors.selected;
        } else if (item.itemState & ODS_HOTLIGHT) {
            bg = colors.hover;
        }
        HBRUSH brush = CreateSolidBrush(bg);
        FillRect(menu->um.hdc, &item.rcItem, brush);
        DeleteObject(brush);
        WCHAR text[256]{};
        GetMenuStringW(menu->um.hmenu, menu->umi.iPosition, text, dimof(text), MF_BYPOSITION);
        int saved = SaveDC(menu->um.hdc);
        SetBkMode(menu->um.hdc, TRANSPARENT);
        SetTextColor(menu->um.hdc, disabled ? colors.disabledText : colors.text);
        HFONT font = GetAppMenuFontForHwnd(hwnd);
        SelectObject(menu->um.hdc, font);
        UINT flags = DT_CENTER | DT_SINGLELINE | DT_VCENTER;
        if (item.itemState & ODS_NOACCEL) {
            flags |= DT_HIDEPREFIX;
        }
        DrawTextW(menu->um.hdc, text, -1, &item.rcItem, flags);
        RestoreDC(menu->um.hdc, saved);
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void InstallDarkMenuBarTheme(HWND hwnd) {
    SetWindowSubclass(hwnd, DarkMenuBarProc, 0xA122, 0);
}

// Windows has only one dark popup-menu palette, not separate Dracula/Black
// palettes. Tint native popup backgrounds with the application theme, as for
// Warm. Include menu-loop hover draws, which do not go through WM_PAINT.
constexpr UINT_PTR kWarmMenuSubclassId = 0xA11C;

static HHOOK gWarmMenuCbtHook = nullptr;
static volatile LONG gWarmMenuPopups = 0;
static thread_local int gWarmMenuDrawDepth = 0;
constexpr UINT kPaintDarkMenuMessage = WM_APP + 0x312;
static const WCHAR* kDarkMenuPaintPending = L"SumatraDarkMenuPaintPending";

static void QueueDarkMenuPaint(HWND hwnd) {
    if (!GetPropW(hwnd, kDarkMenuPaintPending)) {
        SetPropW(hwnd, kDarkMenuPaintPending, (HANDLE)1);
        PostMessageW(hwnd, kPaintDarkMenuMessage, 0, 0);
    }
}

static int MenuChannelMin(int a, int b, int c) {
    int m = a < b ? a : b;
    return c < m ? c : m;
}

static int MenuChannelAbs(int a, int b) {
    return a > b ? a - b : b - a;
}

// System light-menu pixels are near-gray or a light blue hover. Warm chrome
// is biased toward red, so a second pass leaves it alone.
static bool IsSystemLightMenuPixel(int r, int g, int b) {
    int mn = MenuChannelMin(r, g, b);
    if (mn < 222) {
        return false;
    }
    if (MenuChannelAbs(r, g) <= 8 && MenuChannelAbs(g, b) <= 8 && MenuChannelAbs(r, b) <= 8) {
        return true;
    }
    return b > r + 10 && b >= g && (b - r) < 48;
}

// Keep HMENU's native measurement, placement, scrolling and input handling.
// Paint its already-laid-out rows, rather than tinting arbitrary gray pixels
// (which cannot distinguish separators, disabled text or selection states).
static bool PaintDarkMenuPopup(HWND hwnd, HDC targetDc) {
    constexpr UINT kGetMenuHandle = 0x01E1; // MN_GETHMENU, native #32768 menu window
    HMENU menu = (HMENU)SendMessageW(hwnd, kGetMenuHandle, 0, 0);
    if (!menu || !IsMenu(menu)) {
        return false;
    }
    int count = GetMenuItemCount(menu);
    if (count <= 0) {
        return false;
    }
    // Native layout is briefly unavailable during flyout creation/animation.
    // Never erase the surface until all native row rectangles are available.
    for (int i = 0; i < count; i++) {
        RECT row{};
        if (!GetMenuItemRect(nullptr, menu, i, &row)) {
            return false;
        }
    }
    RECT window{};
    GetWindowRect(hwnd, &window);
    RECT bounds{0, 0, RectDx(window), RectDy(window)};
    // Never clear the on-screen surface row by row. Native menus (and Warm's
    // tint) do not expose such intermediate frames. Compose the entire dark
    // surface off-screen and publish it in one transfer.
    HDC dc = CreateCompatibleDC(targetDc);
    HBITMAP bufferBitmap = CreateCompatibleBitmap(targetDc, bounds.right, bounds.bottom);
    if (!dc || !bufferBitmap) {
        if (dc) DeleteDC(dc);
        if (bufferBitmap) DeleteObject(bufferBitmap);
        return false;
    }
    HGDIOBJ oldBitmap = SelectObject(dc, bufferBitmap);
    auto colors = ThemeMenuColors();
    HBRUSH surface = CreateSolidBrush(colors.surface);
    FillRect(dc, &bounds, surface);
    DeleteObject(surface);
    int saved = SaveDC(dc);
    SetBkMode(dc, TRANSPARENT);
    // Use the same application menu font as WM_MEASUREITEM, including DPI.
    HFONT font = GetAppMenuFontForHwnd(hwnd);
    SelectObject(dc, font);
    POINT cursor{};
    GetCursorPos(&cursor);
    int gutter = GetMenuCheckMarkCx(hwnd) + DpiScale(hwnd, 12);
    int inset = DpiScale(hwnd, 8);
    for (int i = 0; i < count; i++) {
        RECT screenRow{};
        if (!GetMenuItemRect(nullptr, menu, i, &screenRow)) {
            continue;
        }
        RECT row = screenRow;
        OffsetRect(&row, -window.left, -window.top);
        WCHAR text[1024]{};
        MENUITEMINFOW item{sizeof(item)};
        item.fMask = MIIM_STATE | MIIM_FTYPE | MIIM_SUBMENU | MIIM_BITMAP | MIIM_DATA;
        if (!GetMenuItemInfoW(menu, i, TRUE, &item)) {
            continue;
        }
        UINT itemType = item.fType;
        ULONG_PTR itemData = item.dwItemData;
        item.fMask = MIIM_STRING;
        item.dwTypeData = text;
        item.cch = dimof(text);
        GetMenuItemInfoW(menu, i, TRUE, &item);
        const WCHAR* label = text;
        if (text[0] == 0 && (itemType & MFT_OWNERDRAW) && itemData) {
            auto modi = (MenuOwnerDrawInfo*)itemData;
            if (modi->text && modi->text[0]) {
                label = ToWStrTemp(modi->text);
            }
        }
        bool disabled = (item.fState & MFS_DISABLED) != 0;
        bool active = (item.fState & MFS_HILITE) != 0;
        COLORREF bg = colors.surface;
        if (active) {
            bool hovered = PtInRect(&screenRow, cursor) != FALSE;
            // Native MFS_HILITE stays set on the parent while its flyout is
            // open. Keyboard and submenu-parent selection use the active tone.
            bg = hovered && !item.hSubMenu ? colors.hover : colors.selected;
            if (hovered && !disabled && (GetKeyState(VK_LBUTTON) & 0x8000)) {
                bg = colors.pressed;
            }
        }
        HBRUSH brush = CreateSolidBrush(bg);
        FillRect(dc, &row, brush);
        DeleteObject(brush);
        if (item.fType & MFT_SEPARATOR) {
            HPEN pen = CreatePen(PS_SOLID, 1, colors.separator);
            HGDIOBJ old = SelectObject(dc, pen);
            int y = (row.top + row.bottom) / 2;
            MoveToEx(dc, row.left + gutter, y, nullptr);
            LineTo(dc, row.right - inset, y);
            SelectObject(dc, old);
            DeleteObject(pen);
            continue;
        }
        WCHAR* shortcut = label ? wcschr(const_cast<WCHAR*>(label), L'\t') : nullptr;
        if (shortcut) {
            *shortcut++ = 0;
        }
        RECT labelRc = row;
        labelRc.left += gutter;
        labelRc.right -= inset + (item.hSubMenu ? DpiScale(hwnd, 16) : 0);
        SetTextColor(dc, disabled ? colors.disabledText : colors.text);
        DrawTextW(dc, label ? label : L"", -1, &labelRc, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        if (shortcut) {
            SetTextColor(dc, disabled ? colors.disabledText : colors.secondaryText);
            DrawTextW(dc, shortcut, -1, &labelRc, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
        }
        HBITMAP iconBmp = item.hbmpItem;
        bool dimIcon = disabled;
        if ((itemType & MFT_OWNERDRAW) && itemData) {
            auto* info = (MenuOwnerDrawInfo*)itemData;
            if (info->hbmpItem) {
                iconBmp = info->hbmpItem;
                dimIcon = disabled && !info->iconUsesItemColor;
            }
        }
        if (item.fState & MFS_CHECKED) {
            RECT check = row;
            check.right = check.left + gutter;
            SetTextColor(dc, disabled ? colors.disabledText : colors.check);
            DrawTextW(dc, item.fType & MFT_RADIOCHECK ? L"\x25CF" : L"\x2713", 1, &check,
                      DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
        } else {
            DrawPopupMenuIcon(dc, row, gutter, iconBmp, dimIcon);
        }
        if (item.hSubMenu) {
            DrawMenuChevron(hwnd, dc, row, disabled ? colors.disabledText : colors.arrow);
        }
    }
    HBRUSH border = CreateSolidBrush(colors.border);
    FrameRect(dc, &bounds, border);
    DeleteObject(border);
    RestoreDC(dc, saved);
    // GetAppMenuFontForHwnd returns a shared cached font, not an owned handle.
    // Menu-loop DCs can be client DCs; WM_PAINT uses the window DC. Match
    // their actual origin so hover updates do not shift the composed rows.
    POINT origin{};
    int targetX = 0;
    int targetY = 0;
    if (WindowFromDC(targetDc) == hwnd && GetDCOrgEx(targetDc, &origin)) {
        targetX = window.left - origin.x;
        targetY = window.top - origin.y;
    }
    BitBlt(targetDc, targetX, targetY, bounds.right, bounds.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBitmap);
    DeleteObject(bufferBitmap);
    DeleteDC(dc);
    return true;
}

static void RecolorMenuDc(HDC hdc, int x, int y, int w, int h) {
    if (!hdc || w <= 1 || h <= 1 || w > 4096 || h > 4096) {
        return;
    }
    if (UseComposedPopupMenus()) {
        HWND popup = WindowFromDC(hdc);
        if (popup) {
            PaintDarkMenuPopup(popup, hdc);
        }
        return;
    }
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = mem ? CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (!mem || !bmp || !bits) {
        if (bmp) {
            DeleteObject(bmp);
        }
        if (mem) {
            DeleteDC(mem);
        }
        return;
    }
    HGDIOBJ old = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, w, h, hdc, x, y, SRCCOPY);
    COLORREF fill = ThemeChromeBackgroundColor();
    COLORREF hot = AccentColor(fill, 18);
    auto* px = (BYTE*)bits;
    int n = w * h;
    for (int i = 0; i < n; i++) {
        int b = px[0];
        int g = px[1];
        int r = px[2];
        if (IsSystemLightMenuPixel(r, g, b)) {
            COLORREF c = (r >= 246 && g >= 246 && b >= 246) ? fill : hot;
            px[0] = GetBValue(c);
            px[1] = GetGValue(c);
            px[2] = GetRValue(c);
        }
        px += 4;
    }
    BitBlt(hdc, x, y, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
}

static bool IsMenuPopupHwnd(HWND hwnd) {
    WCHAR cls[16]{};
    int n = GetClassNameW(hwnd, cls, dimof(cls));
    return n > 0 && str::Eq(cls, L"#32768");
}

static bool MenuDcNeedsWarm(HDC hdc) {
    if (gWarmMenuDrawDepth > 0 || gWarmMenuPopups <= 0 || !hdc ||
        !(ThemeUsesEyeCareChrome() || ThemeUsesDarkChrome())) {
        return false;
    }
    HWND popup = WindowFromDC(hdc);
    if (!IsMenuPopupHwnd(popup)) {
        return false;
    }
    if (UseComposedPopupMenus()) {
        // Dark draws are replaced before the native transfer, not tinted
        // afterwards. Only Warm uses this post-transfer correction path.
        return false;
    }
    return true;
}

static void RecolorWarmMenuWindow(HWND hwnd) {
    if (gWarmMenuDrawDepth > 0 || !(ThemeUsesEyeCareChrome() || ThemeUsesDarkChrome())) {
        return;
    }
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr)) {
        return;
    }
    int w = wr.right - wr.left;
    int h = wr.bottom - wr.top;
    HDC hdc = GetWindowDC(hwnd);
    if (!hdc) {
        return;
    }
    gWarmMenuDrawDepth++;
    RecolorMenuDc(hdc, 0, 0, w, h);
    gWarmMenuDrawDepth--;
    ReleaseDC(hwnd, hdc);
}

static LRESULT CALLBACK WarmMenuSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == kPaintDarkMenuMessage) {
        RemovePropW(hwnd, kDarkMenuPaintPending);
        RecolorWarmMenuWindow(hwnd);
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemovePropW(hwnd, kDarkMenuPaintPending);
        RemoveWindowSubclass(hwnd, WarmMenuSubclassProc, id);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (UseComposedPopupMenus() && msg == WM_ERASEBKGND) {
        // The buffered paint supplies every pixel; a separate native erase
        // would still expose a blank frame before the composed menu arrives.
        return 1;
    }
    if (UseComposedPopupMenus() && gWarmMenuDrawDepth == 0 && msg == WM_PAINT) {
        // Own the paint pass, rather than showing native pixels first and
        // replacing them asynchronously. Native HMENU still owns layout/input.
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        HDC dc = GetWindowDC(hwnd);
        gWarmMenuDrawDepth++;
        bool painted = dc && PaintDarkMenuPopup(hwnd, dc);
        gWarmMenuDrawDepth--;
        if (dc) ReleaseDC(hwnd, dc);
        EndPaint(hwnd, &ps);
        if (painted) return 0;
        // Layout may not exist during popup creation; let Windows finish it.
        InvalidateRect(hwnd, nullptr, FALSE);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (UseComposedPopupMenus() && gWarmMenuDrawDepth == 0 && (msg == WM_PRINT || msg == WM_PRINTCLIENT) && wp) {
        // Windows' menu opening animation uses this off-screen print path.
        gWarmMenuDrawDepth++;
        bool painted = PaintDarkMenuPopup(hwnd, (HDC)wp);
        gWarmMenuDrawDepth--;
        if (painted) return 0;
    }
    // Hover repaints from the menu loop, not only WM_PAINT. Queries do not draw.
    bool skip = msg == WM_NCHITTEST || msg == WM_SETCURSOR || msg == WM_MOUSEACTIVATE || msg == WM_GETOBJECT;
    LRESULT r = DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == WM_WINDOWPOSCHANGED && (((WINDOWPOS*)lp)->flags & SWP_SHOWWINDOW) && ThemeUsesEyeCareChrome()) {
        // DWM draws the outer rim separately from the menu pixels we tint.
        dwm::SetWindowBorderColor(hwnd, ThemeMenuColors().border);
    }
    if (!skip) {
        if (UseComposedPopupMenus()) {
            // Hover drawing is detected by the GDI hook. Read-only queries,
            // idle notifications and unrelated messages must not repaint.
            constexpr UINT kNativeSelectItem = 0x01E5; // MN_SELECTITEM
            if (gWarmMenuDrawDepth == 0 &&
                (msg == WM_MOUSEMOVE || msg == WM_NCMOUSEMOVE || msg == kNativeSelectItem || msg == WM_KEYDOWN)) {
                // Complete native state handling, then publish one frame in
                // window coordinates. Native hover also draws text directly,
                // bypassing the hooked bitmap/background transfers.
                RecolorWarmMenuWindow(hwnd);
            } else if (gWarmMenuDrawDepth == 0 && (msg == WM_NCPAINT || msg == WM_WINDOWPOSCHANGED)) {
                QueueDarkMenuPaint(hwnd);
            }
        } else {
            RecolorWarmMenuWindow(hwnd);
        }
    }
    if (msg == WM_PRINT || msg == WM_PRINTCLIENT) {
        HDC hdc = (HDC)wp;
        RECT rc{};
        if (hdc && (ThemeUsesEyeCareChrome() || ThemeUsesDarkChrome()) && GetClipBox(hdc, &rc) != ERROR &&
            rc.right > rc.left && rc.bottom > rc.top) {
            gWarmMenuDrawDepth++;
            RecolorMenuDc(hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top);
            gWarmMenuDrawDepth--;
        }
    }
    return r;
}

using MenuBitBltFn = BOOL(WINAPI*)(HDC, int, int, int, int, HDC, int, int, DWORD);
using MenuPatBltFn = BOOL(WINAPI*)(HDC, int, int, int, int, DWORD);
using MenuStretchBltFn = BOOL(WINAPI*)(HDC, int, int, int, int, HDC, int, int, int, int, DWORD);
using MenuAlphaBlendFn = BOOL(WINAPI*)(HDC, int, int, int, int, HDC, int, int, int, int, BLENDFUNCTION);
using MenuFillRectFn = int(WINAPI*)(HDC, const RECT*, HBRUSH);
using MenuExtTextOutFn = BOOL(WINAPI*)(HDC, int, int, UINT, const RECT*, LPCWSTR, UINT, const INT*);
using MenuTextOutFn = BOOL(WINAPI*)(HDC, int, int, LPCWSTR, int);

static MenuBitBltFn gMenuBitBlt = nullptr;
static MenuPatBltFn gMenuPatBlt = nullptr;
static MenuStretchBltFn gMenuStretchBlt = nullptr;
static MenuAlphaBlendFn gMenuAlphaBlend = nullptr;
static MenuFillRectFn gMenuFillRect = nullptr;
static MenuExtTextOutFn gMenuExtTextOut = nullptr;
static MenuTextOutFn gMenuTextOut = nullptr;

static bool ReplaceDarkMenuTransfer(HDC dc) {
    if (!UseComposedPopupMenus() || gWarmMenuDrawDepth > 0 || gWarmMenuPopups <= 0 || !dc) {
        return false;
    }
    HWND popup = WindowFromDC(dc);
    if (!IsMenuPopupHwnd(popup)) {
        return false;
    }
    // Native menu-loop hover/selection draws bypass WM_PAINT. Replace their
    // transfer with the composed frame, rather than exposing native colors
    // until a posted repaint runs. Fall back while geometry is unavailable.
    gWarmMenuDrawDepth++;
    // Never inherit native row DC clipping/viewport offsets. All composed
    // frames use the same window DC as the initial paint.
    HDC windowDc = GetWindowDC(popup);
    bool painted = windowDc && PaintDarkMenuPopup(popup, windowDc);
    if (windowDc) ReleaseDC(popup, windowDc);
    gWarmMenuDrawDepth--;
    return painted;
}

static BOOL WINAPI WarmMenuBitBlt(HDC hdc, int x, int y, int cx, int cy, HDC src, int x1, int y1, DWORD rop) {
    if (ReplaceDarkMenuTransfer(hdc)) return TRUE;
    BOOL ok = gMenuBitBlt(hdc, x, y, cx, cy, src, x1, y1, rop);
    if (ok && cx > 0 && cy > 0 && MenuDcNeedsWarm(hdc)) {
        gWarmMenuDrawDepth++;
        RecolorMenuDc(hdc, x, y, cx, cy);
        gWarmMenuDrawDepth--;
    }
    return ok;
}

static BOOL WINAPI WarmMenuPatBlt(HDC hdc, int x, int y, int cx, int cy, DWORD rop) {
    if (ReplaceDarkMenuTransfer(hdc)) return TRUE;
    BOOL ok = gMenuPatBlt(hdc, x, y, cx, cy, rop);
    if (ok && cx > 0 && cy > 0 && MenuDcNeedsWarm(hdc)) {
        gWarmMenuDrawDepth++;
        RecolorMenuDc(hdc, x, y, cx, cy);
        gWarmMenuDrawDepth--;
    }
    return ok;
}

static BOOL WINAPI WarmMenuStretchBlt(HDC hdc, int x, int y, int cx, int cy, HDC src, int x1, int y1, int cx1, int cy1,
                                      DWORD rop) {
    if (ReplaceDarkMenuTransfer(hdc)) return TRUE;
    BOOL ok = gMenuStretchBlt(hdc, x, y, cx, cy, src, x1, y1, cx1, cy1, rop);
    if (ok && cx > 0 && cy > 0 && MenuDcNeedsWarm(hdc)) {
        gWarmMenuDrawDepth++;
        RecolorMenuDc(hdc, x, y, cx, cy);
        gWarmMenuDrawDepth--;
    }
    return ok;
}

static BOOL WINAPI WarmMenuAlphaBlend(HDC hdc, int x, int y, int cx, int cy, HDC src, int x1, int y1, int cx1, int cy1,
                                      BLENDFUNCTION blend) {
    if (ReplaceDarkMenuTransfer(hdc)) return TRUE;
    BOOL ok = gMenuAlphaBlend(hdc, x, y, cx, cy, src, x1, y1, cx1, cy1, blend);
    if (ok && cx > 0 && cy > 0 && MenuDcNeedsWarm(hdc)) {
        gWarmMenuDrawDepth++;
        RecolorMenuDc(hdc, x, y, cx, cy);
        gWarmMenuDrawDepth--;
    }
    return ok;
}

static int WINAPI WarmMenuFillRect(HDC hdc, const RECT* rc, HBRUSH br) {
    if (ReplaceDarkMenuTransfer(hdc)) return 1;
    int ok = gMenuFillRect(hdc, rc, br);
    if (ok && rc && MenuDcNeedsWarm(hdc)) {
        int w = rc->right - rc->left;
        int h = rc->bottom - rc->top;
        if (w > 0 && h > 0) {
            gWarmMenuDrawDepth++;
            RecolorMenuDc(hdc, rc->left, rc->top, w, h);
            gWarmMenuDrawDepth--;
        }
    }
    return ok;
}

// Native menu-loop text draws can bypass bitmap/background transfers. Letting
// them through after the composed frame exposes the native text origin for a
// moment (particularly noticeable while rapidly sweeping a context menu).
static BOOL WINAPI ThemedMenuExtTextOut(HDC dc, int x, int y, UINT options, const RECT* rect, LPCWSTR text, UINT count,
                                        const INT* advances) {
    if (ReplaceDarkMenuTransfer(dc)) return TRUE;
    return gMenuExtTextOut(dc, x, y, options, rect, text, count, advances);
}

static BOOL WINAPI ThemedMenuTextOut(HDC dc, int x, int y, LPCWSTR text, int count) {
    if (ReplaceDarkMenuTransfer(dc)) return TRUE;
    return gMenuTextOut(dc, x, y, text, count);
}

// 14-byte absolute jump: mov r11, imm64; jmp r11. steal must cover whole instructions.
static void* InstallMenuPrologueHook(void* target, void* hookFn, int steal) {
    if (!target || !hookFn || steal < 13 || steal > 48) {
        return nullptr;
    }
    BYTE* tramp = (BYTE*)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) {
        return nullptr;
    }
    memcpy(tramp, target, (size_t)steal);
    tramp[steal] = 0x49;
    tramp[steal + 1] = 0xBB;
    *(void**)(tramp + steal + 2) = (BYTE*)target + steal;
    tramp[steal + 10] = 0x41;
    tramp[steal + 11] = 0xFF;
    tramp[steal + 12] = 0xE3;
    DWORD old = 0;
    if (!VirtualProtect(target, (size_t)steal, PAGE_EXECUTE_READWRITE, &old)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return nullptr;
    }
    BYTE* code = (BYTE*)target;
    code[0] = 0x49;
    code[1] = 0xBB;
    *(void**)(code + 2) = hookFn;
    code[10] = 0x41;
    code[11] = 0xFF;
    code[12] = 0xE3;
    for (int i = 13; i < steal; i++) {
        code[i] = 0x90;
    }
    VirtualProtect(target, (size_t)steal, old, &old);
    FlushInstructionCache(GetCurrentProcess(), tramp, (size_t)steal + 16);
    FlushInstructionCache(GetCurrentProcess(), target, (size_t)steal);
    return tramp;
}

static void* HookExportIfPrologue(HMODULE mod, const char* name, const BYTE* prologue, int prologueLen, void* hookFn,
                                  int steal) {
    if (!mod || prologueLen < 13 || steal < prologueLen) {
        return nullptr;
    }
    void* target = (void*)GetProcAddress(mod, name);
    if (!target || memcmp(target, prologue, (size_t)prologueLen) != 0) {
        return nullptr;
    }
    return InstallMenuPrologueHook(target, hookFn, steal);
}

static void InstallWarmMenuGdiHooks() {
    // Shared gdi32/msimg32 save-reg prologue through the first push.
    static const BYTE kSavePush[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C,
                                     0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};
    static const BYTE kFill[] = {0x48, 0x83, 0xEC, 0x58, 0x4D, 0x8B, 0xD0, 0x49, 0xFF, 0xC8, 0x49, 0x83, 0xF8, 0x1E};

    HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
    HMODULE user = GetModuleHandleW(L"user32.dll");
    HMODULE img = LoadLibraryW(L"msimg32.dll");
    gMenuBitBlt = (MenuBitBltFn)HookExportIfPrologue(gdi, "BitBlt", kSavePush, (int)sizeof(kSavePush),
                                                     (void*)WarmMenuBitBlt, (int)sizeof(kSavePush));
    gMenuPatBlt = (MenuPatBltFn)HookExportIfPrologue(gdi, "PatBlt", kSavePush, (int)sizeof(kSavePush),
                                                     (void*)WarmMenuPatBlt, (int)sizeof(kSavePush));
    gMenuStretchBlt = (MenuStretchBltFn)HookExportIfPrologue(gdi, "StretchBlt", kSavePush, (int)sizeof(kSavePush),
                                                             (void*)WarmMenuStretchBlt, (int)sizeof(kSavePush));
    gMenuAlphaBlend = (MenuAlphaBlendFn)HookExportIfPrologue(img, "AlphaBlend", kSavePush, (int)sizeof(kSavePush),
                                                             (void*)WarmMenuAlphaBlend, (int)sizeof(kSavePush));
    gMenuFillRect = (MenuFillRectFn)HookExportIfPrologue(user, "FillRect", kFill, (int)sizeof(kFill),
                                                         (void*)WarmMenuFillRect, (int)sizeof(kFill));
    gMenuExtTextOut = (MenuExtTextOutFn)HookExportIfPrologue(gdi, "ExtTextOutW", kSavePush, (int)sizeof(kSavePush),
                                                             (void*)ThemedMenuExtTextOut, (int)sizeof(kSavePush));
    gMenuTextOut = (MenuTextOutFn)HookExportIfPrologue(gdi, "TextOutW", kSavePush, (int)sizeof(kSavePush),
                                                       (void*)ThemedMenuTextOut, (int)sizeof(kSavePush));
}

static LRESULT CALLBACK WarmMenuCbtProc(int code, WPARAM wp, LPARAM lp) {
    HWND hwnd = (HWND)wp;
    if (code == HCBT_CREATEWND && IsMenuPopupHwnd(hwnd)) {
        InterlockedIncrement(&gWarmMenuPopups);
        SetWindowSubclass(hwnd, WarmMenuSubclassProc, kWarmMenuSubclassId, 0);
    } else if (code == HCBT_DESTROYWND && IsMenuPopupHwnd(hwnd)) {
        InterlockedDecrement(&gWarmMenuPopups);
    }
    return CallNextHookEx(gWarmMenuCbtHook, code, wp, lp);
}

void InstallWarmMenuColorHook() {
    if (gWarmMenuCbtHook) {
        return;
    }
    InstallWarmMenuGdiHooks();
    gWarmMenuCbtHook = SetWindowsHookExW(WH_CBT, WarmMenuCbtProc, nullptr, GetCurrentThreadId());
}

// https://gist.github.com/kjk/1df108aa126b7d8e298a5092550a53b7
// TODO: improve how we paint the menu:
static UINT MenuItemStateFromDrawItem(const DRAWITEMSTRUCT* dis, UINT fallbackState) {
    if (dis->hwndItem && dis->itemID != 0) {
        UINT st = GetMenuState((HMENU)dis->hwndItem, dis->itemID, MF_BYCOMMAND);
        if (st != (UINT)-1) {
            return st;
        }
    }
    return fallbackState;
}

// - position text the right way (not just DT_CENTER)
//   taking into account LTR mode
// - paint shortcut (part after \t if exists) separately
// - paint MFS_DISABLED state
// - paint icons for system menus
void MenuCustomDrawItem(HWND hwnd, DRAWITEMSTRUCT* dis) {
    if (ODT_MENU != dis->CtlType) {
        return;
    }
    if (UseComposedPopupMenus()) {
        HWND popup = WindowFromDC(dis->hDC);
        if (IsMenuPopupHwnd(popup)) {
            // Match WM_PAINT exactly, including its font and fixed gutters.
            // Owner-draw prevents native hover text from leaking through.
            gWarmMenuDrawDepth++;
            bool painted = PaintDarkMenuPopup(popup, dis->hDC);
            gWarmMenuDrawDepth--;
            if (painted) return;
        }
    }
    auto modi = (MenuOwnerDrawInfo*)dis->itemData;
    if (!modi) {
        return;
    }

    // https://msdn.microsoft.com/en-us/library/windows/desktop/ms647578(v=vs.85).aspx

    // low-order word of the dwTypeData member is the bitmap handle
    // HBITMAP bmp = (HBITMAP)LOWORD(modi->dwTypeData) ?
    // bool isBitmap = bit::IsMaskSet(modi->fType, (uint)MFT_BITMAP);

    // ???
    // bool isMenuBarBreak = bit::IsMaskSet(modi->fType, (uint)MFT_MENUBARBREAK);

    // ???
    // bool isMenuBreak = bit::IsMaskSet(modi->fType, (uint)MFT_MENUBREAK);

    bool isSeparator = bit::IsMaskSet(modi->fType, (uint)MFT_SEPARATOR);

    // default should be drawn in bold
    // bool isDefault = bit::IsMaskSet(modi->fState, (uint)MFS_DEFAULT);

    // disabled should be drawn grayed out
    UINT itemState = MenuItemStateFromDrawItem(dis, modi->fState);
    bool isDisabled = bit::IsMaskSet(itemState, (uint)MFS_DISABLED);

    // don't know what that means
    // bool isHilited = bit::IsMaskSet(modi->fState, (uint)MFS_HILITE);

    // checked/unchecked state for check and radio menus
    bool isChecked = bit::IsMaskSet(itemState, (uint)MFS_CHECKED);

    // if isChecked, show as radio button (i.e. circle)
    bool isRadioCheck = bit::IsMaskSet(modi->fType, (uint)MFT_RADIOCHECK);

    auto hdc = dis->hDC;
    HFONT font = GetAppMenuFontForHwnd(hwnd);
    ScopedSelectFont restoreFont(hdc, font);

    COLORREF bgCol = ThemeChromeBackgroundColor();
    COLORREF txtCol = ThemeWindowTextColor();

    bool isSelected = bit::IsMaskSet(dis->itemState, (uint)ODS_SELECTED);
    if (isDisabled) {
        txtCol = ThemeWindowTextDisabledColor();
        if (isSelected) {
            bgCol = ThemeUsesDarkChrome() ? ThemeWindowControlBackgroundColor() : AccentColor(bgCol, 10);
        }
    } else if (isSelected) {
        bgCol = ThemeUsesDarkChrome() ? ThemeWindowControlBackgroundColor() : AccentColor(bgCol, 40);
    }

    RECT rc = dis->rcItem;
    int rcDy = RectDy(rc);

    int cxCheckMark = GetMenuCheckMarkCx(hwnd);
    int padY = DpiScale(hwnd, kMenuPaddingY);
    int padX = DpiScale(hwnd, kMenuPaddingX);

    COLORREF prevTxtCol = SetTextColor(hdc, txtCol);
    COLORREF prevBgCol = SetBkColor(hdc, bgCol);
    defer {
        SetTextColor(hdc, prevTxtCol);
        SetBkColor(hdc, prevBgCol);
    };

    auto brBg = CreateSolidBrush(bgCol);
    FillRect(hdc, &rc, brBg);
    auto brTxt = CreateSolidBrush(txtCol);

    defer {
        DeleteObject(brBg);
        DeleteObject(brTxt);
    };

    if (isSeparator) {
        ReportIf(modi->text);
        int sx = rc.left + cxCheckMark;
        int y = rc.top + (rcDy / 2);
        int ex = rc.right - padX;
        auto pen = CreatePen(PS_SOLID, 1, AccentColor(bgCol, 36));
        auto prevPen = SelectObject(hdc, pen);
        MoveToEx(hdc, sx, y, nullptr);
        LineTo(hdc, ex, y);
        SelectObject(hdc, prevPen);
        DeleteObject(pen);
        return;
    }

    // TODO: probably could be a bitmap etc.
    if (!modi->text) {
        return;
    }

    char* shortcutText = nullptr;
    char* menuText = ParseMenuTextTemp(modi->text, &shortcutText);

    // DrawTextEx handles & => underscore drawing
    rc.top += padY;
    rc.left += cxCheckMark;
    TempWStr ws = ToWStrTemp(menuText);
    DrawTextExW(hdc, ws, -1, &rc, DT_LEFT, nullptr);
    if (shortcutText != nullptr) {
        ws = ToWStrTemp(shortcutText);
        rc = dis->rcItem;
        rc.top += padY;
        int rightInset = padX + (cxCheckMark / 2);
        if (modi->hasSubMenu) {
            rightInset += DpiScale(hwnd, 16);
        }
        rc.right -= rightInset;
        DrawTextExW(hdc, ws, -1, &rc, DT_RIGHT, nullptr);
    }

    constexpr int kRadioCircleDx = 6;
    if (isChecked) {
        rc = dis->rcItem;
        // draw radio check indicator (a circle)
        if (isRadioCheck) {
            int dx = DpiScale(hwnd, kRadioCircleDx);
            int offX = DpiScale(hwnd, 1); // why? beause it looks better
            rc.left = rc.left + offX + (cxCheckMark / 2) - (dx / 2);
            rc.right = rc.left + dx;
            rc.top = rc.top + (rcDy / 2) - (dx / 2);
            rc.bottom = rc.top + dx;
            ScopedSelectObject restoreBrush(hdc, brTxt);
            Ellipse(hdc, rc.left, rc.top, rc.right, rc.bottom);
        } else {
            // Same system check bitmap as non-owner-draw menus (light mode).
            DrawMenuCheckMark(hwnd, hdc, rc, cxCheckMark);
        }
    }
    if (!isChecked && modi->iconUsesItemColor) {
        DrawPopupMenuIcon(hdc, dis->rcItem, cxCheckMark, modi->hbmpItem, false);
    }
    if (modi->hasSubMenu && UseComposedPopupMenus()) {
        DrawMenuChevron(hwnd, hdc, dis->rcItem, txtCol);
    }
}

HMENU BuildMenu(MainWindow* win) {
    WindowTab* tab = win->CurrentTab();

    auto ctx = NewBuildMenuCtx(tab, Point{0, 0});
    AutoDelete delCtx(ctx);
    HMENU mainMenu = BuildMenuFromDef(menuDefMenubar, CreateMenu(), ctx);

    MarkMenuOwnerDraw(mainMenu, true);
    return mainMenu;
}

HMENU BuildMenubarPopupMenu(MainWindow* win) {
    // Independent tree (not shared HMENU handles from win->menu). Sharing the
    // menubar's submenus with a TrackPopupMenu parent breaks flyouts under
    // owner-draw — Go / Zoom / Selection would highlight but never open.
    WindowTab* tab = win ? win->CurrentTab() : nullptr;
    auto ctx = NewBuildMenuCtx(tab, Point{0, 0});
    AutoDelete delCtx(ctx);
    return BuildMenuFromDef(menuDefMenubar, CreatePopupMenu(), ctx);
}

void MenuRefreshStateForWindow(MainWindow* win) {
    MenuUpdateStateForWindow(win);
}

void UpdateAppMenu(MainWindow* win, HMENU m) {
    ReportIf(!win);
    if (!win) {
        return;
    }
    // GetMenuItemID() returns -1 for owner-drawn items; read wID explicitly.
    UINT_PTR id = 0;
    MENUITEMINFOW miiId{};
    miiId.cbSize = sizeof(miiId);
    miiId.fMask = MIIM_ID;
    if (GetMenuItemCount(m) > 0 && GetMenuItemInfoW(m, 0, TRUE, &miiId)) {
        id = miiId.wID;
    }
    if (id == menuDefFile[0].idOrSubmenu) {
        RebuildFileMenu(win->CurrentTab(), m);
    } else if (id == menuDefFavorites[0].idOrSubmenu) {
        MenuEmpty(m);
        // build with a real ctx (not nullptr): command-visibility now hides
        // document-dependent commands when no document is loaded, and a null ctx
        // looks like "no document" -- which dropped CmdFavoriteAdd/CmdFavoriteDel
        // from the rebuilt menu, so RebuildFavMenu's MenuSetText then failed
        auto ctx = NewBuildMenuCtx(win->CurrentTab(), Point{0, 0});
        AutoDelete delCtx(ctx);
        BuildMenuFromDef(menuDefFavorites, m, ctx);
        RebuildFavMenu(win, m);
    } else if (id == menuDefZoom[0].idOrSubmenu) {
        BuildMenuZoom(m);
    }
    MenuUpdateStateForWindow(win);
}

// show/hide top-level menu bar. This doesn't persist across launches
// so that accidental removal of the menu isn't catastrophic
void ToggleMenuBar(MainWindow* win, bool showTemporarily) {
    ReportIf(!win->menu);

    if (win->presentation) {
        return;
    }

    HWND hwnd = win->hwndFrame;

    if (showTemporarily) {
        if (win->tabsInTitlebar) {
            // can't show regular menu with custom caption, so do nothing
            return;
        }
        SetMenu(hwnd, win->menu);
        return;
    }

    if (win->isFullScreen) {
        gGlobalPrefs->fullscreen.showMenubar = !gGlobalPrefs->fullscreen.showMenubar;
        if (gGlobalPrefs->fullscreen.showMenubar) {
            // use rebar-based menu bar (WS_CAPTION is stripped in fullscreen, so SetMenu won't work)
            CreateMenuBarRebar(win);
        } else {
            DestroyMenuBarRebar(win);
        }
        RelayoutWindow(win);
        ShowMenuBarRebar(win);
        return;
    }

    if (win->tabsInTitlebar) {
        // toggle rebar menu bar while keeping tabs in titlebar
        bool isShowing = IsShowingMenuBarRebar(win);
        if (isShowing) {
            DestroyMenuBarRebar(win);
            gGlobalPrefs->showMenubar = false;
            gGlobalPrefs->showMenubarWithTabs = false;
        } else {
            CreateMenuBarRebar(win);
            gGlobalPrefs->showMenubar = true;
            gGlobalPrefs->showMenubarWithTabs = true;
        }
        // layout first so the rebar is positioned correctly, then show it
        RelayoutWindow(win);
        ShowMenuBarRebar(win);
        return;
    }

    if (ThemeUsesEyeCareChrome()) {
        bool isShowing = IsShowingMenuBarRebar(win);
        if (isShowing) {
            DestroyMenuBarRebar(win);
            gGlobalPrefs->showMenubar = false;
        } else {
            SetMenu(hwnd, nullptr);
            CreateMenuBarRebar(win);
            gGlobalPrefs->showMenubar = true;
        }
        RelayoutWindow(win);
        ShowMenuBarRebar(win);
        return;
    }

    bool hideMenu = GetMenu(hwnd) != nullptr;
    SetMenu(hwnd, hideMenu ? nullptr : win->menu);
    gGlobalPrefs->showMenubar = !hideMenu;
    gGlobalPrefs->showMenubarWithTabs = !hideMenu;
}

// Undocumented menu messages used to scroll oversized popup menus (same as the
// on-screen up/down arrow buttons).
constexpr UINT kMnButtonDown = 0x01ED;
constexpr WPARAM kMnScrollDown = (WPARAM)0xFFFFFFFC;
constexpr WPARAM kMnScrollUp = (WPARAM)0xFFFFFFFD;

static HHOOK gMenuWheelLLHook = nullptr;
static int gMenuWheelHookDepth = 0;

static HWND GetMenuPopupHwndAtPoint(POINT pt) {
    HWND hwnd = WindowFromPoint(pt);
    for (int guard = 0; hwnd && guard < 16; guard++, hwnd = GetParent(hwnd)) {
        WCHAR cls[16]{};
        if (GetClassNameW(hwnd, cls, (int)dimof(cls)) && str::Eq(cls, L"#32768")) {
            return hwnd;
        }
    }
    HWND best = nullptr;
    LONG bestArea = 0;
    hwnd = nullptr;
    while ((hwnd = FindWindowExW(nullptr, hwnd, L"#32768", nullptr)) != nullptr) {
        RECT rc;
        if (!GetWindowRect(hwnd, &rc) || !PtInRect(&rc, pt)) {
            continue;
        }
        LONG area = (rc.right - rc.left) * (rc.bottom - rc.top);
        if (!best || area < bestArea) {
            best = hwnd;
            bestArea = area;
        }
    }
    return best;
}

static void ScrollMenuPopupHwnd(HWND hMenu, int delta) {
    if (!hMenu || delta == 0) {
        return;
    }
    WPARAM scrollCmd = delta > 0 ? kMnScrollUp : kMnScrollDown;
    int steps = abs(delta) / WHEEL_DELTA;
    if (steps < 1) {
        steps = 1;
    }
    steps *= 3;
    if (steps > 15) {
        steps = 15;
    }
    for (int i = 0; i < steps; i++) {
        SendMessageW(hMenu, kMnButtonDown, scrollCmd, 0);
    }
}

static bool MenuWheelScrollHandleDelta(int delta) {
    if (delta == 0) {
        return false;
    }
    POINT pt;
    GetCursorPos(&pt);
    HWND hMenu = GetMenuPopupHwndAtPoint(pt);
    if (!hMenu) {
        hMenu = FindWindowW(L"#32768", nullptr);
    }
    if (!hMenu) {
        return false;
    }
    ScrollMenuPopupHwnd(hMenu, delta);
    return true;
}

static LRESULT CALLBACK MenuWheelLowLevelMouseHook(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0 && gMenuWheelHookDepth > 0 && wParam == WM_MOUSEWHEEL) {
        MSLLHOOKSTRUCT* info = (MSLLHOOKSTRUCT*)lParam;
        if (info) {
            int delta = (short)HIWORD(info->mouseData);
            if (MenuWheelScrollHandleDelta(delta)) {
                return 1;
            }
        }
    }
    return CallNextHookEx(gMenuWheelLLHook, nCode, wParam, lParam);
}

void MenuWheelScrollHookInstall() {
    gMenuWheelHookDepth++;
    if (!gMenuWheelLLHook) {
        gMenuWheelLLHook = SetWindowsHookExW(WH_MOUSE_LL, MenuWheelLowLevelMouseHook, GetModuleHandleW(nullptr), 0);
    }
}

void MenuWheelScrollHookUninstall() {
    if (gMenuWheelHookDepth > 0) {
        gMenuWheelHookDepth--;
    }
    if (gMenuWheelHookDepth == 0 && gMenuWheelLLHook) {
        UnhookWindowsHookEx(gMenuWheelLLHook);
        gMenuWheelLLHook = nullptr;
    }
}

bool MenuWheelScrollIsActive() {
    return gMenuWheelHookDepth > 0;
}

bool MenuWheelScrollHandleWheel(WPARAM wp) {
    if (!MenuWheelScrollIsActive()) {
        return false;
    }
    int delta = (short)HIWORD(wp);
    return MenuWheelScrollHandleDelta(delta);
}
