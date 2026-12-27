/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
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
#include "GlobalPrefs.h"
#include "Annotation.h"
#include "SumatraConfig.h"
#include "SumatraPDF.h"
#include "MainWindow.h"
#include "WindowTab.h"
#include "ChmModel.h"
#include "Commands.h"
#include "ExternalViewers.h"
#include "FileHistory.h"
#include "Installer.h"
#include "RegistryPreview.h"
#include "TextToSpeech.h"
#include "CommandAvailability.h"
#include "EbookFontConfig.h"
#include "EbookFontMenu.h"
#include "OcrService.h"
#include "EbookAnnotations.h"
#include "TableOfContents.h"
#include "DisplayFilter.h"

// clang-format off

static UINT_PTR gNoDocWhitelist[] = {
    CmdOpenFile,
    CmdExit,
    CmdNewWindow,
    CmdContributeTranslation,
    CmdOptions,
    CmdAdvancedOptions,
    CmdAdvancedSettings,
    CmdChangeLanguage,
    CmdAssociateCommonFileTypes,
    CmdCheckUpdate,
    CmdHelpOpenManual,
    CmdHelpOpenManualOnWebsite,
    CmdHelpOpenKeyboardShortcuts,
    CmdHelpVisitWebsite,
    CmdHelpAbout,
    CmdDebugDownloadSymbols,
    CmdDebugShowNotif,
    CmdDebugStartStressTest,
    CmdDebugTestApp,
    CmdDebugTogglePredictiveRender,
    CmdDebugToggleRtl,
    CmdChangeScrollbar,
    CmdToggleAntiAlias,
    CmdToggleSmoothScroll,
    CmdToggleScrollbarInSinglePage,
    CmdToggleLazyLoading,
    CmdToggleEscToExit,
    CmdToggleFullscreen,
    CmdToggleMenuBar,
    CmdToggleToolbar,
    CmdToggleUseTabs,
    CmdToggleTabsMru,
    CmdToggleTips,
    CmdToggleFrequentlyRead,
    CmdToggleChmUI,
    CmdToggleReuseInstance,
    CmdToggleInverseSearch,
    CmdToggleLinks,
    CmdToggleWindowsPreviewer,
    CmdToggleWindowsSearchFilter,
    CmdInvertColors,
    CmdFavoriteToggle,
    CmdShowLog,
    CmdClearHistory,
    CmdHomePageRemoveMissingFiles,
    CmdOcrFullDocumentModeFast,
    CmdOcrFullDocumentModeAccurate,
    CmdReopenLastClosedFile,
    CmdSelectNextTheme,
    CmdListPrinters,
    CmdDebugCrashMe,
    CmdDebugCorruptMemory,
    CmdScreenshot,
    CmdPasteClipboardImage,
    CmdTabGroupRestore,
    CmdSetScreenshotHotkey,
    0,
};

static UINT_PTR gDisableIfNoSelection[] = {
    CmdCopySelection,
    CmdTranslateSelection,
    CmdTranslateSelectionWithDeepL,
    CmdTranslateSelectionWithGoogle,
    CmdSearchSelectionWithWikipedia,
    CmdSearchSelectionWithGoogleScholar,
    CmdSearchSelectionWithBing,
    CmdSearchSelectionWithGoogle,
    CmdCreateAnnotHighlight,
    CmdCreateAnnotSquiggly,
    CmdCreateAnnotStrikeOut,
    CmdCreateAnnotUnderline,
    0,
};

static UINT_PTR removeIfNoInternetPerms[] = {
    CmdCheckUpdate,
    CmdTranslateSelection,
    CmdTranslateSelectionWithGoogle,
    CmdTranslateSelectionWithDeepL,
    CmdSearchSelectionWithGoogle,
    CmdSearchSelectionWithBing,
    CmdSearchSelectionWithWikipedia,
    CmdSearchSelectionWithGoogleScholar,
    CmdHelpVisitWebsite,
    CmdHelpOpenManualOnWebsite,
    CmdHelpOpenKeyboardShortcuts,
    CmdContributeTranslation,
    0,
};

