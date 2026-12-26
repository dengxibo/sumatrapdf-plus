/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

// @gen-start cmd-enum
// clang-format off
enum {
    // commands are integers sent with WM_COMMAND so start them
    // at some number higher than 0
    CmdFirst = 200,
    CmdSeparator = CmdFirst,

    CmdOpenFile = 201,
    CmdClose = 202,
    CmdCloseCurrentDocument = 203,
    CmdCloseOtherTabs = 204,
    CmdCloseTabsToTheRight = 205,
    CmdCloseTabsToTheLeft = 206,
    CmdCloseAllTabs = 207,
    CmdSaveAs = 208,
    CmdPrint = 209,
    CmdShowInFolder = 210,
    CmdRenameFile = 211,
    CmdDeleteFile = 212,
    CmdExit = 213,
    CmdReloadDocument = 214,
    CmdCreateShortcutToFile = 215,
    CmdSendByEmail = 216,
    CmdProperties = 217,
    CmdSinglePageView = 218,
    CmdFacingView = 219,
    CmdBookView = 220,
    CmdToggleContinuousView = 221,
    CmdToggleMangaMode = 222,
    CmdRotateLeft = 223,
    CmdRotateRight = 224,
    CmdToggleBookmarks = 225,
    CmdToggleTableOfContents = 226,
    CmdToggleFullscreen = 227,
    CmdPresentationWhiteBackground = 228,
    CmdPresentationBlackBackground = 229,
    CmdTogglePresentationMode = 230,
    CmdToggleToolbar = 231,
    CmdChangeScrollbar = 232,
    CmdToggleMenuBar = 233,
    CmdToggleUseTabs = 234,
    CmdToggleTabsMru = 235,
    CmdCopySelection = 236,
    CmdTranslateSelectionWithGoogle = 237,
    CmdTranslateSelectionWithDeepL = 238,
    CmdSearchSelectionWithGoogle = 239,
    CmdSearchSelectionWithBing = 240,
    CmdSearchSelectionWithWikipedia = 241,
    CmdSearchSelectionWithGoogleScholar = 242,
    CmdSelectAll = 243,
    CmdNewWindow = 244,
    CmdDuplicateInNewWindow = 245,
    CmdDuplicateInNewTab = 246,
    CmdCopyImage = 247,
    CmdCopyLinkTarget = 248,
    CmdCopyComment = 249,
    CmdCopyFilePath = 250,
    CmdScrollUp = 251,
    CmdScrollDown = 252,
    CmdScrollLeft = 253,
    CmdScrollRight = 254,
    CmdScrollLeftPage = 255,
    CmdScrollRightPage = 256,
    CmdScrollUpPage = 257,
    CmdScrollDownPage = 258,
    CmdScrollDownHalfPage = 259,
    CmdScrollUpHalfPage = 260,
    CmdGoToNextPage = 261,
    CmdGoToPrevPage = 262,
    CmdGoToFirstPage = 263,
    CmdGoToLastPage = 264,
    CmdGoToPage = 265,
    CmdFindFirst = 266,
    CmdFindNext = 267,
    CmdFindPrev = 268,
    CmdFindNextSel = 269,
    CmdFindPrevSel = 270,
    CmdFindToggleMatchCase = 271,
    CmdSaveAnnotations = 272,
    CmdSaveAnnotationsNewFile = 273,
    CmdEditAnnotations = 274,
    CmdDeleteAnnotation = 275,
    CmdZoomFitPage = 276,
    CmdZoomActualSize = 277,
    CmdZoomFitWidth = 278,
    CmdZoom6400 = 279,
    CmdZoom3200 = 280,
    CmdZoom1600 = 281,
    CmdZoom800 = 282,
    CmdZoom400 = 283,
    CmdZoom200 = 284,
    CmdZoom150 = 285,
    CmdZoom125 = 286,
    CmdZoom100 = 287,
    CmdZoom50 = 288,
    CmdZoom25 = 289,
    CmdZoom12_5 = 290,
    CmdZoom8_33 = 291,
    CmdZoomFitContent = 292,
    CmdZoomShrinkToFit = 293,
    CmdZoomCustom = 294,
    CmdZoomIn = 295,
    CmdZoomOut = 296,
    CmdZoomFitWidthAndContinuous = 297,
    CmdZoomFitPageAndSinglePage = 298,
    CmdContributeTranslation = 299,
    CmdOpenWithKnownExternalViewerFirst = 300,
    CmdOpenWithExplorer = 301,
    CmdOpenWithDirectoryOpus = 302,
    CmdOpenWithTotalCommander = 303,
    CmdOpenWithDoubleCommander = 304,
    CmdOpenWithAcrobat = 305,
    CmdOpenWithFoxIt = 306,
    CmdOpenWithFoxItPhantom = 307,
    CmdOpenWithPdfXchange = 308,
    CmdOpenWithXpsViewer = 309,
    CmdOpenWithHtmlHelp = 310,
    CmdOpenWithPdfDjvuBookmarker = 311,
    CmdOpenWithKnownExternalViewerLast = 312,
    CmdOpenSelectedDocument = 313,
    CmdPinSelectedDocument = 314,
    CmdForgetSelectedDocument = 315,
    CmdExpandAll = 316,
    CmdCollapseAll = 317,
    CmdSaveEmbeddedFile = 318,
    CmdOpenEmbeddedPDF = 319,
    CmdSaveAttachment = 320,
    CmdOpenAttachment = 321,
    CmdOptions = 322,
    CmdAdvancedOptions = 323,
    CmdAdvancedSettings = 324,
    CmdChangeLanguage = 325,
    CmdCheckUpdate = 326,
    CmdHelpOpenManual = 327,
    CmdHelpOpenManualOnWebsite = 328,
    CmdHelpOpenKeyboardShortcuts = 329,
    CmdHelpVisitWebsite = 330,
    CmdHelpAbout = 331,
    CmdMoveFrameFocus = 332,
    CmdFavoriteAdd = 333,
    CmdFavoriteDel = 334,
    CmdFavoriteToggle = 335,
    CmdToggleLinks = 336,
    CmdToggleShowAnnotations = 337,
    CmdShowAnnotations = 338,
    CmdHideAnnotations = 339,
    CmdCreateAnnotText = 340,
    CmdCreateAnnotLink = 341,
    CmdCreateAnnotFreeText = 342,
    CmdCreateAnnotLine = 343,
    CmdCreateAnnotSquare = 344,
    CmdCreateAnnotCircle = 345,
    CmdCreateAnnotPolygon = 346,
    CmdCreateAnnotPolyLine = 347,
    CmdCreateAnnotHighlight = 348,
    CmdCreateAnnotUnderline = 349,
    CmdCreateAnnotSquiggly = 350,
    CmdCreateAnnotStrikeOut = 351,
    CmdCreateAnnotRedact = 352,
    CmdCreateAnnotStamp = 353,
    CmdCreateAnnotCaret = 354,
    CmdCreateAnnotInk = 355,
    CmdCreateAnnotPopup = 356,
    CmdCreateAnnotFileAttachment = 357,
    CmdInvertColors = 358,
    CmdTogglePageInfo = 359,
    CmdToggleZoom = 360,
    CmdNavigateBack = 361,
    CmdNavigateForward = 362,
    CmdToggleCursorPosition = 363,
    CmdOpenNextFileInFolder = 364,
    CmdOpenPrevFileInFolder = 365,
    CmdCommandPalette = 366,
    CmdShowLog = 367,
    CmdShowErrors = 368,
    CmdClearHistory = 369,
    CmdReopenLastClosedFile = 370,
    CmdNextTab = 371,
    CmdPrevTab = 372,
    CmdNextTabSmart = 373,
    CmdPrevTabSmart = 374,
    CmdMoveTabLeft = 375,
    CmdMoveTabRight = 376,
    CmdSelectNextTheme = 377,
    CmdToggleFrequentlyRead = 378,
    CmdInvokeInverseSearch = 379,
    CmdExec = 380,
    CmdViewWithExternalViewer = 381,
    CmdSelectionHandler = 382,
    CmdSetTheme = 383,
    CmdToggleInverseSearch = 384,
    CmdDebugCorruptMemory = 385,
    CmdDebugCrashMe = 386,
    CmdDebugDownloadSymbols = 387,
    CmdDebugTestApp = 388,
    CmdDebugShowNotif = 389,
    CmdDebugStartStressTest = 390,
    CmdDebugTogglePredictiveRender = 391,
    CmdDebugToggleRtl = 392,
    CmdToggleAntiAlias = 393,
    CmdToggleSmoothScroll = 394,
    CmdToggleScrollbarInSinglePage = 395,
    CmdToggleLazyLoading = 396,
    CmdToggleEscToExit = 397,
    CmdListPrinters = 398,
    CmdToggleWindowsPreviewer = 399,
    CmdToggleWindowsSearchFilter = 400,
    CmdScreenshot = 401,
    CmdCropImage = 402,
    CmdResizeImage = 403,
    CmdSaveImage = 404,
    CmdConvertImageToPdf = 405,
    CmdPasteClipboardImage = 406,
    CmdTabGroupSave = 407,
    CmdTabGroupRestore = 408,
    CmdToggleTips = 409,
    CmdChangeBackgroundColor = 410,
    CmdSetTabColor = 411,
    CmdPdfCompress = 412,
    CmdPdfDecompress = 413,
    CmdPdfDeletePages = 414,
    CmdPdfExtractPages = 415,
    CmdPdfEncrypt = 416,
    CmdPdfDecrypt = 417,
    CmdPdfBake = 418,
    CmdPdShowInfo = 419,
    CmdDocumentExtractText = 420,
    CmdDocumentShowOutline = 421,
    CmdSetScreenshotHotkey = 422,
    CmdToggleReuseInstance = 423,
    CmdToggleChmUI = 424,
    CmdSearchSelectionWithYoudaoDict = 425,
    CmdToggleLightDarkTheme = 426,
    CmdAnalyzeSelectionWithDoubao = 427,
    CmdTranslateSelection = 428,
    CmdToggleDoubleClickWordLookup = 429,
    CmdTogglePreservePdfImages = 430,
    CmdToggleJoinSplitPdfImages = 431,
    CmdSetPdfDocumentColorModeAuto = 432,
    CmdSetPdfDocumentColorModeBlack = 433,
    CmdSetPdfDocumentColorModeLight = 434,
    CmdLookupSelection = 435,
    CmdToggleEngineeringDrawingEnhance = 436,
    CmdReadAloud = 437,
    CmdPauseReadAloud = 438,
    CmdContinueReadAloud = 439,
    CmdStopReadAloud = 440,
    CmdReadAloudFromTopPage = 441,
    CmdReadAloudFromCursor = 442,
    CmdReadAloudSelection = 443,
    CmdFindToggleMatchWholeWord = 444,
    CmdAssociateCommonFileTypes = 445,
    CmdSetEbookLatinFont = 446,
    CmdSetEbookCjkFont = 447,
    CmdEbookFontSizeDecrease = 448,
    CmdEbookFontSizeIncrease = 449,
    CmdPdfTocAddAfter = 450,
    CmdPdfTocAddChild = 451,
    CmdPdfTocEdit = 452,
    CmdPdfTocDelete = 453,
    CmdPdfTocMoveUp = 454,
    CmdPdfTocMoveDown = 455,
    CmdPdfTocPromote = 456,
    CmdPdfTocDemote = 457,
    CmdEbookFontSizeReset = 458,
    CmdOcrCurrentPage = 459,
    CmdOcrDocument = 460,
    CmdToggleAutoOcr = 461,
    CmdOcrRegion = 462,
    CmdOcrCancel = 463,
    CmdSaveSearchablePdf = 464,
    CmdExtractPdfToc = 465,
    CmdPdfTocCalibrate = 466,
    CmdPdfTocSetCurrentPage = 467,
    CmdPdfTocFindInBody = 468,
    CmdPdfTocReplaceFromSelection = 469,
    CmdHomePageRemoveMissingFiles = 470,
    CmdOcrFullDocumentModeFast = 471,
    CmdOcrFullDocumentModeAccurate = 472,
    CmdOcrReRecognizeAllPages = 473,
    CmdToggleOcrAutoSave = 474,
    CmdAiRecognizePdfToc = 475,
    CmdPdfRotatePages = 476,
    CmdDeskewPage = 477,
    CmdDeskewAllScannedPages = 478,
    CmdToggleOcrDeskew = 479,
    CmdDisplayFilter = 480,
    CmdPdfTocApplyOffsetBelow = 481,
    CmdSetDocumentImageDarkAuto = 482,
    CmdSetDocumentImageDarkOriginal = 483,
    CmdSetDocumentImageDarkTone = 484,
    CmdReadAloudSettings = 485,
    CmdToggleThumbnails = 486,
    CmdPickEbookLatinFont = 487,
    CmdPickEbookCjkFont = 488,
    CmdAddHandwrittenSignature = 489,
    CmdOpenAskAi = 490,
    CmdExportPageImages = 491,
    CmdCapturePageRegion = 492,
    CmdTocLocateCurrentChapter = 493,
    CmdViewImage = 494,
    CmdReadAloudSystemVoice = 495,
    CmdReadAloudOfflineVoice = 496,
    CmdReadAloudEdgeVoice = 497,
    CmdToggleSingleFacing = 498,
    CmdEpubParagraphLayout = 499,
    CmdCaptureRegionForAskAi = 500,
    CmdCreateCover = 501,
    CmdToggleCovers = 502,
    CmdChangeCoverColor = 503,
    CmdDeleteCover = 504,
    CmdCopySelectionAsSingleParagraph = 505,
    CmdCreateAnnotSquareOutline = 506,
    CmdTogglePdfSplit = 507,
    CmdToggleStackedSplit = 508,
    CmdDisplayFilterLight = 509,
    CmdDisplayFilterStandard = 510,
    CmdDisplayFilterStrong = 511,
    CmdGoToPrevAnnotation = 512,
    CmdGoToNextAnnotation = 513,
    CmdPdfRemovePermissions = 514,
    CmdOfficeChangePassword = 515,
    CmdOfficeRemovePassword = 516,
    CmdDeleteCurrentPage = 517,
    CmdPdfTocDeleteInvalid = 518,
    CmdPdfScanEnhance = 519,
    CmdNone = 520,