static UINT_PTR removeIfNoFullscreenPerms[] = {
    CmdTogglePresentationMode,
    CmdToggleFullscreen,
    0,
};

static UINT_PTR removeIfNoPrefsPerms[] = {
    CmdOptions,
    CmdAdvancedOptions,
    CmdPinSelectedDocument,
    CmdForgetSelectedDocument,
    CmdHomePageRemoveMissingFiles,
    CmdFavoriteAdd,
    CmdFavoriteDel,
    CmdFavoriteToggle,
    0,
};

static UINT_PTR removeIfNoCopyPerms[] = {
    CmdTranslateSelection,
    CmdTranslateSelectionWithGoogle,
    CmdTranslateSelectionWithDeepL,
    CmdSearchSelectionWithGoogle,
    CmdSearchSelectionWithBing,
    CmdSearchSelectionWithWikipedia,
    CmdSearchSelectionWithGoogleScholar,
    CmdSelectAll,
    CmdCopySelection,
    CmdCopyLinkTarget,
    CmdCopyComment,
    CmdCopyImage,
    0,
};

static UINT_PTR removeIfNoDiskAccessPerm[] = {
    CmdNewWindow,
    CmdOpenFile,
    CmdOpenNextFileInFolder,
    CmdOpenPrevFileInFolder,
    CmdClose,
    CmdShowInFolder,
    CmdSaveAs,
    CmdExportPageImages,
    CmdRenameFile,
    CmdDeleteFile,
    CmdSendByEmail,
    CmdContributeTranslation,
    CmdAdvancedOptions,
    CmdAdvancedSettings,
    CmdFavoriteAdd,
    CmdFavoriteDel,
    CmdFavoriteToggle,
    CmdOpenSelectedDocument,
    CmdPinSelectedDocument,
    CmdForgetSelectedDocument,
    CmdInvokeInverseSearch,
    CmdPasteClipboardImage,
    CmdCreateShortcutToFile,
    CmdSaveEmbeddedFile,
    CmdShowLog,
    0,
};

static UINT_PTR removeIfAnnotsNotSupported[] = {
    CmdSaveAnnotations,
    CmdSaveAnnotationsNewFile,
    CmdEditAnnotations,
    CmdDeleteAnnotation,
    CmdShowAnnotations,
    CmdHideAnnotations,
    CmdToggleShowAnnotations,
    CmdAddHandwrittenSignature,
    CmdCreateAnnotSquareOutline,
    0,
};

static UINT_PTR removeIfChm[] = {
    CmdSinglePageView,
    CmdFacingView,
    CmdBookView,
    CmdToggleContinuousView,
    CmdToggleSingleFacing,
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
    0,
};

static i32 gBlacklistCommandsFromPalette[] = {
    CmdNone,
    CmdOpenWithKnownExternalViewerFirst,
    CmdOpenWithKnownExternalViewerLast,
    CmdCommandPalette,
    CmdNextTabSmart,
    CmdPrevTabSmart,
    CmdSetTheme,
    CmdOpenSelectedDocument,
    CmdPinSelectedDocument,
    CmdForgetSelectedDocument,
    CmdExpandAll,
    CmdCollapseAll,
    CmdMoveFrameFocus,
    CmdFavoriteDel,
    CmdPresentationWhiteBackground,
    CmdPresentationBlackBackground,
    CmdSaveEmbeddedFile,
    CmdOpenEmbeddedPDF,
    CmdSaveAttachment,
    CmdOpenAttachment,
    CmdCreateShortcutToFile,
    0,
};

static i32 gCommandsDebugOnly[] = {
    CmdDebugCorruptMemory,
    CmdDebugCrashMe,
    CmdDebugDownloadSymbols,
    CmdDebugTestApp,
    CmdDebugShowNotif,
    CmdDebugStartStressTest,
    0,
};

// clang-format on

static bool CmdIdInList(int cmdId, UINT_PTR* ids) {
    for (int i = 0; ids[i]; i++) {
        if ((int)ids[i] == cmdId) {
            return true;
        }
    }
    return false;
}