    /* range for file history */
    CmdFileHistoryFirst,
    CmdFileHistoryLast = CmdFileHistoryFirst + 32,

    /* range for favorites */
    CmdFavoriteFirst,
    CmdFavoriteLast = CmdFavoriteFirst + 256,

    CmdLast = CmdFavoriteLast,
    CmdFirstCustom = CmdLast + 100,

    // aliases, at the end to not mess ordering
    CmdViewLayoutFirst = CmdSinglePageView,
    CmdViewLayoutLast = CmdToggleMangaMode,

    CmdZoomFirst = CmdZoomFitPage,
    CmdZoomLast = CmdZoomCustom,

    CmdCreateAnnotFirst = CmdCreateAnnotText,
    CmdCreateAnnotLast = CmdCreateAnnotFileAttachment,
};
// clang-format on
// @gen-end cmd-enum

// order of CreateAnnot* must be the same as enum AnnotationType
/*
TOOD: maybe add commands for those annotations
Sound,
Movie,
Widget,
Screen,
PrinterMark,
TrapNet,
Watermark,
ThreeD,
*/

struct CommandArg {
    enum class Type : u16 {
        None,
        Bool,
        Int,
        Float,
        String,
        Color,
    };

    // arguments are a linked list for simplicity
    struct CommandArg* next = nullptr;

    Type type = Type::None;

    // TODO: we have a fixed number of argument names
    // we could use seqstrings and use u16 for arg name id
    const char* name = nullptr;

    // TODO: could be a union
    const char* strVal = nullptr;
    bool boolVal = false;
    int intVal = 0;
    float floatVal = 0.0;
    ParsedColor colorVal;

    CommandArg() = default;
    ~CommandArg();
};

void FreeCommandArgs(CommandArg* first);

struct CustomCommand {
    // all commands are stored as linked list
    struct CustomCommand* next = nullptr;

    // the command id like CmdOpenFile
    int origId = 0;

    // for debugging, the full definition of the command
    // as given by the user
    const char* definition = nullptr;

    // optional name, if given this shows up in command palette
    const char* name = nullptr;

    // optional keyboard shortcut
    const char* key = nullptr;

    // a unique command id generated by us, starting with CmdFirstCustom
    // it identifies a command with their fixed set of arguments
    int id = 0;

    // optional
    const char* idStr = nullptr;

    CommandArg* firstArg = nullptr;
    CustomCommand() = default;
    ~CustomCommand();
};

extern CustomCommand* gFirstCustomCommand;
extern SeqStrings gCommandDescriptions;

int GetCommandIdByName(const char*);
int GetCommandIdByDesc(const char*);
const char* GetCommandDescription(int cmdId);