static bool CmdIdInI32List(int cmdId, i32* ids) {
    while (*ids) {
        if (cmdId == *ids) {
            return true;
        }
        ids++;
    }
    return false;
}

static CommandVisibility MapForSurface(CommandVisibility v, CommandSurface surface) {
    if (surface == CommandSurface::Palette && v == CommandVisibility::Disable) {
        return CommandVisibility::Hide;
    }
    return v;
}

bool CmdWorksWithoutDocument(int cmdId) {
    return CmdIdInList(cmdId, gNoDocWhitelist);
}

static void PopulateTabCloseFlags(AppCommandCtx& ctx) {
    if (!ctx.win) {
        return;
    }
    int nTabs = ctx.win->TabCount();
    ctx.nTabs = nTabs;
    WindowTab* currTab = ctx.tab;
    int tabIdx = ctx.win->GetTabIdx(currTab);
    ctx.canCloseTabsToRight = tabIdx < (nTabs - 1);
    ctx.canCloseTabsToLeft = false;
    int nFirstDocTab = 0;
    for (int i = 0; i < nTabs; i++) {
        WindowTab* t = ctx.win->GetTab(i);
        if (t->IsAboutTab()) {
            nFirstDocTab = 1;
            continue;
        }
        ctx.hasDocTabs = true;
        if (t == currTab) {
            if (i > nFirstDocTab) {
                ctx.canCloseTabsToLeft = true;
            }
            continue;
        }
        ctx.canCloseOtherTabs = true;
    }
}

AppCommandCtx NewAppCommandCtx(MainWindow* win, Point cursorPos) {
    AppCommandCtx ctx;
    ctx.win = win;
    ctx.cursorPos = cursorPos;
    if (!win) {
        return ctx;
    }

    ctx.tab = win->CurrentTab();
    // Menu/command visibility must follow the current tab's controller. Using
    // win->IsDocLoaded() (ctrl == CurrentTab()->ctrl) hides Go/Zoom/Selection
    // entirely when win->ctrl is briefly mismatched/null — hamburger then builds
    // empty flyouts (subN=0) that highlight but never show items.
    ctx.isDocLoaded = ctx.tab && ctx.tab->IsDocLoaded();
    ctx.filePath = ctx.tab ? ctx.tab->filePath : nullptr;
    ctx.allowToggleMenuBar = true;

    if (ctx.tab) {
        ctx.isChm = ctx.tab->AsChm();
        EngineBase* engine = ctx.tab->GetEngine();
        if (engine && engine->kind == kindEngineComicBooks) {
            ctx.isCbx = true;
        }
        if (engine && engine->IsImageCollection()) {
            ctx.isImageCollection = true;
        }
        ctx.isReflowableEbook = IsReflowableEbookTabForFontMenu(ctx.tab);
        ctx.engineKind = ctx.tab->GetEngineType();
        ctx.canSendEmail = CanSendAsEmailAttachment(ctx.tab);
        ctx.isPdf = CouldBePDFDoc(ctx.tab);
        if (ctx.isPdf && engine) {
            ctx.isPdfEncrypted = EngineMupdfIsEncrypted(engine);
        }
        if (engine) {
            ctx.canEditPdfToc = EngineMupdfCanEditToc(engine);
        }
        ctx.canContinueReadAloud = CanContinueReadAloud(ctx.tab);
    }

    ctx.hasSelection = ctx.isDocLoaded && ctx.tab && win->showSelection && ctx.tab->selectionOnPage;

    if (ctx.isDocLoaded && win->ctrl) {
        ctx.isSinglePage = IsSingle(win->ctrl->GetDisplayMode());
        ctx.pageCount = win->ctrl->PageCount();
        ctx.hasToc = win->ctrl->HasToc();
    }

    DisplayModel* dm = win->AsFixed();
    if (dm) {
        auto engine = dm->GetEngine();
        ctx.supportsAnnots = EngineSupportsAnnotations(engine) && !win->isFullScreen;
        ctx.hasUnsavedAnnotations = EngineHasUnsavedAnnotations(engine);
        int pageNoUnderCursor = dm->GetPageNoByPoint(cursorPos);
        if (pageNoUnderCursor > 0) {
            ctx.isCursorOnPage = true;
        }
        ctx.annotationUnderCursor = dm->GetAnnotationAtPos(cursorPos, nullptr);
        IPageElement* pageEl = dm->GetElementAtPos(cursorPos, nullptr, true);
        if (pageEl) {
            char* value = pageEl->GetValue();
            ctx.cursorOnLinkTarget = value && pageEl->Is(kindPageElementDest);
            ctx.cursorOnComment = value && pageEl->Is(kindPageElementComment);
            ctx.cursorOnImage = pageEl->Is(kindPageElementImage);
        }
    }

    if (!CanAccessDisk()) {
        ctx.supportsAnnots = false;
        ctx.hasUnsavedAnnotations = false;
    }

    ctx.isSpeaking = TtsIsSpeaking();
    PopulateTabCloseFlags(ctx);
    return ctx;
}