CustomCommand* CreateCustomCommand(const char* definition, int origCmdId, CommandArg* args);
CustomCommand* FindCustomCommand(int cmdId);
void FreeCustomCommands();
CommandArg* NewStringArg(const char* name, const char* val);
CommandArg* NewFloatArg(const char* name, float val);
void InsertArg(CommandArg** firstPtr, CommandArg* arg);

CustomCommand* CreateCommandFromDefinition(const char* definition);
CommandArg* GetCommandArg(CustomCommand*, const char* argName);
int GetCommandIntArg(CustomCommand* cmd, const char* name, int defValue);
bool GetCommandBoolArg(CustomCommand* cmd, const char* name, bool defValue);
const char* GetCommandStringArg(CustomCommand* cmd, const char* name, const char* defValue);
void GetCommandsWithOrigId(Vec<CustomCommand*>& commands, int origId);

constexpr const char* kCmdArgColor = "color";
constexpr const char* kCmdArgBgColor = "bgcolor";
constexpr const char* kCmdArgOpacity = "opacity";
constexpr const char* kCmdArgOpenEdit = "openedit";
constexpr const char* kCmdArgTextSize = "textsize";
constexpr const char* kCmdArgBorderWidth = "borderwidth";
constexpr const char* kCmdArgInteriorColor = "interiorcolor";

constexpr const char* kCmdArgCopyToClipboard = "copytoclipboard";
constexpr const char* kCmdArgSetContent = "setcontent";
constexpr const char* kCmdArgExe = "exe";
constexpr const char* kCmdArgURL = "url";
constexpr const char* kCmdArgLevel = "level";
constexpr const char* kCmdArgFilter = "filter";
constexpr const char* kCmdArgN = "n";
constexpr const char* kCmdArgMode = "mode";
constexpr const char* kCmdArgTheme = "theme";
constexpr const char* kCmdArgFontFamily = "fontfamily";
constexpr const char* kCmdArgCommandLine = "cmdline";
constexpr const char* kCmdArgToolbarText = "toolbartext";
constexpr const char* kCmdArgFocusEdit = "focusedit";
constexpr const char* kCmdArgFocusList = "focuslist";