CommandVisibility GetCommandVisibility(int cmdId, const AppCommandCtx& ctx, CommandSurface surface) {
    if (cmdId == CmdTogglePdfSplit || cmdId == CmdToggleStackedSplit) {
        // CHM keeps the split buttons on the toolbar, but the view cannot split.
        if (!ctx.isDocLoaded || ctx.isChm) {
            return CommandVisibility::Disable;
        }
    }
    if (cmdId == CmdTocLocateCurrentChapter) {
        if (CanLocateCurrentTocItem(ctx.win)) {
            return CommandVisibility::Show;
        }
        return surface == CommandSurface::Palette ? CommandVisibility::Hide : CommandVisibility::Disable;
    }
    if (cmdId <= CmdFirst) {
        return CommandVisibility::Hide;
    }

    if (cmdId >= CmdPdfTocAddAfter && cmdId <= CmdPdfTocDemote) {
        return ctx.canEditPdfToc ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (cmdId == CmdExtractPdfToc) {
        EngineBase* engine = ctx.tab ? ctx.tab->GetEngine() : nullptr;
        return EngineMupdfCanExtractToc(engine) ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (cmdId == CmdAiRecognizePdfToc) {
        return ctx.isPdf ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (cmdId == CmdPdfTocCalibrate || cmdId == CmdPdfTocSetCurrentPage || cmdId == CmdPdfTocFindInBody ||
        cmdId == CmdPdfTocApplyOffsetBelow || cmdId == CmdPdfTocReplaceFromSelection) {
        return ctx.canEditPdfToc ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (cmdId == CmdPdfTocDeleteInvalid) {
        return ctx.canEditPdfToc ? CommandVisibility::Show : CommandVisibility::Hide;
    }

    CustomCommand* cmd = FindCustomCommand(cmdId);
    int origCmdId = cmd ? cmd->origId : cmdId;
    if (origCmdId == CmdExportPageImages) {
        return CanAccessDisk() && ctx.isPdf && ctx.isDocLoaded ? CommandVisibility::Show : CommandVisibility::Disable;
    }
    if (origCmdId == CmdCapturePageRegion) {
        return ctx.tab && ctx.tab->AsFixed() && HasPermission(Perm::CopySelection) ? CommandVisibility::Show
                                                                                   : CommandVisibility::Disable;
    }
    if (origCmdId == CmdCaptureRegionForAskAi) {
        return gGlobalPrefs->enableAskAI && ctx.tab && ctx.tab->AsFixed() && HasPermission(Perm::CopySelection) &&
                       HasPermission(Perm::InternetAccess)
                   ? CommandVisibility::Show
                   : CommandVisibility::Hide;
    }
    if (origCmdId == CmdSetTheme) {
        return CommandVisibility::Show;
    }
    if (origCmdId == CmdSetEbookLatinFont || origCmdId == CmdSetEbookCjkFont) {
        // Individual font families apply to reflowable ebooks. Keep the
        // general font commands available for configuring the defaults.
        if (surface == CommandSurface::Palette && cmd && !ctx.isReflowableEbook) {
            return CommandVisibility::Hide;
        }
        return CommandVisibility::Show;
    }
    if (origCmdId == CmdEpubParagraphLayout) {
        return SupportsEpubParagraphLayout(ctx.tab) ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (origCmdId == CmdEbookFontSizeIncrease) {
        if (!ctx.isDocLoaded || !ctx.isReflowableEbook) {
            return CommandVisibility::Hide;
        }
        if (!SupportsEbookFontSizeChange(ctx.tab)) {
            return CommandVisibility::Disable;
        }
        return CanIncreaseEbookFontSize(ctx.tab->filePath) ? CommandVisibility::Show : CommandVisibility::Disable;
    }
    if (origCmdId == CmdEbookFontSizeDecrease) {
        if (!ctx.isDocLoaded || !ctx.isReflowableEbook) {
            return CommandVisibility::Hide;
        }
        if (!SupportsEbookFontSizeChange(ctx.tab)) {
            return CommandVisibility::Disable;
        }
        return CanDecreaseEbookFontSize(ctx.tab->filePath) ? CommandVisibility::Show : CommandVisibility::Disable;
    }
    if (origCmdId == CmdEbookFontSizeReset) {
        if (!SupportsEbookFontSizeChange(ctx.tab)) {
            return CommandVisibility::Disable;
        }
        return UsesNonDefaultEbookFontSize(ctx.tab->filePath) ? CommandVisibility::Show : CommandVisibility::Disable;
    }

    if (surface == CommandSurface::Palette) {
        if (CmdIdInI32List(cmdId, gCommandsDebugOnly)) {
            if (!gIsDebugBuild) {
                return CommandVisibility::Hide;
            }
        }
        if (CmdIdInI32List(cmdId, gBlacklistCommandsFromPalette)) {
            return CommandVisibility::Hide;
        }
    }

    if (CmdCloseOtherTabs == cmdId) {
        return ctx.canCloseOtherTabs ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (CmdCloseTabsToTheRight == cmdId) {
        return ctx.canCloseTabsToRight ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (CmdCloseTabsToTheLeft == cmdId) {
        return ctx.canCloseTabsToLeft ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (CmdReopenLastClosedFile == cmdId) {
        return RecentlyCloseDocumentsCount() > 0 ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (cmdId == CmdTabGroupSave) {
        if (surface == CommandSurface::Palette) {
            return ctx.hasDocTabs ? CommandVisibility::Show : CommandVisibility::Hide;
        }
        bool enabled = ctx.tab && ctx.tab->win && HasOpenedDocuments(ctx.tab->win);
        return enabled ? CommandVisibility::Show : CommandVisibility::Disable;
    }
    if (cmdId == CmdNextTab || cmdId == CmdPrevTab || cmdId == CmdNextTabSmart || cmdId == CmdPrevTabSmart ||
        cmdId == CmdMoveTabLeft || cmdId == CmdMoveTabRight) {
        return ctx.nTabs >= 2 ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (cmdId == CmdToggleWindowsSearchFilter && !IsOurExeInstalled()) {
        return CommandVisibility::Hide;
    }
    if (cmdId == CmdToggleWindowsPreviewer && !IsOurExeInstalled() && !PreviewDllAvailableBesideExe()) {
        return CommandVisibility::Hide;
    }

    if (CmdWorksWithoutDocument(cmdId)) {
        return MapForSurface(CommandVisibility::Show, surface);
    }

    if ((cmdId == CmdToggleAutoOcr || cmdId == CmdToggleOcrAutoSave || cmdId == CmdToggleOcrDeskew) &&
        !ctx.isDocLoaded) {
        return CommandVisibility::Disable;
    }

    if (!ctx.isDocLoaded) {
        return CommandVisibility::Hide;
    }

    if (ctx.tab) {
        int idFirst = CmdOpenWithKnownExternalViewerFirst + 1;
        int idLast = CmdOpenWithKnownExternalViewerLast;
        if (cmdId >= idFirst && cmdId <= idLast) {
            bool canView = CanViewWithKnownExternalViewer(ctx.tab, cmdId);
            return canView ? CommandVisibility::Show : CommandVisibility::Hide;
        }
    }

    bool isKnownEV = (cmdId >= CmdOpenWithKnownExternalViewerFirst) && (cmdId <= CmdOpenWithKnownExternalViewerLast);
    if (origCmdId == CmdViewWithExternalViewer || isKnownEV) {
        if (isKnownEV) {
            bool canView = HasKnownExternalViewerForCmd(cmdId);
            return canView ? CommandVisibility::Show : CommandVisibility::Hide;
        }
        const char* filter = GetCommandStringArg(cmd, kCmdArgFilter, nullptr);
        bool matches = PathMatchFilter(ctx.filePath, filter);
        return matches ? CommandVisibility::Show : CommandVisibility::Hide;
    }

    if ((origCmdId == CmdSelectionHandler) || CmdIdInList(cmdId, gDisableIfNoSelection)) {
        return ctx.hasSelection ? CommandVisibility::Show : CommandVisibility::Disable;
    }

    if (surface == CommandSurface::Palette && cmdId == CmdToggleFrequentlyRead) {
        return CommandVisibility::Hide;
    }

    if (cmdId == CmdToggleMenuBar) {
        return ctx.allowToggleMenuBar ? CommandVisibility::Show : CommandVisibility::Hide;
    }

    if (cmdId == CmdSaveAnnotations) {
        bool unsaved = ctx.hasUnsavedAnnotations;
        if (CanAccessDisk()) {
            WindowTab* tab = ctx.tab;
            if (!tab && ctx.win) {
                tab = ctx.win->CurrentTab();
            }
            if (!unsaved && EbookAnnotationsHasUnsavedChanges(tab)) {
                unsaved = true;
            }
        }
        return unsaved ? CommandVisibility::Show : CommandVisibility::Disable;
    }
    if (cmdId == CmdSaveAnnotationsNewFile) {
        return ctx.hasUnsavedAnnotations ? CommandVisibility::Show : CommandVisibility::Disable;
    }

    bool ebookRectangle = (cmdId == CmdCreateAnnotSquare || cmdId == CmdCreateAnnotSquareOutline) && ctx.win &&
                          !ctx.win->isFullScreen && EbookAnnotationsSupported(ctx.win->CurrentTab());
    if (!ctx.supportsAnnots && !ebookRectangle) {
        if ((cmdId >= (int)CmdCreateAnnotFirst) && (cmdId <= (int)CmdCreateAnnotLast) &&
            !(cmdId == CmdCreateAnnotFreeText && ctx.tab && ctx.win && !ctx.win->isFullScreen &&
              EbookAnnotationsSupported(ctx.tab))) {
            return CommandVisibility::Hide;
        }
        // EPUB keeps the signature button. Stamps and ink already live in the
        // ebook sidecar, and the pad commits into that same store.
        bool ebookSignature = cmdId == CmdAddHandwrittenSignature && ctx.tab && ctx.win && !ctx.win->isFullScreen &&
                              EbookAnnotationsSupported(ctx.tab);
        if (!ebookSignature && CmdIdInList(cmdId, removeIfAnnotsNotSupported)) {
            return CommandVisibility::Hide;
        }
    }

    if (ctx.isChm && CmdIdInList(cmdId, removeIfChm)) {
        return CommandVisibility::Hide;
    }

    if (!ctx.canSendEmail && cmdId == CmdSendByEmail) {
        return CommandVisibility::Hide;
    }

    if (cmdId == CmdPdfRotatePages) {
        EngineBase* engine = ctx.tab ? ctx.tab->GetEngine() : nullptr;
        CommandVisibility v =
            EngineMupdfCanAdjustPageView(engine) ? CommandVisibility::Show : CommandVisibility::Disable;
        return MapForSurface(v, surface);
    }
    if (cmdId == CmdDeskewPage || cmdId == CmdDeskewAllScannedPages) {
        EngineBase* engine = ctx.tab ? ctx.tab->GetEngine() : nullptr;
        CommandVisibility v =
            EngineMupdfCanAdjustPageView(engine) ? CommandVisibility::Show : CommandVisibility::Disable;
        return MapForSurface(v, surface);
    }
    if (!ctx.isPdf) {
        if (cmdId == CmdPdShowInfo || cmdId == CmdPdfBake || cmdId == CmdPdfCompress || cmdId == CmdPdfDecompress ||
            cmdId == CmdPdfEncrypt || cmdId == CmdPdfDecrypt || cmdId == CmdPdfRemovePermissions ||
            cmdId == CmdPdfDeletePages || cmdId == CmdPdfExtractPages || cmdId == CmdDeleteCurrentPage) {
            return CommandVisibility::Hide;
        }
    }
    if (cmdId == CmdPdfScanEnhance) {
        EngineBase* engine = ctx.tab ? ctx.tab->GetEngine() : nullptr;
        if (!EngineMupdfIsPdf(engine)) {
            return CommandVisibility::Hide;
        }
    }
    if (ctx.pageCount < 2) {
        if (cmdId == CmdPdfDeletePages || cmdId == CmdPdfExtractPages || cmdId == CmdDeleteCurrentPage) {
            return CommandVisibility::Hide;
        }
    }
    if (cmdId == CmdDeleteCurrentPage) {
        EngineBase* engine = ctx.tab ? ctx.tab->GetEngine() : nullptr;
        if (!EngineMupdfCanEditPdfToc(engine)) {
            return CommandVisibility::Disable;
        }
    }
    if (ctx.isPdf && ctx.isPdfEncrypted && cmdId == CmdPdfEncrypt) {
        return CommandVisibility::Hide;
    }
    if (ctx.isPdf && !ctx.isPdfEncrypted && (cmdId == CmdPdfDecrypt || cmdId == CmdPdfRemovePermissions)) {
        return CommandVisibility::Hide;
    }
    if (cmdId == CmdOfficeChangePassword || cmdId == CmdOfficeRemovePassword) {
        WindowTab* tab = ctx.tab;
        if (!tab && ctx.win) {
            tab = ctx.win->CurrentTab();
        }
        EngineBase* engine = tab ? tab->GetEngine() : nullptr;
        if (!EngineMupdfIsOfficePasswordProtected(engine)) {
            return CommandVisibility::Hide;
        }
    }

    if (!ctx.hasToc && cmdId == CmdDocumentShowOutline) {
        return CommandVisibility::Hide;
    }

    if (cmdId == CmdDocumentExtractText) {
        bool canExtract = ctx.engineKind == kindEngineMupdf || ctx.engineKind == kindEngineDjVu;
        if (!canExtract || ctx.isImageCollection) {
            return CommandVisibility::Hide;
        }
    }

    if (cmdId == CmdSaveSearchablePdf) {
        if (!ctx.isPdf || ctx.engineKind != kindEngineMupdf || !CanAccessDisk() || gPluginMode) {
            return CommandVisibility::Hide;
        }
    }

    if (cmdId == CmdOcrCurrentPage || cmdId == CmdOcrDocument || cmdId == CmdOcrReRecognizeAllPages ||
        cmdId == CmdToggleAutoOcr || cmdId == CmdToggleOcrAutoSave || cmdId == CmdToggleOcrDeskew ||
        cmdId == CmdOcrRegion || cmdId == CmdOcrCancel) {
        if (ctx.engineKind != kindEngineMupdf && ctx.engineKind != kindEngineDjVu &&
            ctx.engineKind != kindEngineImage && ctx.engineKind != kindEngineImageDir &&
            ctx.engineKind != kindEngineComicBooks && ctx.engineKind != kindEnginePostScript &&
            ctx.engineKind != kindEngineMobi) {
            return CommandVisibility::Hide;
        }
        if (cmdId == CmdOcrCancel && !OcrHasQueuedJobs()) {
            return CommandVisibility::Disable;
        }
    }

    if (cmdId == CmdDisplayFilterLight || cmdId == CmdDisplayFilterStandard || cmdId == CmdDisplayFilterStrong) {
        if (!DisplayFilterSupportedForTab(ctx.tab)) {
            return CommandVisibility::Hide;
        }
    }

    if (cmdId == CmdToggleMangaMode) {
        if (surface == CommandSurface::Palette && ctx.isSinglePage) {
            return CommandVisibility::Hide;
        }
        if (!ctx.isCbx) {
            return CommandVisibility::Hide;
        }
    }

    if (!ctx.annotationUnderCursor && cmdId == CmdDeleteAnnotation) {
        return CommandVisibility::Disable;
    }

    if ((cmdId == CmdCheckUpdate) && gIsStoreBuild) {
        return CommandVisibility::Hide;
    }

    if (!HasPermission(Perm::InternetAccess) && CmdIdInList(cmdId, removeIfNoInternetPerms)) {
        return CommandVisibility::Hide;
    }
    if (!HasPermission(Perm::FullscreenAccess) && CmdIdInList(cmdId, removeIfNoFullscreenPerms)) {
        return CommandVisibility::Hide;
    }
    if (!HasPermission(Perm::SavePreferences) && CmdIdInList(cmdId, removeIfNoPrefsPerms)) {
        return CommandVisibility::Hide;
    }
    if (!HasPermission(Perm::PrinterAccess) && cmdId == CmdPrint) {
        return CommandVisibility::Hide;
    }
    if (!CanAccessDisk()) {
        if (CmdIdInList(cmdId, removeIfNoDiskAccessPerm)) {
            return CommandVisibility::Hide;
        }
        if (CmdIdInList(cmdId, removeIfAnnotsNotSupported)) {
            return CommandVisibility::Hide;
        }
        if (cmdId >= CmdOpenWithKnownExternalViewerFirst && cmdId <= CmdOpenWithKnownExternalViewerLast) {
            return CommandVisibility::Hide;
        }
    }
    if (!HasPermission(Perm::CopySelection) && CmdIdInList(cmdId, removeIfNoCopyPerms)) {
        return CommandVisibility::Hide;
    }

    if (!ctx.cursorOnLinkTarget && cmdId == CmdCopyLinkTarget) {
        return CommandVisibility::Hide;
    }
    if (!ctx.cursorOnComment && cmdId == CmdCopyComment) {
        return CommandVisibility::Hide;
    }
    if (!ctx.cursorOnImage && cmdId == CmdViewImage) {
        return CommandVisibility::Hide;
    }
    if (!ctx.cursorOnImage && ctx.engineKind != kindEngineImage) {
        if (cmdId == CmdCopyImage || cmdId == CmdSaveImage || cmdId == CmdCropImage || cmdId == CmdResizeImage ||
            cmdId == CmdConvertImageToPdf) {
            return CommandVisibility::Hide;
        }
    }
    if ((cmdId == CmdToggleBookmarks) || (cmdId == CmdToggleTableOfContents)) {
        bool chmSidebar = ctx.tab && ctx.tab->AsChm() && ctx.tab->AsChm()->HasHtmlSidebar();
        return (ctx.hasToc || chmSidebar) ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (cmdId == CmdToggleThumbnails) {
        return ctx.pageCount > 0 ? CommandVisibility::Show : CommandVisibility::Hide;
    }

    if (cmdId == CmdPauseReadAloud) {
        return ctx.isSpeaking ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (cmdId == CmdContinueReadAloud) {
        return (ctx.canContinueReadAloud && !ctx.isSpeaking) ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (cmdId == CmdStopReadAloud) {
        return (ctx.isSpeaking || ctx.canContinueReadAloud) ? CommandVisibility::Show : CommandVisibility::Hide;
    }
    if (cmdId == CmdReadAloudSelection) {
        return ctx.hasSelection ? CommandVisibility::Show : CommandVisibility::Hide;
    }

    return MapForSurface(CommandVisibility::Show, surface);
}
