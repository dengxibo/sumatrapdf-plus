/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/StrFormat.h"
#include <shlobj.h>
#include "utils/ScopedWin.h"
#include "utils/WinDynCalls.h"
#include "utils/CryptoUtil.h"
#include "utils/DirIter.h"
#include "utils/Dpi.h"
#include "utils/FileUtil.h"
#include "utils/FileWatcher.h"
#include "utils/GuessFileType.h"
#include "utils/HtmlParserLookup.h"
#include <stdio.h>
#include "utils/HttpUtil.h"
#include "utils/SquareTreeParser.h"
#include "utils/ThreadUtil.h"
#include "utils/UITask.h"
#include "utils/WinUtil.h"
#include "utils/GdiPlusUtil.h"
#include "utils/Archive.h"
#include "utils/Timer.h"
#include "utils/LzmaSimpleArchive.h"

#include "wingui/UIModels.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"
#include "wingui/WebView.h"

#include "wingui/LabelWithCloseWnd.h"
#include "wingui/FrameRateWnd.h"

#include "SimpleBrowserWindow.h"

#include "Settings.h"
#include "DisplayMode.h"
#include "DocProperties.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "Annotation.h"
#include "PdfCreator.h"
#include "PdfTools.h"
#include "OfficePasswordDlg.h"
#include "GlobalPrefs.h"
#include "ChmModel.h"
#include "PalmDbReader.h"
#include "EbookBase.h"
#include "EbookDoc.h"
#include "MobiDoc.h"
#include "DisplayModel.h"
#include "FileHistory.h"
#include "PdfSync.h"
#include "RenderCache.h"
#include "ProgressUpdateUI.h"
#include "TextSelection.h"
#include "TextSearch.h"
#include "SumatraPDF.h"
#include "Notifications.h"
#include "MainWindow.h"
#include "WindowTab.h"
#include "UpdateCheck.h"
#include "resource.h"
#include "Commands.h"
#include "Flags.h"
#include "AppSettings.h"
#include "AppTools.h"
#include "Canvas.h"
#include "CrashHandler.h"
#include "ExternalViewers.h"
#include "Favorites.h"
#include "FileThumbnails.h"
#include "Menu.h"
#include "Print.h"
#include "SearchAndDDE.h"
#include "Selection.h"
#include "SelectionToolbar.h"
#include "DisplayFilter.h"
#include "Screenshot.h"
#include "ImageSaveCropResize.h"
#include "StressTesting.h"
#include "EpubPerfLog.h"
#include "EpubMediaOverlay.h"
#include "FzImgReader.h"
#include "HomePage.h"
#include "OverlayScrollbar.h"
#include "SumatraDialogs.h"
#include "SumatraProperties.h"
#include "TabGroupsManage.h"
#include "TableOfContents.h"
#include "SidebarThumbs.h"
#include "Tabs.h"
#include "WindowCompare.h"
#include "Toolbar.h"
#include "FindBar.h"
#include "FindWindow.h"
#include "WordLookup.h"
#include "AiTocApi.h"
#include "InlineTranslate.h"
#include "HandwrittenSignature.h"
#include "OcrService.h"
#include "AiToc.h"
#include "AppDialogTheme.h"
#include "PrintedTocModel.h"
#include "ExtractPdfToc.h"
#include "TocCalib.h"
#include "TocExtraction.h"
#include "LookupAudio.h"
#include "Translations.h"
#include "uia/Provider.h"
#include "Version.h"
#include "SumatraConfig.h"
#include "EditAnnotations.h"
#include "EbookAnnotations.h"
#include "EbookFontConfig.h"
#include "EbookFontMenu.h"
#include "EditEbookAnnotations.h"
#include "CommandPalette.h"
#include "Installer.h"
#include "RegistryPreview.h"
#include "RegistrySearchFilter.h"
#include "Theme.h"
#include "CaptionGlyphs.h"
#include "PdfDarkMode.h"
#include "DarkModeSubclass.h"
#include "TextToSpeech.h"
#include "EdgeSpeechTransport.h"
#include "OfflineSpeech.h"
#include "OfflineSpeechInstall.h"
#include "ReadAloudHighlight.h"
#include "ReadAloudFollow.h"
#include "ReadAloudBar.h"
#include "MediaOverlayPlayer.h"
#include "PdfPageAudio.h"

#include "utils/Log.h"

using Gdiplus::Color;
using Gdiplus::Graphics;
using Gdiplus::Pen;
using Gdiplus::SolidBrush;

constexpr const char* kRestrictionsFileName = "sumatrapdfrestrict.ini";

#define kSumatraWindowTitle kAppName

// used to show it in debug, but is not very useful,
// so always disable
bool gShowFrameRate = false;

// in plugin mode, the window's frame isn't drawn and closing and
// fullscreen are disabled, so that SumatraPDF can be displayed
// embedded (e.g. in a web browser)
const char* gPluginURL = nullptr; // owned by Flags in WinMain
bool gMyWindowWasEmbedded = false;

bool NeedsWindowEmbeddingHacks() {
    return gMyWindowWasEmbedded || gPluginMode;
}

bool SettingsUseTabs() {
    return gGlobalPrefs->useTabs && !NeedsWindowEmbeddingHacks();
}

bool SettingsRestoreSession() {
    return gGlobalPrefs->restoreSession && !NeedsWindowEmbeddingHacks();
}

bool SettingsRememberOpenedFiles() {
    return gGlobalPrefs->rememberOpenedFiles && !NeedsWindowEmbeddingHacks();
}

static Kind kNotifPersistentWarning = "persistentWarning";
static Kind kNotifZoom = "zoom";

RenderCache* gRenderCache;
HCURSOR gCursorDrag;

// set after mouse shortcuts involving the Alt key (so that the menu bar isn't activated)
bool gSupressNextAltMenuTrigger = false;

bool gCrashOnOpen = false;
bool gEngineMupdfFastShutdown = false;
bool gRedrawLog = false;
// SUMATRA_OCR_AUTO_BENCH=1: automation hook for OCR alignment testing. Auto-
// confirms the searchable-PDF save prompts and triggers "recognize all scanned
// pages" (with auto-save) right after a document loads.
bool gOcrAutoBench = false;
// SUMATRA_COPY_BENCH=<file>: automation hook. After a document loads, run
// select-all and the copy path (with paragraph merging per settings) and write
// the UTF-8 result to the file, then quit.
char* gCopyBenchOutPath = nullptr;

static void RelayoutFrame(MainWindow* win, bool updateToolbars = true, int sidebarDx = -1);
static void ClosePdfSplit(MainWindow* win, bool keepActivePosition);
static void SuspendPdfSplit(MainWindow* win);
static void RestorePdfSplit(MainWindow* win, WindowTab* tab);
static void RefreshPdfSplit(MainWindow* win);
static void UpdatePdfSplitScrollbars(MainWindow* win);
static void RefreshChmSplitTheme(MainWindow* win);
static void PaintToolbarContentHairline(MainWindow* win, HDC hdc);
static Rect GetToolbarContentHairlineRect(MainWindow* win);
static void SyncSidebarColumnWidth(MainWindow* win);
static bool gSidebarSplitterWrapSuspended = false;
static bool gSidebarWidthDragScrollbarsHidden = false;
static constexpr UINT WM_SIDEBAR_RELAYOUT = WM_APP + 0x423;
static constexpr UINT WM_COPY_BENCH_RUN = WM_APP + 0x424;
static void UpdateOverlayScrollbarPositions(MainWindow* win);
static void SyncCanvasScrollBarTheme(MainWindow* win);
static void BeginFrameRedrawSuppression(MainWindow* win);
static void EndFrameRedrawSuppression(MainWindow* win);
static void ResyncReadAloudAfterLayoutChange(WindowTab* tab, MainWindow* win);
static void ScheduleReadAloudResyncAfterLayoutChange(MainWindow* win, WindowTab* tab);
static void ReadAloudFinishSession(WindowTab* tab, MainWindow* win);
static void RefreshReadAloudAfterLayout(WindowTab* tab, MainWindow* win);
static void ReadAloudStartFromViewportTop(WindowTab* tab, const char* errMsg);
static void ReadAloudStartFromPageGlyph(WindowTab* tab, int startPage, int startGlyph, const char* errMsg);

static const char* HwndName(HWND hwnd) {
    WCHAR cls[64]{};
    GetClassNameW(hwnd, cls, dimof(cls));
    if (str::Eq(cls, FRAME_CLASS_NAME)) {
        return "frame";
    }
    if (str::Eq(cls, CANVAS_CLASS_NAME)) {
        return "canvas";
    }
    // TODO: could identify more windows (rebar, toc, etc.)
    return "other";
}

static void LogRedraw(const char* what, HWND hwnd, const RECT* rc = nullptr) {
    if (!gRedrawLog) {
        return;
    }
    if (rc) {
        logf("redraw: %s hwnd=0x%p (%s) rc=(%d,%d,%d,%d)\n", what, hwnd, HwndName(hwnd), rc->left, rc->top, rc->right,
             rc->bottom);
    } else {
        logf("redraw: %s hwnd=0x%p (%s)\n", what, hwnd, HwndName(hwnd));
    }
}

// in restricted mode, some features can be disabled (such as
// opening files, printing, following URLs), so that SumatraPDF
// can be used as a PDF reader on locked down systems
static Perm gPolicyRestrictions = Perm::All;
// only the listed protocols will be passed to the OS for
// opening in e.g. a browser or an email client (ignored,
// if gPolicyRestrictions doesn't contain Perm::DiskAccess)
static StrVec gAllowedLinkProtocols;
// only files of the listed perceived types will be opened
// externally by LinkHandler::LaunchFile (i.e. when clicking
// on an in-document link); examples: "audio", "video", ...
static StrVec gAllowedFileTypes;

static const char* gNextPrevDir = nullptr;
static StrVec gNextPrevDirCache; // cached files in gNextPrevDir

static void CloseDocumentInCurrentTab(MainWindow*, bool keepUIEnabled, bool deleteModel);
static void ReadAloudClearSourceTab();
static void ReadAloudFromViewportTopInTab(WindowTab* tab);
static void ReadAloudFromCursorInTab(WindowTab* tab, Point screenPt);
static void ReadAloudInTab(WindowTab* tab);
static void ReadAloudSelectionInTab(WindowTab* tab);
static bool ReadAloudResolveReadFromCursorPoint(MainWindow* win, Point* ptOut);
static void ReadAloudStopRememberPos();
static void ReadAloudPlaybackStop();
static void ReadAloudPrepareRestart(WindowTab* tab, MainWindow* win);
static void ReadAloudStartFromTop(MainWindow* win, WindowTab* tab);
static void ReadAloudStartFromCursor(MainWindow* win, WindowTab* tab);
static void ReadAloudStartSelection(MainWindow* win, WindowTab* tab);
static void ResetReadAloudStateForTab(WindowTab* tab);
static void StopReadAloudIfSourceTab(WindowTab* tab);
static void StopReadAloudIfSourceWindow(MainWindow* win);
static void SyncNativeMenuBar(MainWindow* win);
static void UpdateMainWindowNativeChrome(MainWindow* win);
void DeleteManualBrowserWindow();
static void OnSidebarSplitterMove(Splitter::MoveEvent*);
static void OnFavSplitterMove(Splitter::MoveEvent*);
static void CloseAuxiliaryTopLevelWindows();
static void AbortDocumentBackgroundLoads(MainWindow* winOnly);
static void ExitProcessAfterShutdown();
static void DetachTabDocControllerForAsyncDelete(WindowTab* tab, DocController** ctrlOut);
static void FastDeleteDocController(DocController* ctrl);

static void TerminateApplication();
static void RestartApplication();

EBookUI* GetEBookUI() {
    if (!gGlobalPrefs) return nullptr;
    return &gGlobalPrefs->eBookUI;
}

LoadArgs::LoadArgs(const char* origPath, MainWindow* win) {
    this->fileArgs = ParseFileArgs(origPath);
    const char* cleanPath = origPath;
    if (fileArgs) {
        cleanPath = fileArgs->cleanPath;
        logf("LoadArgs: origPath='%s', cleanPath='%s'\n", origPath, cleanPath);
    }
    char* path = path::NormalizeTemp(cleanPath);
    if (!str::EqI(path, cleanPath)) {
        logf("LoadArgs: cleanPath='%s', path='%s'\n", cleanPath, path);
    }
    this->fileName.SetCopy(path);
    this->win = win;
}

LoadArgs::~LoadArgs() {
    delete fileArgs;
    if (tabState) {
        FreeTabState(tabState);
        tabState = nullptr;
    }
}

const char* LoadArgs::FilePath() const {
    return fileName.Get();
}

void LoadArgs::SetFilePath(const char* path) {
    fileName.SetCopy(path);
}

LoadArgs* LoadArgs::Clone() {
    LoadArgs* res = new LoadArgs(fileName, win);
    res->engine = engine;
    res->showWin = showWin;
    res->forceReuse = forceReuse;
    res->noPlaceWindow = noPlaceWindow;
    res->isNewWindow = isNewWindow;
    res->placeWindow = placeWindow;
    res->noSavePrefs = noSavePrefs;
    res->lazyLoad = lazyLoad;
    res->async = async;
    res->syncLoad = syncLoad;
    res->showLoadingProgress = showLoadingProgress;
    res->activateExisting = activateExisting;
    res->enforceOpenLimit = enforceOpenLimit;
    res->sessionRestore = sessionRestore;
    // Deep copy. The source LoadArgs still owns its TabState; sharing the
    // pointer let one finish free it while another load still applied it.
    res->tabState = CloneTabState(tabState);
    return res;
}

void SetCurrentLang(const char* langCode) {
    if (!langCode) {
        return;
    }
    const char* canonical = trans::ValidateLangCode(langCode);
    if (!canonical) {
        logf("SetCurrentLang: unknown lang code: '%s'\n", langCode);
        return;
    }
    str::ReplaceWithCopy(&gGlobalPrefs->uiLanguage, canonical);
    trans::SetCurrentLangByCode(canonical);
}

#define DEFAULT_FILE_PERCEIVED_TYPES "audio,video,webpage"
#define DEFAULT_LINK_PROTOCOLS "http,https,mailto,file"

void InitializePolicies(bool restrict) {
    // default configuration should be to restrict everything
    ReportIf(gPolicyRestrictions != Perm::All);
    ReportIf(gAllowedLinkProtocols.Size() != 0 || gAllowedFileTypes.Size() != 0);

    // the -restrict command line flag overrides any sumatrapdfrestrict.ini configuration
    if (restrict) {
        gPolicyRestrictions = Perm::RestrictedUse;
        return;
    }

    // allow to restrict SumatraPDF's functionality from an INI file in the
    // same directory as SumatraPDF.exe (see ../docs/sumatrapdfrestrict.ini)
    // (if the file isn't there, everything is allowed)
    TempStr restrictPath = GetPathInExeDirTemp(kRestrictionsFileName);
    if (!file::Exists(restrictPath)) {
        Split(&gAllowedLinkProtocols, DEFAULT_LINK_PROTOCOLS, ",");
        Split(&gAllowedFileTypes, DEFAULT_FILE_PERCEIVED_TYPES, ",");
        return;
    }

    ByteSlice restrictData = file::ReadFile(restrictPath);
    SquareTreeNode* root = ParseSquareTree(restrictData);
    AutoDelete delRoot(root);
    SquareTreeNode* polsec = root ? root->GetChild("Policies") : nullptr;
    // if the restriction file is broken, err on the side of full restriction
    if (!polsec) {
        return;
    }

    static Perm perms[] = {Perm::InternetAccess, Perm::DiskAccess,    Perm::SavePreferences, Perm::RegistryAccess,
                           Perm::PrinterAccess,  Perm::CopySelection, Perm::FullscreenAccess};
    static SeqStrings permNames =
        "InternetAccess\0DiskAccess\0SavePreferences\0RegistryAccess\0PrinterAccess\0CopySelection\0FullscreenAccess\0";

    // enable policies as indicated in sumatrapdfrestrict.ini
    for (int i = 0; i < dimofi(perms); i++) {
        const char* name = seqstrings::IdxToStr(permNames, i);
        const char* val = polsec->GetValue(name);
        if (val && atoi(val) != 0) {
            gPolicyRestrictions = gPolicyRestrictions | perms[i];
        }
    }

    // determine the list of allowed link protocols and perceived file types
    if ((gPolicyRestrictions & Perm::DiskAccess) != (Perm)0) {
        const char* value = polsec->GetValue("LinkProtocols");
        if (value != nullptr) {
            char* protocols = str::DupTemp(value);
            str::ToLowerInPlace(protocols);
            str::TransCharsInPlace(protocols, " :;", ",,,");
            Split(&gAllowedLinkProtocols, protocols, ",", true);
        }
        value = polsec->GetValue("SafeFileTypes");
        if (value != nullptr) {
            char* protocols = str::DupTemp(value);
            str::ToLowerInPlace(protocols);
            str::TransCharsInPlace(protocols, " :;", ",,,");
            Split(&gAllowedFileTypes, protocols, ",", true);
        }
    }
}

void RestrictPolicies(Perm revokePermission) {
    gPolicyRestrictions = (gPolicyRestrictions | Perm::RestrictedUse) & ~revokePermission;
}

bool HasPermission(Perm permission) {
    return (permission & gPolicyRestrictions) == permission;
}

bool CanAccessDisk() {
    return HasPermission(Perm::DiskAccess);
}

// TODO: could add a setting
bool AnnotationsAreDisabled() {
    if (!CanAccessDisk()) {
        // annotations must be saved back to a file so lack of disk access
        // implies no ability to edit annotations
        return true;
    }
    return false;
}

static TempStr PlusUrlForBrowserTemp(const char* url);

// lets the shell open a URI for any supported scheme in
// the appropriate application (web browser, mail client, etc.)
bool SumatraLaunchBrowser(const char* url) {
    TempStr openUrl = PlusUrlForBrowserTemp(url);
    if (gPluginMode) {
        // pass the URI back to the browser
        ReportIf(gWindows.empty());
        if (gWindows.empty()) {
            return false;
        }
        HWND plugin = gWindows.at(0)->hwndFrame;
        HWND parent = GetAncestor(plugin, GA_PARENT);
        int urlLen = str::Leni(openUrl);
        if (!parent || !openUrl || (urlLen > 4096)) {
            return false;
        }
        COPYDATASTRUCT cds = {0x4C5255 /* URL */, (DWORD)urlLen + 1, (char*)openUrl};
        return SendMessageW(parent, WM_COPYDATA, (WPARAM)plugin, (LPARAM)&cds);
    }

    if (!CanAccessDisk()) {
        return false;
    }

    // check if this URL's protocol is allowed
    AutoFreeStr protocol;
    if (!str::Parse(url, "%S:", &protocol)) {
        return false;
    }
    str::ToLowerInPlace(protocol);
    if (!gAllowedLinkProtocols.Contains(protocol)) {
        return false;
    }

    return LaunchFileShell(openUrl, nullptr, "open");
}

static bool UrlHostResponds(const char* urlA) {
    DWORD timeoutMs = 3000;
    HINTERNET hInet = InternetOpenW(L"SumatraPdfHTTP", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!hInet) {
        return false;
    }
    InternetSetOptionW(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
    InternetSetOptionW(hInet, INTERNET_OPTION_SEND_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
    InternetSetOptionW(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeoutMs, sizeof(timeoutMs));

    DWORD flags = INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_RELOAD | INTERNET_FLAG_SECURE;
    WCHAR* url = ToWStrTemp(urlA);
    HINTERNET hReq = InternetOpenUrlW(hInet, url, nullptr, 0, flags, 0);
    bool ok = false;
    if (hReq) {
        DWORD status = 0;
        DWORD size = sizeof(status);
        if (HttpQueryInfoW(hReq, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, nullptr)) {
            ok = status > 0 && status < 500;
        }
        InternetCloseHandle(hReq);
    }
    InternetCloseHandle(hInet);
    return ok;
}

static bool GitHubPlusReachable() {
    static int cached = -1;
    static DWORD cachedAt = 0;
    DWORD now = GetTickCount();
    if (cached >= 0 && now - cachedAt < 60 * 1000) {
        return cached == 1;
    }
    bool ok = UrlHostResponds(kPlusRepoURL);
    cached = ok ? 1 : 0;
    cachedAt = now;
    logf("GitHubPlusReachable: %d\n", cached);
    return ok;
}

static TempStr PlusUrlForBrowserTemp(const char* url) {
    constexpr const char* kGitHubPrefix = "https://github.com/dengxibo/sumatrapdf-plus";
    if (!url || !str::StartsWith(url, kGitHubPrefix) || GitHubPlusReachable()) {
        return str::DupTemp(url);
    }

    const char* rest = url + str::Len(kGitHubPrefix);
    if (str::StartsWith(rest, "/discussions")) {
        return str::DupTemp("https://gitee.com/dengxibo/sumatrapdf-plus/issues");
    }
    if (str::Eq(rest, "/releases/latest")) {
        return str::DupTemp("https://gitee.com/dengxibo/sumatrapdf-plus/releases");
    }
    return str::FormatTemp("https://gitee.com/dengxibo/sumatrapdf-plus%s", rest);
}

void OpenPlusManual() {
    SumatraLaunchBrowser(kPlusManualURL);
}

void OpenPlusShortcuts() {
    SumatraLaunchBrowser(kPlusShortcutsURL);
}

bool DocIsSupportedFileType(Kind kind) {
    if (EpubDoc::IsSupportedFileType(kind)) {
        return true;
    }
    if (Fb2Doc::IsSupportedFileType(kind)) {
        return true;
    }
    if (MobiDoc::IsSupportedFileType(kind)) {
        return true;
    }
    if (PalmDoc::IsSupportedFileType(kind)) {
        return true;
    }
    return false;
}

// lets the shell open a file of any supported perceived type
// in the default application for opening such files
bool OpenFileExternally(const char* path) {
    if (!CanAccessDisk() || gPluginMode) {
        return false;
    }

    // check if this file's perceived type is allowed
    char* ext = path::GetExtTemp(path);
    char* perceivedType = ReadRegStrTemp(HKEY_CLASSES_ROOT, ext, "PerceivedType");
    // since we allow following hyperlinks, also allow opening local webpages
    if (str::EndsWithI(path, ".htm") || str::EndsWithI(path, ".html") || str::EndsWithI(path, ".xhtml")) {
        perceivedType = str::DupTemp("webpage");
    }
    str::ToLowerInPlace(perceivedType);
    if (gAllowedFileTypes.Contains("*")) {
        /* allow all file types (not recommended) */;
    } else if (!perceivedType || !gAllowedFileTypes.Contains(perceivedType)) {
        return false;
    }

    // TODO: only do this for trusted files (cf. IsUntrustedFile)?
    return LaunchFileShell(path);
}

static bool SwitchEbookDisplayMode(MainWindow* win, DisplayMode displayMode, bool keepContinuous);
static bool gApplyingReadestPage = false;

static bool EngineUsesReadestWindowPage(EngineBase* engine) {
    if (!engine) {
        return false;
    }
    if (engine->kind == kindEngineMobi) {
        return true;
    }
    if (engine->kind != kindEngineMupdf || str::EqI(engine->defaultExt, ".pdf")) {
        return false;
    }
    if (str::EqI(engine->defaultExt, ".epub")) {
        return true;
    }
    const char* path = engine->FilePath();
    return path && (str::EndsWithI(path, ".epub") || str::EndsWithI(path, ".mobi") || str::EndsWithI(path, ".prc") ||
                    str::EndsWithI(path, ".azw") || str::EndsWithI(path, ".azw1") || str::EndsWithI(path, ".azw3"));
}

static void CaptureFontReloadAnchor(WindowTab* tab);

void SwitchToDisplayMode(MainWindow* win, DisplayMode displayMode, bool keepContinuous) {
    if (!win->IsDocLoaded()) {
        return;
    }

    WindowTab* tab = win->CurrentTab();
    auto previousMode = win->ctrl->GetDisplayMode();
    // SetDisplayMode scrolls to the start of the row. Save the line first.
    bool captured = tab && !tab->fontReloadAnchor && !tab->holdPaintForFontReload && !win->changingEbookFitPreset &&
                    EngineUsesReadestWindowPage(tab->GetEngine()) && !EbookLayoutSizeIsUserOverride();
    if (captured) CaptureFontReloadAnchor(tab);
    bool follow = tab && tab == GetReadAloudSourceTab() && tab->readAloudAutoScroll && ReadAloudFollowEnabled() &&
                  TtsIsSpeaking();
    if (!SwitchEbookDisplayMode(win, displayMode, keepContinuous)) {
        win->ctrl->SetDisplayMode(displayMode, keepContinuous);
    }
    if (!gApplyingReadestPage) {
        EngineBase* engine = tab ? tab->GetEngine() : nullptr;
        if (EngineUsesReadestWindowPage(engine) && !EbookLayoutSizeIsUserOverride()) {
            tab->readestColumnsUserLocked = true;
            ApplyReadestEbookPage(win);
        }
    }
    if (!IsMainWindowValid(win)) {
        return;
    }
    if (captured && win->CurrentTab() == tab && !tab->holdPaintForFontReload) {
        str::FreePtr(&tab->fontReloadAnchor);
        tab->fontReloadChapter = -1;
    }
    if (follow && win->CurrentTab() == tab && !tab->readAloudLayoutStale && GetReadAloudSourceTab() == tab &&
        win->ctrl && previousMode != win->ctrl->GetDisplayMode()) {
        if (DisplayModel* dm = win->AsFixed()) {
            // The old scroll target belongs to the previous layout.
            win->scrollTargetY = dm->yOffset();
            win->readAloudScrollFromCode = false;
            ReadAloudFollowNow(win);
        }
    }
    UpdateToolbarState(win);
}

static WindowTab* FindTabByController(DocController* ctrl) {
    for (MainWindow* win : gWindows) {
        for (WindowTab* tab : win->Tabs()) {
            if (tab->ctrl == ctrl) {
                return tab;
            }
        }
    }
    return nullptr;
}

WindowTab* FindTabByFile(const char* file) {
    char* normFile = path::NormalizeTemp(file);

    for (MainWindow* win : gWindows) {
        for (WindowTab* tab : win->Tabs()) {
            const char* fp = tab->filePath;
            if (!fp || !path::IsSame(fp, normFile)) {
                continue;
            }
            return tab;
        }
    }
    return nullptr;
}

static void DeferredLoadTocTree(MainWindow* win);
static void DeferredReloadTocTree(MainWindow* win);
static bool RefreshSidebarDpiFonts(MainWindow* win);
static bool DefaultShowTocForPath(const char* path);

struct EbookPagesProgressTask {
    char* path = nullptr;
    bool reloadToc = false;
};

struct PdfThemeProbeCompleteTask {
    char* path = nullptr;
};

// True only when tab is the selected tab and win->ctrl matches (same as CtrlMatchesCurrentTab).
static bool TabIsForegroundForUi(WindowTab* tab) {
    if (!tab || !tab->win || !tab->ctrl) {
        return false;
    }
    MainWindow* win = tab->win;
    WindowTab* curr = win->CurrentTab();
    return curr == tab && win->ctrl == tab->ctrl;
}

static void PdfThemeProbeCompleteUI(PdfThemeProbeCompleteTask* task) {
    AutoFreeStr path(task->path);
    task->path = nullptr;
    delete task;
    if (!path) {
        return;
    }
    WindowTab* tab = FindTabByFile(path);
    if (!tab || !IsWindowTabValid(tab) || !tab->ctrl || !tab->win || !IsMainWindowValid(tab->win) ||
        tab->win->isBeingClosed) {
        return;
    }
    DisplayModel* dm = tab->ctrl->AsFixed();
    if (!dm) {
        return;
    }
    EngineMupdfInvalidateDarkMode(dm->GetEngine());
    gRenderCache->CancelRendering(dm);
    gRenderCache->FreeForDisplayModel(dm);
    gRenderCache->darkModeEpoch++;
    if (TabIsForegroundForUi(tab)) {
        dm->RenderVisibleParts();
        ScheduleRepaint(tab->win, 0);
    }
}

static DWORD gLastEbookProgressRepaintMs = 0;
static DWORD gLastEbookProgressTocInvalidateMs = 0;
static const DWORD kEbookProgressRepaintIntervalMs = 200;
static const DWORD kEbookProgressTocInvalidateIntervalMs = 2000;
static const DWORD kEbookProgressToolbarIntervalMs = 800;

static EbookPagesProgressTask* gPendingEbookProgress = nullptr;
static bool gEbookProgressScheduled = false;

static void EbookPagesProgressUI(EbookPagesProgressTask* task);
static void FinishFontReloadPlacement(MainWindow* win, WindowTab* tab, DisplayModel* dm);
static void UpdateEbookFontReloadProgress(WindowTab* tab, int percent);
static void PresentFinishedEbookFontReload(MainWindow* win, WindowTab* tab, DisplayModel* dm);

static void PostPendingEbookProgress() {
    if (!gPendingEbookProgress) {
        return;
    }
    EbookPagesProgressTask* next = gPendingEbookProgress;
    gPendingEbookProgress = nullptr;
    gEbookProgressScheduled = true;
    uitask::Post(MkFunc0<EbookPagesProgressTask>(EbookPagesProgressUI, next), "EbookPagesProgress");
}

static void EbookPagesProgressUI(EbookPagesProgressTask* task) {
    gEbookProgressScheduled = false;
    defer {
        PostPendingEbookProgress();
    };
    if (!task || !task->path) {
        delete task;
        return;
    }
    bool reloadToc = task->reloadToc;
    AutoFreeStr path(task->path);
    task->path = nullptr;
    delete task;
    WindowTab* tab = FindTabByFile(path);
    if (!tab || !IsWindowTabValid(tab) || !tab->win || !tab->ctrl || !IsMainWindowValid(tab->win) ||
        tab->win->isBeingClosed) {
        return;
    }
    if (tab->win->GetTabIdx(tab) < 0) {
        return;
    }
    DisplayModel* dm = tab->ctrl->AsFixed();
    if (!dm || !dm->pagesInfo) {
        return;
    }
    bool isForeground = TabIsForegroundForUi(tab);
    if (dm->hasPendingRestoreScroll) {
        dm->OnMorePagesAvailable(isForeground);
    } else {
        dm->OnMorePagesAvailablePreservingScroll(isForeground);
    }
    if (!isForeground) {
        return;
    }
    dm->TryApplyPendingRestoreScroll();
    // Restore skips TOC sync while the saved page is still pending. Once that
    // page is showing, select it; the tree may already have loaded at page 1.
    if (!dm->hasPendingRestoreScroll && tab->win && tab->win->CurrentTab() == tab && tab->win->tocVisible &&
        tab->win->tocLoaded && tab->win->ctrl) {
        UpdateTocSelection(tab->win, tab->win->ctrl->CurrentPageNo());
    }
    if (tab->fontReloadProgressPending && tab->holdPaintForFontReload && tab->fontReloadChapter >= 0) {
        int counted = EngineMupdfGetReflowChaptersCounted(dm->engine);
        int percent =
            15 + 70 * CalcPerc(std::min(counted, tab->fontReloadChapter + 1), tab->fontReloadChapter + 1) / 100;
        UpdateEbookFontReloadProgress(tab, percent);
    }
    // The previous controller can still publish pages while its replacement is loading.
    bool remappedReadAloud = false;
    if (!tab->asyncLoadPending && (tab->fontReloadAnchor || tab->holdPaintForFontReload)) {
        bool wasWaitingForFontPlacement = tab->holdPaintForFontReload;
        FinishFontReloadPlacement(tab->win, tab, dm);
        if (wasWaitingForFontPlacement && tab->holdPaintForFontReload &&
            !EngineIsProgressiveEbookLoading(dm->GetEngine())) {
            PresentFinishedEbookFontReload(tab->win, tab, dm);
        }
        if (wasWaitingForFontPlacement && !tab->holdPaintForFontReload) {
            RemapAnchorsAfterReflow(tab, tab->win);
            remappedReadAloud = true;
        }
    }
    // Placement can finish before the spoken chapter is counted. Keep trying
    // until the highlight uses the new pagination; do not follow the old boxes.
    // A remap that ran before the chapter existed has to run again. While pages
    // are still being counted, the next progress tick is the retry.
    bool ebookReady = dm->GetEngine() && !EngineIsProgressiveEbookLoading(dm->GetEngine());
    if (tab->readAloudLayoutStale && !tab->holdPaintForFontReload && !tab->asyncLoadPending &&
        (!remappedReadAloud || ebookReady)) {
        RefreshReadAloudAfterLayout(tab, tab->win);
    }
    MainWindow* win = tab->win;
    EngineBase* engine = dm->GetEngine();
    if (engine && win->linkHandler) {
        EngineMupdfTryCompletePendingReflowNav(engine, win->linkHandler);
    }
    bool progressiveLoad = EngineIsProgressiveEbookLoading(engine);
    RefreshEbookAnnotationExcerpts(tab, progressiveLoad);
    static DWORD gLastEbookProgressToolbarMs = 0;
    DWORD now = GetTickCount();
    if (!progressiveLoad || gLastEbookProgressToolbarMs == 0 ||
        now - gLastEbookProgressToolbarMs >= kEbookProgressToolbarIntervalMs) {
        gLastEbookProgressToolbarMs = now;
        int pageCount = engine ? engine->PageCount() : dm->PageCount();
        UpdateToolbarPageText(win, pageCount);
        if (!progressiveLoad) {
            ToolbarUpdateStateForWindow(win, false);
            FlushTocTreeWrapHeights(win);
        }
    }
    // reloadToc fires when background chapter counting finishes (InvalidateTocTree);
    // it must not wait for layout batches, otherwise TOC never loads because
    // reloadToc is only true on the first notify while layout is still batched.
    if (reloadToc && !EngineIsProgressiveEbookLoading(engine) && isForeground) {
        int pageCount = engine ? engine->PageCount() : dm->PageCount();
        UpdateToolbarPageText(win, pageCount);
        // Opening defaults were applied at load. A recount after closing the
        // sidebar must only refresh the tree, never change visibility.
        if (win->tocVisible && win->ctrl && win->ctrl->HasToc()) {
            if (win->tocLoaded) {
                ClearTocBox(win, true);
            }
            auto fn = MkFunc0<MainWindow>(DeferredReloadTocTree, win);
            uitask::Post(fn, "DeferredLoadToc");
        } else if (win->tocVisible) {
            InvalidateTocTree(win);
        }
    }
    if (isForeground && EngineIsProgressiveEbookLoading(engine)) {
        if (gLastEbookProgressRepaintMs == 0 || now - gLastEbookProgressRepaintMs >= kEbookProgressRepaintIntervalMs) {
            gLastEbookProgressRepaintMs = now;
            ScheduleRepaint(win, 0);
            // TOC gray/reachable state updates are expensive with TreeWrapLabels custom
            // draw; throttle invalidation during background chapter counting.
            if (win->tocVisible && win->tocLoaded &&
                (gLastEbookProgressTocInvalidateMs == 0 ||
                 now - gLastEbookProgressTocInvalidateMs >= kEbookProgressTocInvalidateIntervalMs)) {
                gLastEbookProgressTocInvalidateMs = now;
                InvalidateTocTree(win);
            }
        }
    }
    if (isForeground && engine && !EngineIsProgressiveEbookLoading(engine)) {
        gLastEbookProgressTocInvalidateMs = 0;
        if (EngineUsesReadestWindowPage(engine)) {
            ApplyReadestEbookPage(win);
        }
    }
    if (isForeground && engine) {
        OnEbookPageCountChanged(win);
    }
    if (!progressiveLoad && IsFindUIVisible(win)) {
        RefreshFindSearchBlockedStatus(win);
    }
}

void NotifyEbookPagesLoadingProgress(const char* filePath, bool reloadToc) {
    if (!filePath) {
        return;
    }

    if (gPendingEbookProgress) {
        gPendingEbookProgress->reloadToc |= reloadToc;
        return;
    }
    if (gEbookProgressScheduled) {
        gPendingEbookProgress = new EbookPagesProgressTask;
        gPendingEbookProgress->path = str::Dup(filePath);
        gPendingEbookProgress->reloadToc = reloadToc;
        return;
    }

    EbookPagesProgressTask* task = new EbookPagesProgressTask;
    task->path = str::Dup(filePath);
    task->reloadToc = reloadToc;
    gEbookProgressScheduled = true;
    auto fn = MkFunc0<EbookPagesProgressTask>(EbookPagesProgressUI, task);
    uitask::Post(fn, "EbookPagesProgress");
}

void NotifyPdfFollowThemeProbeComplete(const char* filePath) {
    if (!filePath) {
        return;
    }
    PdfThemeProbeCompleteTask* task = new PdfThemeProbeCompleteTask;
    task->path = str::Dup(filePath);
    auto fn = MkFunc0<PdfThemeProbeCompleteTask>(PdfThemeProbeCompleteUI, task);
    uitask::Post(fn, "PdfThemeProbeComplete");
}

// ok for tab to be null
void SelectTabInWindow(WindowTab* tab) {
    if (!tab || !tab->win) {
        return;
    }
    auto win = tab->win;
    if (tab == win->CurrentTab()) {
        return;
    }
    TabsSelect(win, win->GetTabIdx(tab));
}

// Find the first window showing a given PDF file
MainWindow* FindMainWindowByFile(const char* file, bool focusTab) {
    WindowTab* tab = nullptr;
    if (!file) {
        return nullptr;
    }
    if (gMostRecentlyOpenedDoc != nullptr) {
        tab = FindTabByController(gMostRecentlyOpenedDoc);
        if (tab) {
            auto lastPath = gMostRecentlyOpenedDoc->GetFilePath();
            if (!path::IsSame(lastPath, file)) {
                tab = nullptr;
            }
        } else {
            gMostRecentlyOpenedDoc = nullptr;
        }
    }
    if (!tab) {
        tab = FindTabByFile(file);
    }
    if (!tab) {
        return nullptr;
    }
    if (focusTab) {
        SelectTabInWindow(tab);
    }
    return tab->win;
}

static i64 FileTimeToI64(FILETIME ft) {
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (i64)u.QuadPart;
}

static void StampTabSourceFileTime(WindowTab* tab) {
    if (!tab || !tab->filePath) {
        if (tab) {
            tab->fileTimeAtLoad = 0;
        }
        return;
    }
    tab->fileTimeAtLoad = FileTimeToI64(file::GetModificationTime(tab->filePath));
}

static void ReloadExistingIfDiskChanged(MainWindow* win, const char* path) {
    if (!win || !path) {
        return;
    }
    WindowTab* tab = FindTabByFile(path);
    if (!tab || tab->win != win) {
        return;
    }
    i64 now = FileTimeToI64(file::GetModificationTime(path));
    if (now == 0 || now == tab->fileTimeAtLoad) {
        return;
    }
    ReloadDocument(win, true);
}

void SetUserOpenActivateExisting(LoadArgs& args) {
    args.activateExisting = !IsCtrlPressed();
}

// Find the first window that has been produced from <file>
MainWindow* FindMainWindowBySyncFile(const char* path, bool focusTab) {
    for (MainWindow* win : gWindows) {
        Vec<Rect> rects;
        int page;
        auto dm = win->AsFixed();
        if (dm && dm->pdfSync && dm->pdfSync->SourceToDoc(path, 0, 0, &page, rects) != PDFSYNCERR_UNKNOWN_SOURCEFILE) {
            return win;
        }
        bool bringFore = focusTab && win->TabCount() > 1;
        if (!bringFore) {
            continue;
        }
        // bring a background tab to the foreground
        for (WindowTab* tab : win->Tabs()) {
            if (tab != win->CurrentTab() && tab->AsFixed() && tab->AsFixed()->pdfSync &&
                tab->AsFixed()->pdfSync->SourceToDoc(path, 0, 0, &page, rects) != PDFSYNCERR_UNKNOWN_SOURCEFILE) {
                TabsSelect(win, win->GetTabIdx(tab));
                return win;
            }
        }
    }
    return nullptr;
}

bool gShowPassword = false;

class HwndPasswordUI : public PasswordUI {
    HWND hwnd;
    size_t pwdIdx;

  public:
    explicit HwndPasswordUI(HWND hwnd) : hwnd(hwnd), pwdIdx(0) {}

    char* GetPassword(const char* fileName, u8* fileDigest, u8 decryptionKeyOut[32], bool* saveKey) override;
};

/* Get password for a given 'fileName', can be nullptr if user cancelled the
   dialog box or if the encryption key has been filled in instead.
   Caller needs to free() the result. */
char* HwndPasswordUI::GetPassword(const char* path, u8* fileDigest, u8 decryptionKeyOut[32], bool* saveKey) {
    FileState* fileFromHistory = gFileHistory.FindByName(path, nullptr);
    if (fileFromHistory && fileFromHistory->decryptionKey && fileDigest && decryptionKeyOut) {
        AutoFreeStr fingerprint = str::MemToHex(fileDigest, 16);
        *saveKey = str::StartsWith(fileFromHistory->decryptionKey, fingerprint.Get());
        if (*saveKey && str::HexToMem(fileFromHistory->decryptionKey + 32, decryptionKeyOut, 32)) {
            return nullptr;
        }
    }

    *saveKey = false;

    // try the list of default passwords before asking the user
    if (pwdIdx < gGlobalPrefs->defaultPasswords->size()) {
        char* pwd = gGlobalPrefs->defaultPasswords->at(pwdIdx++);
        return str::Dup(pwd);
    }

    if (IsStressTesting()) {
        return nullptr;
    }

    // can't show a dialog (e.g. thumbnail generation thread)
    if (!hwnd) {
        return nullptr;
    }

    // extract the filename from the URL in plugin mode instead
    // of using the more confusing temporary filename
    if (gPluginMode) {
        TempStr urlName = url::GetFileNameTemp(gPluginURL);
        if (urlName) {
            path = urlName;
        }
    }
    path = path::GetBaseNameTemp(path);

    // check if the window is still valid as it might have been closed by now
    if (!IsWindow(hwnd)) {
        ReportIf(true);
        hwnd = GetForegroundWindow();
    }
    // make sure that the password dialog is visible
    HwndToForeground(hwnd);

    bool* rememberPwd = SettingsRememberOpenedFiles() ? saveKey : nullptr;
    return Dialog_GetPassword(hwnd, path, rememberPwd, &gShowPassword);
}

// update global windowState for next default launch when either
// no pdf is opened or a document without window dimension information
void RememberDefaultWindowPosition(MainWindow* win) {
    // Closing from fullscreen already stored that state. Teardown must not
    // replace it when the frame leaves fullscreen or becomes hidden.
    if (win->preserveSavedWindowState) {
        return;
    }
    // ignore spurious WM_SIZE and WM_MOVE messages happening during initialization
    if (!IsWindowVisible(win->hwndFrame)) {
        return;
    }

    if (win->presentation) {
        gGlobalPrefs->windowState = win->windowStateBeforePresentation;
    } else if (win->isFullScreen) {
        gGlobalPrefs->windowState = WIN_STATE_FULLSCREEN;
    } else if (IsZoomed(win->hwndFrame)) {
        gGlobalPrefs->windowState = WIN_STATE_MAXIMIZED;
    } else if (!IsIconic(win->hwndFrame)) {
        gGlobalPrefs->windowState = WIN_STATE_NORMAL;
    }

    if (win->sidebarWidthIsAi && win->plainSidebarDx > 0) {
        gGlobalPrefs->sidebarDx = win->plainSidebarDx;
    } else if (!win->sidebarWidthIsAi) {
        gGlobalPrefs->sidebarDx = WindowRect(win->hwndTocBox).dx;
    }

    if (IsIconic(win->hwndFrame) || win->presentation) {
        return;
    }

    if (WIN_STATE_NORMAL == gGlobalPrefs->windowState) {
        gGlobalPrefs->windowPos = WindowRect(win->hwndFrame);
    } else if (WIN_STATE_MAXIMIZED == gGlobalPrefs->windowState) {
        // use GetWindowPlacement to get the non-maximized position
        // so we know which monitor the window is on (for #5277)
        WINDOWPLACEMENT wp{};
        wp.length = sizeof(wp);
        if (GetWindowPlacement(win->hwndFrame, &wp)) {
            gGlobalPrefs->windowPos = ToRect(wp.rcNormalPosition);
        }
    }
}

static void PersistWindowState(MainWindow* win) {
    if (!win || win->preserveSavedWindowState) {
        return;
    }
    // Memory only. Writing the settings file here would run during startup
    // restore, before documents are back, and wipe the saved session.
    RememberDefaultWindowPosition(win);
}

static void UpdateDisplayStateWindowRect(MainWindow* win, FileState* fs, bool updateGlobal = true) {
    if (updateGlobal) {
        RememberDefaultWindowPosition(win);
    }

    fs->windowState = gGlobalPrefs->windowState;
    fs->windowPos = gGlobalPrefs->windowPos;
    fs->sidebarDx = gGlobalPrefs->sidebarDx;
}

static void UpdateSidebarDisplayState(WindowTab* tab, FileState* fs) {
    ReportIf(!tab);
    MainWindow* win = tab->win;
    fs->showToc = tab->showToc;
    fs->sidebarVisibilityManual = tab->sidebarVisibilityManual;
    str::ReplaceWithCopy(&fs->sidebarView, SidebarViewToStr((SidebarView)tab->sidebarView));
    if (win->tocLoaded && tab == win->CurrentTab() && tab->currToc) {
        // Do not call GetToc() here. A stale MuPDF tree is deleted by that
        // call while currToc and the sidebar still point at it.
        TocTree* tocTree = tab->currToc;
        EngineBase* engine = tab->GetEngine();
        if (engine && engine->kind == kindEngineMupdf && tocTree != engine->PeekCachedToc()) {
            tocTree = nullptr;
        }
        if (tocTree) {
            UpdateTocExpansionState(tab->tocState, win->tocTreeView, tocTree);
        }
    }
    *fs->tocState = tab->tocState;
}

void UpdateTabFileDisplayStateForTab(WindowTab* tab) {
    if (!tab || !tab->ctrl) {
        return;
    }
    MainWindow* win = tab->win;
    // TODO: this is called multiple times for each tab
    RememberDefaultWindowPosition(win);
    const char* fp = tab->filePath;
    FileState* fs = gFileHistory.FindByName(fp, nullptr);
    if (!fs) {
        return;
    }
    tab->ctrl->GetDisplayState(fs);
    UpdateDisplayStateWindowRect(win, fs, false);
    UpdateSidebarDisplayState(tab, fs);
    fs->displayFilterMode = tab->displayFilterMode;
    fs->displayFilterBrightness = tab->displayFilterBrightness;
    fs->displayFilterContrast = tab->displayFilterContrast;
    fs->displayFilterSharpness = tab->displayFilterSharpness;
    fs->displayFilterStrength = tab->displayFilterStrength;
    fs->autoOcrOn = tab->autoOcrOn;
}

static bool gForceRtl = false;

bool IsUIRtl() {
    if (gForceRtl) {
        return true;
    }
    return trans::IsCurrLangRtl();
}

uint MbRtlReadingMaybe() {
    if (IsUIRtl()) {
        return MB_RTLREADING;
    }
    return 0;
}

void MessageBoxWarning(HWND hwnd, const char* msg, const char* title) {
    uint type = MB_OK | MB_ICONEXCLAMATION | MbRtlReadingMaybe();
    if (!title) {
        title = _TRA("Warning");
    }
    MsgBox(hwnd, msg, title, type);
}

static BOOL CALLBACK SetRtlCallback(HWND hwnd, LPARAM lParam) {
    HwndSetRtl(hwnd, (bool)lParam);
    return TRUE;
}

// updates the layout for a window to either left-to-right or right-to-left
// depending on the currently used language (see IsUIRtl)
static void UpdateWindowRtlLayout(MainWindow* win) {
    bool wasRTL = HwndIsRtl(win->hwndFrame);
    bool isRTL = IsUIRtl();
    if (wasRTL == isRTL) {
        return;
    }

    // https://www.microsoft.com/middleeast/msdn/mirror.aspx
    HwndSetRtl(win->hwndFrame, isRTL);
    EnumChildWindows(win->hwndFrame, SetRtlCallback, (LPARAM)isRTL);

    // https://github.com/sumatrapdfreader/sumatrapdf/issues/5326
    // Rtl reverses mouse positions on x-axis which messes up
    // identification of elements on page
    // I could 1. UnmirrorRtl() or 2. make canvas always non-rtl
    // for now chose 2
    HwndSetRtl(win->hwndCanvas, false);

    bool tocVisible = win->tocVisible;
    bool favVisible = gGlobalPrefs->showFavorites;
    if (tocVisible || favVisible) {
        SetSidebarVisibility(win, false, false);
    }

    if (win->tabsCtrl) win->tabsCtrl->LayoutTabs();

    SetWindowPos(win->hwndFrame, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOSIZE | SWP_NOMOVE);
    RelayoutCaption(win);

    if (win->tocLabelWithClose) win->tocLabelWithClose->Layout();
    if (win->favLabelWithClose) win->favLabelWithClose->Layout();

    RelayoutNotifications(win->hwndCanvas);

    // TODO: also update the canvas scrollbars (?)

    // ensure that the ToC sidebar is on the correct side and that its
    // title and close button are also correctly laid out
    if (tocVisible || favVisible) {
        SetSidebarVisibility(win, tocVisible, favVisible);
        if (tocVisible) {
            SendMessageW(win->hwndTocBox, WM_SIZE, 0, 0);
        }
        if (favVisible) {
            SendMessageW(win->hwndFavBox, WM_SIZE, 0, 0);
        }
    }
    ReCreateToolbar(win);
    RelayoutWindow(win);
    win->RedrawAll(true);
}

static bool IsMenubarVisible() {
    if (SettingsUseTabs()) {
        return gGlobalPrefs->showMenubarWithTabs;
    }
    return gGlobalPrefs->showMenubar;
}

void RebuildMenuBarForWindow(MainWindow* win) {
    HMENU oldMenu = win->menu;
    win->menu = BuildMenu(win);
    if (!win->presentation && !win->isFullScreen && IsMenubarVisible()) {
        if (win->tabsInTitlebar) {
            // use rebar menu bar instead of native menu when tabs are in titlebar
            if (IsShowingMenuBarRebar(win)) {
                RebuildMenuBarButtons(win);
                // Home and document menus are different widths. Resize the rebar
                // to the new buttons so the old labels are not left painted over.
                if (!win->captionRect.IsEmpty()) {
                    RelayoutCaption(win);
                }
                if (win->hwndMenuReBar) {
                    RedrawWindow(win->hwndMenuReBar, nullptr, nullptr,
                                 RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                }
                if (!win->captionRect.IsEmpty()) {
                    RECT r = ToRECT(win->captionRect);
                    InvalidateRect(win->hwndFrame, &r, TRUE);
                }
            }
        } else {
            SyncNativeMenuBar(win);
        }
    }
    FreeMenuOwnerDrawInfoData(oldMenu);
    DestroyMenu(oldMenu);
}

static bool ShouldSaveThumbnail(FileState* ds) {
    // don't create thumbnails if we won't be needing them at all
    if (!HasPermission(Perm::SavePreferences)) {
        return false;
    }

    // don't create thumbnails for files that won't need them anytime soon
    Vec<FileState*> list;
    if (gGlobalPrefs->homePageSortByFrequentlyRead) {
        gFileHistory.GetFrequencyOrder(list);
    } else {
        gFileHistory.GetRecentlyOpenedOrder(list);
    }
    int idx = list.Find(ds);
    if (idx < 0) {
        return false;
    }

    if (HasThumbnail(ds)) {
        return false;
    }
    return true;
}

struct ControllerCallbackHandler : DocControllerCallback {
    MainWindow* win{nullptr};

  public:
    explicit ControllerCallbackHandler(MainWindow* win) : win(win) {}
    ~ControllerCallbackHandler() override = default;

    void Repaint() override { ScheduleRepaint(win, 0); }
    void PageNoChanged(DocController* ctrl, int pageNo) override;
    void OnUserPageTurn(DocController* ctrl) override;
    void ZoomChanged(DocController* ctrl, float zoomVirtual) override;
    void UpdateScrollbars(Size canvas) override;
    void RequestRendering(int pageNo, bool prioritize = false) override;
    bool IsRenderCached(int pageNo) override;
    void CleanUp(DisplayModel* dm) override;
    void RenderThumbnail(DisplayModel* dm, Size size, const OnBitmapRendered*) override;
    void GotoLink(IPageDestination* dest) override { win->linkHandler->GotoLink(dest); }
    void FocusFrame(bool always) override;
    void ActivateChmPane() override {
        if (win->AsChm()) ActivatePrimaryPdfPane(win);
    }
    void ChmDocumentColorScheme(bool dark) override;
    void SaveDownload(const char* url, const ByteSlice&) override;
};

DocControllerCallback* CreateControllerCallbackHandler(MainWindow* win) {
    return new ControllerCallbackHandler(win);
}

struct ThumbnailRenderData {
    const OnBitmapRendered* saveThumbnail = nullptr;
};

static void ThumbnailRenderFinished(ThumbnailRenderData* d, PageRenderRequest* req) {
    // extract bitmap from request and pass to original callback
    // the callback takes ownership of the bitmap
    RenderedBitmap* bmp = req->bmp;
    req->bmp = nullptr; // prevent double-free
    d->saveThumbnail->Call(bmp);
    delete d->saveThumbnail;
    delete d;
}

static float GetThumbnailZoom(EngineBase* engine, int pageNo, const RectF& pageRect, Size size) {
    if (pageRect.IsEmpty() || size.IsEmpty()) {
        return 0.f;
    }
    RectF transformed = engine->Transform(pageRect, pageNo, 1.f, 0);
    if (transformed.IsEmpty()) {
        return 0.f;
    }
    return std::min(size.dx / transformed.dx, size.dy / transformed.dy);
}

void ControllerCallbackHandler::RenderThumbnail(DisplayModel* dm, Size size, const OnBitmapRendered* saveThumbnail) {
    auto engine = dm->GetEngine();
    RectF pageRect = engine->PageMediabox(1);
    float zoom = GetThumbnailZoom(engine, 1, pageRect, size);
    if (zoom <= 0.f) {
        // saveThumbnail must always be called for clean-up code
        saveThumbnail->Call(nullptr);
        return;
    }

    // always render thumbnails with anti-aliasing for quality
    bool savedAntiAlias = engine->disableAntiAlias;
    engine->disableAntiAlias = false;

    auto* td = new ThumbnailRenderData();
    td->saveThumbnail = saveThumbnail;
    auto cb = MkFunc1(ThumbnailRenderFinished, td);
    gRenderCache->Render(dm, 1, 0, zoom, pageRect, cb, true);
    engine->disableAntiAlias = savedAntiAlias;
}

struct CreateThumbnailFromFileData {
    char* filePath = nullptr;
    RenderedBitmap* bmp = nullptr;
    ~CreateThumbnailFromFileData() { str::Free(filePath); }
};

static void CreateThumbnailFromFileFinish(CreateThumbnailFromFileData* d) {
    if (d->bmp) {
        FileState* fs = gFileHistory.FindByPath(d->filePath);
        SetThumbnail(fs, d->bmp);
        for (MainWindow* win : gWindows) {
            if (win && win->hwndCanvas) {
                InvalidateRect(win->hwndCanvas, nullptr, FALSE);
            }
        }
    }
    delete d;
}

static RenderedBitmap* LoadEpubCoverThumbnail(const char* path) {
    auto* archive = OpenArchiveFromFile(path, ArchiveLoadMode::Lazy, {});
    if (!archive) {
        return nullptr;
    }
    defer {
        delete archive;
    };

    auto* container = archive->GetFileDataByName("META-INF/container.xml");
    if (!container || !container->data) {
        return nullptr;
    }
    AutoFreeStr opfPath = EpubParseContainerXml(container->data, container->fileSizeUncompressed);
    auto* opf = opfPath ? archive->GetFileDataByName(opfPath) : nullptr;
    EpubPackage pkg;
    if (!opf || !opf->data || !EpubParsePackage(&pkg, opfPath, opf->data, opf->fileSizeUncompressed) ||
        !pkg.coverImagePath) {
        return nullptr;
    }
    auto* cover = archive->GetFileDataByName(pkg.coverImagePath);
    if (!cover || !cover->data) {
        return nullptr;
    }
    auto* image = BitmapFromData(ByteSlice((const u8*)cover->data, cover->fileSizeUncompressed));
    if (!image) {
        return nullptr;
    }
    defer {
        delete image;
    };
    int width = (int)image->GetWidth();
    int height = (int)image->GetHeight();
    if (width <= 0 || height <= 0) {
        return nullptr;
    }
    double scale = std::min({1.0, 320.0 / width, 480.0 / height});
    int dx = std::max(1, (int)(width * scale + 0.5));
    int dy = std::max(1, (int)(height * scale + 0.5));
    Gdiplus::Bitmap thumbnail(dx, dy, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics graphics(&thumbnail);
        graphics.Clear((Gdiplus::ARGB)Gdiplus::Color::White);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        if (graphics.DrawImage(image, 0, 0, dx, dy) != Gdiplus::Ok) {
            return nullptr;
        }
    }
    HBITMAP bitmap = nullptr;
    if (thumbnail.GetHBITMAP((Gdiplus::ARGB)Gdiplus::Color::White, &bitmap) != Gdiplus::Ok) {
        return nullptr;
    }
    return new RenderedBitmap(bitmap, {dx, dy});
}

// A fallback cover page may place the artwork in one corner of a large white page.
static RenderedBitmap* TrimEpubThumbnailMargins(RenderedBitmap* bitmap) {
    if (!bitmap) {
        return nullptr;
    }
    Size size = bitmap->GetSize();
    Gdiplus::Bitmap src(bitmap->GetBitmap(), nullptr);
    Gdiplus::Rect bounds(0, 0, size.dx, size.dy);
    Gdiplus::BitmapData pixels{};
    if (src.LockBits(&bounds, Gdiplus::ImageLockModeRead, PixelFormat32bppRGB, &pixels) != Gdiplus::Ok) {
        return nullptr;
    }

    int left = size.dx, top = size.dy, right = 0, bottom = 0, nonWhite = 0;
    for (int y = 0; y < size.dy; ++y) {
        const auto* row = (const u8*)pixels.Scan0 + y * pixels.Stride;
        for (int x = 0; x < size.dx; ++x) {
            const u8* p = row + x * 4;
            if (p[0] >= 248 && p[1] >= 248 && p[2] >= 248) {
                continue;
            }
            left = std::min(left, x);
            top = std::min(top, y);
            right = std::max(right, x + 1);
            bottom = std::max(bottom, y + 1);
            ++nonWhite;
        }
    }
    src.UnlockBits(&pixels);

    int width = right - left;
    int height = bottom - top;
    // Require a substantial, dense block of artwork. Text pages keep their layout.
    if (width < std::max(1, size.dx / 4) || height < std::max(1, size.dy / 4) || nonWhite * 5 < width * height * 3 ||
        width * height * 5 > size.dx * size.dy * 4) {
        return nullptr;
    }
    left = std::max(0, left - 1);
    top = std::max(0, top - 1);
    right = std::min(size.dx, right + 1);
    bottom = std::min(size.dy, bottom + 1);
    Gdiplus::Bitmap* cropped = src.Clone(left, top, right - left, bottom - top, PixelFormat32bppRGB);
    if (!cropped) {
        return nullptr;
    }
    HBITMAP result = nullptr;
    auto status = cropped->GetHBITMAP((Gdiplus::ARGB)Gdiplus::Color::White, &result);
    delete cropped;
    return status == Gdiplus::Ok ? new RenderedBitmap(result, {right - left, bottom - top}) : nullptr;
}

static void CreateThumbnailFromFileThread(CreateThumbnailFromFileData* d) {
    bool epub = str::EndsWithI(d->filePath, ".epub");
    if (epub) {
        d->bmp = LoadEpubCoverThumbnail(d->filePath);
        if (d->bmp) {
            auto fn = MkFunc0<CreateThumbnailFromFileData>(CreateThumbnailFromFileFinish, d);
            uitask::Post(fn, "SetThumbnailFromFile");
            return;
        }
    }
    SetCreateEngineForThumbnail(true);
    defer {
        SetCreateEngineForThumbnail(false);
    };
    HwndPasswordUI pwdUI(nullptr);
    EngineBase* engine = CreateEngineFromFile(d->filePath, &pwdUI, true);
    if (!engine) {
        delete d;
        return;
    }
    RectF pageRect = engine->PageMediabox(1);
    Size size = epub ? Size{320, 480} : Size{kPageThumbnailDx, kPageThumbnailDy};
    float zoom = GetThumbnailZoom(engine, 1, pageRect, size);
    if (zoom <= 0.f) {
        engine->Release();
        delete d;
        return;
    }
    RenderPageArgs args(1, zoom, 0, &pageRect);
    d->bmp = engine->RenderPage(args);
    engine->Release();
    if (epub) {
        if (auto* cropped = TrimEpubThumbnailMargins(d->bmp)) {
            delete d->bmp;
            d->bmp = cropped;
        }
    }
    auto fn = MkFunc0<CreateThumbnailFromFileData>(CreateThumbnailFromFileFinish, d);
    uitask::Post(fn, "SetThumbnailFromFile");
}

// create a thumbnail by loading the file with a temporary engine
// used for lazy-loaded files that don't have a loaded controller
static void CreateThumbnailFromFileAsync(FileState* ds) {
    auto* d = new CreateThumbnailFromFileData();
    d->filePath = str::Dup(ds->filePath);
    auto fn = MkFunc0<CreateThumbnailFromFileData>(CreateThumbnailFromFileThread, d);
    RunAsync(fn, "CreateThumbnailFromFile");
}

static void CreateThumbnailForFile(MainWindow* win, FileState* ds) {
    if (!ShouldSaveThumbnail(ds)) {
        return;
    }

    // don't create thumbnails for password protected documents
    // (unless we're also remembering the decryption key anyway)
    if (win->IsDocLoaded()) {
        auto* model = win->AsFixed();
        if (model) {
            auto* engine = model->GetEngine();
            bool withPwd = engine->IsPasswordProtected();
            const char* decrKey = engine->decryptionKey.s;
            if (withPwd && !decrKey) {
                RemoveThumbnail(ds);
                return;
            }
            // save decryption key to file history so the thumbnail thread can use it
            if (decrKey && !str::Eq(ds->decryptionKey, decrKey)) {
                free(ds->decryptionKey);
                ds->decryptionKey = str::Dup(decrKey);
            }
        }
    }

    // always use file-based async thumbnail creation; it's independent
    // of the tab lifecycle so it works even if the tab is closed before
    // the render completes
    CreateThumbnailFromFileAsync(ds);
}

void RequestHomePageThumbnail(FileState* fs) {
    if (!fs || fs->thumbnail || fs->thumbnailGenRequested) {
        return;
    }
    if (!HasPermission(Perm::SavePreferences)) {
        return;
    }
    if (str::IsEmpty(fs->filePath) || !file::Exists(fs->filePath)) {
        return;
    }
    fs->thumbnailGenRequested = true;
    CreateThumbnailFromFileAsync(fs);
}

/* Send the request to render a given page to a rendering thread */
void ControllerCallbackHandler::RequestRendering(int pageNo, bool prioritize) {
    if (!win) {
        return;
    }
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return;
    }

    // don't render any plain images on the rendering thread,
    // they'll be rendered directly in DrawDocument during
    // WM_PAINT on the UI thread
    if (dm->ShouldCacheRendering(pageNo)) {
        gRenderCache->RequestRendering(dm, pageNo, prioritize);
    }
}

bool ControllerCallbackHandler::IsRenderCached(int pageNo) {
    if (!win || !gRenderCache) {
        return false;
    }
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return false;
    }
    return gRenderCache->Exists(dm, pageNo, dm->GetRotation(), dm->GetZoomSafe(pageNo));
}

void ControllerCallbackHandler::CleanUp(DisplayModel* dm) {
    gRenderCache->CancelRendering(dm);
    gRenderCache->WaitForRenderingComplete(dm);
    gRenderCache->FreeForDisplayModel(dm);
}

void ControllerCallbackHandler::FocusFrame(bool always) {
    if (always && win->AsChm()) {
        ActivatePrimaryPdfPane(win);
    }
    // The CHM host is an owned popup. A click can leave that popup, or another
    // window, as the foreground window, so Alt+F4 never reaches this frame.
    if (always && win->hwndFrame && GetForegroundWindow() != win->hwndFrame) {
        SetForegroundWindow(win->hwndFrame);
    }
    if (win->AsChm()) {
        // WebView2 must keep keyboard focus for the click that activated this
        // pane. Moving focus to the frame cancels the link activation.
        // Alt+F4 is forwarded from the WebView accelerator handler.
        return;
    }
    if (always || !FindMainWindowByHwnd(GetFocus())) {
        HwndSetFocus(win->hwndFrame);
    }
}

void ControllerCallbackHandler::SaveDownload(const char* url, const ByteSlice& data) {
    TempStr path = url::GetFileNameTemp(url);
    // LinkSaver linkSaver(win->CurrentTab(), win->hwndFrame, fileName);
    SaveDataToFile(win->hwndFrame, path, data);
}

void ControllerCallbackHandler::ChmDocumentColorScheme(bool dark) {
    static bool syncing = false;
    if (syncing || !win) {
        return;
    }
    bool sumatraDark = GetPdfDocumentColorMode() != PdfDocumentColorMode::Light && ThemeUsesDarkChrome();
    if (dark == sumatraDark) {
        return;
    }

    syncing = true;
    if (dark) {
        bool modeChanged = false;
        if (GetPdfDocumentColorMode() == PdfDocumentColorMode::Light) {
            SetPdfDocumentColorMode(PdfDocumentColorMode::Auto);
            modeChanged = true;
        }
        if (!ThemeUsesDarkChrome()) {
            ToggleLightDarkTheme();
        } else if (modeChanged) {
            UpdateDocumentColors(true);
        }
    } else if (ThemeUsesDarkChrome()) {
        ToggleLightDarkTheme();
    }
    for (MainWindow* w : gWindows) {
        UpdatePdfDocumentColorModeToolbarButton(w);
    }
    SaveSettings();
    syncing = false;
}

static void makeFullScrollbar(SCROLLINFO& si) {
    si.nPos = 0;
    si.nMin = 0;
    si.nMax = 99;
    si.nPage = 100;
}

SeqStrings gScrollbarModeNames = "windows\0smart\0overlay\0hidden\0";

int ScrollbarModeFromPrefs() {
    int idx = seqstrings::StrToIdxIS(gScrollbarModeNames, gGlobalPrefs->scrollbars);
    if (idx < 0) {
        idx = kScrollbarWindows;
    }
    if (idx == kScrollbarOverlay) idx = kScrollbarWindows; // legacy overlay preference
    return idx;
}

bool ScrollbarsAreHidden() {
    return ScrollbarModeFromPrefs() == kScrollbarHidden;
}

bool ScrollbarsUseOverlay() {
    int mode = ScrollbarModeFromPrefs();
    return mode == kScrollbarSmart || mode == kScrollbarOverlay;
}

OverlayScrollbar::Mode ScrollbarsOverlayMode() {
    return ScrollbarModeFromPrefs() == kScrollbarSmart ? OverlayScrollbar::Mode::AutoHide
                                                       : OverlayScrollbar::Mode::Standard;
}

void ControllerCallbackHandler::UpdateScrollbars(Size canvas) {
    DisplayModel* dm = win->AsFixed();
    if (!dm) return;
    bool hidden = ScrollbarsAreHidden() || win->presentation != PM_DISABLED;
    Size view = dm->GetViewPort().Size();
    SCROLLINFO si{sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS};
    if (view.dx >= canvas.dx)
        makeFullScrollbar(si);
    else {
        si.nMin = 0;
        si.nMax = canvas.dx - 1;
        si.nPage = view.dx;
        si.nPos = dm->GetViewPort().x;
    }
    CanvasSetScrollInfo(win, SB_HORZ, &si, !hidden);
    OverlayScrollbarShow(win->overlayScrollH, !hidden && view.dx < canvas.dx);

    bool pageScrollbar =
        UsesPageScrollbar(dm->GetDisplayMode(), dm->GetZoomVirtual(), gGlobalPrefs->scrollbarInSinglePage);
    bool showVertical;
    if (pageScrollbar) {
        si.nMin = 0;
        si.nMax = dm->PageCount() - 1;
        si.nPage = 1;
        si.nPos = dm->CurrentPageNo() - 1;
        showVertical = dm->PageCount() > 1;
    } else {
        showVertical = view.dy < canvas.dy;
        if (!showVertical)
            makeFullScrollbar(si);
        else {
            si.nMin = 0;
            si.nMax = canvas.dy - 1;
            si.nPage = view.dy;
            si.nPos = dm->GetViewPort().y;
            if (kZoomFitPage != dm->GetZoomVirtual()) {
                // Preserve the existing 5% overlap when paging through a book.
                si.nPage = (uint)(si.nPage * 0.95);
                si.nMax -= view.dy - (int)si.nPage;
            }
        }
    }
    CanvasSetScrollInfo(win, SB_VERT, &si, !hidden);
    OverlayScrollbarShow(win->overlayScrollV, !hidden && showVertical);
    // Positions can change while both bars remain visible.
    OverlayScrollbarUpdatePos(win->overlayScrollV);
    OverlayScrollbarUpdatePos(win->overlayScrollH);
    OverlayScrollbarRedraw(win->overlayScrollV);
    OverlayScrollbarRedraw(win->overlayScrollH);
}
static TempStr BuildZoomString(float zoomLevel) {
    TempStr zoomLevelStr = ZoomLevelStr(zoomLevel);
    const char* zoomStr = _TRA("Zoom");
    return str::FormatTemp("%s: %s", zoomStr, zoomLevelStr);
}

static void UpdatePageInfoHelper(DocController* ctrl, NotificationWnd* wnd, int pageNo) {
    if (!ctrl->ValidPageNo(pageNo)) {
        pageNo = ctrl->CurrentPageNo();
    }
    int nPages = ctrl->PageCount();
    TempStr pageInfo = str::FormatTemp("%s %d / %d", _TRA("Page:"), pageNo, nPages);
    float zoomLevel = ctrl->GetZoomVirtual();
    auto zoomStr = BuildZoomString(zoomLevel);
    pageInfo = str::JoinTemp(pageInfo, " ", zoomStr);
    NotificationUpdateMessage(wnd, pageInfo);
}

static void TogglePageInfoHelper(MainWindow* win) {
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    NotificationWnd* wnd = GetNotificationForGroup(win->hwndCanvas, kNotifPageInfo);
    if (wnd) {
        RemoveNotificationsForGroup(win->hwndCanvas, kNotifPageInfo);
        return;
    }
    NotificationCreateArgs args;
    args.hwndParent = win->hwndCanvas;
    args.timeoutMs = 0;
    args.msg = "";
    args.groupId = kNotifPageInfo;
    wnd = ShowNotification(args);
    UpdatePageInfoHelper(win->ctrl, wnd, -1);
}

void ControllerCallbackHandler::ZoomChanged(DocController* ctrl, float zoomVirtual) {
    // discard change requests from documents
    // loaded asynchronously in a background tab
    if (win->ctrl != ctrl) {
        return;
    }
    OnFindViewLayoutChanged(win);
    NotificationWnd* wnd = GetNotificationForGroup(win->hwndCanvas, kNotifPageInfo);
    if (!wnd) {
        return;
    }
    UpdatePageInfoHelper(win->ctrl, wnd, win->currPageNo);
}

static void RefreshChmSidebarToolbar(MainWindow* win) {
    if (!IsMainWindowValid(win) || !win->AsChm()) {
        return;
    }
    // The help page builds #left after the document first reports loaded, so the
    // sidebar button has to be rechecked once that page is actually on screen.
    ToolbarUpdateStateForWindow(win, false);
    UpdateToolbarState(win);
}

// The current page edit box is updated with the current page number
void ControllerCallbackHandler::PageNoChanged(DocController* ctrl, int pageNo) {
    // discard page number change requests from documents
    // loaded asynchronously in a background tab
    if (win->ctrl != ctrl) {
        return;
    }

    ReportIf(!win->ctrl || win->ctrl->PageCount() <= 0);
    if (!win->ctrl || win->ctrl->PageCount() == 0) {
        return;
    }

    if (kInvalidPageNo != pageNo) {
        bool deferPageToolbar = win->mouseAction == MouseAction::SelectingText;
        if (!deferPageToolbar) {
            DisplayModel* dm = win->ctrl->AsFixed();
            EngineBase* engine = dm ? dm->GetEngine() : nullptr;
            if (engine && pageNo > engine->PageCount()) {
                pageNo = engine->PageCount();
            }
            if (GetActivePdfPageController(win) == ctrl) {
                UpdateToolbarCurrentPageText(win, pageNo);
                ToolbarUpdateStateForWindow(win, false, true);
            }
            if (win->AsChm() && win->AsChm() == ctrl) {
                RefreshChmSidebarToolbar(win);
                auto fn = MkFunc0<MainWindow>(RefreshChmSidebarToolbar, win);
                uitask::Post(fn, "RefreshChmSidebarToolbar");
            }
            int totalPages = engine ? engine->PageCount() : win->ctrl->PageCount();
            // A page turn changes the value, not the geometry of the page slot.
            // Reflow can change the total, in which case refresh the full slot.
            TempStr totalText = totalPages > 0 ? str::FormatTemp(" / %d", totalPages) : (TempStr) " ";
            if (!str::Eq(HwndGetTextTemp(win->hwndPageTotal), totalText)) {
                UpdateToolbarPageText(win, totalPages, win->ctrl->HasPageLabels());
            }
        }
    }
    if (pageNo == win->currPageNo) {
        return;
    }

    if (GetActivePdfPageController(win) == ctrl) UpdateTocSelection(win, pageNo);
    win->currPageNo = pageNo;
    OcrScheduleForPage(win, pageNo);

    NotificationWnd* wnd = GetNotificationForGroup(win->hwndCanvas, kNotifPageInfo);
    if (!wnd) {
        return;
    }
    UpdatePageInfoHelper(win->ctrl, wnd, pageNo);
}

void ControllerCallbackHandler::OnUserPageTurn(DocController*) {
    ReadAloudUserTookTheView(win);
}

// TODO: remove when we figure out why this ctrl->GetFilePath() is not always same as path
static NO_INLINE void VerifyController(DocController* ctrl, const char* path) {
    if (!ctrl) {
        return;
    }
    const char* ctrlFilePath = ctrl->GetFilePath();
    if (str::Eq(ctrlFilePath, path)) {
        return;
    }
    ReportIf(true);
}

static DocController* CreateControllerForChm(const char* path, PasswordUI* pwdUI, MainWindow* win) {
    Kind kind = GuessFileType(path, true);

    bool isChm = ChmModel::IsSupportedFileType(kind);
    if (!isChm) {
        return nullptr;
    }
    ChmModel* chmModel = ChmModel::Create(path, win->cbHandler);
    if (!chmModel) {
        return nullptr;
    }
    // make sure that MSHTML can't be used as a potential exploit
    // vector through another browser and our plugin (which doesn't
    // advertise itself for Chm documents but could be tricked into
    // loading one nonetheless); note: this crash should never happen,
    // since gGlobalPrefs->chmUI.useFixedPageUI is set in SetupPluginMode
    ReportIf(gPluginMode);
    // if CLSID_WebBrowser isn't available, fall back on ChmEngine
    DocController* ctrl = nullptr;
    if (!chmModel->SetParentHwnd(win->hwndCanvas)) {
        delete chmModel;
        EngineBase* engine = CreateEngineFromFile(path, pwdUI, true);
        if (!engine) {
            return nullptr;
        }
        ReportIf(engine->kind != kindEngineChm);
        ctrl = new DisplayModel(engine, win->cbHandler);
        ReportIf(!ctrl || !ctrl->AsFixed() || ctrl->AsChm());
    } else {
        // another ChmModel might still be active
        chmModel->RemoveParentHwnd();
        ctrl = chmModel;
        ReportIf(!ctrl->AsChm() || ctrl->AsFixed());
    }
    ReportIf(!ctrl);
    VerifyController(ctrl, path);
    return ctrl;
}

// this allows us to target the right file when processing
// a sequence of DDE commands. Without this commands target
// the tab by path and if there's more than one with the same
// path, we pick the first one
// https://github.com/sumatrapdfreader/sumatrapdf/issues/3903
DocController* gMostRecentlyOpenedDoc = nullptr;

DocController* CreateControllerForEngineOrFile(EngineBase* engine, const char* path, PasswordUI* pwdUI,
                                               MainWindow* win) {
    auto timeStart = TimeGet();
    bool chmInFixedUI = gGlobalPrefs->chmUI.useFixedPageUI;
    // TODO: sniff file content only once
    if (!engine) {
        engine = CreateEngineFromFile(path, pwdUI, chmInFixedUI);
    }
    if (!engine) {
        // as a last resort, try to open as chm file
        auto ctrl = CreateControllerForChm(path, pwdUI, win);
        gMostRecentlyOpenedDoc = ctrl;
        return ctrl;
    }
    int nPages = engine ? engine->pageCount : 0;
    auto dur = TimeSinceInMs(timeStart);
    logf("CreateControllerForEngineOrFile: '%s', %d pages, took %2.f ms\n", path, nPages, dur);
    if (nPages <= 0) {
        // seen nPages < 0 in a crash in epub file
        SafeEngineRelease(&engine);
        return nullptr;
    }
    DocController* ctrl = new DisplayModel(engine, win->cbHandler);
    ReportIf(!ctrl || !ctrl->AsFixed() || ctrl->AsChm());
    VerifyController(ctrl, path);
    gMostRecentlyOpenedDoc = ctrl;
    return ctrl;
}

static void SetFrameTitleForTab(WindowTab* tab, bool needRefresh) {
    if (!tab || !IsWindowTabValid(tab)) {
        return;
    }
    const char* titlePath = tab->filePath;
    if (!gGlobalPrefs->fullPathInTitle) {
        titlePath = path::GetBaseNameTemp(titlePath);
    }

    TempStr docTitle = (TempStr) "";
    if (tab->ctrl) {
        TempStr title = tab->ctrl->GetPropertyTemp(kPropTitle);
        if (title != nullptr) {
            str::NormalizeWSInPlace(title);
            docTitle = str::DupTemp(title);
            if (!str::IsEmpty(title)) {
                docTitle = str::FormatTemp("- [%s] ", title);
            }
        }
    }

    TempStr s = nullptr;
    if (!IsUIRtl()) {
        s = str::FormatTemp("%s %s- %s", titlePath, docTitle, kSumatraWindowTitle);
    } else {
        // explicitly revert the title, so that filenames aren't garbled
        s = str::FormatTemp("%s %s- %s", kSumatraWindowTitle, docTitle, titlePath);
    }
    if (needRefresh && tab->ctrl) {
        // TODO: this isn't visible when tabs are used
        s = str::FormatTemp(_TRA("[Changes detected; refreshing] %s"), tab->frameTitle);
    }
    str::ReplaceWithCopy(&tab->frameTitle, s);
}

static void UpdateUiForCurrentTab(MainWindow* win) {
    if (!IsMainWindowValid(win) || win->isBeingClosed) {
        return;
    }
    // hide the scrollbars before any other relayouting (for assertion in MainWindow::GetViewPortSize)
    if (!win->AsFixed()) {
        if (!ScrollbarsAreHidden() && !ScrollbarsUseOverlay()) {
            ShowScrollBar(win->hwndCanvas, SB_BOTH, FALSE);
        }
        OverlayScrollbarShow(win->overlayScrollV, false);
        OverlayScrollbarShow(win->overlayScrollH, false);
    }

    WindowTab* tab = win->CurrentTab();
    UiMenuDocKind menuKind = UiMenuDocKind::None;
    if (tab && tab->IsAboutTab()) {
        menuKind = UiMenuDocKind::About;
    } else if (win->ctrl) {
        menuKind = win->AsChm() ? UiMenuDocKind::Chm : UiMenuDocKind::Fixed;
    }
    if (menuKind != win->uiMenuDocKind) {
        win->uiMenuDocKind = menuKind;
        RebuildMenuBarForWindow(win);
    }
    // the toolbar isn't supported for ebook docs (yet)
    ShowOrHideToolbar(win);
    // TODO: unify?
    ToolbarUpdateStateForWindow(win, true);
    UpdateToolbarState(win);

    int pageCount = win->ctrl ? win->ctrl->PageCount() : 0;
    UpdateToolbarPageText(win, pageCount);
    UpdateToolbarFindText(win);

    UpdateFindbox(win);

    const char* title = (tab && tab->frameTitle) ? tab->frameTitle : kSumatraWindowTitle;
    HwndSetText(win->hwndFrame, title);

    SyncToolbarPageEditStyle(win);
}

static bool showTocByDefault(const char* path) {
    if (!gGlobalPrefs->showToc) {
        return false;
    }
    // we don't want to show toc by default for comic book files
    Kind kind = GuessFileTypeFromName(path);
    bool showByDefault = !IsEngineCbxSupportedFileType(kind);
    return showByDefault;
}

static bool DefaultShowTocForPath(const char* path) {
    if (!path) {
        return false;
    }
    bool showToc = showTocByDefault(path);
    if (gGlobalPrefs->rememberStatePerDocument) {
        FileState* fs = gFileHistory.FindByPath(path);
        if (fs) {
            showToc = fs->showToc;
        }
    }
    return showToc;
}

static bool DefaultSidebarForLoadedTab(WindowTab* tab, const char* path, bool showToc) {
    Kind kind = GuessFileTypeFromName(path);
    if (kind != kindFilePDF && kind != kindFileChm) {
        return showToc;
    }
    if (!gGlobalPrefs->showToc || !tab->ctrl) {
        return false;
    }
    // Editable PDFs can provide an empty tree so the user can extract a TOC.
    TocTree* toc = tab->ctrl->GetToc();
    if (toc && toc->root && toc->root->child) {
        tab->sidebarView = (int)SidebarView::Bookmarks;
        return true;
    }
    FileState* fileState = gFileHistory.FindByPath(path);
    if (!gPluginMode && CanAccessDisk() && fileState && !fileState->favorites->IsEmpty()) {
        tab->sidebarView = (int)SidebarView::Favorites;
        return true;
    }
    return false;
}

bool ResolveRestoredSidebarVisibility(WindowTab* tab, bool showToc) {
    if (showToc && !tab->sidebarVisibilityManual && tab->sidebarView == (int)SidebarView::Bookmarks) {
        return DefaultSidebarForLoadedTab(tab, tab->filePath, showToc);
    }
    return showToc;
}

static bool WinCtrlIsOwnedByAnyTab(MainWindow* win, DocController* ctrl) {
    if (!ctrl || !win) {
        return false;
    }
    for (auto& t : win->Tabs()) {
        if (t->ctrl == ctrl) {
            return true;
        }
    }
    return false;
}

static WindowTab* TabForWinCtrl(MainWindow* win, DocController* ctrl) {
    if (!ctrl || !win) {
        return nullptr;
    }
    for (auto& t : win->Tabs()) {
        if (t->ctrl == ctrl) {
            return t;
        }
    }
    return nullptr;
}

static void DetachWinCtrlIfMatches(MainWindow* win, DocController* ctrl) {
    if (win && ctrl && win->ctrl == ctrl) {
        win->ctrl = nullptr;
    }
}

static void SafeDeleteDocController(MainWindow* win, DocController*& ctrl) {
    if (!ctrl) {
        return;
    }
    if (InterlockedCompareExchange(&ctrl->pendingAsyncDelete, 0, 0) != 0) {
        ctrl = nullptr;
        return;
    }
    if (DisplayModel* dm = ctrl->AsFixed()) {
        gRenderCache->CancelRendering(dm);
        dm->pauseRendering = true;
        EngineMupdfAbortAndWaitBackgroundWork(dm->GetEngine());
        dm->cb = nullptr;
        gRenderCache->FreeForDisplayModel(dm);
        gRenderCache->WaitForRenderingComplete(dm);
    }
    DetachWinCtrlIfMatches(win, ctrl);
    for (auto& t : win->Tabs()) {
        if (t->ctrl == ctrl) {
            t->ctrl = nullptr;
        }
    }
    if (gMostRecentlyOpenedDoc == ctrl) {
        gMostRecentlyOpenedDoc = nullptr;
    }
    delete ctrl;
    ctrl = nullptr;
}

// Document is represented as DocController. Replace current DocController (if any) with ctrl
// in current tab.
// meaning of the internal values of LoadArgs:
// isNewWindow : if true then 'win' refers to a newly created window that needs
//   to be resized and placed
// placeWindow : if true then the Window will be moved/sized according
//   to the 'state' information even if the window was already placed
//   before (isNewWindow=false)

static void ReplaceDocumentInCurrentTab(LoadArgs* args, DocController* ctrl, FileState* fs) {
    MainWindow* win = args->win;
    ReportIf(!win);
    if (!win) {
        return;
    }
    if (!IsMainWindowValid(win) || win->isBeingClosed) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !IsWindowTabValid(tab)) {
        SafeDeleteDocController(win, ctrl);
        return;
    }

    // Never load settings from a preexisting state if the user doesn't wish to
    // (unless we're just refreshing the document, i.e. only if state && !state->useDefaultState)
    if (!fs && gGlobalPrefs->rememberStatePerDocument) {
        const char* fn = args->FilePath();
        fs = gFileHistory.FindByPath(fn);
        if (fs) {
            if (fs->windowPos.IsEmpty()) {
                fs->windowPos = gGlobalPrefs->windowPos;
            }
            EnsureAreaVisibility(fs->windowPos);
        }
    }
    if (fs && fs->useDefaultState) {
        fs = nullptr;
    }

    DisplayMode displayMode = gGlobalPrefs->defaultDisplayModeEnum;
    float zoomVirtual = gGlobalPrefs->defaultZoomFloat;
    ScrollState ss(1, -1, -1);
    int rotation = 0;
    const char* path = args->FilePath();
    if (!fs && !args->tabState && !tab->tabState && UsesEbookOpeningDefaults(path)) {
        displayMode = GetDefaultEbookDisplayMode(path);
    }
    // Async font reload has already detached win->ctrl. Preserve the live
    // sidebar even when it differs from the last saved file state.
    bool preserveSidebar = tab->reloadForEbookFontChange;
    bool useSidebarDefault = !fs && !preserveSidebar && !args->tabState && !tab->tabState && !tab->ctrl;
    bool showToc = preserveSidebar ? tab->showToc : DefaultShowTocForPath(path);
    bool showAsFullScreen = WIN_STATE_FULLSCREEN == gGlobalPrefs->windowState;
    int showType = SW_NORMAL;
    if (gGlobalPrefs->windowState == WIN_STATE_MAXIMIZED || showAsFullScreen) {
        showType = SW_MAXIMIZE;
    }

    if (fs) {
        ss.page = fs->pageNo;
        displayMode = DisplayModeFromString(fs->displayMode, DisplayMode::Automatic);
        showAsFullScreen = WIN_STATE_FULLSCREEN == fs->windowState;
        if (fs->windowState == WIN_STATE_NORMAL) {
            showType = SW_NORMAL;
        } else if (fs->windowState == WIN_STATE_MAXIMIZED || showAsFullScreen) {
            showType = SW_MAXIMIZE;
        } else if (fs->windowState == WIN_STATE_MINIMIZED) {
            showType = SW_MINIMIZE;
        }
        if (win->presentation) {
            showToc = tab->showTocPresentation;
        } else if (preserveSidebar || (win->ctrl && str::Eq(path, win->ctrl->GetFilePath()))) {
            // Preserve per-tab sidebar visibility across reloads (e.g. theme change).
            showToc = tab->showToc;
        } else {
            showToc = fs->showToc;
            LoadTabSidebarView(tab);
        }
        ParsedColor* bgParsed = GetPrefsColor(fs->bgCol);
        if (bgParsed->parsedOk) {
            tab->bgColor = bgParsed->col;
            tab->bgColorCheckered = (bgParsed->col == kColorUnset);
        }
        ParsedColor* tabColParsed = GetPrefsColor(fs->tabCol);
        if (tabColParsed->parsedOk) {
            tab->tabColor = tabColParsed->col;
        }
        RestoreDisplayFilterForTab(tab, fs);
    } else {
        // No remembered row for this file: wand off. Do not keep the previous book's.
        RestoreDisplayFilterForTab(tab, nullptr);
    }

    AbortFinding(args->win, true);

    // Calib holds a raw engine pointer. Drop it before the old controller dies
    // (reload / file-watcher refresh) so TOC custom-draw cannot use a freed engine.
    if (tab->tocCalib) {
        CloseTocCalibForTab(tab);
        HideTocCalib(win);
    }

    // Overlay entries and selected annotations borrow pointers from the old
    // engine. Clear them before layout can pump WM_PAINT with the new controller.
    EndFreeTextInPlaceEditForTab(tab, true);
    ClearPdfMarkupOverlays(tab);
    tab->selectedAnnotation = nullptr;
    tab->selectedEbookAnnotation = nullptr;
    DocController* prevCtrl = win->ctrl;
    tab->ctrl = ctrl;
    win->ctrl = tab->ctrl;
    ApplyAutoOcrDefaultForTab(tab);
    if (fs) {
        tab->autoOcrOn = fs->autoOcrOn;
    }
    if (gOcrAutoBench) {
        // automation hook: start the all-pages OCR once per process. Saving the
        // searchable PDF reloads the document, which would re-post the command
        // forever if we didn't latch it off.
        static bool gOcrAutoBenchPosted = false;
        if (!gOcrAutoBenchPosted) {
            gOcrAutoBenchPosted = true;
            PostMessage(win->hwndFrame, WM_COMMAND, CmdOcrDocument, 0);
        }
    }
    if (gCopyBenchOutPath) {
        // automation hook: exercise the copy path once per process. Deferred to
        // the message loop so the page layout is finished by the time the
        // select-all runs.
        static bool gCopyBenchPosted = false;
        if (!gCopyBenchPosted) {
            gCopyBenchPosted = true;
            PostMessageW(win->hwndFrame, WM_COPY_BENCH_RUN, 0, 0);
        }
    }
    EngineMupdfSetReflowLoadWhenForeground(tab->GetEngine(), true);

    EngineBase* engine = tab->GetEngine();
    if (engine) {
        engine->hideAnnotations = tab->hideAnnotations;
        float imageZoom = gGlobalPrefs->imageUI.defaultZoomFloat;
        if (engine->kind == kindEngineImage && imageZoom != 0) {
            zoomVirtual = imageZoom;
        }
    }

    bool restoreFontView =
        tab->reloadForEbookFontChange && !tab->reloadOnFocus && IsValidZoom(tab->restoreZoomAfterFontReload);
    if (restoreFontView) {
        displayMode = tab->restoreDisplayModeAfterFontReload;
    }
    if (UsesEbookOpeningDefaults(path) && displayMode == DisplayMode::Automatic) {
        displayMode = GetDefaultEbookDisplayMode(path);
    }

    // ToC items might hold a reference to an Engine, so make sure to
    // delete them before destroying the whole DisplayModel
    // (same for linkOnLastButtonDown)
    ClearTocBox(win);
    ClearMouseState(win);

    // TODO: this crashes with new tabs
    // ReportIf(win->IsAboutWindow() || win->IsDocLoaded() != (win->ctrl != nullptr));
    // TODO: https://code.google.com/p/sumatrapdf/issues/detail?id=1570
    if (win->ctrl) {
        DisplayModel* dm = win->AsFixed();
        if (dm) {
            int dpi = gGlobalPrefs->customScreenDPI;
            if (dpi == 0) {
                dpi = DpiGetForHwnd(win->hwndFrame);
            }
            // clamp saved page only after all pages are known; during progressive
            // reflow loading DisplayModel defers restore until pages are available
            if (win->ctrl->PageCount() > 0 && !EngineIsProgressiveEbookLoading(engine)) {
                int maxPage = win->ctrl->PageCount();
                if (ss.page > maxPage) {
                    ss.page = maxPage;
                    ss.x = -1;
                    ss.y = -1;
                }
            }
            dm->SetInitialViewSettings(displayMode, ss.page, win->GetViewPortSize(), dpi);
            // TODO: also expose Manga Mode for image folders?
            if (tab->GetEngineType() == kindEngineComicBooks || tab->GetEngineType() == kindEngineImageDir) {
                dm->SetDisplayR2L(fs ? fs->displayR2L : gGlobalPrefs->comicBookUI.cbxMangaMode);
            }
            if (prevCtrl && prevCtrl->AsFixed() && str::Eq(win->ctrl->GetFilePath(), prevCtrl->GetFilePath())) {
                gRenderCache->KeepForDisplayModel(prevCtrl->AsFixed(), dm);
                dm->CopyNavHistory(*prevCtrl->AsFixed());
            }
            // tell UI Automation about content change
            if (win->uiaProvider) {
                win->uiaProvider->OnDocumentUnload();
                win->uiaProvider->OnDocumentLoad(dm);
            }
        } else if (win->AsChm()) {
            win->AsChm()->SetParentHwnd(win->hwndCanvas);
            win->ctrl->SetDisplayMode(displayMode);
            ss.page = limitValue(ss.page, 1, win->ctrl->PageCount());
            win->ctrl->GoToPage(ss.page, false);
        } else {
            ReportIf(true);
        }
    } else {
        fs = nullptr;
    }

    if (fs) {
        ReportIf(!win->IsDocLoaded());
        zoomVirtual = ZoomFromString(fs->zoom, kZoomFitPage);
        if (win->ctrl->ValidPageNo(ss.page)) {
            if (kZoomFitContent != zoomVirtual) {
                ss.x = fs->scrollPos.x;
                ss.y = fs->scrollPos.y;
            }
            // else let win->AsFixed()->Relayout() scroll to fit the page (again)
        } else if (win->ctrl->PageCount() > 0 && !EngineIsProgressiveEbookLoading(tab->GetEngine())) {
            ss.page = limitValue(ss.page, 1, win->ctrl->PageCount());
        }
        // else let win->ctrl->GoToPage(ss.page, false) verify the page number
        rotation = fs->rotation;
        if (!preserveSidebar) {
            tab->tocState = *fs->tocState;
        }
    }

    // Relayout before tearing down prevCtrl so WM_PAINT during document swap
    // never calls SetViewPortSize with an invalid zoom.
    if (!fs && engine && zoomVirtual == kZoomFitPage && EngineMupdfFirstPageLooksFixedLayout(engine)) {
        // Hybrid FXL+reflow EPUBs (this 图解 OKR book): Fit Page letterboxes a
        // 1398×2000 cover in a landscape pane. Fit Width fills the reading area.
        zoomVirtual = kZoomFitWidth;
    }
    if (restoreFontView) {
        zoomVirtual = tab->restoreZoomAfterFontReload;
        rotation = tab->restoreRotationAfterFontReload;
    }
    if (win->AsFixed()) {
        win->AsFixed()->Relayout(zoomVirtual, rotation);
    } else if (win && win->ctrl && win->IsDocLoaded()) {
        win->ctrl->SetZoomVirtual(zoomVirtual, nullptr);
    }

    // Annotation rows still point at prevCtrl. SetSidebarVisibility paints
    // after that engine is gone (Ctrl+S save). Drop the rows first.
    if (prevCtrl) {
        ClearAnnotationSidebarForReload(tab);
    }
    SafeDeleteDocController(win, prevCtrl);

#if defined(ENABLE_REDRAW_ON_RELOAD)
    // TODO: why is this needed?
    if (!args->isNewWindow && win->IsDocLoaded()) {
        win->RedrawAll();
    }
#endif

    SetFrameTitleForTab(tab, false);
    UpdateUiForCurrentTab(win);
    StampTabSourceFileTime(tab);

    if (tab->GetEngine()) {
        auto probeFn = MkFunc0<EngineBase>(EngineMupdfScheduleFollowThemeProbe, tab->GetEngine());
        uitask::Post(probeFn, "SchedulePdfThemeProbe");
    }

    if (CanAccessDisk() && tab->GetEngineType() == kindEngineMupdf) {
        ReportIf(!win->AsFixed() || win->AsFixed()->pdfSync);
        path = args->FilePath();
        int res = Synchronizer::Create(path, win->AsFixed()->GetEngine(), &win->AsFixed()->pdfSync);
        // expose SyncTeX in the UI
        if (PDFSYNCERR_SUCCESS == res) {
            gGlobalPrefs->enableTeXEnhancements = true;
        }
    }

    bool shouldPlace = args->isNewWindow || args->placeWindow && fs;
    if (args->noPlaceWindow) {
        shouldPlace = false;
    }
    if (shouldPlace) {
        if (args->isNewWindow && fs && !fs->windowPos.IsEmpty() && showType == SW_NORMAL) {
            // Make sure it doesn't have a position like outside of the screen etc.
            Rect rect = ShiftRectToWorkArea(fs->windowPos);
            // This shouldn't happen until !win.IsAboutWindow(), so that we don't
            // accidentally update gGlobalState with this window's dimensions
            MoveWindow(win->hwndFrame, rect);
        }
        if (args->showWin) {
            if (!IsWindowVisible(win->hwndFrame)) {
                // A hidden startup window still has the standard caption until
                // ShowMainWindow applies the deferred frame change.
                int state = WIN_STATE_NORMAL;
                if (showType == SW_MAXIMIZE) {
                    state = WIN_STATE_MAXIMIZED;
                } else if (showType == SW_MINIMIZE) {
                    state = WIN_STATE_MINIMIZED;
                }
                ShowMainWindow(win, state);
            } else if (!showAsFullScreen) {
                ShowWindow(win->hwndFrame, showType);
            }
        }

#if 0
        // fix https://github.com/sumatrapdfreader/sumatrapdf/issues/5456
        // bad initial layout with RememberOpenedFiles = false
        // it's redundant with LayoutAndFocusOnStartup()

        // Fire deferred SWP_FRAMECHANGED for custom caption so the
        // non-client area is recalculated and the client rect is correct.
        // ShowMainWindow normally does this, but this code path bypasses it.
        if (win->tabsInTitlebar) {
            uint swpFlags = SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOSIZE | SWP_NOMOVE;
            SetWindowPos(win->hwndFrame, nullptr, 0, 0, 0, 0, swpFlags);
        }
#endif

        if (win) {
            UpdateWindow(win->hwndFrame);
        }
        if (args->isNewWindow && win) {
            HwndEnsureVisible(win->hwndFrame);
        }
    }

    // if the window isn't shown and win.canvasRc is still empty, zoom
    // has not been determined yet
    // cf. https://code.google.com/p/sumatrapdf/issues/detail?id=2541
    // ReportIf(win->IsDocLoaded() && args->showWin && win->canvasRc.IsEmpty() && !win->AsChm());

    if (!IsMainWindowValid(win) || win->isBeingClosed) {
        return;
    }
    if (useSidebarDefault && win->IsDocLoaded()) {
        showToc = DefaultSidebarForLoadedTab(tab, path, showToc);
    } else if (win->IsDocLoaded() && !win->presentation) {
        TabState* state = tab->tabState ? tab->tabState : args->tabState;
        if (state) {
            tab->sidebarVisibilityManual = tab->sidebarVisibilityManual || state->sidebarVisibilityManual;
            showToc = state->showToc;
        }
        showToc = ResolveRestoredSidebarVisibility(tab, showToc);
    }
    if (win->IsDocLoaded() && win->ctrl && !win->ctrl->HasToc()) {
        SidebarView saved = (SidebarView)tab->sidebarView;
        if (saved == SidebarView::Bookmarks) {
            if (showToc && SidebarViewAvailable(win, SidebarView::Thumbnails)) {
                tab->sidebarView = (int)SidebarView::Thumbnails;
            } else if (!SidebarViewAvailable(win, SidebarView::Favorites)) {
                showToc = false;
            }
        }
    }
    SetSidebarVisibility(win, showToc, gGlobalPrefs->showFavorites);
    // Sync reload (save-in-place) can attach the model before reflow page
    // counting finishes. Lay out the pages already known so the canvas can scroll.
    if (DisplayModel* dmSync = win->AsFixed()) {
        EngineBase* syncEngine = dmSync->GetEngine();
        if (dmSync->pagesInfo && syncEngine && dmSync->PageCount() < syncEngine->PageCount()) {
            dmSync->OnMorePagesAvailable(true, false);
        }
    }
    // restore scroll state after the canvas size has been restored
    if ((args->showWin || ss.page != 1) && win->AsFixed()) {
        win->AsFixed()->SetScrollState(ss);
    }
    // SetScrollState suppresses nothing, but the TOC tree is often still
    // deferred. If it is already loaded, follow the restored page now.
    if (win->tocVisible && win->tocLoaded && win->ctrl && win->AsFixed() && !win->AsFixed()->hasPendingRestoreScroll) {
        UpdateTocSelection(win, win->ctrl->CurrentPageNo());
    }

    TabsOnChangedDoc(win);

    if (!win->IsDocLoaded()) {
        win->RedrawAll(true);
        return;
    }

    TempStr unsupported = win->ctrl->GetPropertyTemp(kPropUnsupportedFeatures);
    if (unsupported) {
        const char* s = _TRA("This document uses unsupported features (%s) and might not render properly");
        TempStr msg = str::FormatTemp(s, unsupported);
        NotificationCreateArgs nargs;
        nargs.hwndParent = win->hwndCanvas;
        nargs.warning = true;
        nargs.timeoutMs = 0;
        nargs.groupId = kNotifPersistentWarning;
        nargs.msg = msg;
        ShowNotification(nargs);
    }

    // This should only happen after everything else is ready
    if ((args->isNewWindow || args->placeWindow) && args->showWin && showAsFullScreen) {
        EnterFullScreen(win);
    } else {
        win->RedrawAll(false);
    }
    if (!args->isNewWindow && win->presentation && win->ctrl) {
        win->ctrl->SetInPresentation(true);
    }
}

struct FontReloadScrollAnchor {
    ScrollState scroll;
    float inPageScrollRatio = -1.f;
    float zoom = kInvalidZoom;
    DisplayMode displayMode = DisplayMode::Automatic;
    int rotation = 0;
};

static FontReloadScrollAnchor FontReloadScrollFromTab(WindowTab* tab);

static float CaptureInPageScrollRatio(DisplayModel* dm, int page) {
    if (!dm || !dm->ValidPageNo(page)) {
        return -1.f;
    }
    PageInfo* pageInfo = dm->GetPageInfo(page);
    if (!pageInfo || pageInfo->pos.dy <= 0) {
        return -1.f;
    }
    float pageTop = (float)(pageInfo->pos.y - dm->windowMargin.top);
    float viewCenter = dm->viewPort.y + dm->viewPort.dy * 0.5f;
    return limitValue((viewCenter - pageTop) / (float)pageInfo->pos.dy, 0.f, 1.f);
}

static FontReloadScrollAnchor CaptureFontReloadScroll(WindowTab* tab) {
    FontReloadScrollAnchor anchor{};
    DisplayModel* dm = tab ? tab->AsFixed() : nullptr;
    if (!dm) {
        return anchor;
    }
    if (tab->holdPaintForFontReload && IsValidZoom(tab->restoreZoomAfterFontReload)) {
        return FontReloadScrollFromTab(tab);
    }
    anchor.zoom = dm->GetZoomVirtual();
    anchor.displayMode = dm->GetDisplayMode();
    anchor.rotation = dm->rotation;
    anchor.scroll = dm->GetScrollState();
    if (!IsContinuous(dm->GetDisplayMode())) {
        int page = anchor.scroll.page;
        if (dm->ValidPageNo(page)) {
            anchor.inPageScrollRatio = CaptureInPageScrollRatio(dm, page);
        }
        return anchor;
    }
    int page = dm->CurrentPageNo();
    if (!dm->ValidPageNo(page)) {
        page = anchor.scroll.page;
    }
    if (!dm->ValidPageNo(page)) {
        return anchor;
    }
    anchor.scroll.page = page;
    anchor.inPageScrollRatio = CaptureInPageScrollRatio(dm, page);
    return anchor;
}

static void SaveTabFontReloadScroll(WindowTab* tab, const FontReloadScrollAnchor& anchor, bool fontSizeChange = false) {
    if (!tab) {
        return;
    }
    CaptureFontReloadAnchor(tab);
    tab->restoreZoomAfterFontReload = anchor.zoom;
    tab->restoreDisplayModeAfterFontReload = anchor.displayMode;
    tab->restoreRotationAfterFontReload = anchor.rotation;
    if (anchor.scroll.page >= 1) {
        tab->restorePageAfterFontReload = anchor.scroll.page;
        tab->restoreScrollXAfterFontReload = anchor.scroll.x;
        tab->restoreScrollYAfterFontReload = anchor.scroll.y;
        tab->restoreInPageScrollRatioAfterFontReload = anchor.inPageScrollRatio;
    }
    // Font-family work is a superset of a size-only relayout. Once a hidden tab
    // has a family change pending, a later A+/A- must not downgrade it.
    if (!tab->reloadForEbookFontChange || !fontSizeChange) {
        tab->reloadForEbookFontSizeChange = fontSizeChange;
    }
    tab->reloadForEbookFontChange = true;
}

static FontReloadScrollAnchor FontReloadScrollFromTab(WindowTab* tab) {
    FontReloadScrollAnchor anchor{};
    if (!tab || tab->restorePageAfterFontReload < 1) {
        anchor.scroll = ScrollState(1, -1, -1);
        return anchor;
    }
    anchor.scroll = ScrollState(tab->restorePageAfterFontReload, tab->restoreScrollXAfterFontReload,
                                tab->restoreScrollYAfterFontReload);
    anchor.inPageScrollRatio = tab->restoreInPageScrollRatioAfterFontReload;
    anchor.zoom = tab->restoreZoomAfterFontReload;
    anchor.displayMode = tab->restoreDisplayModeAfterFontReload;
    anchor.rotation = tab->restoreRotationAfterFontReload;
    return anchor;
}

static void ClearTabFontReloadScroll(WindowTab* tab) {
    if (!tab) {
        return;
    }
    tab->reloadForEbookFontChange = false;
    tab->reloadForEbookFontSizeChange = false;
    tab->restorePageAfterFontReload = 0;
    tab->restoreScrollXAfterFontReload = -1;
    tab->restoreScrollYAfterFontReload = -1;
    tab->restoreInPageScrollRatioAfterFontReload = -1.f;
    tab->restoreZoomAfterFontReload = kInvalidZoom;
    tab->restoreDisplayModeAfterFontReload = DisplayMode::Automatic;
    tab->restoreRotationAfterFontReload = 0;
    str::FreePtr(&tab->fontReloadAnchor);
    tab->fontReloadChapter = -1;
    tab->fontReloadAnchorPage = 0;
    tab->fontReloadAnchorRect = RectF();
    tab->holdPaintForFontReload = false;
}

static bool FontReloadSkipChar(WCHAR c) {
    return c == L' ' || c == L'\t' || c == L'\n' || c == L'\r' || c == 0x00A0 || c == 0x3000 || c == 0x00AD ||
           c == 0x200B;
}

// Whitespace-stripped text of the first line that meets the viewport, plus
// enough of the following lines to make the phrase unique after a reflow.
static char* CaptureViewportFirstLineUtf8(DisplayModel* dm, int* chapterOut, int* lineInset) {
    *lineInset = 0;
    if (chapterOut) {
        *chapterOut = -1;
    }
    if (!dm || !dm->engine) {
        return nullptr;
    }
    int page = dm->FirstVisiblePageNo();
    if (!dm->ValidPageNo(page)) {
        page = dm->CurrentPageNo();
    }
    if (!dm->ValidPageNo(page)) {
        return nullptr;
    }
    WCHAR buf[80];
    int n = 0;
    int meaningful = 0;
    // CvtToScreen is already in canvas-window coordinates.
    Rect viewport(Point(), dm->viewPort.Size());
    int lastPage = std::min(page + 1, dm->PageCount());
    for (int pageNo = page; pageNo <= lastPage && meaningful < 32; pageNo++) {
        int textLen = 0;
        Rect* coords = nullptr;
        const WCHAR* text = dm->engine->GetTextForPage(pageNo, &textLen, &coords);
        if (!text || textLen <= 0 || !coords) {
            continue;
        }
        for (int i = 0; i < textLen && meaningful < 32; i++) {
            WCHAR c = text[i];
            if (FontReloadSkipChar(c)) {
                continue;
            }
            RectF glyph = ToRectF(coords[i]).Intersect(dm->PageMediaBox(pageNo));
            if (glyph.IsEmpty()) {
                continue;
            }
            if (n == 0) {
                // Text extraction can include glyphs clipped by the EPUB page.
                // Pick an actually visible glyph, not a union spanning hidden
                // lines or the blank gap between two pages.
                Rect visible = dm->CvtToScreen(pageNo, glyph).Intersect(viewport);
                if (visible.IsEmpty() || visible.dy <= 1) {
                    continue;
                }
                if (IsContinuous(dm->GetDisplayMode())) {
                    *lineInset = std::max(0, visible.y - dm->windowMargin.top);
                }
                int chapter = -1;
                int chapterStart = 0;
                if (chapterOut && EngineMupdfGetReflowPageChapter(dm->engine, pageNo, &chapter, &chapterStart)) {
                    *chapterOut = chapter;
                }
            }
            buf[n++] = c;
            meaningful++;
        }
        // Keep the anchor within its chapter, even at a chapter/page boundary.
        if (meaningful >= 4) {
            break;
        }
    }
    if (meaningful < 4) {
        return nullptr;
    }
    buf[n] = 0;
    return str::Dup(ToUtf8Temp(buf));
}

static void CaptureFontReloadAnchor(WindowTab* tab) {
    if (!tab || !str::IsEmpty(tab->fontReloadAnchor)) {
        return;
    }
    DisplayModel* dm = tab->AsFixed();
    if (dm && tab->lastFontReloadAnchor) {
        ScrollState scroll = dm->GetScrollState();
        if (scroll.page == tab->lastFontReloadPage && scroll.x == tab->lastFontReloadX &&
            scroll.y == tab->lastFontReloadY && dm->GetZoomVirtual() == tab->lastFontReloadZoom &&
            dm->GetDisplayMode() == tab->lastFontReloadDisplayMode) {
            tab->fontReloadAnchor = str::Dup(tab->lastFontReloadAnchor);
            tab->fontReloadChapter = tab->lastFontReloadChapter;
            return;
        }
        // Navigation or a view change starts a new reading anchor.
        str::FreePtr(&tab->lastFontReloadAnchor);
    }
    int chapter = -1;
    char* anchor = CaptureViewportFirstLineUtf8(dm, &chapter, &tab->fontReloadLineInset);
    if (!anchor) {
        return;
    }
    tab->fontReloadAnchor = anchor;
    tab->fontReloadChapter = chapter;
    logf("EpubFontAnchor captured chapter=%d page=%d viewY=%d text=%s\n", chapter, dm ? dm->CurrentPageNo() : 0,
         dm ? dm->viewPort.y : 0, anchor);
}

// Scroll so the captured line sits at the top of the viewport. Returns false
// when the chapter is not laid out yet and the caller should try again.
struct FontReloadGlyph {
    int page;
    RectF rect;
};

static bool FindFontReloadAnchorGlyph(DisplayModel* dm, const char* anchor, int* page, RectF* rect) {
    Vec<WCHAR> normalized;
    Vec<FontReloadGlyph> glyphs;
    int last = std::min(*page + 2, dm->engine->PageCount());
    for (int candidate = *page; candidate <= last; candidate++) {
        int len = 0;
        Rect* coords = nullptr;
        const WCHAR* text = dm->engine->GetTextForPage(candidate, &len, &coords);
        if (!text || !coords) {
            continue;
        }
        RectF media = dm->PageMediaBox(candidate);
        for (int i = 0; i < len; i++) {
            RectF glyph = ToRectF(coords[i]).Intersect(media);
            if (FontReloadSkipChar(text[i]) || glyph.IsEmpty()) {
                continue;
            }
            normalized.Append(text[i]);
            glyphs.Append(FontReloadGlyph{candidate, glyph});
        }
    }
    normalized.Append(0);
    const WCHAR* hit = wcsstr(normalized.els, ToWStrTemp(anchor));
    if (!hit) {
        return false;
    }
    FontReloadGlyph glyph = glyphs[(int)(hit - normalized.els)];
    *page = glyph.page;
    *rect = glyph.rect;
    return true;
}

static bool TryPlaceFontReloadAnchor(WindowTab* tab, DisplayModel* dm) {
    if (!tab || !dm || !dm->engine || str::IsEmpty(tab->fontReloadAnchor)) {
        return false;
    }
    if (tab->fontReloadChapter >= 0) {
        if (tab->fontReloadAnchorPage == 0) {
            int found = EngineMupdfFindReflowAnchor(dm->engine, tab->fontReloadChapter, tab->fontReloadAnchor,
                                                    &tab->fontReloadAnchorPage, &tab->fontReloadAnchorRect);
            if (found < 0) {
                return false;
            }
            if (found == 0) {
                // Unsupported text (e.g. image-only pages) keeps the existing
                // structured-text fallback. Don't retry the HTML search.
                tab->fontReloadAnchorPage = -1;
            }
        }
        if (tab->fontReloadAnchorPage > 0) {
            int pageNo = tab->fontReloadAnchorPage;
            // The target is already counted by the engine. Reach it directly
            // instead of holding the old frame through every UI layout batch.
            // Leave enough laid-out canvas below the anchor for a full viewport.
            // Otherwise GoToPage clamps the requested offset at the temporary
            // end of the progressive layout and keeps that wrong offset later.
            int layoutThrough =
                IsContinuous(dm->GetDisplayMode()) ? std::min(pageNo + 2, dm->engine->PageCount()) : pageNo;
            dm->EnsureReflowLayoutForPage(layoutThrough);
            if (!dm->ValidPageNo(pageNo) || (dm->reflowLayoutValidUpto > 0 && pageNo > dm->reflowLayoutValidUpto)) {
                return false;
            }
            // HTML flow coordinates can precede the actual glyph after a word
            // has been split across lines/pages (notably Chinese text). Refine
            // the fast chapter lookup using the located page and its neighbors;
            // the phrase can cross a newly created page boundary.
            FindFontReloadAnchorGlyph(dm, tab->fontReloadAnchor, &pageNo, &tab->fontReloadAnchorRect);
            tab->fontReloadAnchorPage = pageNo;
            if (IsContinuous(dm->GetDisplayMode())) {
                dm->EnsureReflowLayoutForPage(std::min(pageNo + 2, dm->engine->PageCount()));
            }
            Point screen = dm->CvtToScreen(pageNo, tab->fontReloadAnchorRect.TL());
            PageInfo* pi = dm->GetPageInfo(pageNo);
            int scrollY = screen.y - (pi->pos.y - dm->viewPort.y);
            if (!IsContinuous(dm->GetDisplayMode())) {
                scrollY += pi->pos.y - dm->windowMargin.top;
            }
            dm->hasPendingRestoreScroll = false;
            dm->fontReloadInPageRatio = -1.f;
            if (IsContinuous(dm->GetDisplayMode())) {
                scrollY -= std::min(tab->fontReloadLineInset, dm->viewPort.dy / 2);
            }
            dm->GoToPage(pageNo, scrollY, false, -1);
            logf("EpubFontAnchor placed page=%d scrollY=%d viewY=%d text=%s\n", pageNo, scrollY, dm->viewPort.y,
                 tab->fontReloadAnchor);
            return true;
        }
    }
    WCHAR* needle = ToWStrTemp(tab->fontReloadAnchor);
    int needleLen = needle ? (int)str::Len(needle) : 0;
    if (needleLen < 4) {
        str::FreePtr(&tab->fontReloadAnchor);
        return false;
    }

    int startPage = 1;
    int endPage = dm->PageCount();
    bool rangeComplete = dm->engine->kind != kindEngineMobi || !EngineIsProgressiveEbookLoading(dm->engine);
    if (tab->fontReloadChapter >= 0) {
        int chStart = 0;
        int chEnd = 0;
        if (!EngineMupdfGetReflowChapterPageRange(dm->engine, tab->fontReloadChapter, &chStart, &chEnd)) {
            if (EngineIsProgressiveEbookLoading(dm->engine)) {
                return false;
            }
            str::FreePtr(&tab->fontReloadAnchor);
            return false;
        }
        startPage = chStart;
        endPage = chEnd;
        int nextStart = 0;
        int nextEnd = 0;
        rangeComplete =
            EngineMupdfGetReflowChapterPageRange(dm->engine, tab->fontReloadChapter + 1, &nextStart, &nextEnd);
        if (rangeComplete) {
            endPage = nextStart - 1;
        }
    }
    int laidOut = dm->PageCount();
    if (dm->reflowLayoutValidUpto > 0) {
        laidOut = std::min(laidOut, dm->reflowLayoutValidUpto);
    }
    int searchTo = std::min(endPage, laidOut);
    for (int pageNo = startPage; pageNo <= searchTo; pageNo++) {
        int textLen = 0;
        Rect* coords = nullptr;
        const WCHAR* text = dm->engine->GetTextForPage(pageNo, &textLen, &coords);
        if (!text || textLen <= 0 || !coords) {
            continue;
        }
        WCHAR* norm = AllocArray<WCHAR>((size_t)textLen + 1);
        int* map = AllocArray<int>((size_t)textLen);
        int m = 0;
        for (int i = 0; i < textLen; i++) {
            if (FontReloadSkipChar(text[i])) {
                continue;
            }
            norm[m] = text[i];
            map[m] = i;
            m++;
        }
        norm[m] = 0;
        const WCHAR* hit = m >= needleLen ? wcsstr(norm, needle) : nullptr;
        int glyph = hit ? map[(int)(hit - norm)] : -1;
        RectF anchorRect = glyph >= 0 ? ToRectF(coords[glyph]) : RectF();
        // MOBI has no chapter index. A captured line may now straddle pages.
        // Only fetch the next pages if this one ends in a prefix of the line.
        if (!hit && pageNo < searchTo) {
            for (int n = std::min(m, needleLen - 1); n > 0; n--) {
                if (wcsncmp(norm + m - n, needle, n) != 0) continue;
                int candidate = pageNo;
                if (FindFontReloadAnchorGlyph(dm, tab->fontReloadAnchor, &candidate, &anchorRect) &&
                    candidate != pageNo)
                    anchorRect = {};
                break;
            }
        }
        free(norm);
        free(map);
        if (anchorRect.IsEmpty()) {
            continue;
        }
        if (dm->reflowLayoutValidUpto > 0 && pageNo > dm->reflowLayoutValidUpto) {
            return false;
        }
        Point screen = dm->CvtToScreen(pageNo, anchorRect.TL());
        PageInfo* pi = dm->GetPageInfo(pageNo);
        if (!pi) {
            continue;
        }
        // Continuous mode adds the page origin and clamps the final canvas offset.
        int pageLocalY = screen.y - (pi->pos.y - dm->viewPort.y);
        int scrollY = pageLocalY;
        if (!IsContinuous(dm->GetDisplayMode())) {
            scrollY = pageLocalY + pi->pos.y - dm->windowMargin.top;
        }
        scrollY = IsContinuous(dm->GetDisplayMode()) ? scrollY - std::min(tab->fontReloadLineInset, dm->viewPort.dy / 2)
                                                     : std::max(0, scrollY);
        dm->hasPendingRestoreScroll = false;
        dm->fontReloadInPageRatio = -1.f;
        dm->GoToPage(pageNo, scrollY, false, -1);
        return true;
    }
    if (!rangeComplete && EngineIsProgressiveEbookLoading(dm->engine)) {
        return false;
    }
    if (searchTo < endPage) {
        return false;
    }
    str::FreePtr(&tab->fontReloadAnchor);
    return false;
}

static void ApplyFontReloadScroll(MainWindow* win, DisplayModel* dm, const FontReloadScrollAnchor& anchor);

static void FinishFontReloadPlacement(MainWindow* win, WindowTab* tab, DisplayModel* dm) {
    if (!tab) {
        return;
    }
    bool placed = TryPlaceFontReloadAnchor(tab, dm);
    if (!placed && tab->fontReloadAnchor) {
        return;
    }
    if (!placed && dm) {
        ApplyFontReloadScroll(win, dm, FontReloadScrollFromTab(tab));
        if (dm->hasPendingRestoreScroll) {
            return;
        }
    }
    if (placed && dm && tab->fontReloadAnchor) {
        str::ReplaceWithCopy(&tab->lastFontReloadAnchor, tab->fontReloadAnchor);
        tab->lastFontReloadChapter = tab->fontReloadChapter;
        ScrollState scroll = dm->GetScrollState();
        tab->lastFontReloadPage = scroll.page;
        tab->lastFontReloadX = scroll.x;
        tab->lastFontReloadY = scroll.y;
        tab->lastFontReloadZoom = dm->GetZoomVirtual();
        tab->lastFontReloadDisplayMode = dm->GetDisplayMode();
    }
    tab->holdPaintForFontReload = false;
    UpdateEbookFontReloadProgress(tab, 90);
    ClearTabFontReloadScroll(tab);
    if (dm && win && tab == win->CurrentTab()) {
        dm->RepaintDisplay();
    }
}

// Exercise the real reading model without creating a desktop window. This is
// opt-in through the existing EPUB benchmark, and works on a locked desktop.
bool RunEpubFontPositionRegression(const char* path) {
    struct ModelCallback : DocControllerCallback {
        void PageNoChanged(DocController*, int) override {}
        void ZoomChanged(DocController*, float) override {}
        void GotoLink(IPageDestination*) override {}
        void Repaint() override {}
        void UpdateScrollbars(Size) override {}
        void RequestRendering(int, bool) override {}
        bool IsRenderCached(int) override { return true; }
        void CleanUp(DisplayModel*) override {}
        void RenderThumbnail(DisplayModel*, Size, const OnBitmapRendered*) override {}
        void FocusFrame(bool) override {}
        void SaveDownload(const char*, const ByteSlice&) override {}
    } callback;
    float originalSize = gGlobalPrefs->eBookUI.fontSize;
    defer {
        gGlobalPrefs->eBookUI.fontSize = originalSize;
    };
    bool allPassed = true;
    for (int scenario = 0; scenario < 6; scenario++) {
        gGlobalPrefs->eBookUI.fontSize = 14;
        EngineBase* engine = CreateEngineFromFile(path, nullptr, true);
        if (!engine) {
            return false;
        }
        EngineMupdfSetReflowLoadWhenForeground(engine, true);
        DWORD waitStart = GetTickCount();
        while (EngineIsProgressiveEbookLoading(engine) && GetTickCount() - waitStart < 120000) {
            Sleep(1);
        }
        if (EngineIsProgressiveEbookLoading(engine)) {
            SafeEngineRelease(&engine);
            return false;
        }
        WindowTab tab(nullptr);
        tab.ctrl = new DisplayModel(engine, &callback);
        DisplayModel* dm = tab.AsFixed();
        DisplayMode mode = scenario < 4 ? DisplayMode::Continuous : DisplayMode::SinglePage;
        float zoom = scenario < 4 ? kZoomFitWidth : kZoomFitPage;
        Size viewport(600, 850);
        dm->SetInitialViewSettings(mode, 1, viewport, 120);
        dm->Relayout(zoom, 0);
        int samples[] = {18, 22, engine->PageCount() / 2, engine->PageCount() * 9 / 10, 18, 22};
        int sample = std::min(samples[scenario], engine->PageCount());
        dm->EnsureReflowLayoutForPage(std::min(sample + 2, engine->PageCount()));
        int offset = scenario < 4 ? dm->GetPageInfo(sample)->pos.dy * 3 / 5 : 0;
        dm->GoToPage(sample, offset, false, -1);
        CaptureFontReloadAnchor(&tab);
        if (!tab.fontReloadAnchor) {
            return false;
        }
        AutoFreeStr expected(str::Dup(tab.fontReloadAnchor));
        int sizes[] = {16, 14, 18, 12, 16, 14};
        for (int step = 0; step < (int)dimof(sizes); step++) {
            if (step == 3) {
                int next = std::min(dm->CurrentPageNo() + 1, dm->PageCount());
                dm->EnsureReflowLayoutForPage(std::min(next + 2, dm->engine->PageCount()));
                dm->GoToPage(next, IsContinuous(mode) ? dm->GetPageInfo(next)->pos.dy / 3 : 0, false, -1);
                CaptureFontReloadAnchor(&tab);
                expected.Set(str::Dup(tab.fontReloadAnchor));
            } else {
                CaptureFontReloadAnchor(&tab);
            }
            bool capturedSame = str::Eq(expected, tab.fontReloadAnchor);
            delete tab.ctrl;
            tab.ctrl = nullptr;
            gGlobalPrefs->eBookUI.fontSize = (float)sizes[step];
            engine = CreateEngineFromFile(path, nullptr, true);
            if (!engine) {
                return false;
            }
            EngineMupdfSetReflowLoadWhenForeground(engine, true);
            tab.ctrl = new DisplayModel(engine, &callback);
            dm = tab.AsFixed();
            dm->SetInitialViewSettings(mode, 1, viewport, 120);
            dm->Relayout(zoom, 0);
            tab.fontReloadAnchorPage = 0;
            tab.holdPaintForFontReload = true;
            waitStart = GetTickCount();
            while (tab.holdPaintForFontReload && GetTickCount() - waitStart < 120000) {
                if (dm->hasPendingRestoreScroll) {
                    dm->OnMorePagesAvailable(true);
                } else {
                    dm->OnMorePagesAvailablePreservingScroll(true);
                }
                FinishFontReloadPlacement(nullptr, &tab, dm);
                Sleep(1);
            }
            for (int phase = 0; phase < 2; phase++) {
                if (phase == 1) {
                    waitStart = GetTickCount();
                    while (EngineIsProgressiveEbookLoading(engine) && GetTickCount() - waitStart < 120000) {
                        dm->OnMorePagesAvailablePreservingScroll(true);
                        Sleep(1);
                    }
                    dm->OnMorePagesAvailablePreservingScroll(true, true);
                }
                bool visible = false, atTop = false;
                int screenY = -9999;
                AutoFreeWStr needle(str::Dup(ToWStrTemp(expected)));
                int firstPage = dm->FirstVisiblePageNo();
                Vec<WCHAR> readingText;
                Vec<Rect> screenGlyphs;
                for (int pageNo = firstPage; pageNo <= std::min(firstPage + 2, dm->PageCount()); pageNo++) {
                    int len = 0;
                    Rect* coords = nullptr;
                    const WCHAR* text = engine->GetTextForPage(pageNo, &len, &coords);
                    if (!text || !coords) {
                        continue;
                    }
                    for (int i = 0; i < len; i++) {
                        RectF glyph = ToRectF(coords[i]).Intersect(dm->PageMediaBox(pageNo));
                        if (!FontReloadSkipChar(text[i]) && !glyph.IsEmpty()) {
                            readingText.Append(text[i]);
                            screenGlyphs.Append(dm->CvtToScreen(pageNo, glyph));
                        }
                    }
                }
                readingText.Append(0);
                const WCHAR* hit = wcsstr(readingText.els, needle);
                if (hit) {
                    Rect screen = screenGlyphs[(int)(hit - readingText.els)];
                    visible = !screen.Intersect(Rect(Point(), dm->viewPort.Size())).IsEmpty();
                    atTop = visible && screen.y >= -screen.dy && screen.y <= dm->windowMargin.top + screen.dy * 2 + 8;
                    screenY = screen.y;
                }
                bool modeKept = dm->GetDisplayMode() == mode && dm->GetZoomVirtual() == zoom;
                bool cacheKept = str::Eq(expected, tab.lastFontReloadAnchor);
                bool passed = capturedSame && modeKept && cacheKept && visible && (!IsContinuous(mode) || atTop) &&
                              !tab.holdPaintForFontReload && !dm->hasPendingRestoreScroll &&
                              (phase == 0 || !EngineIsProgressiveEbookLoading(engine));
                allPassed = allPassed && passed;
                EpubPerfLogEmit("font_position",
                                str::FormatTemp("\"scenario\":%d,\"step\":%d,\"phase\":%d,\"size\":%d,"
                                                "\"page\":%d,\"screen_y\":%d,\"captured_same\":%s,"
                                                "\"visible\":%s,\"at_top\":%s,\"mode_kept\":%s,"
                                                "\"cache_kept\":%s,\"passed\":%s",
                                                scenario, step, phase, sizes[step], dm->CurrentPageNo(), screenY,
                                                capturedSame ? "true" : "false", visible ? "true" : "false",
                                                atTop ? "true" : "false", modeKept ? "true" : "false",
                                                cacheKept ? "true" : "false", passed ? "true" : "false"));
            }
        }
    }
    return allPassed;
}

static void ApplyFontReloadScroll(MainWindow* win, DisplayModel* dm, const FontReloadScrollAnchor& anchor) {
    (void)win;
    if (!dm || anchor.scroll.page < 1) {
        return;
    }
    if (IsContinuous(dm->GetDisplayMode()) && anchor.inPageScrollRatio >= 0) {
        dm->pendingRestoreScroll = ScrollState(anchor.scroll.page, -1, -1);
        dm->hasPendingRestoreScroll = true;
        dm->fontReloadInPageRatio = anchor.inPageScrollRatio;
        dm->TryApplyPendingRestoreScroll();
        return;
    }
    dm->SetScrollState(anchor.scroll);
}

static bool ShouldReloadForThemeChange(WindowTab* tab);
static bool IsReflowableEbookEngine(EngineBase* engine);
static bool TabNeedsReflowThemeApply(WindowTab* tab);
static void StampTabReflowThemeEpoch(WindowTab* tab);
static void BumpReflowThemeEpoch();
static void ApplyThemeChangeToTab(MainWindow* win, WindowTab* tab, bool updateUi = true);
static void ScheduleReflowThemeRetry(MainWindow* win, WindowTab* tab);
static void CancelReflowThemeRetry(MainWindow* win);
static void ApplyFontChangeToTab(MainWindow* win, WindowTab* tab, const FontReloadScrollAnchor& anchor,
                                 bool showLayoutUi = false, bool fontSizeChange = false);
static void ApplyEbookFontSizeChangeToTab(MainWindow* win, WindowTab* tab,
                                          const FontReloadScrollAnchor* savedAnchor = nullptr);

static int gEbookFontLayoutUiDepth = 0;
static NotificationWnd* gEbookFontLayoutNotif = nullptr;
static HCURSOR gEbookFontLayoutOldCursor = nullptr;
static const char* gEbookFontLayoutMsg = nullptr;
static bool gEbookFontLayoutShowsChapters = false;

static void OnEbookFontLayoutRelayoutProgress(int percent, void*) {
    if (!gEbookFontLayoutNotif || !gEbookFontLayoutMsg) {
        return;
    }
    UpdateNotificationProgress(gEbookFontLayoutNotif, gEbookFontLayoutMsg, percent);
}

static void OnEbookFontLayoutChapterProgress(int chaptersDone, int chapterTotal, void*) {
    if (!gEbookFontLayoutNotif || !gEbookFontLayoutMsg || chapterTotal <= 0) {
        return;
    }
    int perc = 10 + CalcPerc(chaptersDone, chapterTotal) * 85 / 100;
    const char* msg = gEbookFontLayoutMsg;
    if (gEbookFontLayoutShowsChapters) {
        msg = str::FormatTemp(_TRA("Adjusting ebook layout… chapter %d / %d"), chaptersDone, chapterTotal);
    }
    UpdateNotificationProgress(gEbookFontLayoutNotif, msg, perc);
}

static void BeginEbookFontLayoutUi(MainWindow* win, const char* msg, bool showChapterProgress) {
    if (!win || !win->hwndCanvas || !msg) {
        return;
    }
    if (gEbookFontLayoutUiDepth++ > 0) {
        return;
    }
    gEbookFontLayoutMsg = msg;
    gEbookFontLayoutShowsChapters = showChapterProgress;
    RemoveNotificationsForGroup(win->hwndCanvas, kNotifEbookFontLayout);
    NotificationCreateArgs nargs;
    nargs.hwndParent = win->hwndCanvas;
    nargs.groupId = kNotifEbookFontLayout;
    nargs.font = GetAppFontForHwnd(win->hwndCanvas);
    nargs.msg = msg;
    gEbookFontLayoutNotif = ShowNotification(nargs);
    if (gEbookFontLayoutNotif) {
        UpdateNotificationProgress(gEbookFontLayoutNotif, msg, 0);
    }
    gEbookFontLayoutOldCursor = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    EngineMupdfSetRelayoutProgressCb(OnEbookFontLayoutRelayoutProgress, nullptr);
    EngineMupdfSetThemeRecountProgressCb(OnEbookFontLayoutChapterProgress, nullptr);
}

static void EndEbookFontLayoutUi() {
    if (gEbookFontLayoutUiDepth <= 0) {
        return;
    }
    if (--gEbookFontLayoutUiDepth > 0) {
        return;
    }
    EngineMupdfSetRelayoutProgressCb(nullptr, nullptr);
    EngineMupdfSetThemeRecountProgressCb(nullptr, nullptr);
    if (gEbookFontLayoutNotif) {
        if (gEbookFontLayoutMsg) {
            UpdateNotificationProgress(gEbookFontLayoutNotif, gEbookFontLayoutMsg, 100);
        }
        RemoveNotification(gEbookFontLayoutNotif);
        gEbookFontLayoutNotif = nullptr;
    }
    if (gEbookFontLayoutOldCursor) {
        SetCursor(gEbookFontLayoutOldCursor);
        gEbookFontLayoutOldCursor = nullptr;
    }
    gEbookFontLayoutMsg = nullptr;
    gEbookFontLayoutShowsChapters = false;
}

static bool IsEbookFontAsyncReload(WindowTab* tab) {
    return tab && tab->reloadForEbookFontChange && !tab->reloadOnFocus;
}

static void UpdateEbookFontReloadProgress(WindowTab* tab, int percent) {
    if (!tab || !tab->fontReloadProgressPending) {
        return;
    }
    int next = std::max(tab->fontReloadProgress, limitValue(percent, 0, 100));
    if (next == tab->fontReloadProgress) {
        return;
    }
    tab->fontReloadProgress = next;
    logf("EpubFontProgress percent=%d holding=%d\n", next, tab->holdPaintForFontReload);
    if (tab->fontReloadProgressNotif) {
        UpdateNotificationProgress(tab->fontReloadProgressNotif, _TRA("Applying ebook font, reformatting pages…"),
                                   tab->fontReloadProgress);
    }
}

void NotifyEbookFontViewportPainted(MainWindow* win, bool rendered, bool failed) {
    WindowTab* tab = win ? win->CurrentTab() : nullptr;
    if (!tab || !tab->fontReloadProgressPending || tab->holdPaintForFontReload || tab->asyncLoadPending ||
        tab->reloadForEbookFontChange) {
        return;
    }
    if (!failed) {
        UpdateEbookFontReloadProgress(tab, rendered ? 100 : 95);
    }
    if (rendered || failed) {
        tab->fontReloadProgressPending = false;
        RemoveNotification(tab->fontReloadProgressNotif);
        tab->fontReloadProgressNotif = nullptr;
    }
}

// Chapter counting can finish without another progress event, leaving
// holdPaintForFontReload set. The canvas then keeps the old frame and the
// banner never reaches the paint that dismisses it. A later viewport change
// (TOC splitter) relayouts the new pages and happens to unstick that.
// Once loading is done, lay out the known pages and present the new size.
static void PresentFinishedEbookFontReload(MainWindow* win, WindowTab* tab, DisplayModel* dm) {
    if (!tab || !tab->holdPaintForFontReload || tab->asyncLoadPending || !dm || !dm->engine) {
        return;
    }
    if (EngineIsProgressiveEbookLoading(dm->engine) || !dm->pagesInfo) {
        return;
    }
    // Scrollbar updates during layout can re-enter through WM_SIZE.
    static bool presenting = false;
    if (presenting) {
        return;
    }
    presenting = true;
    defer {
        presenting = false;
    };
    bool pagesBehind = dm->pagesInfoCount < dm->engine->PageCount();
    bool layoutBehind =
        dm->pagesInfo && dm->reflowLayoutValidUpto > 0 && dm->reflowLayoutValidUpto < dm->pagesInfoCount;
    if (pagesBehind) {
        dm->OnMorePagesAvailable(true, true);
    } else if (layoutBehind) {
        dm->Relayout(dm->GetZoomVirtual(), dm->rotation);
    }
    bool wasHolding = tab->holdPaintForFontReload;
    FinishFontReloadPlacement(win, tab, dm);
    if (tab->holdPaintForFontReload) {
        // The saved line is not in the finished book. Show the new size at the
        // saved scroll instead of keeping the previous frame on screen.
        logf("EpubFontReload drop anchor after finished layout page=%d validUpto=%d\n", tab->restorePageAfterFontReload,
             dm->reflowLayoutValidUpto);
        str::FreePtr(&tab->fontReloadAnchor);
        tab->fontReloadAnchorPage = 0;
        dm->hasPendingRestoreScroll = false;
        dm->fontReloadInPageRatio = -1.f;
        FinishFontReloadPlacement(win, tab, dm);
    }
    if (tab->holdPaintForFontReload) {
        dm->hasPendingRestoreScroll = false;
        dm->fontReloadInPageRatio = -1.f;
        tab->holdPaintForFontReload = false;
        UpdateEbookFontReloadProgress(tab, 90);
        ClearTabFontReloadScroll(tab);
        if (win && tab == win->CurrentTab()) {
            dm->RepaintDisplay();
        }
    }
    if (wasHolding && !tab->holdPaintForFontReload) {
        RemapAnchorsAfterReflow(tab, win);
    }
}

static int ReadestDisplayDpi(MainWindow* win, DisplayModel* dm) {
    if (dm && dm->GetEngine() && dm->dpiFactor > 0) {
        int dpi = (int)(dm->dpiFactor * dm->GetEngine()->GetFileDPI() + 0.5f);
        if (dpi >= 36) {
            return dpi;
        }
    }
    int dpi = 0;
    if (gGlobalPrefs && gGlobalPrefs->customScreenDPI > 0) {
        dpi = gGlobalPrefs->customScreenDPI;
    } else if (win && win->hwndFrame) {
        // Same HWND SetInitialViewSettings uses, so the open layout and the
        // later fit use one DPI.
        dpi = DpiGetForHwnd(win->hwndFrame);
    } else if (win && win->hwndCanvas) {
        dpi = DpiGetForHwnd(win->hwndCanvas);
    }
    return dpi >= 36 ? dpi : 96;
}

// One column is flush to the window (fit-width). Two columns keep the window margin
// and the gap between the pages. The result is what both the first layout and a
// later resize must use, so opening a book does not paginate twice.
static bool MeasureReadestEbookPage(MainWindow* win, DisplayModel* dm, bool followWidth, DisplayMode mode, int* areaW,
                                    int* areaH, int* columns, int* gap) {
    if (!win || !areaW || !areaH || !columns || !gap) {
        return false;
    }
    int outerW = 0;
    int outerH = 0;
    WindowMargin em{};
    int spacingDx = 0;
    if (dm && dm->totalViewPortSize.dy > 0) {
        outerW = dm->totalViewPortSize.dx;
        outerH = dm->totalViewPortSize.dy;
        em = dm->windowMargin;
        spacingDx = dm->pageSpacing.dx;
        if (dm->PageCount() > 1 && !dm->InPresentation() && gGlobalPrefs && !ScrollbarsAreHidden() &&
            (UsesPageScrollbar(mode, dm->zoomVirtual, gGlobalPrefs->scrollbarInSinglePage) ||
             (IsContinuous(mode) && (dm->zoomVirtual == kZoomFitWidth || dm->zoomVirtual == kZoomFitPage)))) {
            outerW = std::max(1, outerW - GetSystemMetrics(SM_CXVSCROLL));
        }
    } else {
        Size view = win->GetViewPortSize();
        outerW = view.dx;
        outerH = view.dy;
        if (gGlobalPrefs) {
            em = gGlobalPrefs->fixedPageUI.windowMargin;
            spacingDx = gGlobalPrefs->fixedPageUI.pageSpacing.dx;
        }
    }
    int insetW = outerW - em.left - em.right;
    int insetH = outerH - em.top - em.bottom;
    int dpi = ReadestDisplayDpi(win, dm);
    int cols = IsSingle(mode) ? 1 : 2;
    if (followWidth) {
        cols = EbookReadestColumnCount(std::max(insetW, 1), dpi);
    }
    *columns = cols;
    *areaW = (dm && cols == 1 && dm->zoomVirtual == kZoomFitWidth) ? outerW : insetW;
    *areaH = insetH;
    *gap = cols > 1 ? spacingDx : 0;
    return true;
}

static void RememberReadestOpeningPage(MainWindow* win, const char* path) {
    if (!win || !gGlobalPrefs) {
        return;
    }
    bool followWidth = gGlobalPrefs->eBookUI.openEpubInContinuousFacing;
    DisplayMode opening = path ? GetDefaultEbookDisplayMode(path) : DisplayMode::ContinuousFacing;
    int areaW = 0;
    int areaH = 0;
    int columns = 1;
    int gap = 0;
    if (!MeasureReadestEbookPage(win, nullptr, followWidth, opening, &areaW, &areaH, &columns, &gap)) {
        return;
    }
    EbookReadestPageCss page;
    if (EbookReadestPageFromViewport(areaW, areaH, columns, gap, ReadestDisplayDpi(win, nullptr), &page)) {
        EbookReadestPageRemember(page);
    }
}

static void HoldReadAloudAcrossFontReload(MainWindow* win, WindowTab* tab);

void ApplyReadestEbookPage(MainWindow* win) {
    if (!win || gApplyingReadestPage || win->changingEbookFitPreset) {
        return;
    }
    if (win->inSizeMove || win->pdfSplitDividerDragging || IsSidebarSplitterLiveDrag()) {
        return;
    }
    if (win->presentation != PM_DISABLED) {
        return;
    }
    gApplyingReadestPage = true;
    defer {
        gApplyingReadestPage = false;
    };

    DisplayModel* dm = win->AsFixed();
    if (!dm || !dm->GetEngine() || dm->totalViewPortSize.dy <= 0) {
        const char* path = win->CurrentTab() ? win->CurrentTab()->filePath : nullptr;
        RememberReadestOpeningPage(win, path);
        return;
    }

    EngineBase* engine = dm->GetEngine();
    WindowTab* tab = win->CurrentTab();
    if (!tab || tab->asyncLoadPending || !EngineUsesReadestWindowPage(engine) || EbookLayoutSizeIsUserOverride())
        return;
    // Chapter counting still holds the document lock. A second pagination here
    // waits on that lock without pumping messages, so the window stops responding.
    if (EngineIsProgressiveEbookLoading(engine)) {
        return;
    }
    int areaW = 0;
    int areaH = 0;
    int columns = 1;
    int gap = 0;
    bool prefFacing = gGlobalPrefs && gGlobalPrefs->eBookUI.openEpubInContinuousFacing;
    bool followWidth = !tab->readestColumnsUserLocked && prefFacing;
    DisplayMode mode = dm->GetDisplayMode();
    if (!MeasureReadestEbookPage(win, dm, followWidth, mode, &areaW, &areaH, &columns, &gap)) {
        return;
    }
    int dpi = ReadestDisplayDpi(win, dm);
    EbookReadestPageCss page;
    if (!EbookReadestPageFromViewport(areaW, areaH, columns, gap, dpi, &page, dm->zoomVirtual == kZoomFitWidth)) {
        return;
    }
    EbookReadestPageRemember(page);

    DisplayMode next = mode;
    if (followWidth) {
        bool continuous = IsContinuous(mode);
        if (columns == 1 && !IsSingle(mode)) {
            next = continuous ? DisplayMode::Continuous : DisplayMode::SinglePage;
        } else if (columns == 2 && IsSingle(mode)) {
            next = continuous ? DisplayMode::ContinuousFacing : DisplayMode::Facing;
        }
    }
    bool mobi = engine->kind == kindEngineMobi;
    bool samePage = mobi ? EngineEbookHasReadestPage(engine, page) : EngineMupdfHasReadestPage(engine, page);
    bool modeChanged = next != mode;
    if (samePage && !modeChanged) return;
    // Save the visible text before the engine replaces its page map. A font
    // reload may already own an anchor from the original document.
    int pageNo = dm->CurrentPageNo();
    bool pending = tab->holdPaintForFontReload;
    if (!samePage && !pending && dm->ValidPageNo(pageNo)) {
        CaptureFontReloadAnchor(tab);
    }
    bool changed =
        !samePage && (mobi ? EngineEbookApplyReadestPage(engine, page) : EngineMupdfApplyReadestPage(engine, page));
    if (!changed && !pending) {
        str::FreePtr(&tab->fontReloadAnchor);
        tab->fontReloadChapter = -1;
    }
    if (!changed && !modeChanged) return;
    if (changed) {
        HoldReadAloudAcrossFontReload(win, tab);
        tab->fontReloadAnchorPage = 0;
        tab->fontReloadAnchorRect = {};
        if (tab->fontReloadAnchor && !pending) {
            tab->holdPaintForFontReload = true;
            tab->restorePageAfterFontReload = pageNo;
        }
        dm->SyncPageCountWithEngine(false);
        dm->InvalidateReflowLayoutAfterEngineReparse();
        gRenderCache->CancelRendering(dm);
        gRenderCache->FreeForDisplayModel(dm);
        EbookAnnotationsInvalidateLayoutCaches(tab);
        CloseEbookNotePopup();
        CloseMarkupNotePopup(true);
    }
    if (modeChanged) {
        dm->SetDisplayMode(next, false);
        ToolbarUpdateStateForWindow(win, false);
    }
    if (changed && (!modeChanged || !IsContinuous(next))) {
        dm->Relayout(dm->zoomVirtual, dm->GetRotation());
        if (!dm->ValidPageNo(pageNo)) {
            pageNo = dm->PageCount();
        }
        if (!tab->holdPaintForFontReload && dm->ValidPageNo(pageNo)) {
            dm->GoToPage(pageNo, false);
        }
    }
    if (changed) {
        if (tab->holdPaintForFontReload) FinishFontReloadPlacement(win, tab, dm);
        if (!tab->holdPaintForFontReload) {
            RemapAnchorsAfterReflow(tab, win);
        } else if (!EngineIsProgressiveEbookLoading(engine)) {
            PresentFinishedEbookFontReload(win, tab, dm);
        }
    }
    dm->RecalcVisibleParts();
    if (dm->cb) {
        dm->cb->UpdateScrollbars(dm->canvasSize);
    }
    dm->RenderVisibleParts();
    dm->RepaintDisplay();
}

void PresentEbookFontReloadAfterLayout(MainWindow* win) {
    if (!win) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    PresentFinishedEbookFontReload(win, tab, tab ? tab->AsFixed() : nullptr);
}

static void FinishEbookFontAsyncReload(MainWindow* win, WindowTab* tab, bool loaded) {
    if (!IsEbookFontAsyncReload(tab)) {
        return;
    }
    // Drop the reload flag now so a focus change cannot start a second reload.
    // The text anchor and the page-ratio fallback stay until the line is placed.
    tab->reloadForEbookFontChange = false;
    tab->reloadForEbookFontSizeChange = false;
    if (loaded) {
        DisplayModel* dm = tab->AsFixed();
        FinishFontReloadPlacement(win, tab, dm);
        // A progressive EPUB may not have counted the chapter yet. Remap once
        // EbookPagesProgressUI can place the saved anchor in the new layout.
        if (tab->holdPaintForFontReload) {
            PresentFinishedEbookFontReload(win, tab, dm);
        }
        if (!tab->holdPaintForFontReload) {
            RemapAnchorsAfterReflow(tab, win);
            // Counting can finish in this same call, before another progress
            // tick. One more pass uses the completed pagination.
            if (tab->readAloudLayoutStale && !EngineIsProgressiveEbookLoading(dm ? dm->GetEngine() : nullptr)) {
                RefreshReadAloudAfterLayout(tab, win);
            }
        }
    } else {
        tab->holdPaintForFontReload = false;
        tab->readAloudLayoutStale = false;
        tab->readAloudStaleScanPages = -1;
        ClearTabFontReloadScroll(tab);
        tab->fontReloadProgressPending = false;
        RemoveNotification(tab->fontReloadProgressNotif);
        tab->fontReloadProgressNotif = nullptr;
    }
}

// Font reload replaces page numbers. Keep the utterance, and stop follow from
// scrolling to the old boxes until they are rebuilt.
static void HoldReadAloudAcrossFontReload(MainWindow* win, WindowTab* tab) {
    if (!tab || !tab->readAloudHighlight || (GetReadAloudSourceTab() != tab && tab->readAloudResumePos < 0)) {
        return;
    }
    tab->readAloudLayoutStale = true;
    tab->readAloudStaleScanPages = -1;
    if (GetReadAloudSourceTab() != tab) return;
    ReadAloudBarUpdate(win);
    if (!win) {
        return;
    }
    if (DisplayModel* oldDm = tab->AsFixed()) {
        win->scrollTargetY = oldDm->yOffset();
    }
    win->readAloudScrollFromCode = false;
    if (win->hwndCanvas) {
        KillTimer(win->hwndCanvas, kSmoothScrollTimerID);
    }
}

static void StartEbookFontAsyncReload(MainWindow* win, WindowTab* tab, const FontReloadScrollAnchor& anchor,
                                      bool fontSizeChange) {
    DisplayModel* dm = tab ? tab->AsFixed() : nullptr;
    if (dm) {
        gRenderCache->CancelRendering(dm);
        gRenderCache->FreeForDisplayModel(dm);
    }
    CaptureFontReloadAnchor(tab);
    HoldReadAloudAcrossFontReload(win, tab);
    tab->fontReloadAnchorPage = 0;
    tab->fontReloadAnchorRect = RectF();
    // The new document opens at the cover. Hold the current frame until the
    // first visible line has been found again.
    tab->holdPaintForFontReload = true;
    tab->fontReloadProgressPending = true;
    tab->fontReloadProgress = 0;
    SaveTabFontReloadScroll(tab, anchor, fontSizeChange);
    tab->reloadOnFocus = false;
    LoadArgs args(tab->filePath, win);
    args.forceReuse = true;
    args.noSavePrefs = true;
    args.showLoadingProgress = true;
    StartLoadDocument(&args);
}

struct EbookFontLayoutUiScope {
    EbookFontLayoutUiScope(MainWindow* win, const char* msg, bool showChapterProgress = false) {
        BeginEbookFontLayoutUi(win, msg, showChapterProgress);
    }
    ~EbookFontLayoutUiScope() { EndEbookFontLayoutUi(); }
};

void ReloadDocumentPreservingScroll(MainWindow* win) {
    if (!win) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab) {
        return;
    }
    ApplyFontChangeToTab(win, tab, CaptureFontReloadScroll(tab));
}

void ApplyTabReloadOnFocus(MainWindow* win, WindowTab* tab, bool autoRefresh) {
    if (!win || !tab || !tab->reloadOnFocus) {
        return;
    }
    tab->reloadOnFocus = false;
    if (tab->reloadForEbookFontChange) {
        FontReloadScrollAnchor anchor = FontReloadScrollFromTab(tab);
        bool fontSizeChange = tab->reloadForEbookFontSizeChange;
        if (tab != win->CurrentTab()) {
            tab->reloadOnFocus = true;
            return;
        }
        if (fontSizeChange) {
            ApplyEbookFontSizeChangeToTab(win, tab, &anchor);
        } else {
            ApplyFontChangeToTab(win, tab, anchor, true);
        }
        return;
    }
    if (TabNeedsReflowThemeApply(tab)) {
        // Deferred apply runs after the tab is installed. Paint immediately so
        // stale dark tiles are replaced instead of sticking until the next page.
        bool paintNow = tab == win->CurrentTab() && win->ctrl == tab->ctrl;
        ApplyThemeChangeToTab(win, tab, paintNow);
        if (TabNeedsReflowThemeApply(tab)) {
            ScheduleReflowThemeRetry(win, tab);
        }
        return;
    }
    ReloadDocument(win, autoRefresh);
}

void ReloadDocument(MainWindow* win, bool autoRefresh) {
    if (IsEditingFreeTextInPlace(win)) {
        EndFreeTextInPlaceEdit(true);
    }
    WindowTab* tab = win->CurrentTab();

    if (!tab) {
        return;
    }
    // TODO: maybe should ensure it never is called for IsAboutTab() ?
    // This only happens if gLazyLoading is true
    if (tab->IsAboutTab()) {
        return;
    }

    tab->selectedAnnotation = nullptr;
    tab->selectedEbookAnnotation = nullptr;
    win->annotationBeingDragged = nullptr;
    win->ebookAnnotationBeingDragged = nullptr;
    win->ebookAnnotationDragPending = nullptr;
    win->annotationBeingResized = false;
    win->annotationUnderCursor = nullptr;
    tab->ignoreNextAutoReload = false;

    if (!tab->IsDocLoaded()) {
        if (!autoRefresh) {
            if (str::IsEmpty(tab->filePath)) {
                logf("ReloadDocument: tab->filePath is empty, can't reload\n");
                return;
            }
            LoadArgs args(tab->filePath, win);
            args.forceReuse = true;
            args.noSavePrefs = true;
            // Do not hand the tab's pointer to the load. The async clone and
            // this stack LoadArgs each own a copy; the tab keeps its own until
            // the finish handler applies it.
            args.tabState = CloneTabState(tab->tabState);
            LoadDocument(&args);
            WindowCompareOnDocumentUnloaded(win);
        }
        return;
    }

    HwndPasswordUI pwdUI(win->hwndFrame);
    const char* path = tab->filePath;
    if (str::IsEmpty(path)) {
        logf("ReloadDocument: tab->filePath is empty, auto refresh: %d\n", (int)autoRefresh);
        return;
    }
    logfa("ReloadDocument: %s, auto refresh: %d\n", path, (int)autoRefresh);
    WindowCompareOnDocumentUnloaded(win);

    // Save display state before potentially destroying the old controller
    FileState* fs = NewFileState(path);
    tab->ctrl->GetDisplayState(fs);
    // In-session reload must always restore the current page/scroll.
    fs->useDefaultState = false;
    UpdateDisplayStateWindowRect(win, fs);
    UpdateSidebarDisplayState(tab, fs);

    // DjVu: libdjvulibre caches file info by path, so we must close the old
    // engine before opening the new one to avoid stale cached data (issue #1298)
    bool isDjVu = str::EndsWithI(path, ".djvu") || str::EndsWithI(path, ".djv");
    if (isDjVu) {
        delete tab->ctrl;
        tab->ctrl = nullptr;
        win->ctrl = nullptr;
    }

    DocController* ctrl = CreateControllerForEngineOrFile(nullptr, path, &pwdUI, win);
    // We don't allow PDF-repair if it is an autorefresh because
    // a refresh event can occur before the file is finished being written,
    // in which case the repair could fail. Instead, if the file is broken,
    // we postpone the reload until the next autorefresh event
    if (!ctrl && autoRefresh) {
        SetFrameTitleForTab(tab, true);
        HwndSetText(win->hwndFrame, tab->frameTitle);
        DeleteFileState(fs);
        return;
    }
    // Set the windows state based on the actual window's placement
    int wstate = WIN_STATE_NORMAL;
    if (win->isFullScreen) {
        wstate = WIN_STATE_FULLSCREEN;
    } else {
        if (IsZoomed(win->hwndFrame)) {
            wstate = WIN_STATE_MAXIMIZED;
        } else if (IsIconic(win->hwndFrame)) {
            wstate = WIN_STATE_MINIMIZED;
        }
    }
    fs->windowState = wstate;
    fs->useDefaultState = false;
    // NewFileState starts the wand off. Keep this book's pressed state across reload.
    fs->displayFilterMode = tab->displayFilterMode;
    fs->displayFilterBrightness = tab->displayFilterBrightness;
    fs->displayFilterContrast = tab->displayFilterContrast;
    fs->displayFilterSharpness = tab->displayFilterSharpness;
    fs->displayFilterStrength = tab->displayFilterStrength;

    LoadArgs args(tab->filePath, win);
    args.showWin = true;
    args.placeWindow = false;
    ReplaceDocumentInCurrentTab(&args, ctrl, fs);

    if (!ctrl) {
        DeleteFileState(fs);
        return;
    }

    // after reload, refresh the annotations list in the edit window
    // so that it stays in sync with the new engine
    UpdateAnnotationsList(tab->editAnnotsWindow);

    tab->reloadOnFocus = false;

    if (gGlobalPrefs->showStartPage) {
        // refresh the thumbnail for this file
        FileState* state = gFileHistory.FindByPath(fs->filePath);
        if (state) {
            CreateThumbnailForFile(win, state);
        }
    }

    if (tab->AsFixed()) {
        // save a newly remembered password into file history so that
        // we don't ask again at the next refresh
        const char* decryptionKey = tab->AsFixed()->GetEngine()->decryptionKey.s;
        if (decryptionKey) {
            FileState* fs2 = gFileHistory.FindByName(fs->filePath, nullptr);
            if (fs2 && !str::Eq(fs2->decryptionKey, decryptionKey)) {
                free(fs2->decryptionKey);
                fs2->decryptionKey = str::Dup(decryptionKey);
            }
        }
    }

    DeleteFileState(fs);
}

static void CreateSidebar(MainWindow* win) {
    {
        Splitter::CreateArgs args;
        args.parent = win->hwndFrame;
        args.type = SplitterType::Vert;
        win->sidebarSplitter = new Splitter();
        win->sidebarSplitter->onMove = MkFunc1Void(OnSidebarSplitterMove);
        win->sidebarSplitter->Create(args);
    }

    CreateToc(win);

    {
        Splitter::CreateArgs args;
        args.parent = win->hwndFrame;
        args.type = SplitterType::Horiz;
        win->favSplitter = new Splitter();
        win->favSplitter->onMove = MkFunc1Void(OnFavSplitterMove);
        win->favSplitter->Create(args);
    }

    CreateFavorites(win);

    if (win->tocVisible) {
        HwndRepaintNow(win->hwndTocBox);
    }

    if (gGlobalPrefs->showFavorites) {
        HwndRepaintNow(win->hwndFavBox);
    }
}

static void UpdateToolbarSidebarText(MainWindow* win) {
    UpdateToolbarPageText(win, -1);
    UpdateToolbarFindText(win);
    UpdateToolbarButtonsToolTipsForWindow(win);
    if (win->tocFilterEdit) {
        win->tocFilterEdit->SetCueText(_TRA("Search Bookmarks"));
    }

    win->tocLabelWithClose->SetLabel(_TRA("Bookmarks"));
    win->tocLabelWithClose->UpdateHeaderActionTooltips();
    win->favLabelWithClose->SetLabel(_TRA("Favorites"));
}

static void UpdateWindowFrameBorderColor(MainWindow* win);
static void OnMainWindowDpiChanged(MainWindow* win, HWND hwnd, const RECT* suggestedRect, int explicitDpi = 0,
                                   bool force = false);

static MainWindow* CreateMainWindow() {
    Rect windowPos = gGlobalPrefs->windowPos;
    if (!windowPos.IsEmpty()) {
        EnsureAreaVisibility(windowPos);
    } else {
        windowPos = GetDefaultWindowPos();
    }
    // we don't want the windows to overlap so shift each window by a bit
    int nShift = (int)gWindows.size();
    windowPos.x += (nShift * 15); // TODO: DPI scale

    const WCHAR* clsName = FRAME_CLASS_NAME;
    const WCHAR* title = ToWStrTemp(kAppName);
    DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    DWORD exStyle = WS_EX_APPWINDOW;
    int x = windowPos.x;
    int y = windowPos.y;
    int dx = windowPos.dx;
    int dy = windowPos.dy;
    // Plugin / lister hosts (sLister, TCSumatraPDF) reparent us as WS_CHILD. Creating a
    // normal WS_EX_APPWINDOW frame at the saved desktop position can flash a top-level
    // Sumatra window before SetParent runs — Plus starts slower than stock, so the flash
    // is much more noticeable (GitHub dengxibo/sumatrapdf-plus#32).
    if (gPluginMode) {
        exStyle = WS_EX_TOOLWINDOW;
        x = -32000;
        y = -32000;
        dx = 64;
        dy = 64;
    }
    HINSTANCE h = GetModuleHandle(nullptr);
    HWND hwndFrame = CreateWindowExW(exStyle, clsName, title, style, x, y, dx, dy, nullptr, nullptr, h, nullptr);
    if (!hwndFrame) {
        return nullptr;
    }

    // WM_NCCALCSIZE returning 0 disables DWM rounded corners; re-enable them.
    dwm::SetWindowRoundedCorners(hwndFrame, true);

    ReportIf(nullptr != FindMainWindowByHwnd(hwndFrame));
    MainWindow* win = new MainWindow(hwndFrame);
    UpdateWindowFrameBorderColor(win);

    // don't add a WS_EX_STATICEDGE so that the scrollbars touch the
    // screen's edge when maximized (cf. Fitts' law) and there are
    // no additional adjustments needed when (un)maximizing
    clsName = CANVAS_CLASS_NAME;
    style = WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    /* position and size determined in OnSize */
    Rect rcFrame = ClientRect(hwndFrame);
    win->hwndCanvas =
        CreateWindowExW(0, clsName, nullptr, style, 0, 0, rcFrame.dx, rcFrame.dy, hwndFrame, nullptr, h, nullptr);
    if (!win->hwndCanvas) {
        delete win;
        return nullptr;
    }

    if (gShowFrameRate) {
        win->frameRateWnd = new FrameRateWnd();
        win->frameRateWnd->Create(win->hwndCanvas);
    }

    // hide scrollbars to avoid showing/hiding on empty window
    if (!ScrollbarsAreHidden() && !ScrollbarsUseOverlay()) {
        ShowScrollBar(win->hwndCanvas, SB_BOTH, FALSE);
    }

    ReportIf(win->menu);
    win->menu = BuildMenu(win);
    // menu bar is shown later, after SetTabsInTitlebar decides the mode:
    // if tabsInTitlebar, we use a rebar menu bar; otherwise native SetMenu
    win->brControlBgColor = CreateSolidBrush(ThemeChromeBackgroundColor());

    // The frame is still hidden. WM_SETREDRAW(TRUE) would add WS_VISIBLE
    // before its caller has chosen the final position and show state.

    ShowWindow(win->hwndCanvas, SW_SHOW);
    UpdateWindow(win->hwndCanvas);

    Tooltip::CreateArgs args;
    args.parent = win->hwndCanvas;
    args.font = GetAppFontForHwnd(win->hwndFrame);
    args.isRtl = IsUIRtl();

    win->infotip = new Tooltip();
    win->infotip->Create(args);

    CreateTabbar(win);
    CreateToolbar(win);
    CreateSidebar(win);
    UpdateFindbox(win);
    if (CanAccessDisk() && !gPluginMode) {
        RegisterCanvasDropTarget(win->hwndCanvas);
    }

    if (gWindows.IsEmpty() && !NeedsWindowEmbeddingHacks()) {
        RegisterScreenshotHotkey(win->hwndFrame);
    }
    gWindows.Append(win);
    ShowMaybeDelayedNotifications(win->hwndCanvas);
    // needed for RTL languages
    UpdateWindowRtlLayout(win);
    UpdateToolbarSidebarText(win);

    if (touch::SupportsGestures()) {
        GESTURECONFIG gc = {0, GC_ALLGESTURES, 0};
        touch::SetGestureConfig(win->hwndCanvas, 0, 1, &gc, sizeof(GESTURECONFIG));
    }

    // Set tabsInTitlebar state without SWP_FRAMECHANGED; the frame change
    // is deferred to ShowMainWindow so the shell sees a normal frame during
    // the first ShowWindow and creates the taskbar button.
    {
        bool inTitleBar = SettingsUseTabs();
        win->tabsInTitlebar = inTitleBar;
        win->tabsCtrl->inTitleBar = inTitleBar;
        if (inTitleBar) {
            RelayoutCaption(win);
        }
    }

    // now show the menu bar in the appropriate style
    if (IsMenubarVisible() && !NeedsWindowEmbeddingHacks()) {
        if (win->tabsInTitlebar) {
            CreateMenuBarRebar(win);
        } else {
            SyncNativeMenuBar(win);
        }
    }

    UpdateMainWindowNativeChrome(win);

    // TODO: this is hackish. in general we should divorce
    // layout re-calculations from MainWindow and creation of windows
    win->UpdateCanvasSize();
    if (UseDarkModeLib() && ThemeUsesDarkChrome()) {
        DarkMode::setDarkTitleBarEx(win->hwndFrame, true);
        DarkMode::setChildCtrlsSubclassAndTheme(win->hwndFrame);
        DarkMode::removeTabCtrlSubclass(win->tabsCtrl->hwnd);
        SyncCanvasScrollBarTheme(win);
        DarkMode::setWindowMenuBarSubclass(win->hwndFrame);
        InstallDarkMenuBarTheme(win->hwndFrame);
        // TODO: this over-rides the font in the control
        // this will only happen with themes
        // could custom paint instead of using DarkMode
        // DarkMode::setDarkTooltips(win->infotip->hwnd, (int)DarkMode::ToolTipsType::tooltip);
        UpdateControlsColors(win);
    }

    // show menu bar rebar now that layout is done
    ShowMenuBarRebar(win);

    return win;
}

static void SettleFullscreenOverTaskbar(HWND hwnd);
static void ReaffirmFullscreenShellAfterThemeChange(MainWindow* win);

void ShowMainWindow(MainWindow* win, int windowState, const Func0* beforeFirstPaint, bool cloakFirstPaint) {
    bool previousSuppressFrameRedraw = win->suppressFrameRedraw;
    if (beforeFirstPaint) {
        // RelayoutFrame must not re-enable the outer redraw guard halfway
        // through preparing a dragged window.
        win->suppressFrameRedraw = true;
    }
    // Suppress an intermediate paint with stale find-control positions (issue #5456).
    SendMessageW(win->hwndFrame, WM_SETREDRAW, FALSE, 0);

    // The standard caption is still in place until the deferred SWP_FRAMECHANGED
    // below. DWM paints that caption with the system accent color and the native
    // minimize/maximize/close buttons. Cloak before ShowWindow so that frame is
    // never presented. The shell still sees a visible window and creates the
    // taskbar button. Compare windows pass cloakFirstPaint and uncloak later.
    bool cloakUntilCustomCaption = false;
    if (cloakFirstPaint) {
        BOOL cloak = TRUE;
        dwm::SetWindowAttribute(win->hwndFrame, DWMWA_CLOAK, &cloak, sizeof(cloak));
    } else if (win->tabsInTitlebar && !NeedsWindowEmbeddingHacks()) {
        if (ThemeUsesEyeCareChrome() || ThemeUsesDarkChrome()) {
            dwm::SetWindowCaptionColors(win->hwndFrame, ThemeChromeBackgroundColor(), ThemeWindowTextColor());
        }
        BOOL cloak = TRUE;
        cloakUntilCustomCaption =
            SUCCEEDED(dwm::SetWindowAttribute(win->hwndFrame, DWMWA_CLOAK, &cloak, sizeof(cloak)));
    }

    // Fullscreen must not SW_MAXIMIZE first. That placement is the work area,
    // and Windows then ignores the later monitor-sized resize, so the taskbar stays up.
    if (WIN_STATE_MAXIMIZED == windowState) {
        ShowWindow(win->hwndFrame, SW_MAXIMIZE);
    } else if (cloakFirstPaint) {
        ShowWindow(win->hwndFrame, SW_SHOWNOACTIVATE);
    } else {
        ShowWindow(win->hwndFrame, SW_SHOW);
    }

    // Fire the deferred SWP_FRAMECHANGED for custom caption (tabsInTitlebar).
    // Must happen after ShowWindow so the shell sees a visible window and
    // creates the taskbar button before we remove the standard frame.
    if (win->tabsInTitlebar) {
        uint flags = SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOSIZE | SWP_NOMOVE;
        SetWindowPos(win->hwndFrame, nullptr, 0, 0, 0, 0, flags);
    }

    // Hidden startup windows can miss the final titlebar/menu-bar geometry
    // until they become visible. Force one relayout before the first paint.
    RelayoutFrame(win);
    ToolbarUpdateStateForWindow(win, true);

    if (beforeFirstPaint) {
        // Initial controls already use this monitor's fonts. A forced refresh
        // would recreate chrome in every open window during the tab gesture.
        OnMainWindowDpiChanged(win, win->hwndFrame, nullptr, 0, false);
        beforeFirstPaint->Call();
        win->suppressFrameRedraw = previousSuppressFrameRedraw;
    }

    // Process any WM_DPICHANGED posted by the first ShowWindow before we
    // apply our own DPI refresh (GetDpiForWindow can still be stale).
    // Do this before fullscreen, and before the first paint, so the monitor
    // rect is final and the work-area frame is never presented.
    MSG msg;
    while (PeekMessageW(&msg, win->hwndFrame, WM_DPICHANGED, WM_DPICHANGED, PM_REMOVE | PM_NOYIELD)) {
        DispatchMessageW(&msg);
    }

    OnMainWindowDpiChanged(win, win->hwndFrame, nullptr, 0, beforeFirstPaint == nullptr);

    if (!beforeFirstPaint && WIN_STATE_FULLSCREEN != windowState) {
        HwndEnsureVisible(win->hwndFrame);
    }

    if (gWindows.Size() == 1 && !NeedsWindowEmbeddingHacks() && (true || IsDebuggerPresent())) {
        HwndToForeground(win->hwndFrame);
    }

    if (WIN_STATE_FULLSCREEN == windowState) {
        EnterFullScreen(win);
    }

    SendMessageW(win->hwndFrame, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(win->hwndFrame, nullptr, nullptr,
                 RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME | RDW_UPDATENOW);

    if (win->tabsInTitlebar) {
        RECT r = ToRECT(win->captionRect);
        InvalidateRect(win->hwndFrame, &r, TRUE);
        RedrawWindow(win->hwndFrame, &r, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME);
        if (win->hwndMenuReBar && IsWindowVisible(win->hwndMenuReBar)) {
            RedrawWindow(win->hwndMenuReBar, nullptr, nullptr,
                         RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        }
        if (win->tabsCtrl && win->tabsCtrl->IsVisible()) {
            RedrawWindow(win->tabsCtrl->hwnd, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW);
        }
    }
    // The shell ignores a fullscreen mark made while the window is still being shown.
    // Repeat it now that the frame is visible, so the taskbar goes behind the page.
    if (win->isFullScreen || win->presentation) {
        SettleFullscreenOverTaskbar(win->hwndFrame);
    }
    if (cloakUntilCustomCaption) {
        BOOL cloak = FALSE;
        dwm::SetWindowAttribute(win->hwndFrame, DWMWA_CLOAK, &cloak, sizeof(cloak));
    }
}

MainWindow* CreateAndShowMainWindow(SessionData* data, bool showWin) {
    int windowState = gGlobalPrefs->windowState;
    MainWindow* win = CreateMainWindow();
    if (!win) {
        return nullptr;
    }
    // CreateMainWindow can inadvertently change windowState (e.g. via layout); restore it
    gGlobalPrefs->windowState = windowState;

    if (data) {
        windowState = data->windowState;
        Rect rect = ShiftRectToWorkArea(data->windowPos);
        MoveWindow(win->hwndFrame, rect);
        // TODO: also restore data->sidebarDx
    }

    // always set up toolbar and sidebar, even if we defer showing
    ShowOrHideToolbar(win);
    SetSidebarVisibility(win, false, gGlobalPrefs->showFavorites);
    ToolbarUpdateStateForWindow(win, true);

    if (SettingsUseTabs() && !gGlobalPrefs->noHomeTab && win->TabCount() == 0) {
        EnsureHomeTabForWindow(win);
        TabsSelect(win, 0);
    }

    if (showWin) {
        ShowMainWindow(win, windowState);
    }
    return win;
}

void DeleteMainWindow(MainWindow* win) {
    WindowCompareOnWindowClosed(win);
    int winIdx = gWindows.Remove(win);

    int nWindowsLeft = gWindows.Size();
    logf("DeleteMainWindow: win: 0x%p, hwndFrame: 0x%p, hwndCanvas: 0x%p, winIdx : %d, nWindowsLeft: %d\n", win,
         win->hwndFrame, win->hwndCanvas, winIdx, nWindowsLeft);
    if (winIdx < 0) {
        logf("  not deleting because not in gWindows, probably already deleted\n");
        return;
    }

    if (win->hwndPdfSplit) DestroyWindow(win->hwndPdfSplit);
    DeletePropertiesWindow(win->hwndFrame);
    ImageList_Destroy((HIMAGELIST)SendMessageW(win->hwndToolbar, TB_GETIMAGELIST, 0, 0));
    RevokeCanvasDropTarget(win->hwndCanvas);

    ReportIf(win->findThread && WaitForSingleObject(win->findThread, 0) == WAIT_TIMEOUT);
    ReportIf(win->printThread && WaitForSingleObject(win->printThread, 0) == WAIT_TIMEOUT);

    if (win->uiaProvider) {
        // tell UIA to release all objects cached in its store
        UiaReturnRawElementProvider(win->hwndCanvas, 0, 0, nullptr);
    }

    delete win;
}

static COLORREF DwmFrameBorderColorForCurrentTheme() {
    if (ThemeUsesDarkChrome()) {
        return AccentColor(ThemeWindowLinkColor(), -20);
    }
    return ThemeFrameBorderColor();
}

// A custom caption removes the standard frame. One pixel of extended frame
// puts the DWM shadow back without adding a glass border.
static void EnableMainWindowShadow(HWND hwnd) {
    if (!hwnd) {
        return;
    }
    MARGINS margins{0, 0, 0, 1};
    dwm::ExtendFrameIntoClientArea(hwnd, &margins);
}

static void SyncNativeMenuBar(MainWindow* win) {
    if (!win || !win->menu || win->presentation || win->isFullScreen || win->tabsInTitlebar) {
        return;
    }
    if (!IsMenubarVisible()) {
        SetMenu(win->hwndFrame, nullptr);
        DestroyMenuBarRebar(win);
        return;
    }
    if (ThemeUsesEyeCareChrome()) {
        SetMenu(win->hwndFrame, nullptr);
        if (IsShowingMenuBarRebar(win)) {
            RebuildMenuBarButtons(win);
        } else {
            CreateMenuBarRebar(win);
        }
    } else {
        DestroyMenuBarRebar(win);
        SetMenu(win->hwndFrame, win->menu);
    }
}

static void UpdateMainWindowNativeChrome(MainWindow* win) {
    if (!win || win->isFullScreen || win->presentation || win->tabsInTitlebar) {
        return;
    }
    if (ThemeUsesEyeCareChrome()) {
        dwm::SetWindowCaptionColors(win->hwndFrame, ThemeChromeBackgroundColor(), ThemeWindowTextColor());
        SyncNativeMenuBar(win);
    } else if (ThemeUsesDarkChrome()) {
        if (UseDarkModeLib()) {
            DarkMode::setDarkTitleBarEx(win->hwndFrame, true);
        }
        SyncNativeMenuBar(win);
    } else {
        dwm::ResetWindowCaptionColors(win->hwndFrame);
        SyncNativeMenuBar(win);
    }
    UpdateWindowFrameBorderColor(win);
    RelayoutFrame(win);
    ShowMenuBarRebar(win);
}

static void UpdateRestoredWindowRoundRgn(MainWindow* win);

static void UpdateWindowFrameBorderColor(MainWindow* win) {
    if (!win || !win->hwndFrame) {
        return;
    }
    // maximized windows can't be edge-resized; hiding the DWM border avoids a bright
    // 1px seam above the taskbar (especially visible on dark themes).
    COLORREF borderCol = DwmFrameBorderColorForCurrentTheme();
    // Exit clears fullscreen before the window leaves the monitor. Rounding the
    // corners then makes DWM draw a 1px border on the shared screen edge.
    bool stillMonitor = WindowRect(win->hwndFrame) == GetFullscreenRect(win->hwndFrame);
    if (IsZoomed(win->hwndFrame) || win->isFullScreen || win->presentation || stillMonitor) {
        borderCol = (COLORREF)DWMWA_COLOR_NONE;
        if (stillMonitor && !win->isFullScreen && !win->presentation) {
            dwm::SetWindowCornerPreference(win->hwndFrame, false);
        }
    } else {
        // COLOR_NONE (used while maximized) can leave bottom corners square after restore.
        dwm::SetWindowCornerPreference(win->hwndFrame, true);
        EnableMainWindowShadow(win->hwndFrame);
    }
    dwm::SetWindowBorderColor(win->hwndFrame, borderCol);
    UpdateRestoredWindowRoundRgn(win);
}

void SyncMainWindowForNoTabsInTitlebar(MainWindow* win) {
    if (!win || win->tabsInTitlebar || win->isFullScreen || win->presentation) {
        return;
    }
    win->captionRect = {};
    for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
        win->captionBtn[i].visible = false;
    }
    win->lastLayoutState = {};

    BeginFrameRedrawSuppression(win);
    uint swpFlags = SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOSIZE | SWP_NOMOVE;
    // Restore the standard non-client title bar before repositioning child windows.
    // Without this, ClientRect still reflects the custom-caption layout and the menu
    // bar ends up where the toolbar used to be.
    SetWindowPos(win->hwndFrame, nullptr, 0, 0, 0, 0, swpFlags);

    DestroyMenuBarRebar(win);
    if (UseDarkModeLib()) {
        if (ThemeUsesDarkChrome()) {
            DarkMode::setDarkTitleBarEx(win->hwndFrame, true);
        } else {
            DarkMode::setDarkTitleBarEx(win->hwndFrame, false);
            DarkMode::removeWindowMenuBarSubclass(win->hwndFrame);
        }
        DarkMode::setChildCtrlsTheme(win->hwndFrame);
    }
    dwm::SetWindowRoundedCorners(win->hwndFrame, true);
    UpdateMainWindowNativeChrome(win);
    UpdateTabWidth(win);
    ShowOrHideToolbar(win);

    if (ThemeUsesEyeCareChrome()) {
        dwm::SetWindowCaptionColors(win->hwndFrame, ThemeChromeBackgroundColor(), ThemeWindowTextColor());
    } else if (!ThemeUsesDarkChrome()) {
        dwm::ResetWindowCaptionColors(win->hwndFrame);
    }
    UpdateWindowFrameBorderColor(win);

    SetWindowPos(win->hwndFrame, nullptr, 0, 0, 0, 0, swpFlags);
    EndFrameRedrawSuppression(win);
}

void SyncMenuBarForTabsInTitlebar(MainWindow* win) {
    if (!win || !win->tabsInTitlebar || win->isFullScreen || win->presentation) {
        return;
    }
    SetMenu(win->hwndFrame, nullptr);
    DestroyMenuBarRebar(win);
    if (IsMenubarVisible()) {
        CreateMenuBarRebar(win);
    }
    if (ThemeUsesEyeCareChrome()) {
        dwm::ResetWindowCaptionColors(win->hwndFrame);
    }
    UpdateWindowFrameBorderColor(win);
    RelayoutCaption(win);
    RelayoutFrame(win);
    ShowMenuBarRebar(win);
}

void InvalidateLoadedThumbnails();

static void RerenderEverything();

static bool IsReflowableEbookEngine(EngineBase* engine) {
    if (!engine) {
        return false;
    }
    if (engine->kind == kindEngineMupdf) {
        return !EngineMupdfIsFixedPageDocument(engine);
    }
    return engine->kind == kindEngineMobi || engine->kind == kindEngineEpub || engine->kind == kindEngineFb2 ||
           engine->kind == kindEnginePdb || engine->kind == kindEngineHtml || engine->kind == kindEngineTxt;
}

static u32 gReflowThemeEpoch = 1;

static void StampTabReflowThemeEpoch(WindowTab* tab) {
    if (tab) {
        tab->reflowThemeEpoch = gReflowThemeEpoch;
    }
}

static void BumpReflowThemeEpoch() {
    gReflowThemeEpoch++;
}

static bool TabNeedsReflowThemeApply(WindowTab* tab) {
    if (!tab || !tab->IsDocLoaded() || tab->IsAboutTab()) {
        return false;
    }
    if (!IsReflowableEbookEngine(tab->GetEngine())) {
        return false;
    }
    return !EngineMupdfTxtUsesRenderPalette(tab->GetEngine()) && tab->reflowThemeEpoch != gReflowThemeEpoch;
}

static bool ShouldReloadForThemeChange(WindowTab* tab) {
    if (!tab || !tab->IsDocLoaded() || tab->IsAboutTab()) {
        return false;
    }
    return IsReflowableEbookEngine(tab->GetEngine());
}

static bool IsReflowableMupdfForTheme(EngineBase* engine) {
    return engine && engine->kind == kindEngineMupdf && !EngineMupdfIsFixedPageDocument(engine);
}

constexpr int kDocumentColorRerenderUiMinPages = 200;
static int gMupdfThemeRelayoutUiDepth = 0;
static HCURSOR gMupdfThemeRelayoutOldCursor = nullptr;

static void BeginMupdfThemeRelayoutUi(MainWindow* win) {
    if (!win) {
        return;
    }
    if (gMupdfThemeRelayoutUiDepth++ > 0) {
        return;
    }
    gMupdfThemeRelayoutOldCursor = SetCursor(LoadCursor(nullptr, IDC_WAIT));
}

static void EndMupdfThemeRelayoutUi() {
    if (gMupdfThemeRelayoutUiDepth <= 0) {
        return;
    }
    if (--gMupdfThemeRelayoutUiDepth > 0) {
        return;
    }
    if (gMupdfThemeRelayoutOldCursor) {
        SetCursor(gMupdfThemeRelayoutOldCursor);
        gMupdfThemeRelayoutOldCursor = nullptr;
    }
}

struct MupdfThemeRelayoutUiScope {
    explicit MupdfThemeRelayoutUiScope(MainWindow* win) { BeginMupdfThemeRelayoutUi(win); }
    ~MupdfThemeRelayoutUiScope() { EndMupdfThemeRelayoutUi(); }
};

static bool RelayoutMupdfForThemeChangeWithProgressUi(MainWindow* win, EngineBase* engine) {
    MupdfThemeRelayoutUiScope ui(win);
    return EngineMupdfRelayoutForThemeChange(engine);
}

static void CancelReflowThemeRetry(MainWindow* win) {
    if (win && win->hwndCanvas) {
        KillTimer(win->hwndCanvas, REFLOW_THEME_RETRY_TIMER_ID);
    }
}

static void ScheduleReflowThemeRetry(MainWindow* win, WindowTab* tab) {
    if (!win || !tab) {
        return;
    }
    tab->reloadOnFocus = true;
    if (tab != win->CurrentTab() || !win->hwndCanvas) {
        return;
    }
    SetTimer(win->hwndCanvas, REFLOW_THEME_RETRY_TIMER_ID, REFLOW_THEME_RETRY_DELAY_IN_MS, nullptr);
}

static int gDocumentColorRerenderUiDepth = 0;
static NotificationWnd* gDocumentColorRerenderNotif = nullptr;
static HCURSOR gDocumentColorRerenderOldCursor = nullptr;

static bool AnyLargePdfTabForColorRerenderUi() {
    for (MainWindow* win : gWindows) {
        for (WindowTab* tab : win->Tabs()) {
            if (!tab->IsDocLoaded() || tab->IsAboutTab()) {
                continue;
            }
            EngineBase* engine = tab->GetEngine();
            if (EngineMupdfIsFixedPageDocument(engine) && engine->PageCount() >= kDocumentColorRerenderUiMinPages) {
                return true;
            }
        }
    }
    return false;
}

static MainWindow* MainWindowForDocumentColorRerenderUi() {
    HWND fg = GetForegroundWindow();
    for (MainWindow* win : gWindows) {
        if (fg == win->hwndFrame || IsChild(win->hwndFrame, fg)) {
            return win;
        }
    }
    return gWindows.size() > 0 ? gWindows.at(0) : nullptr;
}

static void BeginDocumentColorRerenderUi() {
    if (!AnyLargePdfTabForColorRerenderUi()) {
        return;
    }
    MainWindow* win = MainWindowForDocumentColorRerenderUi();
    if (!win || !win->hwndCanvas) {
        return;
    }
    if (gDocumentColorRerenderUiDepth++ > 0) {
        return;
    }
    NotificationCreateArgs nargs;
    nargs.hwndParent = win->hwndCanvas;
    nargs.groupId = kNotifThemeRelayout;
    nargs.msg = _TRA("Applying document colors, re-rendering pages…");
    gDocumentColorRerenderNotif = ShowNotification(nargs);
    gDocumentColorRerenderOldCursor = SetCursor(LoadCursor(nullptr, IDC_WAIT));
}

static void EndDocumentColorRerenderUi() {
    if (gDocumentColorRerenderUiDepth <= 0) {
        return;
    }
    if (--gDocumentColorRerenderUiDepth > 0) {
        return;
    }
    if (gDocumentColorRerenderNotif) {
        RemoveNotification(gDocumentColorRerenderNotif);
        gDocumentColorRerenderNotif = nullptr;
    }
    if (gDocumentColorRerenderOldCursor) {
        SetCursor(gDocumentColorRerenderOldCursor);
        gDocumentColorRerenderOldCursor = nullptr;
    }
}

struct DocumentColorRerenderUiScope {
    DocumentColorRerenderUiScope() { BeginDocumentColorRerenderUi(); }
    ~DocumentColorRerenderUiScope() { EndDocumentColorRerenderUi(); }
};

static void ReloadTocUiAfterReflowReparse(MainWindow* win, WindowTab* tab, bool forceReload = false) {
    EngineBase* engine = tab ? tab->GetEngine() : nullptr;
    bool engineRequestedReload = EngineMupdfReflowTocNeedsUiReload(engine);
    if (!engineRequestedReload && !forceReload) {
        return;
    }
    if (!win || tab != win->CurrentTab() || !win->tocVisible) {
        return;
    }
    if (engineRequestedReload) {
        EngineMupdfClearReflowTocNeedsUiReload(engine);
    }
    if (win->tocLoaded) {
        ClearTocBox(win, true);
    }
    if (tab->GetEngine() && tab->GetEngine()->HasToc()) {
        LoadTocTree(win);
        if (win->tocLoaded && win->ctrl) {
            UpdateTocSelection(win, win->ctrl->CurrentPageNo());
        }
    }
}

static bool IsReflowMupdfEpubEngine(EngineBase* engine) {
    return engine && engine->kind == kindEngineMupdf && !EngineMupdfIsFixedPageDocument(engine);
}

// Reflow EPUB CSS/theme updates relayout in ApplyThemeChangeToTab before the main
// window canvas size is refreshed; run again after RelayoutFrame/UpdateCanvasSize.
static void ReflowMupdfRelayoutUiAfterCanvasResize(MainWindow* win, bool forceEvenDuringProgressiveLoad = false) {
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    DisplayModel* previousModel = win->AsFixed();
    bool hadLayout = previousModel && previousModel->pagesInfo && previousModel->totalViewPortSize.dy > 0 &&
                     previousModel->zoomReal > 0;
    win->lastLayoutState = {};
    RelayoutFrame(win);
    win->UpdateCanvasSize();
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return;
    }
    if (!forceEvenDuringProgressiveLoad && EngineIsProgressiveEbookLoading(dm->GetEngine())) {
        return;
    }
    if (!IsReflowMupdfEpubEngine(dm->GetEngine())) {
        return;
    }
    // Palette CSS does not change geometry. Existing layout remains valid;
    // UpdateCanvasSize already relayouts if the actual canvas size changed.
    // A full Relayout here resolves every estimated page size after progressive
    // loading, turning the first theme toggle into a whole-book layout pass.
    if (!hadLayout || dm != previousModel) {
        dm->RelayoutPreservingAnchorPageAfterViewPortUpdate();
    }
}

static void RefreshDisplayModelAfterThemeChange(DisplayModel* dm, bool updateUi) {
    if (!dm || !dm->pagesInfo) {
        return;
    }
    EngineBase* engine = dm->GetEngine();
    bool reflowMupdf = IsReflowMupdfEpubEngine(engine);
    if (reflowMupdf) {
        dm->SyncPageCountWithEngine(false);
        if (!updateUi) {
            return;
        }
        // Palette-only user CSS: geometry unchanged until pages re-render. Full
        // relayout runs once after toolbar/canvas resize (ReflowMupdfRelayoutUiAfterCanvasResize).
        if (dm->totalViewPortSize.dy <= 0) {
            return;
        }
        dm->RecalcVisibleParts();
        dm->RenderVisibleParts();
        if (dm->cb) {
            dm->cb->UpdateScrollbars(dm->canvasSize);
        }
        dm->RepaintDisplay();
        return;
    }
    if (!updateUi) {
        dm->SyncPageCountWithEngine(false);
        return;
    }
    dm->SyncPageCountWithEngine(updateUi);
    dm->RecalcVisibleParts();
    dm->RenderVisibleParts();
    if (dm->cb) {
        dm->cb->UpdateScrollbars(dm->canvasSize);
    }
}

static void ApplyThemeChangeToTab(MainWindow* win, WindowTab* tab, bool updateUi) {
    if (!win || !tab || !tab->IsDocLoaded() || tab->IsAboutTab()) {
        return;
    }
    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        ReloadDocument(win, false);
        return;
    }

    EngineBase* engine = tab->GetEngine();
    // Pause background reflow loading so this operation isn't starved of docLock
    // (no-op unless a reflowable EPUB is still progressively loading).
    ReflowLoadingPauseScope reflowPause(engine);
    if (IsReflowableMupdfForTheme(engine)) {
        DisplayModel* dmTheme = tab->AsFixed();
        if (!RelayoutMupdfForThemeChangeWithProgressUi(win, engine)) {
            logfa("ApplyThemeChangeToTab: in-place reflow theme CSS update failed\n");
            if (dmTheme) {
                gRenderCache->CancelRendering(dmTheme);
                gRenderCache->FreeForDisplayModel(dmTheme);
            }
            ScheduleReflowThemeRetry(win, tab);
            return;
        }
        gRenderCache->CancelRendering(dm);
        gRenderCache->FreeForDisplayModel(dm);
        RefreshDisplayModelAfterThemeChange(dm, updateUi && tab == win->CurrentTab());
        ReloadTocUiAfterReflowReparse(win, tab, false);
        tab->reloadOnFocus = false;
        StampTabReflowThemeEpoch(tab);
        CancelReflowThemeRetry(win);
        return;
    }

    if (IsReflowableEbookEngine(engine)) {
        // MOBI and other ebook engines bake theme colors at RenderPage time.
        // Drop stale tiles so switching back does not show old-theme content
        // under a frame painted with the new theme.
        gRenderCache->CancelRendering(dm);
        gRenderCache->FreeForDisplayModel(dm);
        EbookAnnotationsInvalidateLayoutCaches(tab);
        RefreshDisplayModelAfterThemeChange(dm, tab == win->CurrentTab());
        if (tab != win->CurrentTab()) {
            tab->reloadOnFocus = true;
        } else {
            StampTabReflowThemeEpoch(tab);
        }
        return;
    }

    reflowPause.Release();
    ReloadDocument(win, false);
}

static void ApplyFontChangeToTab(MainWindow* win, WindowTab* tab, const FontReloadScrollAnchor& anchor,
                                 bool showLayoutUi, bool fontSizeChange) {
    if (!win || !tab || !tab->IsDocLoaded() || tab->IsAboutTab()) {
        return;
    }
    EngineBase* engine = tab->GetEngine();
    if (IsReflowableMupdfForTheme(engine)) {
        StartEbookFontAsyncReload(win, tab, anchor, false);
        return;
    }
    // MOBI/AZW recreate the engine for a font-size change. The utterance stays;
    // the highlight is rebuilt after the new pages exist.
    HoldReadAloudAcrossFontReload(win, tab);
    // A selected sentence is stored in the old page coordinates. EPUB drops it
    // when the document is replaced. Do not leave that shadow on the new layout.
    if (win->CurrentTab() == tab) {
        DeleteOldSelectionInfo(win, true);
        ScheduleRepaint(win, 0);
    }
    // The recreated book publishes the cover first. Keep the frame the reader
    // already has until the saved line is in the new pagination.
    SaveTabFontReloadScroll(tab, anchor, fontSizeChange);
    tab->holdPaintForFontReload = true;
    bool wasAsyncLoad = tab->asyncLoadPending;
    tab->asyncLoadPending = true;
    bool ownsUi = showLayoutUi && tab == win->CurrentTab();
    if (ownsUi) {
        BeginEbookFontLayoutUi(win, _TRA("Applying ebook font, reloading…"), false);
    }
    defer {
        if (ownsUi) {
            EndEbookFontLayoutUi();
        }
    };
    DisplayModel* dm = tab->AsFixed();
    if (dm) {
        gRenderCache->CancelRendering(dm);
        gRenderCache->FreeForDisplayModel(dm);
    }
    if (gEbookFontLayoutNotif) {
        OnEbookFontLayoutRelayoutProgress(20, nullptr);
    }
    ReloadDocument(win, false);
    if (gEbookFontLayoutNotif) {
        OnEbookFontLayoutRelayoutProgress(90, nullptr);
    }
    tab->asyncLoadPending = wasAsyncLoad;
    dm = tab->AsFixed();
    FinishFontReloadPlacement(win, tab, dm);
    if (tab->holdPaintForFontReload && dm && !EngineIsProgressiveEbookLoading(dm->GetEngine())) {
        PresentFinishedEbookFontReload(win, tab, dm);
    }
    if (!tab->holdPaintForFontReload) {
        RemapAnchorsAfterReflow(tab, win);
    }
    tab->reloadOnFocus = false;
}

void UpdateAfterEbookFontChange() {
    for (MainWindow* win : gWindows) {
        WindowTab* current = win->CurrentTab();
        for (WindowTab* tab : win->Tabs()) {
            if (!ShouldReloadForThemeChange(tab)) {
                continue;
            }
            if (tab == current) {
                ApplyFontChangeToTab(win, tab, CaptureFontReloadScroll(tab), true);
            } else {
                SaveTabFontReloadScroll(tab, CaptureFontReloadScroll(tab));
                tab->reloadOnFocus = true;
            }
        }
        RebuildMenuBarForWindow(win);
    }
    RerenderEverything();
}

static void SyncCanvasScrollBarTheme(MainWindow* win) {
    if (!win || !win->hwndCanvas) {
        return;
    }
    OverlayScrollbarRedraw(win->overlayScrollV);
    OverlayScrollbarRedraw(win->overlayScrollH);
}

void UpdateAfterWarmColorPreview() {
    UpdateDocumentColors(false, false);
    for (MainWindow* win : gWindows) {
        DeleteObject(win->brControlBgColor);
        win->brControlBgColor = CreateSolidBrush(ThemeChromeBackgroundColor());
        UpdateToolbarAfterThemeChange(win);
        UpdateFindWindowTheme(win);
        UpdateControlsColors(win);
        dwm::SetWindowCaptionColors(win->hwndFrame, ThemeChromeBackgroundColor(), ThemeWindowTextColor());
        UpdateWindowFrameBorderColor(win);
        if (DisplayModel* dm = win->AsFixed()) dm->RenderVisibleParts();
        RedrawWindow(win->hwndFrame, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
    }
    RefreshAllAppDialogsTheme();
    RefreshEditAnnotationsWindowsTheme();
    RefreshEbookAnnotationsWindowsTheme();
    RefreshInlineTranslatePopupTheme();
    FinishInlineTranslatePopupTheme();
}

void UpdateAfterThemeChange() {
    auto themeStart = TimeGet();
    // Theme changes touch the toolbar, rebars, sidebars, canvas background and
    // (for reflow/OCR documents) page layout at different times. Letting each
    // child paint as it becomes ready exposes a patchwork of old/new colors and
    // repeatedly redraws the hovered theme button, producing a fuzzy halo.
    // Freeze only the foreground frame's screen output while keeping every
    // window logically visible: WM_SETREDRAW on a top-level window clears
    // WS_VISIBLE and breaks taskbar/sidebar visibility decisions.
    HWND frozenFrame = nullptr;
    HWND foreground = GetForegroundWindow();
    HWND foregroundOwner = foreground ? GetAncestor(foreground, GA_ROOTOWNER) : nullptr;
    for (auto win : gWindows) {
        if (win->hwndFrame == foreground || win->hwndFrame == foregroundOwner || IsChild(win->hwndFrame, foreground)) {
            frozenFrame = win->hwndFrame;
            break;
        }
    }
    bool frameLocked = frozenFrame && LockWindowUpdate(frozenFrame);

    BumpReflowThemeEpoch();
    InvalidateLoadedThumbnails();
    // Reflowable documents are updated below. Doing it here as well reparses
    // synthesized Markdown/TXT HTML twice and briefly exposes stale links.
    UpdateDocumentColors(false, false);

    // Apply EPUB/CSS updates before chrome work so page rerender can start ASAP.
    for (auto win : gWindows) {
        RefreshChmSplitTheme(win);
        WindowTab* currentTab = win->CurrentTab();
        for (WindowTab* tab : win->Tabs()) {
            ChmModel* chm = tab->AsChm();
            if (chm && chm->UsesNativeHtmlWindow() && tab->IsDocLoaded() && !tab->IsAboutTab()) {
                if (tab == currentTab) {
                    chm->ReloadCurrentPageForThemeChange();
                } else {
                    tab->reloadOnFocus = true;
                }
                continue;
            }
            if (!ShouldReloadForThemeChange(tab) || EngineMupdfTxtUsesRenderPalette(tab->GetEngine())) {
                continue;
            }
            if (tab == currentTab) {
                ApplyThemeChangeToTab(win, tab);
            } else {
                // Hidden tabs collapse multiple theme changes into one update
                // when selected instead of synchronously reparsing every book.
                tab->reloadOnFocus = true;
            }
        }
    }
    RerenderEverything();

    for (auto win : gWindows) {
        ResizePageImagePreview(win->hwndCanvas);
        DeleteObject(win->brControlBgColor);
        win->brControlBgColor = CreateSolidBrush(ThemeChromeBackgroundColor());

        RebuildMenuBarForWindow(win);
        // TODO: probably leaking toolbar image list
        UpdateToolbarAfterThemeChange(win);
        // Rebar border style changes with dark/light chrome and alters toolbar
        // height; RelayoutFrame must run so the canvas moves with the toolbar.
        ReflowMupdfRelayoutUiAfterCanvasResize(win);
        DisplayModel* dm = win->AsFixed();
        if (dm && !EngineIsProgressiveEbookLoading(dm->GetEngine())) {
            if (!IsReflowMupdfEpubEngine(dm->GetEngine())) {
                dm->OnMorePagesAvailablePreservingScroll(true, true);
            }
        } else if (dm) {
            dm->RecalcVisibleParts();
            if (dm->cb) {
                dm->cb->UpdateScrollbars(dm->canvasSize);
            }
        }
        RecreateFindBar(win);
        UpdateFindWindowTheme(win);
        if (UseDarkModeLib()) {
            // Fullscreen has no caption. setDarkTitleBarEx turns rounded corners,
            // Mica and the DWM frame back on, and a window that still carries a
            // maximized placement then yields the bottom edge to the taskbar.
            if (!win->isFullScreen && !win->presentation) {
                if (ThemeUsesDarkChrome()) {
                    DarkMode::setDarkTitleBarEx(win->hwndFrame, true);
                    DarkMode::setWindowMenuBarSubclass(win->hwndFrame);
                    InstallDarkMenuBarTheme(win->hwndFrame);
                    // DarkMode::setDarkTooltips(win->infotip->hwnd, (int)DarkMode::ToolTipsType::tooltip);
                } else {
                    DarkMode::setDarkTitleBarEx(win->hwndFrame, false);
                    DarkMode::removeWindowMenuBarSubclass(win->hwndFrame);
                    if (!win->tabsInTitlebar) {
                        dwm::ResetWindowCaptionColors(win->hwndFrame);
                    }
                }
            }
            DarkMode::setChildCtrlsTheme(win->hwndFrame);
            SyncCanvasScrollBarTheme(win);
        }
        UpdateMainWindowNativeChrome(win);
        ToolbarFindUpdateTheme(win);
        UpdateControlsColors(win);
        SidebarThumbsOnThemeChanged(win);
        UpdateWindowFrameBorderColor(win);
        uint flags = RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN;
        RedrawWindow(win->hwndFrame, nullptr, nullptr, flags);
    }
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND hwnd, LPARAM) -> BOOL {
            if (GetWindowLongW(hwnd, GWL_STYLE) & WS_CAPTION) {
                UpdateWindowCaptionTheme(hwnd);
            }
            return TRUE;
        },
        0);
    RefreshAllAppDialogsTheme();
    RefreshWordLookupTheme();
    RefreshSelectionToolbarTheme();
    RefreshAnnotHoverTheme();
    RefreshMarkupNoteTheme();
    RefreshEbookNoteTheme();
    // Prepare the translation / Ask AI popup while the frame is still frozen,
    // but do not paint it yet. Its controls update together with the frame below.
    RefreshInlineTranslatePopupTheme();
    RefreshDisplayFilterPanelsTheme();
    RefreshEditAnnotationsWindowsTheme();
    RefreshEbookAnnotationsWindowsTheme();

    if (frameLocked) {
        LockWindowUpdate(nullptr);
        RedrawWindow(frozenFrame, nullptr, nullptr,
                     RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME | RDW_UPDATENOW);
    }
    FinishInlineTranslatePopupTheme();
    // After DWM has finished the color change. Do not re-enter fullscreen
    // and do not toggle topmost; that flashes the taskbar.
    for (auto win : gWindows) {
        ReaffirmFullscreenShellAfterThemeChange(win);
    }
    logf("ThemeChange: total %.2f ms\n", TimeSinceInMs(themeStart));
}

static void RenameFileInHistory(const char* oldPath, const char* newPath) {
    logf("RenameFileInHistory: oldPath: '%s', newPath: '%s'\n", oldPath, newPath);
    if (path::IsSame(oldPath, newPath)) {
        return;
    }
    FileState* fs = gFileHistory.FindByPath(newPath);
    bool oldIsPinned = false;
    int oldOpenCount = 0;
    if (fs) {
        oldIsPinned = fs->isPinned;
        oldOpenCount = fs->openCount;
        gFileHistory.Remove(fs);
        // TODO: merge favorites as well?
        if (fs->favorites->size() > 0) {
            UpdateFavoritesTreeForAllWindows();
        }
        DeleteFileState(fs);
    }
    fs = gFileHistory.FindByName(oldPath, nullptr);
    if (fs) {
        SetFileStatePath(fs, newPath);
        // merge Frequently Read data, so that a file
        // doesn't accidentally vanish from there
        fs->isPinned = fs->isPinned || oldIsPinned;
        fs->openCount += oldOpenCount;
        // the thumbnail is recreated by LoadDocument
        delete fs->thumbnail;
        fs->thumbnail = nullptr;
    }
}

static void ReloadTab(WindowTab* tab) {
    // tab might have been closed, so first ensure it's still valid
    // https://github.com/sumatrapdfreader/sumatrapdf/issues/1958
    MainWindow* win = FindMainWindowByTab(tab);
    if (win == nullptr) {
        return;
    }
    tab->reloadOnFocus = true;
    if (tab == win->CurrentTab()) {
        // delay the reload slightly, in case we get another request immediately after this one
        SetTimer(win->hwndCanvas, AUTO_RELOAD_TIMER_ID, AUTO_RELOAD_DELAY_IN_MS, nullptr);
    }
}

static void ScheduleReloadTab(WindowTab* tab) {
    auto fn = MkFunc0<WindowTab>(ReloadTab, tab);
    uitask::Post(fn, "ReloadTab");
}

// return true if adjustd path
static bool AdjustPathForMaybeMovedFile(LoadArgs* args) {
    const char* path = args->FilePath();
    if (DocumentPathExists(path)) {
        return false;
    }
    bool failEarly = args->win && !args->forceReuse && !args->engine;
    bool fileInHistory = gFileHistory.FindByPath(path) != nullptr;
    if (!failEarly || !fileInHistory) {
        return failEarly;
    }
    // try to find non-existent files with history data
    // on a different removable drive before failing
    char* adjPath = str::DupTemp(path);
    if (AdjustVariableDriveLetter(adjPath)) {
        RenameFileInHistory(path, adjPath);
        args->SetFilePath(adjPath);
    }
    return false;
}

static void LoadDocumentMarkNotExist(MainWindow* win, const char* path, bool noSavePrefs) {
    ShowWindow(win->hwndFrame, SW_SHOW);

    // display the notification ASAP (SaveSettings() can introduce a notable delay)
    win->RedrawAll(true);

    if (!gFileHistory.MarkFileInexistent(path)) {
        return;
    }
    // TODO: handle this better. see https://github.com/sumatrapdfreader/sumatrapdf/issues/1674
    if (!noSavePrefs) {
        SaveSettings();
    }
    // update the Frequently Read list
    if (1 == gWindows.size() && gWindows.at(0)->IsCurrentTabAbout()) {
        gWindows.at(0)->RedrawAll(true);
    }
}

static void ShowFileNotFound(MainWindow* win, const char* path, bool noSavePrefs) {
    NotificationCreateArgs nargs;
    nargs.hwndParent = win->hwndCanvas;
    nargs.warning = true;
    nargs.msg = str::FormatTemp(_TRA("File %s not found"), path);
    ShowNotification(nargs);
    LoadDocumentMarkNotExist(win, path, noSavePrefs);
}

void ShowErrorLoadingNotification(MainWindow* win, const char* path, bool noSavePrefs) {
    WindowCompareOnDocumentReady(win, path, false);
    // TODO: same message as in Canvas.cpp to not introduce
    // new translation. Find a better message e.g. why failed.
    NotificationCreateArgs nargs;
    nargs.hwndParent = win->hwndCanvas;
    nargs.font = GetAppFontForHwnd(win->hwndCanvas);
    nargs.msg = str::FormatTemp(_TRA("Error loading %s"), path);
    nargs.warning = true;
    nargs.timeoutMs = 1000 * 5;
    ShowNotification(nargs);
    LoadDocumentMarkNotExist(win, path, noSavePrefs);
}

extern void SetTabState(WindowTab* tab, TabState* state);

// we call this via uitask::Post so that SaveSettings() doesn't run
// synchronously in the middle of LoadDocumentFinish while other
// documents may still be loading or tabs are being closed
// (fixes crashes with dangling tab->ctrl under rapid DDE opens + hooks)
static void SaveSettingsVoid() {
    SaveSettings();
}

// progressive ebook early display can attach a DisplayModel before
// LoadDocumentFinish runs SetInitialViewSettings (e.g. background tab)
static void EnsureDisplayModelPagesInfo(MainWindow* win, WindowTab* tab) {
    DisplayModel* dm = tab ? tab->AsFixed() : nullptr;
    if (!dm) {
        return;
    }
    bool needPagesInfo = !dm->pagesInfo;
    bool needZoom = !IsValidZoom(dm->zoomVirtual);
    if (!needPagesInfo && !needZoom) {
        return;
    }
    logf("SESSIONTRACE EnsurePages begin file='%s' needPages=%d needZoom=%d actualPage=%d\n", tab->filePath,
         needPagesInfo, needZoom, dm->CurrentPageNo());

    int dpi = gGlobalPrefs->customScreenDPI;
    if (dpi == 0) {
        dpi = DpiGetForHwnd(win->hwndFrame);
    }
    DisplayMode displayMode = gGlobalPrefs->defaultDisplayModeEnum;
    float zoomVirtual = gGlobalPrefs->defaultZoomFloat;
    int startPage = 1;
    int rotation = 0;
    if (tab->tabState) {
        displayMode = DisplayModeFromString(tab->tabState->displayMode, DisplayMode::Automatic);
        startPage = tab->tabState->pageNo;
        zoomVirtual = ZoomFromString(tab->tabState->zoom, zoomVirtual);
        rotation = tab->tabState->rotation;
    } else if (gGlobalPrefs->rememberStatePerDocument && tab->filePath) {
        FileState* fs = gFileHistory.FindByPath(tab->filePath);
        if (fs) {
            displayMode = DisplayModeFromString(fs->displayMode, DisplayMode::Automatic);
            startPage = fs->pageNo;
            zoomVirtual = ZoomFromString(fs->zoom, kZoomFitPage);
            rotation = fs->rotation;
        }
    }
    EngineBase* engine = tab->GetEngine();
    if (engine && engine->kind == kindEngineImage && gGlobalPrefs->imageUI.defaultZoomFloat != 0) {
        zoomVirtual = gGlobalPrefs->imageUI.defaultZoomFloat;
    }
    if (UsesEbookOpeningDefaults(tab->filePath) &&
        ((!tab->tabState && !gFileHistory.FindByPath(tab->filePath)) || displayMode == DisplayMode::Automatic)) {
        displayMode = GetDefaultEbookDisplayMode(tab->filePath);
    }
    if (!tab->tabState && zoomVirtual == kZoomFitPage && EngineMupdfFirstPageLooksFixedLayout(engine)) {
        zoomVirtual = kZoomFitWidth;
    }
    if (!IsValidZoom(zoomVirtual)) {
        zoomVirtual = kZoomFitWidth;
    }
    if (needPagesInfo) {
        dm->SetInitialViewSettings(displayMode, startPage, win->GetViewPortSize(), dpi);
    }
    if (needPagesInfo || needZoom) {
        dm->Relayout(zoomVirtual, rotation);
        // Relayout positions pages but does not show the scrollbar. A slow docx
        // finishes that layout while the chapter count still holds the document
        // lock, so the later progress update sees nothing left to do and the bar
        // stays hidden until the tab is focused again.
        if (dm->cb && win->ctrl == dm) {
            dm->cb->UpdateScrollbars(dm->canvasSize);
        }
    }
    ScrollState actual = dm->GetScrollState();
    logf(
        "SESSIONTRACE EnsurePages end file='%s' startPage=%d actualPage=%d scroll=%.1f,%.1f pending=%d "
        "pendingPage=%d\n",
        tab->filePath, startPage, actual.page, actual.x, actual.y, dm->hasPendingRestoreScroll,
        dm->pendingRestoreScroll.page);
}

static void EnforceMaxOpenDocuments(MainWindow* win, WindowTab* keepTab);

// attach a finished async load to a tab that is not currently selected
// (LoadDocumentFinish assumes CurrentTab() matches the tab bar selection)
static void AttachDocumentToBackgroundTab(LoadArgs* args, WindowTab* tab) {
    MainWindow* win = args->win;
    const char* fullPath = args->FilePath();
    DocController* ctrl = args->ctrl;
    ReportIf(!tab || !ctrl);
    if (!tab || !ctrl || !IsWindowTabValid(tab) || !IsMainWindowValid(win) || win->isBeingClosed) {
        SafeDeleteDocController(win, ctrl);
        args->ctrl = nullptr;
        return;
    }
    if (win->GetTabIdx(tab) < 0) {
        SafeDeleteDocController(win, ctrl);
        args->ctrl = nullptr;
        return;
    }

    tab->SetFilePath(fullPath);
    SafeDeleteDocController(win, tab->ctrl);
    tab->ctrl = ctrl;
    args->ctrl = nullptr;
    ApplyAutoOcrDefaultForTab(tab);
    if (gGlobalPrefs->rememberStatePerDocument) {
        FileState* ocrFs = gFileHistory.FindByPath(fullPath);
        if (ocrFs && !ocrFs->useDefaultState) {
            tab->autoOcrOn = ocrFs->autoOcrOn;
        }
        EnableAutoOcrIfTextlessScanPdf(tab);
        FileState* filterFs = ocrFs;
        if (filterFs && filterFs->useDefaultState) {
            filterFs = nullptr;
        }
        RestoreDisplayFilterForTab(tab, filterFs);
    } else {
        EnableAutoOcrIfTextlessScanPdf(tab);
        RestoreDisplayFilterForTab(tab, nullptr);
    }
    StampTabReflowThemeEpoch(tab);
    EngineMupdfSetReflowLoadWhenForeground(tab->GetEngine(), false);

    // A font reload may finish after the user switches to another tab.
    if (!tab->reloadForEbookFontChange) {
        LoadTabSidebarView(tab);
        tab->showToc = DefaultShowTocForPath(fullPath);
        FileState* fs = gGlobalPrefs->rememberStatePerDocument ? gFileHistory.FindByPath(fullPath) : nullptr;
        if ((!fs || fs->useDefaultState) && !tab->tabState && !args->tabState) {
            bool showToc = showTocByDefault(fullPath) || (gGlobalPrefs->showToc && tab->ctrl->HasToc());
            tab->showToc = DefaultSidebarForLoadedTab(tab, fullPath, showToc);
        }
    }
    if (tab->ctrl && !tab->ctrl->HasToc() && (SidebarView)tab->sidebarView == SidebarView::Bookmarks) {
        if (tab->showToc && SidebarViewAvailable(win, SidebarView::Thumbnails)) {
            tab->sidebarView = (int)SidebarView::Thumbnails;
        } else {
            tab->showToc = false;
        }
    }

    // Associate the saved state with this background tab before initializing
    // its layout, so fixed-layout documents start directly on the saved page.
    if (!tab->tabState && args->tabState) {
        tab->tabState = args->tabState;
        args->tabState = nullptr;
    }
    EnsureDisplayModelPagesInfo(win, tab);
    DisplayModel* backgroundDm = tab->AsFixed();
    if (backgroundDm) {
        ScrollState actual = backgroundDm->GetScrollState();
        logf(
            "SESSIONTRACE AttachBackground file='%s' actualPage=%d scroll=%.1f,%.1f tabStatePage=%d argsStatePage=%d\n",
            tab->filePath, actual.page, actual.x, actual.y, tab->tabState ? tab->tabState->pageNo : -1,
            args->tabState ? args->tabState->pageNo : -1);
    }

    // Defer SetTabState until LoadModelIntoTab selects this tab. Applying scroll
    // state here calls GoToPage -> UpdateScrollbars which uses win->AsFixed()
    // (the foreground tab), not tab->ctrl, and crashes during concurrent loads.
    if (tab->tabState) {
        tab->sidebarVisibilityManual = tab->sidebarVisibilityManual || tab->tabState->sidebarVisibilityManual;
        tab->showToc = ResolveRestoredSidebarVisibility(tab, tab->tabState->showToc);
        tab->tocState = *tab->tabState->tocState;
    } else {
        tab->showToc = ResolveRestoredSidebarVisibility(tab, tab->showToc);
    }

    // Already loaded into this background tab. needRefresh=true would leave
    // "[Changes detected; refreshing]" on the window title when the tab is selected.
    SetFrameTitleForTab(tab, false);
    UpdateTabTitle(tab);
    StampTabSourceFileTime(tab);

    const char* path = tab->filePath;
    ReportIf(tab->watcher);
    if (gGlobalPrefs->reloadModifiedDocuments) {
        auto fn = MkFunc0(ScheduleReloadTab, tab);
        bool enableManualCheck = true;
        tab->watcher = FileWatcherSubscribe(path, fn, enableManualCheck);
    }

    if (SettingsRememberOpenedFiles()) {
        FileState* ds = gFileHistory.MarkFileLoaded(fullPath);
        if (gGlobalPrefs->showStartPage) {
            CreateThumbnailForFile(win, ds);
        }
        if (!args->noSavePrefs) {
            auto fn = MkFunc0Void(SaveSettingsVoid);
            uitask::Post(fn, "SaveSettingsAfterDocLoad");
        }
    }

    if (CanAccessDisk() && !gPluginMode && !IsStressTesting()) {
        AddPathToRecentDocs(fullPath);
    }
    if (CanAccessDisk() && !gPluginMode) {
        file::DeleteZoneIdentifier(fullPath);
    }
    if (args->enforceOpenLimit && !args->lazyLoad && !args->sessionRestore) {
        EnforceMaxOpenDocuments(win, tab);
    }
}

// Apply saved reading state once the controller is attached.
// tab->tabState and args->tabState may still alias on older call sites.
// Free each object once. Without a controller, keep one copy on the tab:
// freeing it here left the in-flight load holding a dangling displayMode.
static void ConsumeLoadTabState(WindowTab* currTab, LoadArgs* args) {
    if (!currTab || !args) {
        return;
    }
    TabState* fromTab = currTab->tabState;
    TabState* fromArgs = args->tabState;
    if (fromTab && fromTab == fromArgs) {
        fromArgs = nullptr;
        args->tabState = nullptr;
    }
    if (!currTab->ctrl) {
        if (!fromTab && fromArgs) {
            currTab->tabState = fromArgs;
            args->tabState = nullptr;
        } else if (fromArgs) {
            FreeTabState(fromArgs);
            args->tabState = nullptr;
        }
        return;
    }
    TabState* apply = fromTab ? fromTab : fromArgs;
    if (apply) {
        SetTabState(currTab, apply);
    }
    // SetTabState can pump and a nested finish may already have freed these.
    if (fromTab && currTab->tabState == fromTab) {
        FreeTabState(fromTab);
        currTab->tabState = nullptr;
    }
    if (fromArgs && args->tabState == fromArgs) {
        FreeTabState(fromArgs);
        args->tabState = nullptr;
    }
}

static int CountOpenDocumentTabs(MainWindow* win) {
    int n = 0;
    if (!win) {
        return 0;
    }
    for (WindowTab* tab : win->Tabs()) {
        if (tab && !tab->IsAboutTab()) {
            n++;
        }
    }
    return n;
}

static bool WindowStillHasTab(MainWindow* win, WindowTab* tab) {
    if (!win || !tab) {
        return false;
    }
    for (WindowTab* t : win->Tabs()) {
        if (t == tab) {
            return true;
        }
    }
    return false;
}

// MaxOpenDocuments counts document tabs in this window. The home tab is not a
// document. Session restore reopens every saved tab, even past the limit.
static void EnforceMaxOpenDocuments(MainWindow* win, WindowTab* keepTab) {
    int maxDocs = gGlobalPrefs ? gGlobalPrefs->maxOpenDocuments : 0;
    if (maxDocs <= 0 || !win || !SettingsUseTabs()) {
        return;
    }
    while (CountOpenDocumentTabs(win) > maxDocs) {
        WindowTab* victim = nullptr;
        int nTabs = win->TabCount();
        for (int i = 0; i < nTabs; i++) {
            WindowTab* tab = win->GetTab(i);
            if (!tab || tab->IsAboutTab() || tab == keepTab) {
                continue;
            }
            victim = tab;
            break;
        }
        if (!victim) {
            return;
        }
        CloseTab(victim, false);
        if (!IsMainWindowValid(win) || win->isBeingClosed) {
            return;
        }
        if (WindowStillHasTab(win, victim)) {
            return;
        }
    }
}

MainWindow* LoadDocumentFinish(LoadArgs* args) {
    MainWindow* win = args->win;
    const char* fullPath = args->FilePath();
    // Only the tab this load is finishing. Clearing whichever tab is current
    // dropped asyncLoadPending on a book that was still opening, and the next
    // tab switch started a second load that reported 载入错误.
    if (win && win->CurrentTab()) {
        WindowTab* curr = win->CurrentTab();
        if (curr && (str::IsEmpty(curr->filePath) || str::EqI(curr->filePath, fullPath))) {
            curr->asyncLoadPending = false;
        }
    }

    WindowTab* reloadTab = win ? win->CurrentTab() : nullptr;
    bool fontReload =
        args->forceReuse && reloadTab && reloadTab->reloadForEbookFontChange && str::EqI(reloadTab->filePath, fullPath);
    HWND outline = fontReload && win->tocTreeView ? win->tocTreeView->hwnd : nullptr;
    bool outlineVisible = outline && IsWindowVisible(outline);
    if (outlineVisible) SendMessageW(outline, WM_SETREDRAW, FALSE, 0);
    defer {
        if (outlineVisible && IsWindow(outline)) {
            SendMessageW(outline, WM_SETREDRAW, TRUE, 0);
            RedrawWindow(outline, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
        }
    };

    bool openNewTab = SettingsUseTabs() && !args->forceReuse;
    ReportIf(openNewTab && args->forceReuse);

    if (win->IsCurrentTabAbout()) {
        // TODO: probably need to do it when switching tabs
        // invalidate the links on the Frequently Read page
        DeleteVecMembers(win->staticLinks);
        Rect rc = {};
        // TODO: a hack, need a way to clear tooltips
        win->infotip->Delete();
        win->DeleteToolTip();
        // there's no tab to reuse at this point
        args->forceReuse = false;
    } else {
        if (openNewTab) {
            SaveCurrentWindowTab(args->win);
        }
        if (fontReload) {
            // ReplaceDocumentInCurrentTab swaps and releases the previous
            // controller after initializing the new layout. Do not expose an
            // unloaded tab between the two models.
            FileWatcherUnsubscribe(reloadTab->watcher);
            reloadTab->watcher = nullptr;
        } else {
            CloseDocumentInCurrentTab(win, true, args->forceReuse);
        }
    }
    if (!args->forceReuse) {
        // insert a new tab for the loaded document
        WindowTab* tab = new WindowTab(win);
        tab->SetFilePath(fullPath);
        win->currentTabTemp = AddTabToWindow(win, tab);
        if (!args->lazyLoad && !args->sessionRestore) {
            args->enforceOpenLimit = true;
        }

        if (!IsMainWindowValid(win) || win->isBeingClosed) {
            return nullptr;
        }

        // logf("LoadDocument: !forceReuse, created win->CurrentTab() at 0x%p\n", win->CurrentTab());
    } else {
        WindowTab* reuseTab = win->CurrentTab();
        if (!reuseTab || !IsWindowTabValid(reuseTab)) {
            SafeDeleteDocController(win, args->ctrl);
            args->ctrl = nullptr;
            return nullptr;
        }
        reuseTab->SetFilePath(fullPath);
#if 0
        auto path = ToUtf8Temp(fullPath);
        logf("LoadDocument: forceReuse, set win->CurrentTab() (0x%p) filePath to '%s'\n", reuseTab, path.Get());
#endif
    }

    // TODO: stop remembering/restoring window positions when using tabs?
    args->placeWindow = !fontReload && !SettingsUseTabs();
    bool lazyLoad = args->lazyLoad;
    if (!lazyLoad) {
        if (!IsMainWindowValid(win) || win->isBeingClosed) {
            return nullptr;
        }
        ReplaceDocumentInCurrentTab(args, args->ctrl, nullptr);
    }

    if (!IsMainWindowValid(win) || win->isBeingClosed) {
        return nullptr;
    }

    if (gPluginMode) {
        // hide the menu for embedded documents opened from the plugin
        SetMenu(win->hwndFrame, nullptr);
        return win;
    }

    auto currTab = win->CurrentTab();
    if (!currTab || !IsWindowTabValid(currTab)) {
        return win;
    }
    const char* path = currTab->filePath;
#if 0
    int nPages = 0;
    if (currTab->ctrl) {
        nPages = currTab->ctrl->PageCount();
    }
    logf("LoadDocument: after ReplaceDocumentInCurrentTab win->CurrentTab() is 0x%p, path: '%s', %d pages\n", currTab,
         path.Get(), nPages);
#endif
    // Lazy load stores the state. A real load applies it after the controller
    // is attached. Do not free a state SetTabState could not apply.
    ConsumeLoadTabState(currTab, args);
    // A font-size reload uses the regular asynchronous EPUB open path. The
    // first coherent batch is now attached, so restore the saved reading
    // anchor without waiting for the remaining chapters to finish counting.
    FinishEbookFontAsyncReload(win, currTab, true);
    StampTabReflowThemeEpoch(currTab);
    // TODO: figure why we hit this.
    // happens when opening 3 files via "Open With"
    // the first file is loaded via cmd-line arg, the rest
    // via DDE Open command.
    ReportIf(currTab->watcher);

    if (gGlobalPrefs->reloadModifiedDocuments) {
        auto fn = MkFunc0(ScheduleReloadTab, currTab);
        // was gGlobalPrefs->enableTeXEnhancements because people complained
        // about network traffic. but then people complained it stopped working
        // we'll now recommend ReloadModifiedDocuments = false for those
        // who complain
        bool enableManualCheck = true;
        currTab->watcher = FileWatcherSubscribe(path, fn, enableManualCheck);
    }

    if (SettingsRememberOpenedFiles()) {
        ReportIf(!str::Eq(fullPath, path));
        FileState* ds = gFileHistory.MarkFileLoaded(fullPath);
        if (gGlobalPrefs->showStartPage) {
            CreateThumbnailForFile(win, ds);
        }
        // TODO: this seems to save the state of file that we just opened
        // add a way to skip saving currTab?
        if (!args->noSavePrefs) {
            auto fn = MkFunc0Void(SaveSettingsVoid);
            uitask::Post(fn, "SaveSettingsAfterDocLoad");
        }
    }

    // Add the file also to Windows' recently used documents (this doesn't
    // happen automatically on drag&drop, reopening from history, etc.)
    if (CanAccessDisk() && !gPluginMode && !IsStressTesting()) {
        AddPathToRecentDocs(fullPath);
    }

    // Remove Zone.Identifier (Mark of the Web) so that Windows Explorer
    // will show previews/thumbnails for this file without security warnings
    if (CanAccessDisk() && !gPluginMode) {
        file::DeleteZoneIdentifier(fullPath);
    }

    if (win->ctrl) {
        WindowTab* ocrTab = win->CurrentTab();
        if (ocrTab && EnableAutoOcrIfTextlessScanPdf(ocrTab)) {
            UpdateAutoOcrToolbarButton(win);
        }
        OcrScheduleForPage(win, win->ctrl->CurrentPageNo());
    }

    WindowCompareOnDocumentReady(win, fullPath, true);
    if (args->enforceOpenLimit && !args->lazyLoad && !args->sessionRestore) {
        EnforceMaxOpenDocuments(win, win->CurrentTab());
    }
    return win;
}

static const char* AsyncLoadingMessage(LoadArgs* args) {
    if (args && args->showLoadingProgress) {
        return _TRA("Applying ebook font, reformatting pages…");
    }
    const char* path = args ? args->FilePath() : nullptr;
    return str::FormatTemp(_TRA("Loading %s ..."), path::GetBaseNameTemp(path));
}

static WindowTab* FindFontReloadProgressTab(NotificationWnd* notification) {
    if (!notification) {
        return nullptr;
    }
    for (MainWindow* win : gWindows) {
        for (WindowTab* tab : win->Tabs()) {
            if (tab->fontReloadProgressNotif == notification) {
                return tab;
            }
        }
    }
    return nullptr;
}

static NotificationWnd* ShowLoadingNotif(MainWindow* win, LoadArgs* args) {
    NotificationCreateArgs nargs;
    nargs.hwndParent = win->hwndCanvas;
    // Stable group id (not FilePath pointer): otherwise a second StartLoadDocument
    // for the same path cannot replace the first loading banner.
    nargs.groupId = args && args->showLoadingProgress ? kNotifEbookFontLayout : kNotifDocumentLoading;
    // Several document loads can overlap. Each task owns its notification and
    // removes it when that task finishes; replacing an earlier notification
    // here would leave the earlier worker with a dangling NotificationWnd*.
    nargs.replaceExisting = args && args->showLoadingProgress;
    // Match window UI font / DPI (GetAppBiggerFont() can pick the wrong DPI hwnd
    // during cold start when the new frame is not yet foreground).
    nargs.font = GetAppFontForHwnd(win->hwndCanvas);
    nargs.msg = AsyncLoadingMessage(args);
    WindowTab* fontTab = args && args->showLoadingProgress ? win->CurrentTab() : nullptr;
    if (fontTab) {
        nargs.onRemoved = MkFunc1<WindowTab, NotificationWnd*>(
            [](WindowTab* tab, NotificationWnd* removed) {
                if (IsWindowTabValid(tab) && tab->fontReloadProgressNotif == removed) {
                    tab->fontReloadProgressNotif = nullptr;
                }
            },
            fontTab);
    }
    NotificationWnd* wnd = ShowNotification(nargs);
    if (fontTab) {
        fontTab->fontReloadProgressNotif = wnd;
    }
    RaiseDocumentLoadingNotification(win->hwndFrame, win->hwndCanvas);
    UpdateTocFilterForDocumentLoading(win);
    return wnd;
}

static void UpdateAsyncLoadingProgress(NotificationWnd* wnd, LoadArgs* args, int percent) {
    if (!wnd || !args || !args->showLoadingProgress) {
        return;
    }
    WindowTab* tab = FindFontReloadProgressTab(wnd);
    if (tab && tab->fontReloadProgressNotif == wnd && tab->fontReloadProgressPending) {
        UpdateEbookFontReloadProgress(tab, std::min(percent, 15));
    } else {
        UpdateNotificationProgress(wnd, AsyncLoadingMessage(args), percent);
    }
}

// Create/select a tab and show the window before the (slow) engine load finishes.
static void PrepareLoadingTab(MainWindow* win, LoadArgs* args) {
    if (!win || !args) {
        return;
    }
    const char* fullPath = args->FilePath();
    WindowTab* reloadTab = win->CurrentTab();
    if (args->forceReuse && reloadTab && reloadTab->reloadForEbookFontChange && reloadTab->ctrl &&
        str::EqI(reloadTab->filePath, fullPath)) {
        // Keep the old controller and chrome alive while the replacement is
        // formatted. Publishing an empty document here rebuilds the menu,
        // clears the outline and toggles toolbar controls on every size step.
        reloadTab->asyncLoadPending = true;
        return;
    }
    bool openNewTab = SettingsUseTabs() && !args->forceReuse;

    if (win->IsCurrentTabAbout()) {
        DeleteVecMembers(win->staticLinks);
        win->infotip->Delete();
        win->DeleteToolTip();
        openNewTab = SettingsUseTabs();
        args->forceReuse = false;
    } else if (openNewTab) {
        SaveCurrentWindowTab(win);
    }

    CloseDocumentInCurrentTab(win, true, args->forceReuse);

    if (openNewTab && win->tabsCtrl) {
        WindowTab* tab = new WindowTab(win);
        tab->SetFilePath(fullPath);
        // AddTabToWindow selects the tab → LoadModelIntoTab. Mark pending so it
        // does not call ReloadDocument / StartLoadDocument a second time.
        tab->asyncLoadPending = true;
        win->currentTabTemp = AddTabToWindow(win, tab);
        win->ctrl = nullptr;
        // Hide sidebar left over from the previous tab while the new doc loads.
        SetSidebarVisibility(win, false, gGlobalPrefs->showFavorites);
    } else if (!win->CurrentTab() && win->tabsCtrl) {
        // No-tabs mode can start from an empty window (TabCount()==0). Create a
        // shell tab before the async load so CurrentTab() and targetTab stay valid.
        WindowTab* tab = new WindowTab(win);
        tab->SetFilePath(fullPath);
        tab->asyncLoadPending = true;
        win->currentTabTemp = AddTabToWindow(win, tab);
        win->ctrl = nullptr;
        SetSidebarVisibility(win, false, gGlobalPrefs->showFavorites);
    } else if (win->CurrentTab()) {
        win->CurrentTab()->SetFilePath(fullPath);
        win->CurrentTab()->asyncLoadPending = true;
        TabsOnChangedDoc(win);
    }

    if (!IsMainWindowValid(win) || win->isBeingClosed) {
        return;
    }

    WindowTab* tab = win->CurrentTab();
    if (tab) {
        SetFrameTitleForTab(tab, false);
    }
    UpdateUiForCurrentTab(win);

    if (!IsWindowVisible(win->hwndFrame) && args->showWin) {
        ShowMainWindow(win, gGlobalPrefs->windowState);
    }
    win->RedrawAll(true);
}

static bool ShouldLoadDocumentAsync(const char* path, LoadArgs* args) {
    if (args->lazyLoad || args->syncLoad) {
        return false;
    }
    if (!gGlobalPrefs->chmUI.useFixedPageUI) {
        Kind kind = GuessFileTypeFromName(path);
        if (ChmModel::IsSupportedFileType(kind)) {
            return false;
        }
    }
    return true;
}

static MainWindow* MaybeCreateWindowForFileLoad(LoadArgs* args) {
    MainWindow* win = args->win;
    bool openNewTab = SettingsUseTabs() && !args->forceReuse;
    if (openNewTab && !args->win) {
        // modify the args so that we always reuse the same window
        // TODO: enable the tab bar if tabs haven't been initialized
        if (!gWindows.empty()) {
            win = gWindows.Last();
            args->win = win;
            args->isNewWindow = false;
        }
    }

    if (!win && 1 == gWindows.size() && gWindows.at(0)->IsCurrentTabAbout()) {
        win = gWindows.at(0);
        args->win = win;
        args->isNewWindow = false;
    } else if (!win || !openNewTab && !args->forceReuse && win->IsDocLoaded()) {
        MainWindow* currWin = win;
        // during startup, create window hidden to avoid flashing the about page;
        // it will be shown by ReplaceDocumentInCurrentTab or ShowMainWindow later
        win = CreateAndShowMainWindow(nullptr, !gIsStartup);
        if (!win) {
            return nullptr;
        }
        args->win = win;
        args->isNewWindow = true;
        if (currWin) {
            RememberFavTreeExpansionState(currWin);
            win->expandedFavorites = currWin->expandedFavorites;
        }
    }
    return win;
}

struct LoadDocumentAsyncData {
    EbookReadestPageCss fontReloadPage{};
    NotificationWnd* wndNotif = nullptr;
    LoadArgs* args = nullptr;
    EngineBase* engine = nullptr;
    WindowTab* targetTab = nullptr;
    volatile LONG displayedOnUI = 0;
    volatile LONG asyncFinishEntered = 0;
    // UI thread only. Early display and the worker completion both finish the
    // load; a second entry used to apply a TabState the first entry had freed.
    int finishDepth = 0;
    bool releaseAfterFinish = false;
    LoadDocumentAsyncData() = default;
    ~LoadDocumentAsyncData() { delete args; }
};

// thread_local: multiple RunAsync load threads can overlap (e.g. restore tabs);
// a single global was overwritten and paired the wrong engine with LoadArgs.
static thread_local LoadDocumentAsyncData* gCurrentAsyncLoad = nullptr;

struct EarlyEngineDisplayTask {
    EngineBase* engine = nullptr;
    LoadDocumentAsyncData* d = nullptr;
};

static void ReleaseAsyncLoad(LoadDocumentAsyncData* d) {
    if (!d) {
        return;
    }
    if (d->finishDepth > 0) {
        // Still inside FinishAsyncDocumentLoad, which may have pumped this
        // completion. The outer frame deletes after it is done with d.
        d->releaseAfterFinish = true;
        return;
    }
    delete d;
}

static void FinishAsyncDocumentLoad(LoadDocumentAsyncData* d) {
    if (!d) {
        return;
    }
    // Claim before any UI that pumps, so the worker completion cannot run a
    // second finish while this one is still applying tab state.
    if (InterlockedExchange(&d->displayedOnUI, 1) != 0) {
        return;
    }
    d->finishDepth++;
    defer {
        d->finishDepth--;
    };
    auto args = d->args;
    MainWindow* win = args->win;
    if (!IsMainWindowValid(win) || win->isBeingClosed) {
        if (args->ctrl) {
            SafeDeleteDocController(win, args->ctrl);
            args->ctrl = nullptr;
        }
        return;
    }
    WindowTab* tab = d->targetTab;
    if (!tab || !IsWindowTabValid(tab)) {
        tab = nullptr;
    }
    if (!tab) {
        tab = win->CurrentTab();
    }
    int tabIdx = tab ? win->GetTabIdx(tab) : -1;
    if (tabIdx < 0) {
        tab = nullptr;
    }
    int selectedIdx = win->tabsCtrl ? win->tabsCtrl->GetSelected() : -1;
    // win->ctrl can still reference targetTab between a tab click and LoadModelIntoTab
    bool isForegroundTab = !SettingsUseTabs();
    if (!isForegroundTab) {
        isForegroundTab = (tabIdx >= 0 && tabIdx == selectedIdx) || (tab && win->ctrl && win->ctrl == tab->ctrl);
    }

    args->activateExisting = false;
    if (tab) {
        tab->asyncLoadPending = false;
    }
    if (isForegroundTab) {
        win->currentTabTemp = nullptr;
        LoadDocumentFinish(args);
    } else if (tab && args->ctrl) {
        AttachDocumentToBackgroundTab(args, tab);
    } else if (args->ctrl) {
        // Tab was closed during load: destroy the orphaned controller to avoid a leak.
        SafeDeleteDocController(win, args->ctrl);
        args->ctrl = nullptr;
    }
}

static void EarlyEngineDisplayUI(EarlyEngineDisplayTask* task) {
    AutoDelete delTask(task);
    LoadDocumentAsyncData* d = task->d;
    defer {
        if (d && d->wndNotif) {
            WindowTab* tab = d->targetTab;
            if (d->args->showLoadingProgress && tab && IsWindowTabValid(tab) && tab->fontReloadProgressPending &&
                tab->fontReloadProgressNotif == d->wndNotif) {
                UpdateEbookFontReloadProgress(tab, 15);
            } else {
                UpdateAsyncLoadingProgress(d->wndNotif, d->args, 100);
                RemoveNotification(d->wndNotif);
            }
            d->wndNotif = nullptr;
        }
        // The worker completion ran reentrantly and left deletion to us.
        if (d && d->releaseAfterFinish && d->finishDepth == 0) {
            delete d;
        }
    };
    if (!d || !task->engine) {
        return;
    }
    auto args = d->args;
    if (args->ctrl) {
        return;
    }
    MainWindow* win = args->win;
    if (!IsMainWindowValid(win) || win->isBeingClosed) {
        return;
    }
    if (task->engine->pageCount <= 0) {
        return;
    }

    DisplayModel* dm = new DisplayModel(task->engine, win->cbHandler);
    VerifyController(dm, args->FilePath());
    gMostRecentlyOpenedDoc = dm;
    args->ctrl = dm;
    d->engine = nullptr;

    FinishAsyncDocumentLoad(d);
}

void NotifyEngineDisplayReady(EngineBase* engine) {
    if (!gCurrentAsyncLoad || !engine) {
        return;
    }
    const char* enginePath = engine->FilePath();
    const char* loadPath = gCurrentAsyncLoad->args->FilePath();
    if (!str::Eq(enginePath, loadPath)) {
        return;
    }
    auto* task = new EarlyEngineDisplayTask();
    task->engine = engine;
    task->d = gCurrentAsyncLoad;
    auto fn = MkFunc0<EarlyEngineDisplayTask>(EarlyEngineDisplayUI, task);
    uitask::Post(fn, "EarlyEngineDisplay");
}

static void LoadDocumentAsyncFinish(LoadDocumentAsyncData* d) {
    if (!d) {
        return;
    }
    // Re-entry from a pump inside FinishAsyncDocumentLoad. The outer call deletes d.
    if (InterlockedExchange(&d->asyncFinishEntered, 1) != 0) {
        return;
    }
    if (d->wndNotif) {
        WindowTab* tab = d->targetTab;
        if (d->args->showLoadingProgress && tab && IsWindowTabValid(tab) && tab->fontReloadProgressPending &&
            tab->fontReloadProgressNotif == d->wndNotif) {
            UpdateEbookFontReloadProgress(tab, 15);
        } else {
            UpdateAsyncLoadingProgress(d->wndNotif, d->args, 100);
            RemoveNotification(d->wndNotif);
        }
        d->wndNotif = nullptr;
    }

    if (InterlockedCompareExchange(&d->displayedOnUI, 0, 0) != 0) {
        ReleaseAsyncLoad(d);
        return;
    }

    auto args = d->args;
    MainWindow* win = args->win;
    if (!IsMainWindowValid(win)) {
        ReleaseAsyncLoad(d);
        return;
    }
    if (win->isBeingClosed) {
        ReleaseAsyncLoad(d);
        return;
    }
    const char* path = args->FilePath();
    if (!args->ctrl && d->engine && d->engine->pageCount > 0) {
        args->ctrl = new DisplayModel(d->engine, win->cbHandler);
        VerifyController(args->ctrl, path);
        gMostRecentlyOpenedDoc = args->ctrl;
        d->engine = nullptr;
    }
    if (!args->ctrl) {
        // Early display can attach the book and drop this task's engine pointer
        // before we get here. That open succeeded.
        if (InterlockedCompareExchange(&d->displayedOnUI, 0, 0) != 0) {
            ReleaseAsyncLoad(d);
            return;
        }
        WindowTab* failTab = d->targetTab;
        if (!failTab || !IsWindowTabValid(failTab)) {
            failTab = win->CurrentTab();
        }
        if (failTab && failTab->ctrl && path && str::EqI(failTab->filePath, path)) {
            failTab->asyncLoadPending = false;
            ReleaseAsyncLoad(d);
            return;
        }
        if (failTab) {
            failTab->asyncLoadPending = false;
        }
        FinishEbookFontAsyncReload(win, failTab, false);
        ShowErrorLoadingNotification(win, path, args->noSavePrefs);
        // re-sync win->ctrl with current tab after ShowErrorLoadingNotification
        // which can pump messages and change tab selection
        WindowTab* currTab = win->CurrentTab();
        win->ctrl = currTab ? currTab->ctrl : nullptr;
        ReleaseAsyncLoad(d);
        return;
    }
    FinishAsyncDocumentLoad(d);
    ReleaseAsyncLoad(d);
}

// Progress notification payload posted from archive extraction (worker
// thread) to the UI thread. The NotificationWnd* is safe to use without
// a separate validity check because every progress task is enqueued
// before LoadDocumentAsyncFinish (which calls RemoveNotification), and
// uitask runs posted tasks in FIFO order on the UI thread.
struct ExtractProgressUITask {
    NotificationWnd* wnd;
    char* path; // owned by the task; duped on the worker thread
    int nDecoded;
    int nTotal;
    bool ebookFontSizeChange;
};

static void UpdateLoadingNotifUI(ExtractProgressUITask* task) {
    AutoDelete delTask(task);
    AutoFreeStr delPath(task->path);
    if (!task->wnd) {
        return;
    }
    const char* basename = path::GetBaseNameTemp(task->path);
    const char* loading = task->ebookFontSizeChange ? _TRA("Applying ebook font, reformatting pages…")
                                                    : str::FormatTemp(_TRA("Loading %s ..."), basename);
    TempStr msg;
    if (task->nTotal > 0) {
        msg = str::FormatTemp("%s (%d/%d)", loading, task->nDecoded, task->nTotal);
    } else {
        msg = str::FormatTemp("%s (%d)", loading, task->nDecoded);
    }
    if (task->ebookFontSizeChange && task->nTotal > 0) {
        int percent = 10 + CalcPerc(task->nDecoded, task->nTotal) * 5 / 100;
        WindowTab* tab = FindFontReloadProgressTab(task->wnd);
        if (tab && tab->fontReloadProgressNotif == task->wnd) {
            UpdateEbookFontReloadProgress(tab, percent);
        } else {
            UpdateNotificationProgress(task->wnd, loading, percent);
        }
    } else {
        NotificationUpdateMessage(task->wnd, msg);
    }
}

struct ExtractProgressState {
    NotificationWnd* wnd;
    const char* path;
    DWORD lastUpdate;
    bool ebookFontSizeChange;
};

static void OnExtractProgress(ExtractProgressState* s, ArchiveExtractProgress* p) {
    // throttle: the last callback (with nDecoded == nTotal) always posts
    // so the final count is displayed; intermediate callbacks post at
    // most once every 100 ms.
    bool isFinal = (p->nTotal > 0 && p->nDecoded == p->nTotal);
    DWORD now = GetTickCount();
    if (!isFinal && (now - s->lastUpdate) < 100) {
        return;
    }
    s->lastUpdate = now;

    auto* task = new ExtractProgressUITask;
    task->wnd = s->wnd;
    task->path = str::Dup(s->path);
    task->nDecoded = p->nDecoded;
    task->nTotal = p->nTotal;
    task->ebookFontSizeChange = s->ebookFontSizeChange;
    auto fn = MkFunc0<ExtractProgressUITask>(UpdateLoadingNotifUI, task);
    uitask::Post(fn, "ExtractProgress");
}

// Progress payload for the network-drive copy step, rendered as
// "Copying <name>: 12.38 MB / 45.00 MB" so users can see large copies
// making progress. nDecoded/nTotal from OnExtractProgress's task carry
// counts; this task carries byte totals instead.
struct CopyProgressUITask {
    NotificationWnd* wnd;
    char* path;
    i64 bytesCopied;
    i64 bytesTotal;
};

static void UpdateCopyNotifUI(CopyProgressUITask* task) {
    AutoDelete delTask(task);
    AutoFreeStr delPath(task->path);
    if (!task->wnd) {
        return;
    }
    const char* basename = path::GetBaseNameTemp(task->path);
    TempStr copied = str::FormatSizeShortTemp(task->bytesCopied, nullptr);
    TempStr msg;
    if (task->bytesTotal > 0) {
        TempStr total = str::FormatSizeShortTemp(task->bytesTotal, nullptr);
        msg = str::FormatTemp("Copying %s: %s / %s", basename, copied, total);
    } else {
        msg = str::FormatTemp("Copying %s: %s", basename, copied);
    }
    NotificationUpdateMessage(task->wnd, msg);
}

struct CopyProgressState {
    NotificationWnd* wnd;
    const char* path;
};

static void OnFileCopyProgress(CopyProgressState* s, file::CopyProgress* p) {
    auto* task = new CopyProgressUITask;
    task->wnd = s->wnd;
    task->path = str::Dup(s->path);
    task->bytesCopied = p->bytesCopied;
    task->bytesTotal = p->bytesTotal;
    auto fn = MkFunc0<CopyProgressUITask>(UpdateCopyNotifUI, task);
    uitask::Post(fn, "CopyProgress");
}

static void LoadDocumentAsync(LoadDocumentAsyncData* d) {
    auto args = d->args;
    AtomicIntInc(&gDangerousThreadCount);
    MainWindow* win = args->win;
    HwndPasswordUI pwdUI(win->hwndFrame ? win->hwndFrame : nullptr);
    const char* path = args->FilePath();
    bool chmInFixedUI = gGlobalPrefs->chmUI.useFixedPageUI;

    // wire up the archive extraction progress callback so eager-load
    // archives (small cbx / epub / fb2z) can update the "Loading ..."
    // notification.
    ExtractProgressState progState;
    progState.wnd = d->wndNotif;
    progState.path = path;
    progState.lastUpdate = 0;
    progState.ebookFontSizeChange = args->showLoadingProgress;
    gArchiveProgressCb = MkFunc1<ExtractProgressState, ArchiveExtractProgress*>(OnExtractProgress, &progState);

    // also wire up the file-copy progress callback so the cbx
    // network-drive caching step (runs before archive open) reports bytes
    // copied into the same loading notification.
    CopyProgressState copyState;
    copyState.wnd = d->wndNotif;
    copyState.path = path;
    file::gFileCopyProgressCb = MkFunc1<CopyProgressState, file::CopyProgress*>(OnFileCopyProgress, &copyState);

    gCurrentAsyncLoad = d;
    InterlockedExchange(&d->displayedOnUI, 0);

    EngineBase* engine = args->engine;
    if (!engine) {
        // Lay the book out to the window on this first pass. A second pagination
        // after the window is shown fights the background loader and the UI hangs.
        if (d->fontReloadPage.active) {
            EbookReadestPageRemember(d->fontReloadPage);
        } else {
            RememberReadestOpeningPage(win, path);
        }
        engine = CreateEngineFromFile(path, &pwdUI, chmInFixedUI);
    }

    gArchiveProgressCb = {};
    file::gFileCopyProgressCb = {};

    d->engine = engine;
    if (!engine) {
        args->ctrl = CreateControllerForEngineOrFile(nullptr, path, &pwdUI, win);
        d->engine = nullptr;
    } else if (engine->pageCount <= 0) {
        SafeEngineRelease(&engine);
        d->engine = nullptr;
        args->ctrl = nullptr;
    } else {
        bool progressiveReflow = EngineIsProgressiveEbookLoading(engine);
        bool earlyDisplayed = InterlockedCompareExchange(&d->displayedOnUI, 0, 0) != 0;
        if (!progressiveReflow && !earlyDisplayed) {
            // Build large outline→TocTree off the UI thread. Otherwise
            // SetSidebarVisibility → LoadTocTree → GetToc freezes the UI for
            // multi-second textbook opens (e.g. ~2.6s / 7750 bookmarks).
            if (engine->kind == kindEngineMupdf && EngineMupdfHasOutline(engine)) {
                engine->GetToc();
            }
            args->ctrl = new DisplayModel(engine, win->cbHandler);
            VerifyController(args->ctrl, path);
            gMostRecentlyOpenedDoc = args->ctrl;
            d->engine = nullptr;
        } else if (args->ctrl || earlyDisplayed) {
            // EarlyEngineDisplayUI already transferred engine ownership to DisplayModel.
            d->engine = nullptr;
        }
    }

    gCurrentAsyncLoad = nullptr;

    auto fn = MkFunc0<LoadDocumentAsyncData>(LoadDocumentAsyncFinish, d);
    uitask::Post(fn, "TaskLoadDocumentAsyncFinish");
    AtomicIntDec(&gDangerousThreadCount);
}

void StartLoadDocument(LoadArgs* argsIn) {
    if (gCrashOnOpen) {
        log("LoadDocumentAsync: about to call CrashMe()\n");
        CrashMe();
    }

    MainWindow* win = argsIn->win;
    bool failEarly = AdjustPathForMaybeMovedFile(argsIn);
    const char* path = argsIn->FilePath();
    if (failEarly) {
        ShowFileNotFound(win, path, argsIn->noSavePrefs);
        return;
    }

    if (argsIn->activateExisting) {
        MainWindow* existing = FindMainWindowByFile(path, true);
        if (existing) {
            existing->Focus();
            ReloadExistingIfDiskChanged(existing, path);
            return;
        }
    }

    win = MaybeCreateWindowForFileLoad(argsIn);
    if (!win) {
        return;
    }

    auto wndNotif = ShowLoadingNotif(win, argsIn);
    UpdateAsyncLoadingProgress(wndNotif, argsIn, 10);
    LoadArgs* args = argsIn->Clone();
    // Opening defaults would place the saved line in a temporary pagination.
    EbookReadestPageCss reloadPage{};
    if (args->forceReuse && IsEbookFontAsyncReload(win->CurrentTab()) && win->AsFixed() &&
        EngineUsesReadestWindowPage(win->AsFixed()->GetEngine()) && !EbookLayoutSizeIsUserOverride()) {
        DisplayModel* dm = win->AsFixed();
        int w, h, cols, gap;
        if (MeasureReadestEbookPage(win, dm, false, dm->GetDisplayMode(), &w, &h, &cols, &gap)) {
            EbookReadestPageFromViewport(w, h, cols, gap, ReadestDisplayDpi(win, dm), &reloadPage,
                                         dm->zoomVirtual == kZoomFitWidth);
        }
    }

    bool willCreateNewTab = SettingsUseTabs() && !args->forceReuse;
    int tabsBeforeLoad = win->TabCount();
    PrepareLoadingTab(win, args);
    if (!args->lazyLoad && !args->sessionRestore && SettingsUseTabs() && win->TabCount() > tabsBeforeLoad) {
        args->enforceOpenLimit = true;
    }
    if (win->CurrentTab()) {
        args->forceReuse = true;
    } else if (willCreateNewTab && win->tabsCtrl) {
        args->forceReuse = true;
    }

    // when using mshtml to display CHM files, we can't load in a thread
    // TODO: that's because we create web control on a thread which
    // violates threading rules and that happens as part of CreateControllerForEngineOrFile()
    // we could probably delay creating web control but that's more complicated
    if (!gGlobalPrefs->chmUI.useFixedPageUI) {
        Kind kind = GuessFileTypeFromName(path);
        bool isChm = ChmModel::IsSupportedFileType(kind);
        if (isChm) {
            // TODO: repeating the code below
            DocController* ctrl = nullptr;
            HwndPasswordUI pwdUI(win->hwndFrame ? win->hwndFrame : nullptr);
            EngineBase* engine = args->engine;
            args->ctrl = CreateControllerForEngineOrFile(engine, path, &pwdUI, win);
            RemoveNotification(wndNotif);
            if (!args->ctrl) {
                ShowErrorLoadingNotification(win, path, args->noSavePrefs);
                // re-sync win->ctrl with current tab after ShowErrorLoadingNotification
                // which can pump messages and change tab selection
                WindowTab* currTab = win->CurrentTab();
                win->ctrl = currTab ? currTab->ctrl : nullptr;
                delete args;
                return;
            }
            args->activateExisting = false;
            LoadDocumentFinish(args);
            delete args;
            return;
        }
    }

    auto data = new LoadDocumentAsyncData;
    data->fontReloadPage = reloadPage;
    data->wndNotif = wndNotif;
    data->args = args;
    data->targetTab = win->CurrentTab();
    auto fn = MkFunc0<LoadDocumentAsyncData>(LoadDocumentAsync, data);
    RunAsync(fn, "LoadDocumentThread");
}

// remember which files failed to open so that a failure to
// open a file doesn't block next/prev file in
static StrVec gFilesFailedToOpen;

MainWindow* LoadDocument(LoadArgs* args) {
    if (gCrashOnOpen) {
        log("LoadDocument: about to call CrashMe()\n");
        CrashMe();
    }

    const char* path = args->FilePath();
    if (args->activateExisting) {
        MainWindow* existing = FindMainWindowByFile(path, true);
        if (existing) {
            existing->Focus();
            ReloadExistingIfDiskChanged(existing, path);
            return existing;
        }
    }

    MainWindow* win = args->win;
    bool failEarly = AdjustPathForMaybeMovedFile(args);

    // fail fast if the file doesn't exist and there is a window the user
    // has just been interacting with
    if (failEarly) {
        ShowFileNotFound(win, path, args->noSavePrefs);
        return nullptr;
    }

    if (ShouldLoadDocumentAsync(path, args)) {
        StartLoadDocument(args);
        return args->win;
    }

    win = MaybeCreateWindowForFileLoad(args);
    if (!win) {
        return nullptr;
    }

    auto timeStart = TimeGet();
    HwndPasswordUI pwdUI(win->hwndFrame);
    DocController* ctrl = nullptr;
    if (!args->lazyLoad) {
        ctrl = CreateControllerForEngineOrFile(args->engine, path, &pwdUI, win);
        {
            auto durMs = TimeSinceInMs(timeStart);
            if (ctrl) {
                int nPages = ctrl->PageCount();
                logf("LoadDocument: %.2f ms, %d pages for '%s'\n", (float)durMs, nPages, path);
            } else {
                logf("LoadDocument: failed to load '%s' in %.2f ms\n", path, (float)durMs);
                AppendIfNotExists(&gFilesFailedToOpen, path);
            }
        }

        if (!ctrl) {
            // ensure window is visible even if loading failed
            // (it may have been created hidden during startup)
            if (!IsWindowVisible(win->hwndFrame)) {
                ShowMainWindow(win, gGlobalPrefs->windowState);
            }
            ShowErrorLoadingNotification(win, path, args->noSavePrefs);
            // re-sync win->ctrl with current tab after ShowErrorLoadingNotification
            // which can pump messages and change tab selection
            WindowTab* currTab = win->CurrentTab();
            win->ctrl = currTab ? currTab->ctrl : nullptr;
            return win;
        }
    }
    args->ctrl = ctrl;
    return LoadDocumentFinish(args);
}

// Recreate the shared canvas back-buffer and paint synchronously after a tab
// switch so stale pixels from the previous tab cannot bleed through.
static void TabSwitchDeferredLayoutSync(WindowTab* tab) {
    if (!tab || !IsWindowTabValid(tab) || !tab->win || !IsMainWindowValid(tab->win)) {
        return;
    }
    if (tab->win->isBeingClosed) {
        return;
    }
    DisplayModel* dm = tab->ctrl ? tab->ctrl->AsFixed() : nullptr;
    if (!dm || !dm->pagesInfo || tab->win->ctrl != dm) {
        if (dm) {
            dm->tabSwitchLayoutSyncPending = false;
        }
        return;
    }
    ScrollState before = dm->GetScrollState();
    logf("SESSIONTRACE DeferredLayout begin file='%s' actualPage=%d scroll=%.1f,%.1f pending=%d pendingPage=%d\n",
         tab->filePath, before.page, before.x, before.y, dm->hasPendingRestoreScroll, dm->pendingRestoreScroll.page);
    dm->tabSwitchLayoutSyncPending = false;
    dm->OnMorePagesAvailable(true, false);
    ScrollState after = dm->GetScrollState();
    logf("SESSIONTRACE DeferredLayout end file='%s' actualPage=%d scroll=%.1f,%.1f pending=%d pendingPage=%d\n",
         tab->filePath, after.page, after.x, after.y, dm->hasPendingRestoreScroll, dm->pendingRestoreScroll.page);
    UpdateToolbarPageText(tab->win, dm->PageCount());
}

static void RepaintCanvasAfterTabSwitch(MainWindow* win, bool discardEbookTiles) {
    if (!IsMainWindowValid(win) || !win->hwndCanvas) {
        return;
    }
    win->UpdateCanvasSize();
    DisplayModel* dm = win->AsFixed();
    if (dm) {
        gRenderCache->CancelRendering(dm);
        EngineBase* engine = dm->GetEngine();
        if (discardEbookTiles && engine && IsReflowableEbookEngine(engine)) {
            if (gWarmColorPreview)
                gRenderCache->KeepForColorTransition(dm);
            else
                gRenderCache->FreeForDisplayModel(dm);
            dm->RepaintDisplay();
        } else {
            gRenderCache->KeepForDisplayModel(dm, dm);
        }
    }
    InvalidateRect(win->hwndCanvas, nullptr, TRUE);
    ScheduleRepaint(win, 0);
}

static void DeferredApplyTabReloadOnFocus(WindowTab* tab) {
    if (!tab || !IsWindowTabValid(tab)) {
        return;
    }
    MainWindow* win = tab->win;
    if (!IsMainWindowValid(win) || win->isBeingClosed) {
        return;
    }
    if (win->CurrentTab() != tab || !tab->reloadOnFocus) {
        return;
    }
    ApplyTabReloadOnFocus(win, tab, false);
    if (win->CurrentTab() != tab) {
        return;
    }
    // Do not CancelRendering/KeepForDisplayModel here: theme CSS just queued
    // replacement tiles. Canceling them leaves stale dark bitmaps on screen
    // until the user turns the page.
    if (win->hwndCanvas) {
        InvalidateRect(win->hwndCanvas, nullptr, TRUE);
        ScheduleRepaint(win, 0);
    }
}

// Loads document data into the MainWindow.
void LoadModelIntoTab(WindowTab* tab) {
    if (!tab) {
        return;
    }

    MainWindow* win = tab->win;
    SuspendPdfSplit(win);
    ClosePageImagePreview(win->hwndCanvas);
    WindowTab* prevTab = win->CurrentTab();
    const bool switchingTab = (tab != prevTab);
    if (switchingTab && win->mouseAction == MouseAction::ImageRegion) CancelDrag(win);
    logf("SESSIONTRACE LoadModelIntoTab begin file='%s' switching=%d loaded=%d tabStatePage=%d\n", tab->filePath,
         switchingTab, tab->ctrl != nullptr, tab->tabState ? tab->tabState->pageNo : -1);
    if (switchingTab) {
        if (win->hwndFindEdit || win->findThread || win->findCountThread) {
            ResetFindUIForTabSwitch(win);
        }
        ParkAskAiSidebar(prevTab);
        // Embedded PDF Sound/RichMedia/Screen audio is global; stop when leaving the tab.
        LookupAudioStop();
        if (prevTab) {
            EngineMupdfClearReflowUiWantsDocLock(prevTab->GetEngine());
        }
        CancelReflowThemeRetry(win);
    }
    if (gGlobalPrefs->lazyLoading && win->ctrl && !tab->ctrl && !tab->IsAboutTab()) {
        // Do not ShowNotification(kNotifDocumentLoading) here. StartLoadDocument
        // already owns that banner (PrepareLoadingTab marks asyncLoadPending, or
        // ReloadDocument below creates one). A second banner was never removed and
        // stuck after the load finished (stacked "Loading …" toasts).
        // The frame is already on screen. ShowWindow(SW_SHOW) in the first seconds
        // after a maximized startup applies the still-unset restored placement and
        // minimizes the window; it does not come back.
        if (!IsWindowVisible(win->hwndFrame)) {
            if (IsZoomed(win->hwndFrame)) {
                ShowWindow(win->hwndFrame, SW_SHOWMAXIMIZED);
            } else if (IsIconic(win->hwndFrame)) {
                ShowWindow(win->hwndFrame, SW_RESTORE);
            } else {
                ShowWindow(win->hwndFrame, SW_SHOWNA);
            }
        }
        win->RedrawAll(true);
    }
    // ShowWindow / RedrawAll can pump messages, potentially destroying win
    if (!IsMainWindowValid(win)) {
        return;
    }
    if (win->ctrl && !WinCtrlIsOwnedByAnyTab(win, win->ctrl)) {
        win->ctrl = nullptr;
    }
    CloseDocumentInCurrentTab(win, true, false);

    win->currentTabTemp = tab;
    win->ctrl = tab->ctrl;
    // CurrentTab() is the tab we just showed. Pause a PDF clip that belongs to another tab.
    if (switchingTab) {
        PdfPageAudioPauseIfNotCurrent();
    }

    DisplayModel* dmSwitch = tab->ctrl ? tab->ctrl->AsFixed() : nullptr;
    if (dmSwitch && switchingTab && dmSwitch->ShouldDeferLayoutSyncOnTabFocus()) {
        dmSwitch->tabSwitchLayoutSyncPending = true;
    }

    if (switchingTab && prevTab) {
        EngineMupdfSetReflowLoadWhenForeground(prevTab->GetEngine(), false);
    }

    bool rerenderAfterTheme = false;
    bool refreshSelectionAfterTheme = false;
    // Apply EPUB palette CSS before the first paint so the opening frame uses
    // the current theme + document color mode instead of stale opposite-color tiles.
    if (!tab->IsAboutTab() && tab->ctrl && tab->reloadOnFocus && TabNeedsReflowThemeApply(tab) &&
        !tab->reloadForEbookFontChange) {
        ApplyThemeChangeToTab(win, tab, false);
        if (!TabNeedsReflowThemeApply(tab)) {
            tab->reloadOnFocus = false;
        } else {
            ScheduleReflowThemeRetry(win, tab);
        }
    }
    // Resume progressive chapter counting only after CSS, so the loader does
    // not hold docLock during the palette update.
    EngineMupdfSetReflowLoadWhenForeground(tab->GetEngine(), true);
    if (!tab->IsAboutTab() && tab->ctrl && tab->reloadOnFocus) {
        if (switchingTab) {
            auto fn = MkFunc0<WindowTab>(DeferredApplyTabReloadOnFocus, tab);
            uitask::Post(fn, "DeferredTabReload");
        } else {
            ApplyTabReloadOnFocus(win, tab, false);
        }
    }

    DisplayModel* dmAfterTheme = tab->AsFixed();
    if (dmAfterTheme && IsReflowableEbookEngine(tab->GetEngine()) &&
        tab->lastDarkModeEpoch != gRenderCache->darkModeEpoch) {
        if (IsReflowableMupdfForTheme(tab->GetEngine())) {
            gRenderCache->CancelRendering(dmAfterTheme);
            gRenderCache->FreeForDisplayModel(dmAfterTheme);
        } else {
            gRenderCache->CancelRendering(dmAfterTheme);
            gRenderCache->FreeForDisplayModel(dmAfterTheme);
            EbookAnnotationsInvalidateLayoutCaches(tab);
            rerenderAfterTheme = true;
            refreshSelectionAfterTheme = true;
        }
        tab->lastDarkModeEpoch = gRenderCache->darkModeEpoch;
    }

    if (win->AsChm()) {
        win->AsChm()->SetParentHwnd(win->hwndCanvas);
    } else if (win->AsFixed() && win->uiaProvider) {
        // tell UI Automation about content change
        win->uiaProvider->OnDocumentLoad(win->AsFixed());
    }

    UpdateUiForCurrentTab(win);
    PickAnotherRandomPromotion();

    EnsureDisplayModelPagesInfo(win, tab);

    DisplayModel* dm = tab->ctrl ? tab->ctrl->AsFixed() : nullptr;
    if (dm && dm->pagesInfo) {
        if (refreshSelectionAfterTheme) {
            dm->OnMorePagesAvailablePreservingScroll(true, false);
            UpdateToolbarPageText(win, dm->PageCount());
        } else if (dm->tabSwitchLayoutSyncPending) {
            auto fn = MkFunc0<WindowTab>(TabSwitchDeferredLayoutSync, tab);
            uitask::Post(fn, "TabSwitchLayoutSync");
        } else {
            dm->OnMorePagesAvailable(true, false);
            UpdateToolbarPageText(win, dm->PageCount());
        }
    } else if (dm) {
        dm->tabSwitchLayoutSyncPending = false;
    }
    if (refreshSelectionAfterTheme) {
        RefreshTextSelectionAfterLayoutChange(tab, win);
        ResyncReadAloudAfterLayoutChange(tab, win);
    }

    if (win->InPresentation()) {
        SetSidebarVisibility(win, tab->showTocPresentation, gGlobalPrefs->showFavorites);
    } else {
        SetSidebarVisibility(win, tab->showToc, gGlobalPrefs->showFavorites);
    }
    BindAskAiSidebar(tab);

    if (dm) {
        if (tab->canvasRc != win->canvasRc) {
            auto viewPort = win->GetViewPortSize();
            win->ctrl->SetViewPortSize(viewPort);
        }
        if (tab->tabState) {
            TabState* state = tab->tabState;
            logf("SESSIONTRACE LoadModelIntoTab applying file='%s' tabStatePage=%d\n", tab->filePath, state->pageNo);
            SetTabState(tab, state);
            // A pumped load finish may already have applied and freed this state.
            if (tab->tabState == state) {
                FreeTabState(state);
                tab->tabState = nullptr;
            }
        } else if (tab->canvasRc == win->canvasRc) {
            // avoid double setting of scroll state -> it gets triggered by SetViewPortSize();
            dm->SetScrollState(dm->GetScrollState());
        }
        if (dm->InPresentation() != win->InPresentation()) {
            dm->SetInPresentation(win->InPresentation());
        }
        ScrollState actual = dm->GetScrollState();
        logf("SESSIONTRACE LoadModelIntoTab end file='%s' actualPage=%d scroll=%.1f,%.1f pending=%d pendingPage=%d\n",
             tab->filePath, actual.page, actual.x, actual.y, dm->hasPendingRestoreScroll,
             dm->pendingRestoreScroll.page);
    } else if (win->AsChm()) {
        win->AsChm()->RestoreCurrentTopic();
    }
    RestorePdfSplit(win, tab);
    tab->canvasRc = win->canvasRc;

    win->showSelection = tab->selectionOnPage != nullptr;
    if (win->uiaProvider) {
        win->uiaProvider->OnSelectionChanged();
    }

    HwndSetFocus(win->hwndFrame);
    if (tab->IsAboutTab()) {
        DeleteVecMembers(win->staticLinks);
        InvalidateRect(win->hwndCanvas, nullptr, TRUE);
        UpdateWindow(win->hwndCanvas);
    } else if (!tab->ctrl) {
        // Shell tabs from session restore need a real load; tabs created by
        // PrepareLoadingTab already have StartLoadDocument in flight.
        if (!tab->asyncLoadPending) {
            ReloadDocument(win, false);
        }
        RepaintCanvasAfterTabSwitch(win, false);
    } else {
        RepaintCanvasAfterTabSwitch(win, rerenderAfterTheme);
        // A background-loaded tab never ran the foreground load's OCR
        // scheduling. Switching between documents on the same page number
        // also may not produce a page-change notification.
        if (win->CurrentTab() == tab && win->ctrl == tab->ctrl) {
            OcrScheduleForPage(win, win->ctrl->CurrentPageNo());
        }
    }
    if (tab->AsFixed()) {
        tab->lastDarkModeEpoch = gRenderCache->darkModeEpoch;
    }
    UpdateAnnotToolToolbarButtons(win);
    UpdateDisplayFilterToolbarButton(win);
    if (IsDisplayFilterPanelVisible(win)) {
        HideDisplayFilterPanel(win);
    }
    if (IsMainWindowValid(win)) {
        WindowCompareOnViewChanged(win);
    }
}

enum class MeasurementUnit {
    pt,
    mm,
    in
};

static TempStr FormatCursorPositionTemp(EngineBase* engine, PointF pt, MeasurementUnit unit) {
    if (pt.x < 0) {
        pt.x = 0;
    }
    if (pt.y < 0) {
        pt.y = 0;
    }
    pt.x /= engine->GetFileDPI();
    pt.y /= engine->GetFileDPI();

    // for MeasurementUnit::in
    float factor = 1;
    const char* unitName = "in";
    switch (unit) {
        case MeasurementUnit::pt:
            factor = 72;
            unitName = "pt";
            break;

        case MeasurementUnit::mm:
            factor = 25.4f;
            unitName = "mm";
            break;
    }

    char* xPos = str::FormatFloatWithThousandSepTemp((double)pt.x * (double)factor);
    char* yPos = str::FormatFloatWithThousandSepTemp((double)pt.y * (double)factor);
    if (unit != MeasurementUnit::in) {
        // use similar precision for all units
        int xLen = str::Leni(xPos);
        if (str::IsDigit(xPos[xLen - 2])) {
            xPos[xLen - 1] = '\0';
        }
        int yLen = str::Leni(yPos);
        if (str::IsDigit(yPos[yLen - 2])) {
            yPos[yLen - 1] = '\0';
        }
    }
    return fmt::FormatTemp("%s x %s %s", xPos, yPos, unitName);
}

static auto cursorPosUnit = MeasurementUnit::pt;
void UpdateCursorPositionHelper(MainWindow* win, Point pos, NotificationWnd* wnd) {
    ReportIf(!win->AsFixed());
    EngineBase* engine = win->AsFixed()->GetEngine();
    PointF pt = win->AsFixed()->CvtFromScreen(pos);
    char* posStr = FormatCursorPositionTemp(engine, pt, cursorPosUnit);
    char* selStr = nullptr;
    if (!win->selectionMeasure.IsEmpty()) {
        pt = PointF(win->selectionMeasure.dx, win->selectionMeasure.dy);
        selStr = FormatCursorPositionTemp(engine, pt, cursorPosUnit);
    }

    char* posInfo = fmt::FormatTemp("%s %s", _TRA("Cursor position:"), posStr);
    if (selStr) {
        posInfo = fmt::FormatTemp("%s - %s %s", posInfo, _TRA("Selection:"), selStr);
    }
    NotificationUpdateMessage(wnd, posInfo);
}

// re-render the document currently displayed in this window
void RefreshAnnotationOverlay(MainWindow* win) {
    if (!win || !win->hwndCanvas) {
        return;
    }
    InvalidateRect(win->hwndCanvas, nullptr, FALSE);
    UpdateWindow(win->hwndCanvas);
    if (win->hwndPdfSplit && IsWindowVisible(win->hwndPdfSplit)) {
        InvalidateRect(win->hwndPdfSplit, nullptr, FALSE);
        UpdateWindow(win->hwndPdfSplit);
    }
}

void MainWindowRerender(MainWindow* win, bool includeNonClientArea) {
    RefreshPdfSplit(win);
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return;
    }
    gRenderCache->CancelRendering(dm);
    gRenderCache->KeepForDisplayModel(dm, dm);
    // KeepForDisplayModel() invalidates visible tiles and CancelRendering()
    // drops their pending requests. Queue the visible pages again now instead
    // of relying on a later scroll/paint to do it. This is especially
    // important when returning from a forced color theme to native colors.
    dm->RenderVisibleParts();
    if (includeNonClientArea) {
        win->RedrawAllIncludingNonClient();
    } else {
        win->RedrawAll(true);
    }
}

static bool AnnotationWantsPendingOverlay(Annotation* annot) {
    if (!annot) {
        return false;
    }
    if (IsPdfTextMarkupAnnotation(annot)) {
        return true;
    }
    switch (annot->type) {
        case AnnotationType::Ink:
        case AnnotationType::PolyLine:
        case AnnotationType::Line:
        case AnnotationType::Square:
        case AnnotationType::Circle:
        case AnnotationType::FreeText:
        case AnnotationType::Stamp:
            return true;
        default:
            return false;
    }
}

static void CachePendingAnnotationPreview(WindowTab* tab, WindowTab::PdfMarkupOverlayAnnot& entry) {
    DisplayModel* dm = tab->AsFixed();
    AnnotationType type = entry.annot->type;
    if (!dm ||
        (type != AnnotationType::Stamp && type != AnnotationType::Line && type != AnnotationType::Ink &&
         type != AnnotationType::PolyLine && type != AnnotationType::Square && type != AnnotationType::Circle &&
         type != AnnotationType::Underline && type != AnnotationType::Squiggly && type != AnnotationType::StrikeOut)) {
        return;
    }
    entry.appearanceZoom = dm->GetZoomSafe(entry.pageNo);
    entry.appearanceRotation = dm->GetRotation();
    entry.appearanceBitmap = RenderAnnotationPreviewBitmap(entry.annot, entry.appearanceZoom, entry.appearanceRotation,
                                                           &entry.appearanceOrigin);
}

static void AddPdfMarkupOverlay(WindowTab* tab, int pageNo, Annotation* annot) {
    if (!tab || !annot || pageNo <= 0 || !AnnotationWantsPendingOverlay(annot)) {
        return;
    }
    for (auto& entry : tab->pdfMarkupOverlays) {
        if (entry.annot == annot) {
            entry.pageNo = pageNo;
            DeleteObject(entry.appearanceBitmap);
            entry.appearanceBitmap = nullptr;
            CachePendingAnnotationPreview(tab, entry);
            return;
        }
    }
    WindowTab::PdfMarkupOverlayAnnot entry{pageNo, annot};
    CachePendingAnnotationPreview(tab, entry);
    tab->pdfMarkupOverlays.Append(entry);
}

void MarkPdfAnnotationStandIn(WindowTab* tab, Annotation* annot) {
    if (!tab || !annot || annot->pageNo <= 0) {
        return;
    }
    AddPdfMarkupOverlay(tab, annot->pageNo, annot);
}

// Refresh a page in the background; optionally draw text markup as overlay until tiles catch up.
void MainWindowRerenderAnnotationChange(MainWindow* win, int pageNo, Annotation* overlayAnnot) {
    RefreshPdfSplit(win);
    DisplayModel* dm = win->AsFixed();
    WindowTab* tab = win->CurrentTab();
    if (!dm || !tab) {
        win->RedrawAll(true);
        return;
    }
    if (pageNo > 0) {
        AddPdfMarkupOverlay(tab, pageNo, overlayAnnot);
        RectF bounds = overlayAnnot ? GetBounds(overlayAnnot) : dm->GetEngine()->PageMediabox(pageNo);
        gRenderCache->CancelRendering(dm);
        gRenderCache->Invalidate(dm, pageNo, bounds);
    } else {
        gRenderCache->CancelRendering(dm);
    }
    dm->RenderVisibleParts();
    // A canvas update does not require erasing and synchronously repainting
    // every child window. Keep the old page visible until its new tile arrives.
    InvalidateRect(win->hwndCanvas, nullptr, FALSE);
}

static void RerenderEverything() {
    for (auto* win : gWindows) {
        MainWindowRerender(win);
    }
}

static void RerenderFixedPage() {
    for (auto* win : gWindows) {
        if (win->AsFixed()) {
            MainWindowRerender(win, true);
        }
    }
}

static void ApplyDocumentColorModeChangeToTab(MainWindow* win, WindowTab* tab) {
    if (!win || !tab || !tab->IsDocLoaded() || tab->IsAboutTab()) {
        return;
    }
    EngineBase* engine = tab->GetEngine();
    if (EngineMupdfTxtUsesRenderPalette(engine)) {
        return;
    }
    if (IsReflowableMupdfForTheme(engine)) {
        ReflowLoadingPauseScope reflowPause(engine);
        DisplayModel* dm = tab->AsFixed();
        if (!RelayoutMupdfForThemeChangeWithProgressUi(win, engine)) {
            if (dm) {
                gRenderCache->CancelRendering(dm);
                gRenderCache->FreeForDisplayModel(dm);
            }
            ScheduleReflowThemeRetry(win, tab);
            return;
        }
        if (dm) {
            gRenderCache->CancelRendering(dm);
            gRenderCache->FreeForDisplayModel(dm);
            RefreshDisplayModelAfterThemeChange(dm, tab == win->CurrentTab());
        }
        ReloadTocUiAfterReflowReparse(win, tab, false);
        tab->reloadOnFocus = false;
        StampTabReflowThemeEpoch(tab);
        CancelReflowThemeRetry(win);
        return;
    }
    ChmModel* chm = tab->AsChm();
    if (chm && chm->UsesNativeHtmlWindow()) {
        chm->ClearUrlDataCache();
        if (tab == win->CurrentTab()) {
            chm->ReloadCurrentPageForThemeChange();
        } else {
            tab->reloadOnFocus = true;
        }
    }
}

static void ApplyDocumentColorModeChangeToAllTabs() {
    BumpReflowThemeEpoch();
    for (MainWindow* win : gWindows) {
        WindowTab* current = win->CurrentTab();
        for (WindowTab* tab : win->Tabs()) {
            if (tab == current) {
                ApplyDocumentColorModeChangeToTab(win, tab);
                continue;
            }
            EngineBase* engine = tab->GetEngine();
            ChmModel* chm = tab->AsChm();
            if ((IsReflowableMupdfForTheme(engine) && !EngineMupdfTxtUsesRenderPalette(engine)) ||
                (chm && chm->UsesNativeHtmlWindow())) {
                tab->reloadOnFocus = true;
            }
        }
    }
}

void UpdateAfterEbookLayoutChange() {
    for (MainWindow* win : gWindows) {
        WindowTab* current = win->CurrentTab();
        for (WindowTab* tab : win->Tabs()) {
            if (!ShouldReloadForThemeChange(tab)) {
                continue;
            }
            if (tab == current) {
                ApplyEbookFontSizeChangeToTab(win, tab);
            } else {
                CaptureFontReloadAnchor(tab);
                SaveTabFontReloadScroll(tab, CaptureFontReloadScroll(tab), true);
                tab->reloadOnFocus = true;
            }
        }
    }
}

static void UpdateBookFontSize(const char* filePath) {
    for (MainWindow* win : gWindows) {
        for (WindowTab* tab : win->Tabs()) {
            if (!str::EqI(tab->filePath, filePath) || !SupportsEbookFontSizeChange(tab)) continue;
            if (tab == win->CurrentTab()) {
                ApplyEbookFontSizeChangeToTab(win, tab);
            } else {
                CaptureFontReloadAnchor(tab);
                SaveTabFontReloadScroll(tab, CaptureFontReloadScroll(tab), true);
                tab->reloadOnFocus = true;
            }
        }
    }
}

struct EbookFontSizeChangeTask {
    MainWindow* win = nullptr;
    WindowTab* tab = nullptr;
    int pendingSteps = 0;
    HWND timerHwnd = nullptr;
};

static constexpr UINT_PTR kEbookFontSizeDebounceTimerId = 0x104;
static constexpr UINT_PTR kOnlineSpeechPreparationTimerId = 0x107;
static constexpr UINT kEbookFontSizeDebounceMs = 280;
static EbookFontSizeChangeTask gEbookFontSizeTask;
static bool gEbookFontSizeTaskPosted = false;

static void ApplyEbookFontSizeChangeToTab(MainWindow* win, WindowTab* tab, const FontReloadScrollAnchor* savedAnchor) {
    if (!win || !tab || !tab->IsDocLoaded() || tab->IsAboutTab()) {
        return;
    }
    FontReloadScrollAnchor anchor = savedAnchor ? *savedAnchor : CaptureFontReloadScroll(tab);
    EngineBase* engine = tab->GetEngine();
    if (IsReflowableMupdfForTheme(engine)) {
        // A font-size change invalidates pagination, rendered pages and text hit
        // geometry at the same time. Use the same asynchronous open path as a
        // normal file open: it publishes one coherent batch with the new CSS,
        // then counts the rest of the chapters progressively in the background.
        // This also avoids pairing a new bitmap with stale structured text.
        StartEbookFontAsyncReload(win, tab, anchor, true);
        return;
    }
    if (IsReflowableEbookEngine(engine)) {
        ApplyFontChangeToTab(win, tab, anchor, false, true);
    }
}

static void ApplyPendingEbookFontSizeChange();

bool SupportsEpubParagraphLayout(WindowTab* tab) {
    if (!tab || !tab->filePath) {
        return false;
    }
    EngineBase* engine = tab->GetEngine();
    if (engine && engine->kind == kindEngineMobi) {
        return true;
    }
    return IsReflowableMupdfForTheme(engine) &&
           (EngineMupdfUsesEpubLayout(engine) || str::EqI(engine->defaultExt, ".fb2") ||
            (str::EqI(engine->defaultExt, ".txt") && str::EndsWithI(tab->filePath, ".txt")));
}

void ShowEpubParagraphLayoutMenu(MainWindow* win) {
    WindowTab* tab = win->CurrentTab();
    if (!SupportsEpubParagraphLayout(tab) || tab->asyncLoadPending || tab->holdPaintForFontReload) {
        return;
    }
    EpubParagraphLayout layout = GetEpubParagraphLayout(tab->filePath);
    const auto defaults = gGlobalPrefs->eBookUI;
    struct Section {
        const char* name;
        int* value;
        int EBookUI::* defaultValue;
        const char* choices[4];
    };
    const Section sections[] = {
        {_TRA("Paragraph spacing"),
         &layout.paragraphSpacing,
         &EBookUI::defaultEpubParagraphSpacing,
         {_TRA("Default"), _TRA("Compact"), _TRA("Medium"), _TRA("Loose")}},
        {_TRA("Line spacing"),
         &layout.lineSpacing,
         &EBookUI::defaultEpubLineSpacing,
         {_TRA("Default"), _TRA("Compact"), _TRA("Medium"), _TRA("Loose")}},
        {_TRA("First-line indent"),
         &layout.firstLineIndent,
         &EBookUI::defaultEpubFirstLineIndent,
         {_TRA("Default"), _TRA("No indent"), _TRA("Two-character indent")}},
        {_TRA("Text alignment"),
         &layout.alignment,
         &EBookUI::defaultEpubTextAlignment,
         {_TRA("Default"), _TRA("Align left"), _TRA("Justified")}},
    };
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }
    constexpr int kChoices = 4;
    constexpr int kSectionCommands = kChoices + 2;
    constexpr UINT kReset = dimofi(sections) * kSectionCommands + 1;
    for (int i = 0; i < dimofi(sections); i++) {
        HMENU submenu = CreatePopupMenu();
        if (!submenu) {
            DestroyMenu(menu);
            return;
        }
        const Section& section = sections[i];
        int first = i * kSectionCommands + 1;
        int preset = defaults.*section.defaultValue;
        const char* defaultLabel = preset > 0 && preset < kChoices && section.choices[preset] ? section.choices[preset]
                                                                                              : _TRA("Original layout");
        for (int j = 0; j < kChoices && section.choices[j]; j++) {
            const char* label =
                j == 0 ? str::FormatTemp(_TRA("Follow default (%s)"), defaultLabel) : section.choices[j];
            AppendMenuW(submenu, MF_STRING | (j == *section.value ? MF_CHECKED : MF_UNCHECKED), first + j,
                        ToWStrTemp(label));
        }
        AppendMenuW(submenu, MF_SEPARATOR, 0, nullptr);
        bool canSetDefault = *section.value > 0 && *section.value < kChoices && section.choices[*section.value] &&
                             *section.value != preset;
        AppendMenuW(submenu, MF_STRING | (canSetDefault ? MF_ENABLED : MF_GRAYED), first + kChoices,
                    ToWStrTemp(_TRA("Set current value as default")));
        if (preset != 0) {
            AppendMenuW(submenu, MF_STRING, first + kChoices + 1, ToWStrTemp(_TRA("Clear global default")));
        }
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)submenu, ToWStrTemp(section.name));
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    bool hasOverrides = layout.HasAdjustments();
    AppendMenuW(menu, MF_STRING | (hasOverrides ? MF_ENABLED : MF_GRAYED), kReset,
                ToWStrTemp(_TRA("Reset paragraph layout")));
    const TbIcon iconKinds[] = {TbIcon::EpubParagraphSpacing, TbIcon::EpubLineSpacing, TbIcon::EpubFirstLineIndent,
                                TbIcon::EpubTextAlign, TbIcon::EpubLayoutReset};
    // Draw the icon from owner-draw data. A system hbmpItem makes Windows size
    // the row to the bitmap and clip the label.
    MarkMenuOwnerDraw(menu, false, false);
    int iconPx = DpiScale(win->hwndFrame, 16);
    bool themedPopup = ThemeUsesDarkChrome() || ThemeUsesEyeCareChrome();
    auto colors = ThemeMenuColors();
    HBITMAP icons[dimofi(iconKinds)]{};
    defer {
        for (HBITMAP bmp : icons) {
            if (bmp) {
                DeleteObject(bmp);
            }
        }
    };
    for (int i = 0; i < dimofi(iconKinds); i++) {
        bool disabled = iconKinds[i] == TbIcon::EpubLayoutReset && !hasOverrides;
        COLORREF color = themedPopup ? (disabled ? colors.disabledText : colors.text)
                                     : GetSysColor(disabled ? COLOR_GRAYTEXT : COLOR_MENUTEXT);
        icons[i] = CreateSvgIconAlphaBitmap(iconPx, iconKinds[i], color);
    }
    auto setIcon = [&](int pos, int iconIndex) {
        if (!icons[iconIndex]) {
            return;
        }
        if (SetMenuOwnerDrawIcon(menu, pos, icons[iconIndex])) {
            return;
        }
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_BITMAP;
        info.hbmpItem = icons[iconIndex];
        SetMenuItemInfoW(menu, (UINT)pos, TRUE, &info);
    };
    for (int i = 0; i < dimofi(sections); i++) {
        setIcon(i, i);
    }
    setIcon(dimofi(sections) + 1, dimofi(iconKinds) - 1);
    Rect button = GetToolbarButtonScreenRect(win, CmdEpubParagraphLayout);
    POINT point{button.x, button.y + button.dy};
    if (button.IsEmpty()) {
        GetCursorPos(&point);
    }
    UINT flags = TPM_RETURNCMD | TPM_TOPALIGN | (IsUIRtl() ? TPM_RIGHTALIGN | TPM_LAYOUTRTL : TPM_LEFTALIGN);
    UINT selected = TrackPopupMenu(menu, flags, point.x, point.y, 0, win->hwndFrame, nullptr);
    DestroyMenu(menu);
    if (!selected || selected > kReset || !IsMainWindowValid(win) || win->CurrentTab() != tab) {
        return;
    }
    if (selected == kReset) {
        layout = {0, 0, 0, 0, layout.mode};
    } else {
        int index = (int)selected - 1;
        const Section& section = sections[index / kSectionCommands];
        int& value = *section.value;
        int next = index % kSectionCommands;
        if (next >= kChoices) {
            gGlobalPrefs->eBookUI.*section.defaultValue = next == kChoices ? value : 0;
        } else {
            if (value == next) {
                return;
            }
            value = next;
        }
    }
    SetEpubParagraphLayout(tab->filePath, layout);
    SetToolbarButtonCheckedState(win, CmdEpubParagraphLayout,
                                 GetEffectiveEbookParagraphLayout(tab->filePath).HasAdjustments());
    StartEbookFontAsyncReload(win, tab, CaptureFontReloadScroll(tab), true);
    SaveSettings();
}

static void ToggleEpubParagraphLayout(MainWindow* win) {
    WindowTab* tab = win->CurrentTab();
    if (!SupportsEpubParagraphLayout(tab)) return;
    bool enabled = GetEffectiveEbookParagraphLayout(tab->filePath).HasAdjustments();
    if (tab->asyncLoadPending || tab->holdPaintForFontReload) {
        SetToolbarButtonCheckedState(win, CmdEpubParagraphLayout, enabled);
        return;
    }
    EpubParagraphLayout layout = GetEpubParagraphLayout(tab->filePath);
    layout.mode = enabled ? EpubParagraphLayoutMode::Original : EpubParagraphLayoutMode::Enhanced;
    SetEpubParagraphLayout(tab->filePath, layout);
    SetToolbarButtonCheckedState(win, CmdEpubParagraphLayout, !enabled);
    StartEbookFontAsyncReload(win, tab, CaptureFontReloadScroll(tab), true);
    SaveSettings();
}

static void ScheduleEbookFontSizeChangeIfNeeded() {
    if (gEbookFontSizeTask.pendingSteps == 0 || !gEbookFontSizeTask.win) {
        return;
    }
    if (gEbookFontSizeTask.timerHwnd && IsWindow(gEbookFontSizeTask.timerHwnd)) {
        KillTimer(gEbookFontSizeTask.timerHwnd, kEbookFontSizeDebounceTimerId);
    }
    HWND hwnd = gEbookFontSizeTask.win->hwndFrame;
    gEbookFontSizeTask.timerHwnd = hwnd;
    gEbookFontSizeTaskPosted = true;
    if (SetTimer(hwnd, kEbookFontSizeDebounceTimerId, kEbookFontSizeDebounceMs, nullptr) == 0) {
        gEbookFontSizeTask.timerHwnd = nullptr;
        uitask::Post(MkFunc0Void(ApplyPendingEbookFontSizeChange), "EbookFontSize");
    }
}

static void ApplyPendingEbookFontSizeChange() {
    MainWindow* win = gEbookFontSizeTask.win;
    int steps = gEbookFontSizeTask.pendingSteps;
    gEbookFontSizeTask.pendingSteps = 0;
    if (!win || !IsMainWindowValid(win) || steps == 0) {
        gEbookFontSizeTaskPosted = false;
        return;
    }
    WindowTab* tab = gEbookFontSizeTask.tab;
    if (win->CurrentTab() != tab || !SupportsEbookFontSizeChange(tab)) {
        gEbookFontSizeTaskPosted = false;
        return;
    }
    while (steps != 0) {
        int dir = steps > 0 ? 1 : -1;
        if (!AdjustEbookFontSize(dir, tab->filePath)) break;
        steps -= dir;
    }
    UpdateBookFontSize(tab->filePath);
    SaveSettings();
    ToolbarUpdateStateForWindow(win, false);
    gEbookFontSizeTaskPosted = false;
    ScheduleEbookFontSizeChangeIfNeeded();
}

static bool SwitchEbookDisplayMode(MainWindow* win, DisplayMode displayMode, bool keepContinuous) {
    WindowTab* tab = win->CurrentTab();
    if (!tab || !SupportsEbookFontSizeChange(tab) || !UsesEbookOpeningDefaults(tab->filePath)) return false;

    // Apply queued font adjustments before switching views. Each book shares one
    // size across views, so switching alone never requests a font rebuild.
    bool pendingSize = gEbookFontSizeTask.tab == tab && gEbookFontSizeTask.pendingSteps != 0;
    if (!pendingSize) {
        win->ctrl->SetDisplayMode(displayMode, keepContinuous);
        SaveSettings();
        return true;
    }
    if (gEbookFontSizeTask.timerHwnd && IsWindow(gEbookFontSizeTask.timerHwnd)) {
        KillTimer(gEbookFontSizeTask.timerHwnd, kEbookFontSizeDebounceTimerId);
    }
    int steps = gEbookFontSizeTask.pendingSteps;
    while (steps != 0) {
        int dir = steps > 0 ? 1 : -1;
        if (!AdjustEbookFontSize(dir, tab->filePath)) break;
        steps -= dir;
    }
    gEbookFontSizeTask = {};
    gEbookFontSizeTaskPosted = false;
    FontReloadScrollAnchor anchor = CaptureFontReloadScroll(tab);
    win->ctrl->SetDisplayMode(displayMode, keepContinuous);
    anchor.displayMode = win->ctrl->GetDisplayMode();
    SaveSettings();
    ApplyEbookFontSizeChangeToTab(win, tab, &anchor);
    return true;
}

void RequestEbookFontSizeChange(MainWindow* win, int direction) {
    if (!win || direction == 0) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !SupportsEbookFontSizeChange(tab)) {
        return;
    }
    if (direction > 0 && !CanIncreaseEbookFontSize(tab->filePath)) {
        return;
    }
    if (direction < 0 && !CanDecreaseEbookFontSize(tab->filePath)) {
        return;
    }
    if (gEbookFontSizeTask.tab != tab) gEbookFontSizeTask.pendingSteps = 0;
    gEbookFontSizeTask.win = win;
    gEbookFontSizeTask.tab = tab;
    gEbookFontSizeTask.pendingSteps += direction;
    ScheduleEbookFontSizeChangeIfNeeded();
}

static void RequestEbookFontSizeReset(MainWindow* win) {
    if (!win) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !SupportsEbookFontSizeChange(tab)) {
        return;
    }
    if (gEbookFontSizeTask.timerHwnd && IsWindow(gEbookFontSizeTask.timerHwnd)) {
        KillTimer(gEbookFontSizeTask.timerHwnd, kEbookFontSizeDebounceTimerId);
    }
    gEbookFontSizeTask = {};
    gEbookFontSizeTaskPosted = false;
    if (!ResetEbookFontSize(tab->filePath)) {
        return;
    }
    UpdateBookFontSize(tab->filePath);
    SaveSettings();
    ToolbarUpdateStateForWindow(win, false);
}

void UpdateDocumentColors(bool rerender, bool updateReflowDocuments) {
    COLORREF bg;
    COLORREF text = ThemePageRenderColors(bg, true);
    COLORREF link = ThemePageLinkColor();
    static bool s_lastPreservePdfImagesInDarkMode = false;
    static int s_lastPreservePdfImagesMinSize = -1;
    static int s_lastPdfDarkModeRenderer = -1;
    static int s_lastPdfDocumentColorMode = -1;
    static int s_lastImageDarkStrategy = -1;
    static bool s_lastThemeUsesDarkChrome = false;
    static bool s_lastThemeUsesOriginalPageColors = false;
    bool preservePdfImages = PdfSmartModePreservesEmbeddedImages();
    int preserveMinSize = preservePdfImages ? GetPreservePdfImagesMinSize() : 0;
    int pdfDarkModeRenderer = (int)GetPdfDarkModeRenderer();
    int pdfDocumentColorMode = (int)GetPdfDocumentColorMode();
    int imageDarkStrategy = (int)GetPdfImageDarkStrategy();
    bool themeUsesDarkChrome = ThemeUsesDarkChrome();
    bool themeUsesOriginalPageColors = ThemeUsesOriginalPageColors();

    if ((text == gRenderCache->textColor) && (bg == gRenderCache->backgroundColor) &&
        (link == gRenderCache->linkColor) && preservePdfImages == s_lastPreservePdfImagesInDarkMode &&
        preserveMinSize == s_lastPreservePdfImagesMinSize && pdfDarkModeRenderer == s_lastPdfDarkModeRenderer &&
        pdfDocumentColorMode == s_lastPdfDocumentColorMode && imageDarkStrategy == s_lastImageDarkStrategy &&
        themeUsesDarkChrome == s_lastThemeUsesDarkChrome &&
        themeUsesOriginalPageColors == s_lastThemeUsesOriginalPageColors) {
        return; // colors didn't change
    }
    bool documentColorModeChanged = pdfDocumentColorMode != s_lastPdfDocumentColorMode;
    s_lastPreservePdfImagesInDarkMode = preservePdfImages;
    s_lastPreservePdfImagesMinSize = preserveMinSize;
    s_lastPdfDarkModeRenderer = pdfDarkModeRenderer;
    s_lastPdfDocumentColorMode = pdfDocumentColorMode;
    s_lastImageDarkStrategy = imageDarkStrategy;
    s_lastThemeUsesDarkChrome = themeUsesDarkChrome;
    s_lastThemeUsesOriginalPageColors = themeUsesOriginalPageColors;

    gRenderCache->textColor = text;
    gRenderCache->backgroundColor = bg;
    gRenderCache->linkColor = link;
    gRenderCache->darkModeEpoch++;

    // Cached bitmaps are either recolored (PDF) or baked (ebooks). Marking them
    // out-of-date is not enough because RequestRendering() skips pages that
    // still Exist() in the cache, so stale tiles keep showing until scrolled.
    // Clear old work before changing EPUB CSS; otherwise OnMorePagesAvailable()
    // queues new-theme renders which are immediately canceled here.
    for (MainWindow* win : gWindows) {
        for (WindowTab* tab : win->Tabs()) {
            DisplayModel* dm = tab->AsFixed();
            if (!dm) {
                continue;
            }
            EngineMupdfInvalidateDarkMode(dm->GetEngine());
            gRenderCache->CancelRendering(dm);
            if (gWarmColorPreview)
                gRenderCache->KeepForColorTransition(dm);
            else
                gRenderCache->FreeForDisplayModel(dm);
        }
    }

    if (updateReflowDocuments) {
        ApplyDocumentColorModeChangeToAllTabs();
        for (MainWindow* win : gWindows) {
            if (win->CurrentTab() && win->CurrentTab()->IsDocLoaded()) {
                ReflowMupdfRelayoutUiAfterCanvasResize(win);
            }
        }
    }

    if (rerender) {
        DocumentColorRerenderUiScope rerenderUi;
        RerenderEverything();
    }
    for (MainWindow* win : gWindows) {
        SidebarThumbsOnThemeChanged(win);
    }
    // Original document colors drop a chosen margin color, including Warm chrome.
    if (documentColorModeChanged) {
        for (MainWindow* win : gWindows) {
            DeleteObject(win->brControlBgColor);
            win->brControlBgColor = CreateSolidBrush(ThemeChromeBackgroundColor());
            UpdateToolbarAfterThemeChange(win);
            UpdateControlsColors(win);
            dwm::SetWindowCaptionColors(win->hwndFrame, ThemeChromeBackgroundColor(), ThemeWindowTextColor());
            UpdateWindowFrameBorderColor(win);
            RedrawWindow(win->hwndFrame, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
        }
    }
}

void UpdateFixedPageScrollbarsVisibility() {
    auto mode = ScrollbarsOverlayMode();
    for (MainWindow* w : gWindows) {
        OverlayScrollbarSetMode(w->overlayScrollV, mode);
        OverlayScrollbarSetMode(w->overlayScrollH, mode);
        if (ScrollbarsAreHidden()) {
            OverlayScrollbarShow(w->overlayScrollV, false);
            OverlayScrollbarShow(w->overlayScrollH, false);
        }
    }
    RerenderFixedPage();
    for (MainWindow* w : gWindows) {
        if (auto* dm = w->AsFixed())
            w->cbHandler->UpdateScrollbars(dm->GetCanvasSize());
        else
            HomePageUpdateScrollbar(w, w->CurrentTab() && w->CurrentTab()->IsAboutTab());
        UpdatePdfSplitScrollbars(w);
    }
}

static void CloseAuxiliaryTopLevelWindows() {
    CloseAboutWindow();
    SafeDeleteCommandPaletteWnd();
    DeleteManualBrowserWindow();
}

static void ExitProcessAfterShutdown() {
    if (gPluginMode) {
        PostQuitMessage(0);
        return;
    }
    CloseAuxiliaryTopLevelWindows();
    ::ExitProcess(0);
}

static void TerminateApplication() {
    if (gPluginMode) {
        PostQuitMessage(0);
        return;
    }
    CloseAuxiliaryTopLevelWindows();
    gEngineMupdfFastShutdown = true;
    AbortDocumentBackgroundLoads(nullptr);
    while (gWindows.size() > 0) {
        MainWindow* w = gWindows.at(0);
        w->isBeingClosed = true;
        HWND hwnd = w->hwndFrame;
        TabsOnCloseWindow(w);
        DeleteMainWindow(w);
        if (hwnd && IsWindow(hwnd)) {
            DestroyWindow(hwnd);
        }
    }
    ::ExitProcess(0);
}

static void RestartApplication() {
    if (gPluginMode) {
        return;
    }
    SaveSettings();
    gDontSaveSettings = true;
    CloseAuxiliaryTopLevelWindows();
    TempStr exePath = GetSelfExePathTemp();
    if (gInstanceMutex) {
        SafeCloseHandle(&gInstanceMutex);
    }
    LaunchProcessWithCmdLine(exePath, "");
    TerminateApplication();
}

static void OnMenuExit() {
    if (gPluginMode) {
        return;
    }

    for (MainWindow* win : gWindows) {
        if (!CanCloseWindow(win)) {
            return;
        }
    }

    // we want to preserve the session state of all windows,
    // so we save it now
    // since we are closing the windows one by one,
    // CloseWindow() must not save the session state every time
    // (or we will end up with just the last window)
    gEngineMupdfFastShutdown = true;
    AbortDocumentBackgroundLoads(nullptr);
    SaveSettings();
    gDontSaveSettings = true;

    CloseAuxiliaryTopLevelWindows();

    // CloseWindow removes the MainWindow from gWindows,
    // so use a stable copy for iteration
    Vec<MainWindow*> toClose = gWindows;
    for (MainWindow* win : toClose) {
        CloseWindow(win, true, false);
        // Cancel on the save prompt leaves this window open. Do not exit anyway.
        if (IsMainWindowValid(win)) {
            gEngineMupdfFastShutdown = false;
            gDontSaveSettings = false;
            return;
        }
    }

    TerminateApplication();
}

// closes a document inside a MainWindow and optionally turns it into
// about window (set keepUIEnabled if a new document will be loaded
// into the tab right afterwards and ReplaceDocumentInCurrentTab would revert
// the UI disabling afterwards anyway)
static void CloseDocumentInCurrentTab(MainWindow* win, bool keepUIEnabled, bool deleteModel) {
    ClosePageImagePreview(win->hwndCanvas);
    HideSelectionToolbar(win);
    EndFreeTextInPlaceEditForTab(win->CurrentTab(), true);
    if (win->ctrl && !WinCtrlIsOwnedByAnyTab(win, win->ctrl)) {
        win->ctrl = nullptr;
    }
    bool wasntFixed = !win->AsFixed();
    if (win->AsChm()) {
        win->AsChm()->RemoveParentHwnd();
    }
    if (keepUIEnabled) {
        ClearTocBoxForTabSwitch(win);
    } else {
        ClearTocBox(win);
    }
    AbortFinding(win, true);
    CancelExtractPdfToc();

    ClearMouseState(win);
    win->annotationUnderCursor = nullptr;
    win->annotationBeingDragged = nullptr;
    win->annotationBeingResized = false;

    win->fwdSearchMark.show = false;
    if (win->uiaProvider) {
        win->uiaProvider->OnDocumentUnload();
    }
    WindowTab* unloadingTab = TabForWinCtrl(win, win->ctrl);
    if (!unloadingTab) {
        unloadingTab = win->CurrentTab();
    }
    if (unloadingTab) {
        if (DisplayModel* unloadDm = unloadingTab->AsFixed()) {
            gRenderCache->CancelRendering(unloadDm);
        }
        unloadingTab->selectedAnnotation = nullptr;
        unloadingTab->selectedEbookAnnotation = nullptr;
        if (deleteModel) {
            ResetReadAloudStateForTab(unloadingTab);
        } else if (GetReadAloudSourceTab() == unloadingTab && TtsIsSpeaking()) {
            // Tab switch: pause and remember position instead of clearing read-aloud state.
            ReadAloudStopRememberPos();
        }
    }
    win->ctrl = nullptr;
    if (deleteModel) {
        if (unloadingTab) {
            EngineBase* unloadEngine = unloadingTab->GetEngine();
            OcrCancelForEngine(unloadEngine);
            PtocCaptureForget(unloadEngine ? unloadEngine->FilePath() : nullptr);
            SafeDeleteDocController(win, unloadingTab->ctrl);
            FileWatcherUnsubscribe(unloadingTab->watcher);
            unloadingTab->watcher = nullptr;
        }
    } else {
        win->currentTabTemp = nullptr;
    }
    RemoveNotificationsForGroup(win->hwndCanvas, kNotifActionResponse);
    RemoveNotificationsForGroup(win->hwndCanvas, kNotifPageInfo);
    RemoveNotificationsForGroup(win->hwndCanvas, kNotifCursorPos);
    RemoveNotificationsForGroup(win->hwndCanvas, kNotifZoom);

    CloseWordLookup();
    CloseInlineTranslatePopup();
    HandwrittenSignatureCancelPlace(win);

    // TODO: this can cause a mouse capture to stick around when called from LoadModelIntoTab (cf. OnSelectionStop)
    if (win->mouseAction == MouseAction::ImageRegion) CancelDrag(win);
    win->mouseAction = MouseAction::None;

    DeletePropertiesWindow(win->hwndFrame);

    {
        // on 3.4.6 we would call DeleteOldSelectionInfo()
        // but it wouldn't delete tab->selectionOnPage because
        // win->currentTab was null. In 3.5 we changed
        // to win->GetCurrentTab() which always returns something
        // other calls to DeleteOldSelectionInfo() might
        // incorrectly clear tab->selectionOnPage
        win->showSelection = false;
        win->selectionMeasure = SizeF();
    }

    if (!keepUIEnabled) {
        SetSidebarVisibility(win, false, gGlobalPrefs->showFavorites);
        ToolbarUpdateStateForWindow(win, true);
        UpdateToolbarPageText(win, 0);
        UpdateToolbarFindText(win);
        UpdateFindbox(win);
        UpdateTabWidth(win);
        if (wasntFixed) {
            // restore the full menu and toolbar
            RebuildMenuBarForWindow(win);
            ShowOrHideToolbar(win);
        }
        if (!ScrollbarsAreHidden() && !ScrollbarsUseOverlay()) {
            ShowScrollBar(win->hwndCanvas, SB_BOTH, FALSE);
        }
        win->RedrawAll();
        HwndSetText(win->hwndFrame, kSumatraWindowTitle);
        ReportIf(win->TabCount() != 0 || win->CurrentTab());
    }

    // Note: this causes https://code.google.com/p/sumatrapdf/issues/detail?id=2702. For whatever reason
    // edit ctrl doesn't receive WM_KILLFOCUS if we do SetFocus() here, even if we call SetFocus() later on
    // HwndSetFocus(win->hwndFrame);
}

static Kind kNotifDeskew = "deskewProgress";
static bool gDeskewAllRunning = false;

struct DeskewAllJob {
    MainWindow* win = nullptr;
    HWND hwndCanvas = nullptr;
    EngineBase* engine = nullptr;
    NotificationWnd* wnd = nullptr;
    int changed = 0;
    int lastPage = 0;
    int pageCount = 0;
};

struct DeskewProgressUi {
    DeskewAllJob* job = nullptr;
    int pageNo = 0;
    int step = 0;
    int pageCount = 0;
};

static void DeskewProgressOnUi(DeskewProgressUi* ui) {
    AutoDelete del(ui);
    DeskewAllJob* job = ui->job;
    if (!job || !job->wnd || !IsMainWindowValid(job->win)) {
        return;
    }
    int perc = CalcPerc(ui->step, ui->pageCount > 0 ? ui->pageCount : 1);
    TempStr msg = str::FormatTemp(_TRA("Deskewing… %d / %d"), ui->step, ui->pageCount);
    UpdateNotificationProgress(job->wnd, msg, perc);
}

static void DeskewProgressCbFn(int pageNo, int step, int pageCount, void* user) {
    auto* job = (DeskewAllJob*)user;
    if (!job) {
        return;
    }
    auto* ui = new DeskewProgressUi;
    ui->job = job;
    ui->pageNo = pageNo;
    ui->step = step;
    ui->pageCount = pageCount;
    uitask::Post(MkFunc0<DeskewProgressUi>(DeskewProgressOnUi, ui), "DeskewProgress");
}

static void DeskewAllFinishOnUi(DeskewAllJob* job) {
    AutoDelete del(job);
    gDeskewAllRunning = false;
    if (job->engine) {
        job->engine->Release();
    }
    if (!job->win || !IsMainWindowValid(job->win)) {
        return;
    }
    if (job->wnd) {
        RemoveNotification(job->wnd);
        job->wnd = nullptr;
    }
    DisplayModel* dm = job->win->AsFixed();
    if (dm && gRenderCache && job->engine) {
        gRenderCache->CancelRendering(dm);
        for (int p = 1; p <= job->engine->PageCount(); p++) {
            gRenderCache->Invalidate(dm, p, job->engine->PageMediabox(p));
        }
    }
    job->win->RedrawAll(true);
    ToolbarUpdateStateForWindow(job->win, false);
    const char* allMsg = _TRA("No scanned pages needed deskewing.");
    if (job->changed > 0) {
        allMsg = str::FormatTemp(_TRA("Deskewed %d page(s)."), job->changed);
    }
    ShowTemporaryNotification(job->hwndCanvas, allMsg);
}

static void DeskewAllWorker(DeskewAllJob* job) {
    job->changed = EngineMupdfDeskewAllScannedPages(job->engine, DeskewProgressCbFn, job);
    uitask::Post(MkFunc0<DeskewAllJob>(DeskewAllFinishOnUi, job), "DeskewAllFinish");
}

static void StartDeskewAllScannedPages(MainWindow* win) {
    if (!win || !win->AsFixed() || !win->AsFixed()->GetEngine()) {
        return;
    }
    if (gDeskewAllRunning) {
        ShowTemporaryNotification(win->hwndCanvas, _TRA("Deskew is already running."));
        return;
    }
    EngineBase* engine = win->AsFixed()->GetEngine();
    if (!EngineMupdfCanAdjustPageView(engine)) {
        return;
    }
    gDeskewAllRunning = true;
    auto* job = new DeskewAllJob;
    job->win = win;
    job->hwndCanvas = win->hwndCanvas;
    job->engine = engine;
    job->pageCount = engine->PageCount();
    engine->AddRef();

    NotificationCreateArgs args;
    args.hwndParent = win->hwndCanvas;
    args.groupId = kNotifDeskew;
    args.msg = _TRA("Deskewing…");
    args.timeoutMs = kNotifNoTimeout;
    job->wnd = ShowNotification(args);
    if (job->wnd) {
        UpdateNotificationProgress(job->wnd, _TRA("Deskewing…"), 0);
    }
    StartThread(MkFunc0<DeskewAllJob>(DeskewAllWorker, job), "DeskewAll");
}

static void ShowSavedAnnotationsNotification(HWND hwndParent, const char* path) {
    StrBuilder msg;
    msg.AppendFmt(_TRA("Saved PDF changes to '%s'"), path);
    NotificationCreateArgs nargs;
    nargs.hwndParent = hwndParent;
    nargs.font = GetDefaultGuiFont();
    nargs.timeoutMs = 5000;
    nargs.msg = msg.Get();
    ShowNotification(nargs);
}

static void ShowSavedAnnotationsFailedNotification(HWND hwndParent, const char* path, const char* mupdfErr) {
    StrBuilder msg;
    msg.AppendFmt(_TRA("Saving of '%s' failed with: '%s'"), path, mupdfErr);
    ShowWarningNotification(hwndParent, msg.Get(), 0);
}

struct ShowErrorData {
    WindowTab* tab;
    const char* path;
};

static void ShowSaveAnnotationError(ShowErrorData* d, const char* err) {
    auto tab = d->tab;
    auto path = d->path;
    ShowSavedAnnotationsFailedNotification(tab->win->hwndCanvas, path, err);
}

static void PreparePdfAnnotationSave(WindowTab* tab) {
    ClearPdfAnnotationInteraction(tab);
    if (DisplayModel* dm = tab->AsFixed()) {
        gRenderCache->CancelRendering(dm);
    }
}

bool SaveAnnotationsToExistingFile(WindowTab* tab) {
    EndFreeTextInPlaceEditForTab(tab, true);
    if (!tab) {
        return false;
    }
    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return false;
    }
    EngineBase* engine = dm->GetEngine();
    if (!engine) {
        return false;
    }
    bool ocr = engine->HasUnsavedOcrText();
    bool pdfCh = EngineMupdfHasUnsavedPdfChanges(engine);
    if (!ocr && !pdfCh) {
        return false;
    }
    AutoFreeStr savedPath(str::Dup(engine->FilePath()));
    const char* path = savedPath;
    bool hadEditAnnotationsBeforeSave = tab->editAnnotsWindow != nullptr;
    int selectedPage = tab->selectedAnnotation ? tab->selectedAnnotation->pageNo : 0;
    int selectedId = EngineMupdfAnnotationId(tab->selectedAnnotation);
    PreparePdfAnnotationSave(tab);
    tab->ignoreNextAutoReload = true;
    ShowErrorData data{tab, path};
    auto fn = MkFunc1(ShowSaveAnnotationError, &data);
    bool ok = true;
    bool replacedViaTemp = false;
    if (pdfCh) {
        char* tmp = nullptr;
        ok = EngineMupdfSaveUpdated(engine, nullptr, fn, &tmp);
        if (!ok) {
            tab->ignoreNextAutoReload = false;
            return false;
        }
        if (tmp) {
            MainWindow* annWin = tab->win;
            ok = SwitchCurrentTabToSavedFile(annWin, path, tmp);
            str::Free(tmp);
            if (!ok) {
                if (IsMainWindowValid(annWin) && annWin->CurrentTab()) {
                    annWin->CurrentTab()->ignoreNextAutoReload = false;
                }
                return false;
            }
            replacedViaTemp = true;
            tab = annWin->CurrentTab();
            if (!tab) {
                return false;
            }
        }
    }
    if (ocr) {
        MainWindow* win = tab->win;
        ok = OcrSaveCachedSearchablePdf(win, path);
        tab = IsMainWindowValid(win) ? win->CurrentTab() : nullptr;
        if (!tab) {
            return ok;
        }
        if (!ok) {
            tab->ignoreNextAutoReload = false;
            return false;
        }
        ShowSavedAnnotationsNotification(tab->win->hwndCanvas, path);
        bool hadEditAnnotations = CloseAndDeleteEditAnnotationsWindow(tab);
        if (hadEditAnnotations) {
            ShowEditAnnotationsWindow(tab, nullptr);
        }
        return true;
    }
    ShowSavedAnnotationsNotification(tab->win->hwndCanvas, path);

    if (replacedViaTemp) {
        // The replacement path already opened a new engine.
        if (hadEditAnnotationsBeforeSave && !tab->editAnnotsWindow) {
            ShowEditAnnotationsWindow(tab, nullptr);
        }
    } else {
        // MuPDF's input still describes the pre-save xref. Reusing it for another
        // incremental save can overwrite the previous revision and make /Prev
        // refer to itself. Reopen, as upstream does, before further edits.
        auto win = tab->win;
        ReloadDocument(win, false);
        tab = win->CurrentTab();
        if (tab && tab->IsDocLoaded()) {
            tab->ignoreNextAutoReload = true;
            auto selected = EngineMupdfFindAnnotation(tab->GetEngine(), selectedPage, selectedId);
            if (hadEditAnnotationsBeforeSave && !tab->editAnnotsWindow) {
                ShowEditAnnotationsWindow(tab, selected);
            }
            if (selected) SetSelectedAnnotation(tab, selected);
            ToolbarUpdateStateForWindow(win, false);
        }
    }

    return true;
}

static void InvokeInverseSearch(WindowTab* tab) {
    if (!tab) {
        return;
    }
    if (!gGlobalPrefs->enableTeXEnhancements) {
        return;
    }
    MainWindow* win = tab->win;
    Point pt = HwndGetCursorPos(win->hwndCanvas);
    OnInverseSearch(win, pt.x, pt.y);
}

// returns true if saved successully
bool SaveAnnotationsToMaybeNewPdfFile(WindowTab* tab) {
    EndFreeTextInPlaceEditForTab(tab, true);
    if (!tab) {
        return false;
    }
    WCHAR dstFileName[MAX_PATH + 1]{};

    OPENFILENAME ofn{};
    StrBuilder fileFilter(256);
    fileFilter.Append(_TRA("PDF documents"));
    fileFilter.Append("\1*.pdf\1");
    fileFilter.Append("\1*.*\1");
    str::TransCharsInPlace(fileFilter.CStr(), "\1", "\0");
    TempWStr fileFilterW = ToWStrTemp(fileFilter);

    // TODO: automatically construct "foo.pdf" => "foo Copy.pdf"
    EngineBase* engine = tab->AsFixed()->GetEngine();
    char* srcFileName = str::Dup(engine->FilePath());
    str::BufSet(dstFileName, dimof(dstFileName), srcFileName);

    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = tab->win->hwndFrame;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = fileFilterW;
    ofn.nFilterIndex = 1;
    // ofn.lpstrTitle = _TRA("Rename To");
    // ofn.lpstrInitialDir = initDir;
    ofn.lpstrDefExt = L".pdf";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

    bool ok = AppGetSaveFileNameW(&ofn);
    if (!ok || !IsWindowTabValid(tab) || tab->GetEngine() != engine) {
        str::Free(srcFileName);
        return false;
    }
    char* dstFilePath = ToUtf8Temp(dstFileName);
    bool savingToExisting = str::Eq(dstFilePath, srcFileName);
    if (savingToExisting) {
        str::Free(srcFileName);
        return SaveAnnotationsToExistingFile(tab);
    }

    ShowErrorData data{tab, dstFilePath};
    auto fn = MkFunc1(ShowSaveAnnotationError, &data);
    bool ocr = engine->HasUnsavedOcrText();
    bool pdfCh = EngineMupdfHasUnsavedPdfChanges(engine);
    ok = true;
    if (pdfCh || ocr) {
        PreparePdfAnnotationSave(tab);
    }
    if (pdfCh) {
        ok = EngineMupdfSaveUpdated(engine, dstFilePath, fn);
        if (!ok) {
            str::Free(srcFileName);
            return false;
        }
    }
    if (ocr) {
        char* err = nullptr;
        ok = EngineMupdfSaveSearchablePdf(engine, dstFilePath, &err);
        str::Free(err);
        if (!ok) {
            str::Free(srcFileName);
            return false;
        }
        engine->ClearUnsavedOcrText();
    }
    if (!pdfCh && !ocr) {
        str::Free(srcFileName);
        return false;
    }

    // have to re-open edit annotations window because the current has
    // a reference to deleted Engine
    bool hadEditAnnotations = CloseAndDeleteEditAnnotationsWindow(tab);

    auto win = tab->win;
    UpdateTabFileDisplayStateForTab(tab);
    CloseDocumentInCurrentTab(win, true, true);
    HwndSetFocus(win->hwndFrame);

    char* newPath = path::NormalizeTemp(dstFilePath);
    // TODO: this should be 'duplicate FileInHistory"
    RenameFileInHistory(srcFileName, newPath);
    str::Free(srcFileName);

    LoadArgs args(newPath, win);
    args.forceReuse = true;
    LoadDocument(&args);

    ShowSavedAnnotationsNotification(win->hwndCanvas, newPath);
    if (hadEditAnnotations) {
        // TODO: improve by remembering which annotation was selected and restoring it after reload
        // could do it by index
        ShowEditAnnotationsWindow(win->CurrentTab(), nullptr);
    }
    return true;
}

enum class SaveChoice {
    Discard,
    SaveNew,
    SaveExisting,
    Cancel,
};

struct SaveAnnotationsDialogData {
    const char* filePath;
    bool ebook = false;
    Tooltip filenameTip;
    HFONT bodyFont = nullptr; // cached application font, same as annotation sidebar
    HFONT headingFont = nullptr;
    AppDialogBrushes brushes;
    int resultId = IDCANCEL;
    bool finished = false;
};

// Pseudo-modal save prompt: keep the frame enabled so the toolbar moon still
// works (true DialogBox disables the owner). Other frame commands are blocked.
static HWND gSaveAnnotationsPromptHwnd = nullptr;

static bool SaveAnnotationsPromptIsOpen() {
    return gSaveAnnotationsPromptHwnd && IsWindow(gSaveAnnotationsPromptHwnd);
}

static void FinishSaveAnnotationsDialog(HWND hwnd, int id) {
    auto data = (SaveAnnotationsDialogData*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (data) {
        data->resultId = id;
        data->finished = true;
    }
    if (IsWindow(hwnd)) {
        DestroyWindow(hwnd);
    }
}

static void LayoutSaveAnnotationsDialog(HWND hwnd, SaveAnnotationsDialogData* data, int dpi) {
    DeleteObject(data->headingFont);
    data->bodyFont = GetAppFontForDpi(dpi);
    LOGFONTW lf{};
    if (GetObjectW(data->bodyFont, sizeof(lf), &lf) == sizeof(lf)) {
        lf.lfWeight = FW_SEMIBOLD;
        data->headingFont = CreateFontIndirectW(&lf);
    }
    AppDialogApplyFontToChildren(hwnd, data->bodyFont);
    int pad = MulDiv(20, dpi, 96), gap = MulDiv(8, dpi, 96);
    int iconPx = AppDialogMessageIconPx(dpi);
    int textX = pad + iconPx + AppDialogMessageIconGap(dpi);
    int buttonGap = MulDiv(8, dpi, 96);
    const int ids[] = {IDC_SAVE_ANNOT_EXISTING, IDC_SAVE_ANNOT_NEW, IDC_SAVE_ANNOT_DISCARD, IDCANCEL};
    Size sizes[4]{};
    int contentWidth = 0, buttonHeight = 0;
    for (int i = 0; i < dimof(ids); i++) {
        if (data->ebook && ids[i] == IDC_SAVE_ANNOT_NEW) {
            continue;
        }
        sizes[i] = AppDialogButtonSize(GetDlgItem(hwnd, ids[i]), dpi);
        contentWidth += sizes[i].dx;
        buttonHeight = std::max(buttonHeight, sizes[i].dy);
    }
    contentWidth += buttonGap * (data->ebook ? 2 : 3);
    contentWidth = std::max(contentWidth, MulDiv(420, dpi, 96));
    HWND message = GetDlgItem(hwnd, IDC_SAVE_ANNOT_MESSAGE);
    HWND question = GetDlgItem(hwnd, IDC_SAVE_ANNOT_QUESTION);
    HDC dc = GetDC(message);
    HGDIOBJ oldFont = SelectObject(dc, GetWindowFont(message));
    int textW = contentWidth;
    RECT textRect{0, 0, textW, 0};
    DrawTextW(dc, HwndGetTextWTemp(message), -1, &textRect, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    int lineHeight = metrics.tmHeight;
    SelectObject(dc, oldFont);
    ReleaseDC(message, dc);
    int messageHeight = std::min(std::max(RectDy(textRect), lineHeight), lineHeight * 2);
    int messageY = pad;
    RECT questionRect{0, 0, textW, 0};
    dc = GetDC(question);
    oldFont = SelectObject(dc, data->bodyFont);
    DrawTextW(dc, HwndGetTextWTemp(question), -1, &questionRect, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, oldFont);
    ReleaseDC(question, dc);
    int questionHeight = std::max(lineHeight, RectDy(questionRect));
    int questionY = messageY + messageHeight + gap;
    int iconY = messageY + std::max(0, (messageHeight + gap + lineHeight - iconPx) / 2);
    int contentBottom = std::max(questionY + questionHeight, iconY + iconPx);
    int buttonY = contentBottom + pad;
    RECT client{}, window{};
    GetClientRect(hwnd, &client);
    GetWindowRect(hwnd, &window);
    int clientW = textX + contentWidth + pad;
    SetWindowPos(hwnd, nullptr, 0, 0, clientW + RectDx(window) - RectDx(client),
                 buttonY + buttonHeight + pad + RectDy(window) - RectDy(client),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    AppDialogPlaceMessageIcon(hwnd, IDI_WARNING, pad, iconY, iconPx);
    MoveWindow(message, textX, messageY, textW, messageHeight, TRUE);
    MoveWindow(question, textX, questionY, textW, questionHeight, TRUE);
    data->filenameTip.SetSingle(path::GetBaseNameTemp(data->filePath), Rect(0, 0, textW, messageHeight), true);
    data->filenameTip.UpdateTheme();
    int buttonsWidth = buttonGap * (data->ebook ? 2 : 3);
    for (const auto& size : sizes) {
        buttonsWidth += size.dx;
    }
    int x = textX + contentWidth - buttonsWidth;
    for (int i = 0; i < dimof(ids); i++) {
        if (data->ebook && ids[i] == IDC_SAVE_ANNOT_NEW) {
            continue;
        }
        MoveWindow(GetDlgItem(hwnd, ids[i]), x, buttonY, sizes[i].dx, buttonHeight, TRUE);
        x += sizes[i].dx + buttonGap;
    }
}

static void RefreshSaveAnnotationsDialogTheme(HWND hwnd, void* ctx) {
    auto data = (SaveAnnotationsDialogData*)ctx;
    data->brushes.Recreate();
    AppDialogApplyChrome(hwnd);
    LayoutSaveAnnotationsDialog(hwnd, data, DpiGet(hwnd));
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

static INT_PTR CALLBACK SaveAnnotationsDialogProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto data = (SaveAnnotationsDialogData*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_INITDIALOG) {
        data = (SaveAnnotationsDialogData*)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, lp);
        HwndSetRtl(hwnd, trans::IsCurrLangRtl());
        data->brushes.Create();
        HwndSetText(hwnd, data->ebook ? _TRA("Save annotations?") : _TRA("Save PDF changes?"));
        HwndSetDlgItemText(hwnd, IDC_SAVE_ANNOT_MESSAGE, path::GetBaseNameTemp(data->filePath));
        HWND filename = GetDlgItem(hwnd, IDC_SAVE_ANNOT_MESSAGE);
        SetWindowLongPtrW(filename, GWL_STYLE,
                          GetWindowLongPtrW(filename, GWL_STYLE) | SS_ENDELLIPSIS | SS_NOPREFIX | SS_NOTIFY);
        Tooltip::CreateArgs tipArgs;
        tipArgs.parent = filename;
        tipArgs.font = GetAppFontForHwnd(hwnd);
        tipArgs.isRtl = trans::IsCurrLangRtl();
        data->filenameTip.Create(tipArgs);
        HwndSetDlgItemText(hwnd, IDC_SAVE_ANNOT_QUESTION,
                           data->ebook ? _TRA("Save this book's annotations before closing?")
                                       : _TRA("Save changes to this file before closing?"));
        HwndSetDlgItemText(hwnd, IDC_SAVE_ANNOT_EXISTING, _TRA("&Save"));
        HwndSetDlgItemText(hwnd, IDC_SAVE_ANNOT_NEW, _TRA("&Save As..."));
        HwndSetDlgItemText(hwnd, IDC_SAVE_ANNOT_DISCARD, _TRA("Don't save"));
        HwndSetDlgItemText(hwnd, IDCANCEL, _TRA("&Cancel"));
        if (data->ebook) {
            ShowWindow(GetDlgItem(hwnd, IDC_SAVE_ANNOT_NEW), SW_HIDE);
        }
        LayoutSaveAnnotationsDialog(hwnd, data, DpiGet(hwnd));
        RegisterAppDialogForTheme(hwnd, RefreshSaveAnnotationsDialogTheme, data);
        AppDialogApplyChrome(hwnd);
        CenterDialog(hwnd);
        HwndSetFocus(GetDlgItem(hwnd, IDC_SAVE_ANNOT_EXISTING));
        SendMessageW(hwnd, WM_UPDATEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0);
        return FALSE;
    }
    if (!data) {
        return FALSE;
    }
    // Use the sidebar's panel layer, not the options-dialog/document background.
    HBRUSH panel = ThemeUsesDarkChrome() ? data->brushes.background : data->brushes.control;
    if (msg == WM_CTLCOLORDLG || msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
        HDC dc = (HDC)wp;
        SetTextColor(dc, ThemeWindowTextColor());
        SetBkColor(dc, ThemeUsesDarkChrome() ? ThemeWindowBackgroundColor() : ThemeWindowControlBackgroundColor());
        return (INT_PTR)panel;
    }
    switch (msg) {
        case WM_ERASEBKGND:
            return AppDialogHandleEraseBkgnd(wp, hwnd, panel);
        case WM_DPICHANGED: {
            auto rect = (RECT*)lp;
            SetWindowPos(hwnd, nullptr, rect->left, rect->top, RectDx(*rect), RectDy(*rect),
                         SWP_NOZORDER | SWP_NOACTIVATE);
            LayoutSaveAnnotationsDialog(hwnd, data, HIWORD(wp));
            return TRUE;
        }
        case WM_COMMAND:
            if (HIWORD(wp) == BN_CLICKED) {
                int id = LOWORD(wp);
                if (id == IDC_SAVE_ANNOT_EXISTING || id == IDC_SAVE_ANNOT_NEW || id == IDC_SAVE_ANNOT_DISCARD ||
                    id == IDCANCEL) {
                    FinishSaveAnnotationsDialog(hwnd, id);
                    return TRUE;
                }
            }
            break;
        case WM_CLOSE:
            FinishSaveAnnotationsDialog(hwnd, IDCANCEL);
            return TRUE;
        case WM_DESTROY:
            UnregisterAppDialogForTheme(hwnd);
            if (gSaveAnnotationsPromptHwnd == hwnd) {
                gSaveAnnotationsPromptHwnd = nullptr;
            }
            break;
    }
    return FALSE;
}

SaveChoice ShouldSaveAnnotationsDialog(HWND hwndParent, const char* filePath, bool ebook = false) {
    // Nested prompt while one is already up: keep unsaved changes (Cancel).
    if (SaveAnnotationsPromptIsOpen()) {
        return SaveChoice::Cancel;
    }

    SaveAnnotationsDialogData data{};
    data.filePath = filePath;
    data.ebook = ebook;

    HWND dlg = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_DIALOG_SAVE_ANNOTATIONS), hwndParent,
                                  SaveAnnotationsDialogProc, (LPARAM)&data);
    if (!dlg) {
        return SaveChoice::Cancel;
    }

    gSaveAnnotationsPromptHwnd = dlg;
    HWND prevModeless = GetCurrentModelessDialog();
    SetCurrentModelessDialog(dlg);

    // Leave the frame enabled so the toolbar moon still receives clicks.
    // Disable other frame chrome so the document cannot be edited underneath.
    // Track only windows we disable so we do not re-enable already-disabled ones.
    MainWindow* win = FindMainWindowByHwnd(hwndParent);
    HWND keepRoots[2] = {win ? win->hwndReBar : nullptr, win ? win->hwndToolbar : nullptr};
    Vec<HWND> disabledChildren;
    if (win && win->hwndFrame) {
        struct EnumDisableCtx {
            HWND* keepRoots;
            Vec<HWND>* disabled;
        } ctx{keepRoots, &disabledChildren};
        EnumChildWindows(
            win->hwndFrame,
            [](HWND child, LPARAM lp) -> BOOL {
                auto* e = (EnumDisableCtx*)lp;
                for (int i = 0; i < 2; i++) {
                    HWND root = e->keepRoots[i];
                    if (root && (child == root || IsChild(root, child))) {
                        return TRUE;
                    }
                }
                if (IsWindowEnabled(child)) {
                    EnableWindow(child, FALSE);
                    e->disabled->Append(child);
                }
                return TRUE;
            },
            (LPARAM)&ctx);
    }

    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);

    MSG msg{};
    while (!data.finished && IsWindow(dlg)) {
        BOOL gm = GetMessageW(&msg, nullptr, 0, 0);
        if (gm <= 0) {
            data.resultId = IDCANCEL;
            data.finished = true;
            break;
        }
        if (IsDialogMessageW(dlg, &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        uitask::DrainQueue();
    }

    for (HWND child : disabledChildren) {
        if (IsWindow(child)) {
            EnableWindow(child, TRUE);
        }
    }

    SetCurrentModelessDialog(prevModeless);
    gSaveAnnotationsPromptHwnd = nullptr;
    if (IsWindow(dlg)) {
        DestroyWindow(dlg);
    }

    DeleteObject(data.headingFont);
    data.brushes.Destroy();
    switch (data.resultId) {
        case IDC_SAVE_ANNOT_EXISTING:
            return SaveChoice::SaveExisting;
        case IDC_SAVE_ANNOT_NEW:
            return SaveChoice::SaveNew;
        case IDC_SAVE_ANNOT_DISCARD:
            return SaveChoice::Discard;
        default:
            // Failure to create the prompt must never discard unsaved changes.
            return SaveChoice::Cancel;
    }
}

// if returns true, can proceed with closing
// if returns false, should cancel closing
static bool MaybeSaveAnnotations(WindowTab* tab) {
    EndFreeTextInPlaceEditForTab(tab, true);
    if (!tab) {
        return true;
    }
    // TODO: hacky because CloseCurrentTab() can call CloseWindow() and
    // they both ask to save annotations
    // Could determine in CloseCurrentTab() if will CloseWindow() and
    // not ask
    if (tab->askedToSaveAnnotations) {
        return true;
    }

    if (EbookAnnotationsSupported(tab)) {
        FlushEbookAnnotationEdits(tab);
        if (!EbookAnnotationsHasUnsavedChanges(tab)) return true;
        MainWindow* win = tab->win;
        auto choice = ShouldSaveAnnotationsDialog(win->hwndFrame, tab->filePath, true);
        if (!IsMainWindowValid(win)) return true;
        if (choice == SaveChoice::Cancel) return false;
        if (choice == SaveChoice::SaveExisting && !EbookAnnotationsRetrySave(tab)) return false;
        tab->askedToSaveAnnotations = true;
        return true;
    }

    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return true;
    }
    EngineBase* engine = dm->GetEngine();
    // shouldn't really happen but did happen.
    // don't block stress testing if opening a document flags it hasving unsaved annotations
    if (IsStressTesting()) {
        return true;
    }
    // if the file no longer exists (e.g. USB removed, network drive disconnected),
    // don't try to access it - engine uses memory-mapped I/O and accessing
    // pages of a gone file causes EXCEPTION_IN_PAGE_ERROR
    auto filePath = dm->GetFilePath();
    if (!file::Exists(filePath)) {
        logf("MaybeSaveAnnotations: file '%s' no longer exists, skipping\n", filePath);
        return true;
    }
    bool shouldConfirm = EngineHasUnsavedAnnotations(engine);
    if (!shouldConfirm) {
        return true;
    }
    tab->askedToSaveAnnotations = true;
    MainWindow* win = tab->win;
    auto path = dm->GetFilePath();
    auto choice = ShouldSaveAnnotationsDialog(win->hwndFrame, path);
    // the dialog pumps messages; during that, the window can be destroyed
    // (e.g. WM_CLOSE from plugin host) which frees win and tab
    if (!IsMainWindowValid(win) || !IsWindowTabValid(tab) || tab->GetEngine() != engine) {
        return true;
    }
    switch (choice) {
        case SaveChoice::Discard:
            return true;
        case SaveChoice::SaveNew: {
            bool didSave = SaveAnnotationsToMaybeNewPdfFile(tab);
            if (!didSave) {
                tab->askedToSaveAnnotations = false;
            }
            return didSave;
        }
        case SaveChoice::SaveExisting: {
            PreparePdfAnnotationSave(tab);
            // const char* path = engine->FileName();
            ShowErrorData data{tab, path};
            auto fn = MkFunc1(ShowSaveAnnotationError, &data);
            char* tmp = nullptr;
            bool ok = EngineMupdfSaveUpdated(engine, nullptr, fn, &tmp);
            if (!ok) {
                tab->askedToSaveAnnotations = false;
                return false;
            }
            if (tmp) {
                bool replaced = SwitchCurrentTabToSavedFile(win, path, tmp);
                str::Free(tmp);
                if (!replaced) {
                    if (IsMainWindowValid(win) && win->CurrentTab()) {
                        win->CurrentTab()->askedToSaveAnnotations = false;
                    }
                    return false;
                }
            }
            return true;
        }
        case SaveChoice::Cancel:
            tab->askedToSaveAnnotations = false;
            return false;
        default:
            ReportIf(true);
    }
    return true;
}

void CloseTab(WindowTab* tab, bool quitIfLast) {
    if (!tab) {
        return;
    }
    MainWindow* win = tab->win;
    bool closingCurrent = (tab == win->CurrentTab());
    logf("CloseTab: tab: 0x%p win: 0x%p, hwndFrame: 0x%x, quitIfLast: %d, dm: 0x%p\n", tab, win, win->hwndFrame,
         (int)quitIfLast, tab->AsFixed());

    // Find UI is per-window but bound to the current document. Closing the
    // current tab is leaving that document (same as a tab switch). RemoveTab
    // then LoadModelIntoTab often sees prevTab == newTab, so the switch path
    // never tears the find window down.
    if (closingCurrent) {
        ResetFindUIForTabSwitch(win);
    }
    RemoveNotificationsForGroup(win->hwndCanvas, kNotifPageInfo);
    RemoveNotificationsForGroup(win->hwndCanvas, kNotifAnnotation);
    RemoveNotificationsForGroup(win->hwndCanvas, kNotifZoom);

    RememberRecentlyClosedDocument(tab->filePath);

    // TODO: maybe should have a way to over-ride this for unconditional close?
    bool canClose = MaybeSaveAnnotations(tab);
    if (!canClose) {
        return;
    }
    if (DisplayModel* dm = tab->AsFixed()) {
        dm->pauseRendering = true;
    }
    // MaybeSaveAnnotations() can show a dialog that pumps messages.
    // During message pumping, the window might be destroyed
    // (e.g., WM_DESTROY from a plugin host). If so, everything
    // is already cleaned up by the reentrant CloseWindow().
    if (!IsMainWindowValid(win)) {
        return;
    }

    // The toolbar belongs to the document being closed. Hide it before
    // detaching the controller or removing the tab it references.
    if (closingCurrent) {
        ClosePdfSplit(win, false);
        HideSelectionToolbar(win);
    }

    // Stop eventual TTS reading
    StopReadAloudIfSourceTab(tab);
    MediaOverlayOnTabDocumentGone(tab);
    PdfPageAudioOnTabGone(tab);
    // Embedded PDF Sound/RichMedia/Screen (and dictionary) audio is a global player.
    LookupAudioStop();

    if (tab->IsAboutTab()) {
        if (SettingsUseTabs() && !gGlobalPrefs->noHomeTab) {
            if (!HasOpenedDocuments(win) && CanCloseWindow(win)) {
                CloseWindow(win, quitIfLast, false);
            }
            return;
        }
    }

    int tabCount = win->TabCount();
    if (tabCount == 1 || (tabCount == 0 && quitIfLast)) {
        if (CanCloseWindow(win)) {
            CloseWindow(win, quitIfLast, false);
            return;
        }
    } else {
        ReportIf(gPluginMode && !gWindows.Contains(win));
        DocController* ctrlToDelete = nullptr;
        DetachTabDocControllerForAsyncDelete(tab, &ctrlToDelete);
        RemoveTab(tab);
        // RemoveTab -> LoadModelIntoTab can pump messages, potentially destroying win
        // and its cbHandler. Since tab was already removed from win's tab list,
        // ~MainWindow won't delete it, so we must delete it here.
        if (!IsMainWindowValid(win)) {
            delete tab;
            FastDeleteDocController(ctrlToDelete);
            return;
        }
        delete tab;
        if (ctrlToDelete) {
            // The native CHM browser is an apartment-threaded COM control.
            // Deactivate and release it on the UI thread that created it.
            if (ctrlToDelete->AsChm()) {
                FastDeleteDocController(ctrlToDelete);
            } else {
                auto fn = MkFunc0<DocController>(FastDeleteDocController, ctrlToDelete);
                RunAsync(fn, "FastDeleteDoc");
            }
        }
    }

    if (!IsMainWindowValid(win)) {
        return;
    }

    auto saveFn = MkFunc0Void(SaveSettingsVoid);
    uitask::Post(saveFn, "SaveSettings");
}

// closes the current tab, selecting the next one
// if on the pinned home tab with no document tabs, closes the window
void CloseCurrentTab(MainWindow* win, bool quitIfLast) {
    WindowTab* tab = win->CurrentTab();
    logf("CloseCurrentTab: tab: 0x%p win: 0x%p, hwndFrame: 0x%x, quitIfLast: %d\n", tab, win, win->hwndFrame,
         (int)quitIfLast);
    if (tab && tab->IsAboutTab() && SettingsUseTabs() && !gGlobalPrefs->noHomeTab && !HasOpenedDocuments(win)) {
        if (CanCloseWindow(win)) {
            CloseWindow(win, true, false);
        }
        return;
    }
    if (tab) {
        CloseTab(tab, quitIfLast);
    } else {
        // Legacy tabless home page (tabs disabled or NoHomeTab).
        CloseWindow(win, true, false);
    }
}

bool CanCloseWindow(MainWindow* win) {
    if (!win) {
        return false;
    }
    // a plugin window should only be closed when its parent is destroyed
    if (gPluginMode && !gWindows.Contains(win)) {
        return false;
    }

    if (win->printThread && !win->printCanceled && WaitForSingleObject(win->printThread, 0) == WAIT_TIMEOUT) {
        UINT flags = MB_ICONEXCLAMATION | MB_YESNO | MbRtlReadingMaybe();
        auto caption = _TRA("Printing in progress.");
        auto msg = _TRA("Printing is still in progress. Abort and quit?");
        int res = MsgBox(win->hwndFrame, msg, caption, flags);
        if (IDNO == res) {
            return false;
        }
    }

    return true;
}

static void AbortDocumentBackgroundLoads(MainWindow* winOnly) {
    for (MainWindow* win : gWindows) {
        if (winOnly && win != winOnly) {
            continue;
        }
        for (WindowTab* tab : win->Tabs()) {
            DisplayModel* dm = tab->AsFixed();
            if (!dm) {
                continue;
            }
            gRenderCache->CancelRendering(dm);
            EngineMupdfAbortBackgroundWork(dm->GetEngine());
        }
    }
}

static void FastDeleteDocController(DocController* ctrl) {
    if (!ctrl) {
        return;
    }
    if (InterlockedCompareExchange(&ctrl->pendingAsyncDelete, 1, 0) != 0) {
        return;
    }
    AtomicIntInc(&gDangerousThreadCount);
    defer {
        AtomicIntDec(&gDangerousThreadCount);
    };
    if (DisplayModel* dm = ctrl->AsFixed()) {
        gRenderCache->CancelRendering(dm);
        dm->pauseRendering = true;
        EngineMupdfAbortAndWaitBackgroundWork(dm->GetEngine());
        dm->cb = nullptr;
        gRenderCache->FreeForDisplayModel(dm);
        gRenderCache->WaitForRenderingComplete(dm);
    }
    if (gMostRecentlyOpenedDoc == ctrl) {
        gMostRecentlyOpenedDoc = nullptr;
    }
    delete ctrl;
}

static void DetachTabDocControllerForAsyncDelete(WindowTab* tab, DocController** ctrlOut) {
    if (!tab || !ctrlOut) {
        return;
    }
    *ctrlOut = nullptr;
    DocController* ctrl = tab->ctrl;
    if (!ctrl) {
        return;
    }
    // FastDelete can free the engine while UIA still holds this DM. Closing the
    // current tab and landing on Home never ran OnDocumentUnload (LoadModelIntoTab
    // only updates UIA for a new Fixed document).
    if (tab->win && tab->win->uiaProvider) {
        DisplayModel* dm = tab->AsFixed();
        if (dm && tab->win->AsFixed() == dm) {
            tab->win->uiaProvider->OnDocumentUnload();
        }
    }
    tab->ctrl = nullptr;
    DetachWinCtrlIfMatches(tab->win, ctrl);
    if (DisplayModel* dm = ctrl->AsFixed()) {
        gRenderCache->CancelRendering(dm);
        dm->pauseRendering = true;
        EngineMupdfAbortBackgroundWork(dm->GetEngine());
        dm->cb = nullptr;
    }
    if (gMostRecentlyOpenedDoc == ctrl) {
        gMostRecentlyOpenedDoc = nullptr;
    }
    FileWatcherUnsubscribe(tab->watcher);
    tab->watcher = nullptr;
    *ctrlOut = ctrl;
}

/* Close the documents associated with window 'hwnd'.
   Closes the window unless this is the last window in which
   case it switches to empty window and disables the "File\Close"
   menu item. */
void CloseWindow(MainWindow* win, bool quitIfLast, bool forceClose) {
    if (!win) {
        return;
    }
    // guard against reentrant CloseWindow calls triggered by Windows theme
    // system message pumping (uxtheme.dll). The forceClose=true path from
    // WM_DESTROY is the expected reentrant cleanup and must still proceed.
    // quitIfLast=true (user clicked X / File->Exit) must also proceed so a
    // prior in-progress close cannot block application shutdown.
    if (win->isBeingClosed && !forceClose && !quitIfLast) {
        return;
    }
    // Ask before this window is marked closing, so the dialog is not inside a half-closed frame.
    // Windows that were only placed beside this one are not included.
    if (!forceClose && !win->isBeingClosed) {
        WindowCompareOfferCloseSpawned(win);
        if (!IsMainWindowValid(win)) {
            return;
        }
    }
    logf("CloseWindow: win: 0x%p, hwndFrame: 0x%x, quitIfLast: %d, forceClose: %d\n", win, win->hwndFrame,
         (int)quitIfLast, (int)forceClose);
    // Save before the frame is hidden or presentation exit changes its size.
    // A fullscreen close must stay fullscreen across that teardown.
    if (!win->preserveSavedWindowState) {
        bool closingFullscreen = win->isFullScreen && win->presentation == PM_DISABLED;
        RememberDefaultWindowPosition(win);
        if (closingFullscreen) {
            gGlobalPrefs->windowState = WIN_STATE_FULLSCREEN;
            win->preserveSavedWindowState = true;
        }
    }
    win->isBeingClosed = true;
    bool closingAll = quitIfLast && gWindows.size() == 1;
    // The save prompt is still ahead. Hiding the frame first makes Cancel leave a
    // hidden window that keeps the file open, so the next launch cannot open it.
    ReportIf(forceClose && !quitIfLast);
    if (forceClose) {
        quitIfLast = true;
    }

    // when used as an embedded plugin, closing should happen automatically
    // when the parent window is destroyed (cf. WM_DESTROY)
    if (gPluginMode && !gWindows.Contains(win) && !forceClose) {
        win->isBeingClosed = false;
        return;
    }

    AbortFinding(win, true);
    AbortPrinting(win);

    for (auto& tab : win->Tabs()) {
        if (tab->AsFixed()) {
            tab->AsFixed()->pauseRendering = true;
        }
    }

    if (win->presentation) {
        ExitFullScreen(win);
    }

    // Stop eventual TTS reading
    StopReadAloudIfSourceWindow(win);
    MediaOverlayOnWindowClosing(win);
    PdfPageAudioOnWindowClosing(win);
    LookupAudioStop();

    bool canCloseWindow = true;
    for (auto& tab : win->Tabs()) {
        bool canCloseTab = MaybeSaveAnnotations(tab);
        if (!canCloseTab) {
            canCloseWindow = false;
        }
        // MaybeSaveAnnotations() can show a dialog that pumps messages.
        // During message pumping, the window might be destroyed by a
        // reentrant CloseWindow() call (e.g., from WM_DESTROY).
        if (!IsMainWindowValid(win)) {
            if (gWindows.size() == 0) {
                ExitProcessAfterShutdown();
            }
            return;
        }
    }

    // TODO: should be more intelligent i.e. close the tabs we can and only
    // leave those where user cancelled closing
    // would have to remember a list of tabs to not close above
    // if list not empty, only close the tabs not on the list
    if (!canCloseWindow) {
        // Cancel stops the close. The frame stays, and so does the open file.
        win->isBeingClosed = false;
        gEngineMupdfFastShutdown = false;
        for (auto& tab : win->Tabs()) {
            if (tab->AsFixed()) {
                tab->AsFixed()->pauseRendering = false;
            }
        }
        if (win->hwndFrame && IsWindow(win->hwndFrame) && !IsWindowVisible(win->hwndFrame)) {
            ShowWindow(win->hwndFrame, SW_SHOW);
        }
        win->Focus();
        return;
    }

    AbortDocumentBackgroundLoads(closingAll ? nullptr : win);
    if (closingAll && win->hwndFrame) {
        gEngineMupdfFastShutdown = true;
        ShowWindow(win->hwndFrame, SW_HIDE);
    }

    bool lastWindow = (1 == gWindows.size());
    // RememberDefaultWindowPosition becomes a no-op once the window is hidden
    RememberDefaultWindowPosition(win);

    // if this is a last window, save state before closing window
    // if not last, save after closing window (#5418)
    if (lastWindow) {
        SaveSettings();
    }
    if (gEngineMupdfFastShutdown && quitIfLast && (lastWindow || gDontSaveSettings)) {
        ExitProcessAfterShutdown();
        return;
    }
    // Detach tree items before tab/engine destruction frees TocItem memory.
    ClearTocBox(win);
    TabsOnCloseWindow(win);

    if (!IsMainWindowValid(win)) {
        if (gWindows.size() == 0) {
            ExitProcessAfterShutdown();
        }
        return;
    }

    if (forceClose) {
        // WM_DESTROY has already been sent, so don't destroy win->hwndFrame again
        DeleteMainWindow(win);
    } else if (lastWindow && !quitIfLast) {
        /* last window - don't delete it */
        CloseDocumentInCurrentTab(win, false, false);
        win->isBeingClosed = false;
        HwndSetFocus(win->hwndFrame);
        ReportIf(!gWindows.Contains(win));
    } else {
        HWND hwnd = win->hwndFrame;
        // hide immediately before destroying so we don't leave a hidden zombie window
        // if SaveSettings or other work above pumped messages and re-entered CloseWindow
        if (!lastWindow || quitIfLast) {
            if (!IsWindowVisible(hwnd) || !gEngineMupdfFastShutdown) {
                ShowWindow(hwnd, SW_HIDE);
            }
        }
        DeleteMainWindow(win);
        DestroyWindow(hwnd);
    }

    if (!lastWindow) {
        SaveSettings();
    }

    if (gWindows.size() == 0) {
        ExitProcessAfterShutdown();
    }
}

// returns false if no filter has been appended
static bool AppendFileFilterForDoc(DocController* ctrl, StrBuilder& fileFilter) {
    // TODO: use ctrl->GetDefaultFileExt()
    Kind type = nullptr;
    if (ctrl->AsFixed()) {
        type = ctrl->AsFixed()->engineType;
    } else if (ctrl->AsChm()) {
        type = kindEngineChm;
    }

    auto ext = ctrl->GetDefaultFileExt();
    if (str::EqI(ext, ".xps")) {
        fileFilter.Append(_TRA("XPS documents"));
    } else if (str::EqI(ext, ".ofd")) {
        fileFilter.Append(_TRA("OFD documents"));
    } else if (str::EqI(ext, ".md") || str::EqI(ext, ".markdown")) {
        fileFilter.Append(_TRA("Markdown documents"));
    } else if (str::EqI(ext, ".doc") || str::EqI(ext, ".docx") || str::EqI(ext, ".xlsx") || str::EqI(ext, ".pptx") ||
               str::EqI(ext, ".hwpx")) {
        fileFilter.Append(_TRA("Office documents"));
    } else if (type == kindEngineDjVu) {
        fileFilter.Append(_TRA("DjVu documents"));
    } else if (type == kindEngineComicBooks) {
        fileFilter.Append(_TRA("Comic books"));
    } else if (type == kindEngineImage) {
        WCHAR* extW = ToWStrTemp(ctrl->GetDefaultFileExt() + 1);
        fileFilter.AppendFmt(_TRA("Image files (*.%s)"), extW);
    } else if (type == kindEngineImageDir) {
        return false; // only show "All files"
    } else if (type == kindEnginePostScript) {
        fileFilter.Append(_TRA("Postscript documents"));
    } else if (type == kindEngineChm) {
        fileFilter.Append(_TRA("CHM documents"));
    } else if (type == kindEngineEpub) {
        fileFilter.Append(_TRA("EPUB ebooks"));
    } else if (type == kindEngineMobi) {
        fileFilter.Append(_TRA("Mobi documents"));
    } else if (type == kindEngineFb2) {
        fileFilter.Append(_TRA("FictionBook documents"));
    } else if (type == kindEnginePdb) {
        fileFilter.Append(_TRA("PalmDoc documents"));
    } else if (type == kindEngineTxt) {
        fileFilter.Append(_TRA("Text documents"));
    } else {
        fileFilter.Append(_TRA("PDF documents"));
    }
    return true;
}

static void SaveCurrentFileAs(MainWindow* win) {
    if (!CanAccessDisk()) {
        return;
    }
    if (!win->IsDocLoaded()) {
        return;
    }

    auto* ctrl = win->ctrl;
    TempStr srcFileName = (TempStr)ctrl->GetFilePath();
    if (gPluginMode) {
        // fall back to a generic "filename" instead of the more confusing temporary filename
        srcFileName = (TempStr) "filename";
        TempStr urlName = url::GetFileNameTemp(gPluginURL);
        if (urlName) {
            srcFileName = urlName;
        }
    }

    if (!srcFileName) {
        ShowTemporaryNotification(win->hwndCanvas, _TRA("File path not available"), kNotif5SecsTimeOut);
        return;
    }

    DisplayModel* dm = win->AsFixed();
    EngineBase* engine = dm ? dm->GetEngine() : nullptr;
    if (EngineHasUnsavedAnnotations(engine)) {
        SaveAnnotationsToMaybeNewPdfFile(win->CurrentTab());
        return;
    }

    auto defExt = ctrl->GetDefaultFileExt();
    // Prepare the file filters (use \1 instead of \0 so that the
    // double-zero terminated string isn't cut by the string handling
    // methods too early on)
    StrBuilder fileFilter(256);
    if (AppendFileFilterForDoc(ctrl, fileFilter)) {
        fileFilter.AppendFmt("\1*%s\1", defExt);
    }
    fileFilter.Append(_TRA("All files"));
    fileFilter.Append("\1*.*\1");
    str::TransCharsInPlace(fileFilter.CStr(), "\1", "\0");

    WCHAR dstFileName[MAX_PATH];
    TempStr baseName = path::GetBaseNameTemp(srcFileName);
    str::BufSet(dstFileName, dimof(dstFileName), baseName);
    if (str::FindChar(dstFileName, ':')) {
        // handle embed-marks (for embedded PDF documents):
        // remove the container document's extension and include
        // the embedding reference in the suggested filename
        WCHAR* colon = (WCHAR*)str::FindChar(dstFileName, ':');
        str::TransCharsInPlace(colon, L":", L"_");
        WCHAR* ext;
        for (ext = colon; ext > dstFileName && *ext != '.'; ext--) {
            // no-op
        }
        if (ext == dstFileName) {
            ext = colon;
        }
        memmove(ext, colon, (str::Len(colon) + 1) * sizeof(WCHAR));
    } else if (str::EndsWithI(dstFileName, ToWStrTemp(defExt))) {
        // Remove the extension so that it can be re-added depending on the chosen filter
        int idx = str::Leni(dstFileName) - str::Leni(defExt);
        dstFileName[idx] = '\0';
    }

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = win->hwndFrame;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = ToWStrTemp(fileFilter);
    ofn.nFilterIndex = 1;
    // defExt can be null, we want to skip '.'
    if (str::Leni(defExt) > 0 && defExt[0] == L'.') {
        defExt++;
    }
    ofn.lpstrDefExt = ToWStrTemp(defExt);
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    // note: explicitly not setting lpstrInitialDir so that the OS
    // picks a reasonable default (in particular, we don't want this
    // in plugin mode, which is likely the main reason for saving as...)

    bool ok = AppGetSaveFileNameW(&ofn);
    if (!ok) {
        return;
    }

    // GetSaveFileNameW() runs a modal dialog that pumps messages.
    // During the dialog, a file watcher notification can trigger ReloadDocument(),
    // destroying the old engine and invalidating srcFileName, defExt, engine pointers.
    // Re-acquire everything from the (potentially new) controller.
    if (!win->IsDocLoaded()) {
        return;
    }
    ctrl = win->ctrl;
    srcFileName = (TempStr)ctrl->GetFilePath();
    if (gPluginMode) {
        srcFileName = (TempStr) "filename";
        TempStr urlName = url::GetFileNameTemp(gPluginURL);
        if (urlName) {
            srcFileName = urlName;
        }
    }
    if (!srcFileName) {
        ShowTemporaryNotification(win->hwndCanvas, _TRA("File path not available"), kNotif5SecsTimeOut);
        return;
    }
    defExt = ctrl->GetDefaultFileExt();
    if (str::Leni(defExt) > 0 && defExt[0] == '.') {
        defExt++;
    }
    dm = win->AsFixed();
    engine = dm ? dm->GetEngine() : nullptr;

    TempStr realDstFileName = ToUtf8Temp(dstFileName);

    // Make sure that the file has a valid extension
    if (!str::EndsWithI(realDstFileName, defExt)) {
        realDstFileName = str::JoinTemp(realDstFileName, defExt);
    }

    logf("Saving '%s' to '%s'\n", srcFileName, realDstFileName);

    // TODO: engine->SaveFileA() is stupid
    // Replace with EngineGetDocumentData() and save that if not empty
    TempStr errorMsg = nullptr;
    AutoFreeStr ocrError;
    if (engine && engine->HasUnsavedOcrText() && EngineMupdfCanEditPdfToc(engine)) {
        if (path::IsSame(srcFileName, realDstFileName)) {
            SaveAnnotationsToExistingFile(win->CurrentTab());
            return;
        }
        char* detail = nullptr;
        PreparePdfAnnotationSave(win->CurrentTab());
        ok = OcrExportCachedTextPdf(engine, realDstFileName, &detail);
        ocrError.Set(detail);
        errorMsg = (TempStr)ocrError.Get();
    } else if (!file::Exists(srcFileName) && engine) {
        // Recreate inexistant files from memory...
        logf("calling engine->SaveFileAs(%s)\n", realDstFileName);
        ok = engine->SaveFileAs(realDstFileName);
    } else if (!path::IsSame(srcFileName, realDstFileName)) {
        ok = file::Copy(realDstFileName, srcFileName, false);
        if (ok) {
            // Make sure that the copy isn't write-locked or hidden
            const DWORD attributesToDrop = FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;
            DWORD attributes = file::GetAttributes(realDstFileName);
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & attributesToDrop)) {
                file::SetAttributes(realDstFileName, attributes & ~attributesToDrop);
            }
        } else {
            TempStr s = GetLastErrorStrTemp();
            if (str::Leni(s) > 0) {
                errorMsg = str::FormatTemp("%s\n\n%s", _TRA("Failed to save a file"), s);
            }
        }
    }
    if (!ok) {
        TempStr msg = (errorMsg != nullptr) ? errorMsg : (TempStr)_TRA("Failed to save a file");
        logf("SaveCurrentFileAs() failed with '%s'\n", msg);
        MessageBoxWarning(win->hwndFrame, msg);
    }

    auto path = ctrl->GetFilePath();
    if (ok && IsUntrustedFile(path, gPluginURL)) {
        file::SetZoneIdentifier(realDstFileName);
    }
}

static bool ConfirmReplaceExistingPdfText(MainWindow* win) {
    if (!win) {
        return false;
    }
    if (gOcrAutoBench) {
        return true;
    }
    TASKDIALOG_BUTTON buttons[2]{};
    buttons[0].nButtonID = IDYES;
    buttons[0].pszButtonText = ToWStrTemp(_TRA("Yes"));
    buttons[1].nButtonID = IDNO;
    buttons[1].pszButtonText = ToWStrTemp(_TRA("No"));
    DWORD flags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT | TDF_POSITION_RELATIVE_TO_WINDOW;
    if (trans::IsCurrLangRtl()) {
        flags |= TDF_RTL_LAYOUT;
    }
    TASKDIALOGCONFIG config{};
    config.cbSize = sizeof(config);
    config.hwndParent = win->hwndFrame;
    config.dwFlags = flags;
    config.pszWindowTitle = ToWStrTemp(_TRA("Save as Searchable PDF"));
    config.pszContent =
        ToWStrTemp(_TRA("This PDF already has searchable text. Replace it with newly recognized text?"));
    config.pszMainIcon = TD_WARNING_ICON;
    config.nDefaultButton = IDNO;
    config.cButtons = dimof(buttons);
    config.pButtons = buttons;
    int pressed = 0;
    HRESULT hr = AppWarningDialog(&config, &pressed);
    return hr == S_OK && pressed == IDYES;
}

static bool ConfirmSearchablePdfSignatureSave(MainWindow* win, EngineBase* engine) {
    WindowTab* tab = win ? win->CurrentTab() : nullptr;
    if (!tab || tab->acceptedPdfTocSignatureWarning || !EngineMupdfPdfHasSignatures(engine)) {
        return true;
    }
    int res = AppMessageBoxW(
        win->hwndFrame,
        ToWStrTemp(_TRA("Saving this PDF will change it after it was digitally signed. The existing signature will "
                        "remain, but viewers will report that the document was modified. Continue?")),
        ToWStrTemp(_TRA("Digitally signed PDF")), MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2);
    if (res != IDYES) {
        return false;
    }
    tab->acceptedPdfTocSignatureWarning = true;
    return true;
}

bool ConfirmOcrAutoSave(MainWindow* win) {
    if (!CanAccessDisk() || gPluginMode) {
        return false;
    }
    if (!win || !win->IsDocLoaded()) {
        return false;
    }
    DisplayModel* dm = win->AsFixed();
    EngineBase* engine = dm ? dm->GetEngine() : nullptr;
    if (!engine || engine->kind != kindEngineMupdf) {
        ShowWarningNotification(win->hwndCanvas, _TRA("Save as searchable PDF is only available for PDF files."),
                                kNotif5SecsTimeOut);
        return false;
    }
    if (!engine->FilePath()) {
        ShowWarningNotification(win->hwndCanvas, _TRA("File path not available"), kNotif5SecsTimeOut);
        return false;
    }
    if (OcrDocumentHasFileTextLayer(engine) && !ConfirmReplaceExistingPdfText(win)) {
        return false;
    }
    if (!ConfirmSearchablePdfSignatureSave(win, engine)) {
        return false;
    }
    return true;
}

void SaveSearchablePdfAs(MainWindow* win, bool extractTocWhenDone) {
    if (!CanAccessDisk() || gPluginMode) {
        return;
    }
    if (!win || !win->IsDocLoaded()) {
        return;
    }
    DisplayModel* dm = win->AsFixed();
    EngineBase* engine = dm ? dm->GetEngine() : nullptr;
    if (!engine || engine->kind != kindEngineMupdf) {
        ShowWarningNotification(win->hwndCanvas, _TRA("Save as searchable PDF is only available for PDF files."),
                                kNotif5SecsTimeOut);
        return;
    }
    const char* srcPath = engine->FilePath();
    if (!srcPath) {
        ShowWarningNotification(win->hwndCanvas, _TRA("File path not available"), kNotif5SecsTimeOut);
        return;
    }

    if (OcrDocumentHasFileTextLayer(engine) && !ConfirmReplaceExistingPdfText(win)) {
        return;
    }
    if (!ConfirmSearchablePdfSignatureSave(win, engine)) {
        return;
    }

    bool doExtract = extractTocWhenDone && EngineMupdfCanEditPdfToc(engine);
    OcrSaveSearchablePdfAfterOcr(win, srcPath, doExtract);
}

static void ClearFileReadOnlyAttr(const char* path) {
    DWORD attrs = file::GetAttributes(path);
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY)) {
        file::SetAttributes(path, attrs & ~FILE_ATTRIBUTE_READONLY);
    }
}

// Close-then-replace: dest may still be briefly locked (AV, OneDrive). Cross-volume
// moves need MOVEFILE_COPY_ALLOWED. Never leave the user on %TEMP%\smpXXXX.tmp.
static bool TryReplaceFileWithTemp(const char* dest, const char* tmp) {
    if (str::IsEmpty(dest) || str::IsEmpty(tmp) || !file::Exists(tmp)) {
        return false;
    }
    if (path::IsSame(dest, tmp)) {
        return true;
    }
    ClearFileReadOnlyAttr(dest);
    DWORD flags = MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH;
    for (int i = 0; i < 8; i++) {
        if (i > 0) {
            Sleep(40 * i);
        }
        WCHAR* destW = ToWStrTemp(dest);
        WCHAR* tmpW = ToWStrTemp(tmp);
        if (file::Exists(dest) && ReplaceFileW(destW, tmpW, nullptr, REPLACEFILE_WRITE_THROUGH, nullptr, nullptr)) {
            return true;
        }
        if (MoveFileExW(tmpW, destW, flags)) {
            return true;
        }
        if (file::Delete(dest) && file::Rename(dest, tmp)) {
            return true;
        }
        if (file::Copy(dest, tmp, false)) {
            file::Delete(tmp);
            return true;
        }
    }
    logf("TryReplaceFileWithTemp failed dest='%s' tmp='%s' err=%u\n", dest, tmp, (unsigned)GetLastError());
    return false;
}

enum class LockedSaveAction {
    Retry,
    SaveAs,
    Cancel,
};

// File is still open elsewhere (WPS, indexer). Do not write a surprise copy.
static LockedSaveAction AskLockedSaveAction(HWND parent, const char* destPath) {
    const char* name = path::GetBaseNameTemp(destPath);
    TempStr mainA = str::FormatTemp(_TRA("Cannot save '%s'"), name && name[0] ? name : destPath);
    constexpr int kSaveAsId = 100;
    TASKDIALOG_BUTTON buttons[3]{};
    buttons[0].nButtonID = IDRETRY;
    buttons[0].pszButtonText = ToWStrTemp(_TRA("&Retry"));
    buttons[1].nButtonID = kSaveAsId;
    buttons[1].pszButtonText = ToWStrTemp(_TRA("&Save As..."));
    buttons[2].nButtonID = IDCANCEL;
    buttons[2].pszButtonText = ToWStrTemp(_TRA("&Cancel"));

    DWORD flags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT | TDF_POSITION_RELATIVE_TO_WINDOW;
    if (trans::IsCurrLangRtl()) {
        flags |= TDF_RTL_LAYOUT;
    }
    TASKDIALOGCONFIG config{};
    config.cbSize = sizeof(config);
    config.hwndParent = parent;
    config.dwFlags = flags;
    config.pszWindowTitle = ToWStrTemp(_TRA("Save"));
    config.pszMainInstruction = ToWStrTemp(mainA);
    config.pszContent = ToWStrTemp(
        _TRA("The file is open in another program. Close it and click Retry, or save a copy to another location."));
    config.pszMainIcon = TD_WARNING_ICON;
    config.nDefaultButton = IDRETRY;
    config.cButtons = dimof(buttons);
    config.pButtons = buttons;

    int pressed = 0;
    HRESULT hr = AppWarningDialog(&config, &pressed);
    if (hr != S_OK || pressed == IDCANCEL || pressed == 0) {
        return LockedSaveAction::Cancel;
    }
    if (pressed == IDRETRY) {
        return LockedSaveAction::Retry;
    }
    if (pressed == kSaveAsId) {
        return LockedSaveAction::SaveAs;
    }
    return LockedSaveAction::Cancel;
}

// Returns an owned path, or nullptr if the user dismissed the picker.
static char* PromptSaveLockedCopy(HWND parent, const char* destPath) {
    const char* ext = path::GetExtTemp(destPath);
    if (str::IsEmpty(ext)) {
        ext = "";
    }
    StrBuilder fileFilter(256);
    if (str::EqI(ext, ".pdf")) {
        fileFilter.Append(_TRA("PDF documents"));
        fileFilter.Append("\1*.pdf\1");
    } else if (str::EqI(ext, ".doc") || str::EqI(ext, ".docx") || str::EqI(ext, ".xlsx") || str::EqI(ext, ".pptx") ||
               str::EqI(ext, ".hwpx")) {
        fileFilter.Append(_TRA("Office documents"));
        fileFilter.AppendFmt("\1*%s\1", ext);
    } else if (ext[0]) {
        fileFilter.AppendFmt("\1*%s\1", ext);
    }
    fileFilter.Append(_TRA("All files"));
    fileFilter.Append("\1*.*\1");
    str::TransCharsInPlace(fileFilter.CStr(), "\1", "\0");

    WCHAR dstFileName[1024]{};
    if (str::Leni(destPath) >= dimof(dstFileName)) {
        str::BufSet(dstFileName, dimof(dstFileName), path::GetBaseNameTemp(destPath));
    } else {
        str::BufSet(dstFileName, dimof(dstFileName), destPath);
    }

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = parent;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = ToWStrTemp(fileFilter);
    ofn.nFilterIndex = 1;
    ofn.lpstrTitle = ToWStrTemp(_TRA("&Save As..."));
    const char* defExt = (ext[0] == '.') ? ext + 1 : ext;
    if (defExt[0]) {
        ofn.lpstrDefExt = ToWStrTemp(defExt);
    }
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!AppGetSaveFileNameW(&ofn)) {
        return nullptr;
    }
    return str::Dup(ToUtf8Temp(dstFileName));
}

bool SwitchCurrentTabToSavedFile(MainWindow* win, const char* destPath, const char* replaceFromTemp) {
    if (!win || str::IsEmpty(destPath)) {
        return false;
    }
    bool replacing = replaceFromTemp && replaceFromTemp[0];
    if (replacing) {
        if (!file::Exists(replaceFromTemp)) {
            return false;
        }
    } else if (!file::Exists(destPath)) {
        return false;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab) {
        return false;
    }
    char* destOwned = str::Dup(path::NormalizeTemp(destPath));
    if (!destOwned) {
        return false;
    }
    defer {
        str::Free(destOwned);
    };
    const char* destNorm = destOwned;
    const char* srcPath = tab->filePath;
    bool sameFile = srcPath && path::IsSame(srcPath, destNorm);

    UpdateTabFileDisplayStateForTab(tab);
    if (!sameFile && srcPath && gGlobalPrefs->rememberStatePerDocument) {
        FileState* srcFs = gFileHistory.FindByPath(srcPath);
        if (srcFs) {
            FileState* dstFs = gFileHistory.FindByPath(destNorm);
            if (!dstFs) {
                dstFs = NewFileState(destNorm);
                gFileHistory.Append(dstFs);
            }
            dstFs->useDefaultState = false;
            dstFs->pageNo = srcFs->pageNo;
            dstFs->rotation = srcFs->rotation;
            dstFs->scrollPos = srcFs->scrollPos;
            dstFs->showToc = srcFs->showToc;
            dstFs->sidebarVisibilityManual = srcFs->sidebarVisibilityManual;
            dstFs->sidebarDx = srcFs->sidebarDx;
            dstFs->displayR2L = srcFs->displayR2L;
            dstFs->windowState = srcFs->windowState;
            dstFs->windowPos = srcFs->windowPos;
            str::ReplacePtr(&dstFs->zoom, srcFs->zoom);
            str::ReplacePtr(&dstFs->displayMode, srcFs->displayMode);
        }
    }

    CloseDocumentInCurrentTab(win, true, true);
    HwndSetFocus(win->hwndFrame);
    const char* loadPath = destNorm;
    char* ownedLoad = nullptr;
    bool cancelled = false;
    if (replacing) {
        Sleep(50);
        for (;;) {
            if (!IsMainWindowValid(win)) {
                file::Delete(replaceFromTemp);
                return false;
            }
            if (TryReplaceFileWithTemp(destNorm, replaceFromTemp)) {
                break;
            }
            LockedSaveAction act = AskLockedSaveAction(win->hwndFrame, destNorm);
            if (act == LockedSaveAction::Retry) {
                Sleep(100);
                continue;
            }
            if (act == LockedSaveAction::SaveAs) {
                char* picked = PromptSaveLockedCopy(win->hwndFrame, destNorm);
                if (!picked) {
                    continue;
                }
                if (path::IsSame(picked, destNorm)) {
                    str::Free(picked);
                    continue;
                }
                if (!file::Copy(picked, replaceFromTemp, false)) {
                    TempStr err = GetLastErrorStrTemp();
                    TempStr msg = err && err[0] ? str::FormatTemp("%s\n\n%s", _TRA("Failed to save a file"), err)
                                                : (TempStr)_TRA("Failed to save a file");
                    MessageBoxWarning(win->hwndFrame, msg, _TRA("Save"));
                    str::Free(picked);
                    continue;
                }
                if (!path::IsSame(picked, replaceFromTemp)) {
                    file::Delete(replaceFromTemp);
                }
                ownedLoad = picked;
                loadPath = ownedLoad;
                break;
            }
            file::Delete(replaceFromTemp);
            cancelled = true;
            break;
        }
    }
    if (!IsMainWindowValid(win)) {
        str::Free(ownedLoad);
        return false;
    }
    LoadArgs args(loadPath, win);
    args.forceReuse = true;
    args.noPlaceWindow = true;
    args.syncLoad = true;
    LoadDocument(&args);
    str::Free(ownedLoad);
    if (cancelled) {
        WindowTab* cur = IsMainWindowValid(win) ? win->CurrentTab() : nullptr;
        if (cur) {
            cur->ignoreNextAutoReload = false;
        }
        return false;
    }
    return true;
}

void SumatraOpenPathInDefaultFileManager(const char* path) {
    if (gPluginMode || !CanAccessDisk()) {
        return;
    }
    OpenPathInDefaultFileManager(path);
}

static void ShowCurrentFileInFolder(MainWindow* win) {
    if (!win->IsDocLoaded()) {
        return;
    }
    auto* ctrl = win->ctrl;
    SumatraOpenPathInDefaultFileManager(ctrl->GetFilePath());
}

static void DeleteCurrentFile(MainWindow* win) {
    if (!CanAccessDisk()) {
        return;
    }
    if (!win->IsDocLoaded()) {
        return;
    }
    if (gPluginMode) {
        return;
    }
    auto* ctrl = win->ctrl;
    const char* path = str::DupTemp(ctrl->GetFilePath());
    // this happens e.g. for embedded documents and directories
    if (!file::Exists(path)) {
        return;
    }
    if (!HomePageConfirmDeleteFiles(win->hwndFrame, 1)) {
        return;
    }
    CloseCurrentTab(win, false);
    if (FindTabByFile(path)) {
        return;
    }
    file::DeleteFileToTrash(path);
    DeleteThumbnailForFile(path);
    FileState* fs = gFileHistory.FindByPath(path);
    if (fs) {
        gFileHistory.Remove(fs);
        DeleteFileState(fs);
    }
    SaveSettings();
    // CloseCurrentTab may have destroyed the window if it had no more tabs
    if (IsMainWindowValid(win)) {
        win->RedrawAll(true);
    }
}

static void RenameCurrentFile(MainWindow* win) {
    if (!CanAccessDisk()) {
        return;
    }
    if (!win->IsDocLoaded()) {
        return;
    }
    if (gPluginMode) {
        return;
    }

    auto* ctrl = win->ctrl;
    const char* srcPath = str::DupTemp(ctrl->GetFilePath());
    // this happens e.g. for embedded documents and directories
    if (!file::Exists(srcPath)) {
        return;
    }

    // Prepare the file filters (use \1 instead of \0 so that the
    // double-zero terminated string isn't cut by the string handling
    // methods too early on)
    const char* defExt = ctrl->GetDefaultFileExt();
    TempWStr defExtW = ToWStrTemp(defExt);
    StrBuilder fileFilter(256);
    bool ok = AppendFileFilterForDoc(ctrl, fileFilter);
    ReportIf(!ok);
    fileFilter.AppendFmt("\1*%s\1", defExt);
    str::TransCharsInPlace(fileFilter.Get(), "\1", "\0");

    WCHAR dstFilePathW[MAX_PATH];
    auto baseName = path::GetBaseNameTemp(srcPath);
    str::BufSet(dstFilePathW, dimof(dstFilePathW), baseName);
    // Remove the extension so that it can be re-added depending on the chosen filter
    if (str::EndsWithI(dstFilePathW, defExtW)) {
        int idx = str::Leni(dstFilePathW) - str::Leni(defExtW);
        dstFilePathW[idx] = '\0';
    }

    WCHAR* srcPathW = ToWStrTemp(srcPath);
    WCHAR* initDir = path::GetDirTemp(srcPathW);

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = win->hwndFrame;
    ofn.lpstrFile = dstFilePathW;
    ofn.nMaxFile = dimof(dstFilePathW);
    ofn.lpstrFilter = ToWStrTemp(fileFilter);
    ofn.nFilterIndex = 1;
    // note: the other two dialogs are named "Open" and "Save As"
    auto s = _TRA("Rename To");
    ofn.lpstrTitle = ToWStrTemp(s);
    ofn.lpstrInitialDir = initDir;
    ofn.lpstrDefExt = defExtW + 1;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

    ok = AppGetSaveFileNameW(&ofn);
    if (!ok) {
        return;
    }
    TempStr dstFilePath = ToUtf8Temp(dstFilePathW);
    TempStr dstPathNormalized = path::NormalizeTemp(dstFilePath);
    TempStr srcPathNormalized = path::NormalizeTemp(srcPath);
    if (path::IsSame(srcPathNormalized, dstPathNormalized)) {
        return;
    }

    UpdateTabFileDisplayStateForTab(win->CurrentTab());
    CloseDocumentInCurrentTab(win, true, true);
    HwndSetFocus(win->hwndFrame);

    DWORD flags = MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING;
    BOOL moveOk = MoveFileExW(srcPathW, dstFilePathW, flags);
    if (!moveOk) {
        LogLastError();
        LoadArgs args(srcPath, win);
        args.forceReuse = true;
        LoadDocument(&args);
        NotificationCreateArgs nargs;
        nargs.hwndParent = win->hwndCanvas;
        nargs.msg = _TRA("Failed to rename the file!");
        nargs.warning = true;
        nargs.timeoutMs = 0;
        ShowNotification(nargs);
        return;
    }
    RenameFileInHistory(srcPath, dstPathNormalized);

    LoadArgs args(dstPathNormalized, win);
    args.forceReuse = true;
    LoadDocument(&args);
}

static void CreateLnkShortcut(MainWindow* win) {
    if (!CanAccessDisk() || gPluginMode) {
        return;
    }
    if (!win->IsDocLoaded()) {
        return;
    }

    auto* ctrl = win->ctrl;
    const char* path = ctrl->GetFilePath();

    const WCHAR* defExt = ToWStrTemp(ctrl->GetDefaultFileExt());

    WCHAR dstFileName[MAX_PATH] = {};
    // Remove the extension so that it can be replaced with .lnk
    auto name = path::GetBaseNameTemp(path);
    str::BufSet(dstFileName, dimof(dstFileName), name);
    str::TransCharsInPlace(dstFileName, L":", L"_");
    if (str::EndsWithI(dstFileName, defExt)) {
        int idx = str::Leni(dstFileName) - str::Leni(defExt);
        dstFileName[idx] = '\0';
    }

    // Prepare the file filters (use \1 instead of \0 so that the
    // double-zero terminated string isn't cut by the string handling
    // methods too early on)
    StrBuilder fileFilter;
    fileFilter.AppendFmt("%s\1*.lnk\1", _TRA("Bookmark Shortcuts"));
    str::TransCharsInPlace(fileFilter.CStr(), "\1", "\0");
    TempWStr fileFilterW = ToWStrTemp(fileFilter);

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = win->hwndFrame;
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);
    ofn.lpstrFilter = fileFilterW;
    ofn.nFilterIndex = 1;
    ofn.lpstrDefExt = L"lnk";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

    if (!AppGetSaveFileNameW(&ofn)) {
        return;
    }

    char* fileName = ToUtf8Temp(dstFileName);
    if (!str::EndsWithI(fileName, ".lnk")) {
        fileName = str::JoinTemp(fileName, ".lnk");
    }

    ScrollState ss(win->ctrl->CurrentPageNo(), 0, 0);
    if (win->AsFixed()) {
        ss = win->AsFixed()->GetScrollState();
    }
    const char* viewMode = DisplayModeToString(ctrl->GetDisplayMode());
    TempStr zoomVirtual = str::FormatTemp("%.2f", ctrl->GetZoomVirtual());
    if (kZoomFitPage == ctrl->GetZoomVirtual()) {
        zoomVirtual = (TempStr) "fitpage";
    } else if (kZoomFitWidth == ctrl->GetZoomVirtual()) {
        zoomVirtual = (TempStr) "fitwidth";
    } else if (kZoomFitContent == ctrl->GetZoomVirtual()) {
        zoomVirtual = (TempStr) "fitcontent";
    }

    TempStr args = str::FormatTemp("\"%s\" -page %d -view \"%s\" -zoom %s -scroll %d,%d", path, ss.page, viewMode,
                                   zoomVirtual, (int)ss.x, (int)ss.y);
    TempStr label = ctrl->GetPageLabeTemp(ss.page);
    TempStr desc = str::FormatTemp(_TRA("Bookmark shortcut to page %s of %s"), label, path);
    auto exePath = GetSelfExePathTemp();
    CreateShortcut(fileName, exePath, args, desc, 1);
}

#if 0
// code adapted from https://support.microsoft.com/kb/131462/en-us
static UINT_PTR CALLBACK FileOpenHook(HWND hDlg, UINT uiMsg, WPARAM wp, LPARAM lp)
{
    switch (uiMsg) {
    case WM_INITDIALOG:
        SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)lp);
        break;
    case WM_NOTIFY:
        if (((LPOFNOTIFY)lp)->hdr.code == CDN_SELCHANGE) {
            LPOPENFILENAME lpofn = (LPOPENFILENAME)GetWindowLongPtr(hDlg, GWLP_USERDATA);
            // make sure that the filename buffer is large enough to hold
            // all the selected filenames
            int cbLength = CommDlg_OpenSave_GetSpec(GetParent(hDlg), nullptr, 0) + MAX_PATH;
            if (cbLength >= 0 && lpofn->nMaxFile < (DWORD)cbLength) {
                WCHAR *oldBuffer = lpofn->lpstrFile;
                lpofn->lpstrFile = (LPWSTR)realloc(lpofn->lpstrFile, cbLength * sizeof(WCHAR));
                if (lpofn->lpstrFile)
                    lpofn->nMaxFile = cbLength;
                else
                    lpofn->lpstrFile = oldBuffer;
            }
        }
        break;
    }

    return 0;
}
#endif

MainWindow* DuplicateTabInNewWindow(WindowTab* tab, bool showWin) {
    if (!tab || tab->IsAboutTab()) {
        return nullptr;
    }
    // so that the file is opened in the same state
    SaveSettings();

    const char* path = tab->filePath;
    ReportIf(!path);
    if (!path) {
        return nullptr;
    }
    MainWindow* newWin = CreateAndShowMainWindow(nullptr, showWin);
    if (!newWin) {
        return nullptr;
    }

    // TODO: should copy the display state from current file
    LoadArgs args(path, newWin);
    args.showWin = showWin;
    args.noPlaceWindow = true;
    args.activateExisting = false;
    LoadDocument(&args);
    return newWin;
}

// create a new window and load currently shown document into it
// meant to make it easy to compare 2 documents
static void DuplicateInNewWindow(MainWindow* win) {
    if (win->IsCurrentTabAbout()) {
        return;
    }
    if (!win->IsDocLoaded()) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    DuplicateTabInNewWindow(tab);
}

// create a new tab in current window and load currently shown document into it
// meant to make it easy to compare 2 documents side by side
static void DuplicateInNewTab(MainWindow* win) {
    if (win->IsCurrentTabAbout()) {
        return;
    }
    if (!win->IsDocLoaded()) {
        return;
    }
    WindowTab* currentTab = win->CurrentTab();
    if (!currentTab || !currentTab->filePath) {
        return;
    }

    const char* path = currentTab->filePath;
    ReportIf(!path);
    if (!path) {
        return;
    }

    // Save current window/tab state before loading new tab
    SaveSettings();

    // TODO: should copy the display state from current file
    LoadArgs args(path, win);
    args.showWin = true;
    args.noPlaceWindow = true;
    args.forceReuse = false; // Force creation of new tab instead of reusing current
    args.activateExisting = false;
    LoadDocument(&args);
}

static void GetFilesFromGetOpenFileName(OPENFILENAMEW* ofn, StrVec& filesOut) {
    WCHAR* dir = ofn->lpstrFile;
    WCHAR* file = ofn->lpstrFile + ofn->nFileOffset;
    // only a single file, full path
    char* path;
    if (file[-1] != 0) {
        path = ToUtf8Temp(dir);
        filesOut.Append(path);
        return;
    }
    // the layout of lpstrFile is:
    // <dir> 0 <file1> 0 <file2> 0 0
    while (*file) {
        path = ToUtf8Temp(path::JoinTemp(dir, file));
        filesOut.Append(path);
        file += str::Leni(file) + 1;
    }
}

static TempWStr GetFileFilterTemp() {
    const struct {
        const char* name; /* nullptr if only to include in "All supported documents" */
        const char* filter;
        bool available;
    } fileFormats[] = {
        {_TRA("PDF documents"), "*.pdf;*.p7m", true},
        {_TRA("XPS documents"), "*.xps;*.oxps", true},
        {_TRA("OFD documents"), "*.ofd", true},
        {_TRA("DjVu documents"), "*.djvu", true},
        {_TRA("Postscript documents"), "*.ps;*.eps", IsEnginePsAvailable()},
        {_TRA("Comic books"), "*.cbz;*.cbr;*.cb7;*.cbt", true},
        {_TRA("CHM documents"), "*.chm", true},
        {_TRA("SVG documents"), "*.svg", true},
        {_TRA("EPUB ebooks"), "*.epub", true},
        {_TRA("Mobi documents"), "*.mobi", true},
        {_TRA("FictionBook documents"), "*.fb2;*.fb2z;*.zfb2;*.fb2.zip", true},
        {_TRA("PalmDoc documents"), "*.pdb;*.prc", true},
        {_TRA("Images"), "*.bmp;*.dib;*.gif;*.jpg;*.jpeg;*.jxr;*.png;*.tga;*.tif;*.tiff;*.webp;*.heic;*.avif", true},
        {_TRA("Text documents"), "*.txt;*.log;*.nfo;file_id.diz;read.me;*.tcr", true},
        {_TRA("Markdown documents"), "*.md;*.markdown", true},
        {_TRA("Office documents"), "*.doc;*.docx;*.wps;*.xlsx;*.ppt;*.pptx;*.dps;*.hwpx", true},
    };
    // Prepare the file filters (use \1 instead of \0 so that the
    // double-zero terminated string isn't cut by the string handling
    // methods too early on)
    StrBuilder fileFilter;
    fileFilter.Append(_TRA("All supported documents"));
    fileFilter.AppendChar('\1');
    for (int i = 0; i < dimof(fileFormats); i++) {
        if (fileFormats[i].available) {
            fileFilter.Append(fileFormats[i].filter);
            fileFilter.AppendChar(';');
        }
    }
    ReportIf(fileFilter.Last() != ';');
    fileFilter.Last() = '\1';
    for (int i = 0; i < dimof(fileFormats); i++) {
        if (fileFormats[i].available && fileFormats[i].name) {
            fileFilter.Append(fileFormats[i].name);
            fileFilter.AppendChar('\1');
            fileFilter.Append(fileFormats[i].filter);
            fileFilter.AppendChar('\1');
        }
    }
    fileFilter.Append(_TRA("All files"));
    fileFilter.Append("\1*.*\1");
    str::TransCharsInPlace(fileFilter.CStr(), "\1", "\0");
    return ToWStrTemp(fileFilter);
}

// cmb13. The Explorer open dialog caps this edit at MAX_PATH - 1, so pasting a
// longer path loses the tail and the dialog says the file is missing.
constexpr int kOpenFileNameEditId = 1148;

static HHOOK gOpenFileNameCbt = nullptr;

static LRESULT CALLBACK OpenFileNameCbtProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_CREATEWND) {
        HWND hwnd = (HWND)wp;
        WCHAR cls[32]{};
        auto* created = (CBT_CREATEWNDW*)lp;
        int id = created && created->lpcs ? (int)(INT_PTR)created->lpcs->hMenu : 0;
        if (id == kOpenFileNameEditId && GetClassNameW(hwnd, cls, dimof(cls)) && str::Eq(cls, L"Edit")) {
            // WM_CREATE sets the limit to MAX_PATH - 1 after this hook returns.
            PostMessageW(hwnd, EM_SETLIMITTEXT, 32767, 0);
        }
    }
    return CallNextHookEx(gOpenFileNameCbt, code, wp, lp);
}

char* PickCompareDocumentPath(HWND owner) {
    if (!CanAccessDisk() || gPluginMode) {
        return nullptr;
    }

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = GetFileFilterTemp();
    ofn.nFilterIndex = 1;
    ofn.lpstrTitle = ToWStrTemp(_TRA("Open a File..."));
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER;
    ofn.nMaxFile = 32768;

    AutoFreeWStr file = AllocArray<WCHAR>(ofn.nMaxFile);
    ofn.lpstrFile = file;

    gOpenFileNameCbt = SetWindowsHookExW(WH_CBT, OpenFileNameCbtProc, nullptr, GetCurrentThreadId());
    BOOL ok = AppGetOpenFileNameW(&ofn);
    if (gOpenFileNameCbt) {
        UnhookWindowsHookEx(gOpenFileNameCbt);
        gOpenFileNameCbt = nullptr;
    }
    if (!ok || !ofn.lpstrFile || !ofn.lpstrFile[0]) {
        return nullptr;
    }
    return str::Dup(ToUtf8Temp(ofn.lpstrFile));
}

static void OpenFile(MainWindow* win) {
    if (!CanAccessDisk()) {
        return;
    }

    // don't allow opening different files in plugin mode
    if (gPluginMode) {
        return;
    }

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = win->hwndFrame;

    ofn.lpstrFilter = GetFileFilterTemp();
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_ALLOWMULTISELECT | OFN_EXPLORER;

    // OFN_ENABLEHOOK disables the new Open File dialog under Windows Vista
    // and later, so don't use it and just allocate enough memory to contain
    // several dozen file paths and hope that this is enough
    // TODO: Use IFileOpenDialog instead (requires a Vista SDK, though)
    ofn.nMaxFile = MAX_PATH * 100;
    if (false && !IsWindowsVistaOrGreater()) {
#if 0
        ofn.lpfnHook = FileOpenHook;
        ofn.Flags |= OFN_ENABLEHOOK;
        ofn.nMaxFile = MAX_PATH / 2;
#endif
    }
    // note: ofn.lpstrFile can be reallocated by GetOpenFileName -> FileOpenHook

    AutoFreeWStr file = AllocArray<WCHAR>(ofn.nMaxFile);
    ofn.lpstrFile = file;

    // Thread hook: only window creation on this thread, and only while the dialog is up.
    gOpenFileNameCbt = SetWindowsHookExW(WH_CBT, OpenFileNameCbtProc, nullptr, GetCurrentThreadId());
    BOOL ok = AppGetOpenFileNameW(&ofn);
    if (gOpenFileNameCbt) {
        UnhookWindowsHookEx(gOpenFileNameCbt);
        gOpenFileNameCbt = nullptr;
    }
    if (!ok) {
        return;
    }

    StrVec files;
    GetFilesFromGetOpenFileName(&ofn, files);
    for (char* path : files) {
        LoadArgs args(path, win);
        SetUserOpenActivateExisting(args);
        LoadDocument(&args);
    }
}

static void RemoveFailedFiles(StrVec& files) {
    for (char* path : gFilesFailedToOpen) {
        int idx = files.Find(path);
        if (idx >= 0) {
            files.RemoveAt(idx);
        }
    }
}

static StrVec& CollectNextPrevFilesIfChanged(const char* path) {
    StrVec& files = gNextPrevDirCache;

    char* dir = path::GetDirTemp(path);
    if (path::IsSame(dir, gNextPrevDir)) {
        // failed files could have changed
        RemoveFailedFiles(files);
        return files;
    }
    files.Reset();
    str::ReplaceWithCopy(&gNextPrevDir, dir);
    DirIter di{dir};
    for (DirIterEntry* de : di) {
        files.Append(de->filePath);
    }
    RemoveFailedFiles(files);

    // remove unsupported files that have never been successfully loaded
    int nFiles = files.Size();
    // remove unsupported files
    // traverse from the end so that removing doesn't change iterator
    for (int i = nFiles - 1; i >= 0; i--) {
        char* path2 = files[i];
        Kind kind = GuessFileTypeFromName(path2);
        bool isSupported = IsSupportedFileType(kind, true) || DocIsSupportedFileType(kind);
        bool inHistory = gFileHistory.FindByPath(path2);
        if (isSupported || inHistory) {
            continue;
        }
        files.RemoveAt(i);
    }
    AppendIfNotExists(&files, path);
    SortNatural(&files);
    return files;
}

static void OpenNextPrevFileInFolder(MainWindow* win, bool forward) {
    ReportIf(win->IsCurrentTabAbout());
    if (win->IsCurrentTabAbout()) {
        return;
    }
    if (!CanAccessDisk() || gPluginMode) {
        return;
    }

    WindowTab* tab = win->CurrentTab();
    bool didRetry = false;
again:
    const char* path = tab->filePath;
    StrVec files = CollectNextPrevFilesIfChanged(path);
    if (files.Size() < 2) {
        return;
    }

    int nFiles = files.Size();
    int idx = files.Find(path);
    if (forward) {
        idx = (idx + 1) % nFiles;
    } else {
        idx = (idx + nFiles - 1) % nFiles;
    }
    path = files[idx];
    if (!file::Exists(path)) {
        if (didRetry) {
            // TODO: can I do something better?
            return;
        }
        didRetry = true;
        str::FreePtr(&gNextPrevDir); // trigger re-reading the directory
        goto again;
    }

    // TODO: check for unsaved modifications
    UpdateTabFileDisplayStateForTab(tab);
    // TODO: should take onFinish() callback so that if failed
    // we could automatically go to next file
    LoadArgs args(path, win);
    args.forceReuse = true;
    LoadDocument(&args);
    HwndRepaintNow(win->tabsCtrl->hwnd);
}

// Visible/real splitter width. Mouse tolerance is handled virtually by
// HandleSidebarSplitterHit() and doesn't consume layout space.
constexpr int kSplitterDx = 1;
constexpr int kSplitterDy = 4;
constexpr int kSidebarMinDx = 150;
constexpr int kTocMinDy = 100;

// Header icons stay at their normal size. The column stops wide enough that
// the buttons on the right do not slide over the view icons.
// Never wider than half the frame, so a small window still keeps a page.
static int SidebarColumnMinDx(MainWindow* win) {
    int minDx = kSidebarMinDx;
    if (win && win->tocLabelWithClose) {
        int buttons = win->tocLabelWithClose->ButtonRowMinDx();
        if (buttons > minDx) {
            minDx = buttons;
        }
    }
    if (win && win->hwndFrame) {
        int half = ClientRect(win->hwndFrame).dx / 2;
        if (half > kSidebarMinDx && minDx > half) {
            minDx = half;
        }
    }
    return minDx;
}

constexpr int kFrameBorderSize = 1;

int FrameResizeCornerHitTest(HWND hwnd) {
    // The visible corner arc sits inside the rounded region. A grab as wide as
    // that arc, plus a few pixels, keeps a 45-degree resize reachable.
    int corner = DpiScale(hwnd, 8) + DpiScale(hwnd, 6);
    if (corner < kFrameResizeHitTest) {
        corner = kFrameResizeHitTest;
    }
    return corner;
}

// true if the window's native vertical scrollbar is currently shown (not
// tracked separately from the scrollbar being present-but-invisible)
static bool WindowHasVisibleVScrollbar(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) {
        return false;
    }
    SCROLLBARINFO sbi{};
    sbi.cbSize = sizeof(sbi);
    if (!GetScrollBarInfo(hwnd, OBJID_VSCROLL, &sbi)) {
        return false;
    }
    return (sbi.rgstate[0] & STATE_SYSTEM_INVISIBLE) == 0;
}

static LRESULT CALLBACK SidebarScrollbarMaskProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    if (msg == WM_ERASEBKGND) {
        return TRUE;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        AutoDeleteBrush brush = CreateSolidBrush(ThemeSidebarBackgroundColor());
        FillRect(hdc, &ps.rcPaint, brush);
        PaintTocSelectionEdgeOnScrollbarMask(hwnd, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void SetSidebarScrollbarMasksVisible(MainWindow* win, bool visible) {
    if (!win) {
        return;
    }
    HWND trees[] = {win->tocTreeView ? win->tocTreeView->hwnd : nullptr,
                    win->favTreeView ? win->favTreeView->hwnd : nullptr};
    HWND parents[] = {win->hwndTocBox, win->hwndFavBox};
    HWND* masks[] = {&win->hwndTocScrollbarMask, &win->hwndFavScrollbarMask};
    for (int i = 0; i < dimof(trees); i++) {
        HWND tree = trees[i];
        HWND& mask = *masks[i];
        if (!tree || !IsWindow(tree)) {
            continue;
        }
        if (IsCustomTreeView(tree)) {
            if (mask) ShowWindow(mask, SW_HIDE);
            continue;
        }
        // A TreeView can recreate its native scrollbar during WM_SIZE.
        // Suspend scrolling at the control level before changing its width.
        LONG_PTR style = GetWindowLongPtrW(tree, GWL_STYLE);
        if (visible && !(style & TVS_NOSCROLL)) {
            if (style & WS_VSCROLL) {
                SetPropW(tree, L"SumatraRestoreSidebarVScroll", (HANDLE)1);
            }
            SetWindowLongPtrW(tree, GWL_STYLE, style | TVS_NOSCROLL);
            ShowScrollBar(tree, SB_BOTH, FALSE);
        } else if (!visible && (style & TVS_NOSCROLL)) {
            SetWindowLongPtrW(tree, GWL_STYLE, style & ~TVS_NOSCROLL);
            if (RemovePropW(tree, L"SumatraRestoreSidebarVScroll")) {
                ShowScrollBar(tree, SB_VERT, TRUE);
            }
            SetWindowPos(tree, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
        // A hidden tree keeps its old width. Masking that rect paints a
        // vertical band through the view that actually grew (favorites).
        HWND parent = IsWindowVisible(tree) ? GetParent(tree) : parents[i];
        if (visible && (!IsWindowVisible(tree) || !WindowHasVisibleVScrollbar(tree))) {
            if (mask) {
                ShowWindow(mask, SW_HIDE);
            }
            continue;
        }
        if (!visible) {
            if (mask) {
                ShowWindow(mask, SW_HIDE);
            }
            RedrawWindow(tree, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
            continue;
        }
        if (!parent || !IsWindow(parent)) {
            continue;
        }
        if (!mask) {
            // The tree must clip this higher sibling, including when its
            // native non-client scrollbar repaints synchronously on resize.
            SetWindowLongPtrW(tree, GWL_STYLE, GetWindowLongPtrW(tree, GWL_STYLE) | WS_CLIPSIBLINGS);
            mask = CreateWindowExW(0, WC_STATIC, nullptr, WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 0, 0, parent, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
            if (mask) {
                SetWindowSubclass(mask, SidebarScrollbarMaskProc, 1, 0);
            }
        } else if (GetParent(mask) != parent) {
            // Favorites is reparented into the bookmarks column. A mask left
            // on the hidden favorites box never covers that tree, and the
            // bookmarks mask then sits on the stale hidden tree width.
            SetParent(mask, parent);
        }
        if (!mask) {
            continue;
        }
        RECT rc{};
        GetWindowRect(tree, &rc);
        MapWindowPoints(HWND_DESKTOP, parent, (POINT*)&rc, 2);
        int width = GetSystemMetrics(SM_CXVSCROLL) + kSidebarScrollbarMaskClientOverlap;
        bool rtl = (GetWindowLongPtrW(tree, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
        int x = rtl ? rc.left : rc.right - width;
        SetWindowPos(mask, HWND_TOP, x, rc.top, width, rc.bottom - rc.top,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOCOPYBITS);
        RedrawWindow(mask, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW);
    }
}

using LayoutState = MainWindow::LayoutState;

struct PdfSplitView;
static void SetActivePdfPane(PdfSplitView* split, bool active);

// Page-canvas formats share an engine. CHM panes each host their own browser control.
struct PdfSplitView final : DocControllerCallback {
    HWND hwnd = nullptr;
    MainWindow* owner = nullptr;
    WindowTab* tab = nullptr;
    DisplayModel* model = nullptr;
    ChmModel* chm = nullptr;
    HWND chmHost = nullptr;
    DoubleBuffer* paintBuffer = nullptr;
    DoubleBuffer* lastCompleteFrame = nullptr;
    DoubleBuffer* dragScaleFrame = nullptr;
    bool settlePreview = false;
    OverlayScrollbar* vertical = nullptr;
    OverlayScrollbar* horizontal = nullptr;
    int wheelDelta = 0;
    int firstPaneShare = 500;
    int pendingFirstPaneShare = 500;
    int dragFirstPanePx = -1;
    int dividerGrabOffset = 0;
    float previousPresetZoom = kInvalidZoom;
    DisplayMode previousPresetMode = DisplayMode::Automatic;
    bool active = false;
    bool primaryInSecondPane = false;
    bool stacked = false;

    int Command() const { return stacked ? CmdToggleStackedSplit : CmdTogglePdfSplit; }
    int Axis(Point pt) const { return stacked ? pt.y : pt.x; }
    int Extent(Size size) const { return stacked ? size.dy : size.dx; }
    Rect AlongAxis(Rect rect) const { return stacked ? Rect{rect.y, rect.x, rect.dy, rect.dx} : rect; }
    Rect ChmHostRect(Size size) const {
        int gutter = DpiScale(hwnd, 8);
        Rect rect = AlongAxis({0, 0, size.dx, size.dy});
        rect.x += gutter;
        rect.dx = std::max(0, rect.dx - gutter);
        return AlongAxis(rect);
    }
    bool draggingDivider = false;

    DocController* Controller() const { return model ? (DocController*)model : chm; }
    void Repaint() override { InvalidateRect(hwnd, nullptr, FALSE); }
    void PageNoChanged(DocController* ctrl, int page) override {
        HwndSetText(
            hwnd, str::FormatTemp("%s — %s / %d", _TRA("Split View"), ctrl->GetPageLabeTemp(page), ctrl->PageCount()));
        Repaint();
        if (active && IsWindowVisible(hwnd)) {
            UpdateToolbarCurrentPageText(owner, page);
            ToolbarUpdateStateForWindow(owner, false, true);
            UpdateTocSelection(owner, page);
        }
    }
    void ZoomChanged(DocController*, float) override {
        if (active) UpdateToolbarViewState(owner);
        Repaint();
    }
    bool UsesPageScroll() const {
        return UsesPageScrollbar(model->GetDisplayMode(), model->GetZoomVirtual(), gGlobalPrefs->scrollbarInSinglePage);
    }
    void UpdateScrollbars(Size canvas) override {
        Rect view = model->GetViewPort();
        bool show = !ScrollbarsAreHidden() && IsWindowVisible(hwnd);
        bool byPage = UsesPageScroll();
        SCROLLINFO vert{sizeof(vert), SIF_RANGE | SIF_PAGE | SIF_POS};
        vert.nMax = byPage ? model->PageCount() - 1 : canvas.dy - 1;
        vert.nPage = byPage ? 1 : view.dy;
        vert.nPos = byPage ? model->CurrentPageNo() - 1 : view.y;
        SCROLLINFO horz{sizeof(horz), SIF_RANGE | SIF_PAGE | SIF_POS};
        horz.nMax = canvas.dx - 1;
        horz.nPage = view.dx;
        horz.nPos = view.x;
        OverlayScrollbarSetInfo(vertical, &vert, true);
        OverlayScrollbarSetInfo(horizontal, &horz, true);
        OverlayScrollbarShow(vertical, show && vert.nMax >= (int)vert.nPage);
        OverlayScrollbarShow(horizontal, show && horz.nMax >= (int)horz.nPage);
        OverlayScrollbarUpdatePos(vertical);
        OverlayScrollbarUpdatePos(horizontal);
    }
    void GotoLink(IPageDestination* dest) override { owner->linkHandler->GotoLink(dest); }
    void RenderThumbnail(DisplayModel*, Size, const OnBitmapRendered*) override {}
    void SaveDownload(const char* url, const ByteSlice& data) override {
        SaveDataToFile(owner->hwndFrame, url::GetFileNameTemp(url), data);
    }
    void FocusFrame(bool always) override {
        if (always) {
            SetActivePdfPane(this, true);
            SetFocus(hwnd);
        }
    }
    void ActivateChmPane() override { SetActivePdfPane(this, true); }
    void RequestRendering(int page, bool prioritize) override {
        gRenderCache->RequestRendering(model, page, prioritize);
    }
    bool IsRenderCached(int page) override {
        return gRenderCache->Exists(model, page, model->GetRotation(), model->GetZoomSafe(page));
    }
    void CleanUp(DisplayModel* dm) override {
        gRenderCache->CancelRendering(dm);
        gRenderCache->WaitForRenderingComplete(dm);
        gRenderCache->FreeForDisplayModel(dm);
    }
};

static PdfSplitView* GetPdfSplit(HWND hwnd) {
    return hwnd ? (PdfSplitView*)GetWindowLongPtrW(hwnd, GWLP_USERDATA) : nullptr;
}

DisplayModel* GetPdfSplitDisplayModel(MainWindow* win) {
    auto* split = GetPdfSplit(win->hwndPdfSplit);
    return split ? split->model : nullptr;
}

DocController* GetActivePdfPageController(MainWindow* win) {
    auto* split = GetPdfSplit(win->hwndPdfSplit);
    return split && split->active && IsWindowVisible(split->hwnd) && split->Controller() ? split->Controller()
                                                                                         : win->ctrl;
}

bool IsReadingSplitChecked(MainWindow* win, int command) {
    auto* split = GetPdfSplit(win->hwndPdfSplit);
    return split && IsWindowVisible(split->hwnd) && split->Command() == command;
}

static void SetActivePdfPane(PdfSplitView* split, bool active) {
    if (!split || !split->Controller() || split->active == active) return;
    split->active = active;
    split->Repaint();
    MainWindow* win = split->owner;
    if (DocController* ctrl = GetActivePdfPageController(win)) {
        int page = ctrl->CurrentPageNo();
        UpdateToolbarCurrentPageText(win, page);
        UpdateTocSelection(win, page);
        ToolbarUpdateStateForWindow(win, false, true);
        UpdateToolbarViewState(win);
    }
}

static bool ActivateSplitPageCanvas(PdfSplitView* split) {
    MainWindow* win = split->owner;
    WindowTab* tab = win->CurrentTab();
    DisplayModel* current = win->AsFixed();
    if (!split->model || !current || !tab || tab->ctrl != current ||
        current->GetEngine() != split->model->GetEngine()) {
        return false;
    }
    // The normal canvas owns all reader input and asynchronous UI. Move that
    // canvas to the activated side and park the former view in the other pane.
    ClosePageImagePreview(win->hwndCanvas);
    CancelDrag(win);
    ResetFindUIForTabSwitch(win);
    StopReadAloudIfSourceTab(tab);
    DeleteOldSelectionInfo(win, true);
    if (win->uiaProvider) win->uiaProvider->OnDocumentUnload();

    DisplayModel* next = split->model;
    split->model = current;
    current->cb = split;
    next->cb = win->cbHandler;
    tab->ctrl = next;
    win->ctrl = next;
    if (gMostRecentlyOpenedDoc == current) gMostRecentlyOpenedDoc = next;
    split->primaryInSecondPane = !split->primaryInSecondPane;
    split->active = false;
    delete split->lastCompleteFrame;
    split->lastCompleteFrame = nullptr;
    split->PageNoChanged(current, current->CurrentPageNo());
    RelayoutFrame(win, false);
    if (win->uiaProvider) win->uiaProvider->OnDocumentLoad(next);
    win->cbHandler->UpdateScrollbars(next->GetCanvasSize());
    win->cbHandler->PageNoChanged(next, next->CurrentPageNo());
    UpdateTocSelection(win, next->CurrentPageNo());
    UpdateToolbarViewState(win);
    next->RenderVisibleParts();
    current->RenderVisibleParts();
    InvalidateRect(win->hwndCanvas, nullptr, FALSE);
    split->Repaint();
    return true;
}

void ActivatePrimaryPdfPane(MainWindow* win) {
    SetActivePdfPane(GetPdfSplit(win->hwndPdfSplit), false);
}

static void UpdatePdfSplitScrollbars(MainWindow* win) {
    auto* split = GetPdfSplit(win->hwndPdfSplit);
    if (!split || !split->model) return;
    OverlayScrollbarSetMode(split->vertical, ScrollbarsOverlayMode());
    OverlayScrollbarSetMode(split->horizontal, ScrollbarsOverlayMode());
    split->UpdateScrollbars(split->model->GetCanvasSize());
}

static void RefreshChmSplitTheme(MainWindow* win) {
    auto* split = GetPdfSplit(win->hwndPdfSplit);
    if (split && split->chm && split->chm->UsesNativeHtmlWindow()) {
        auto* chm = split->chm;
        Point scroll = chm->GetScrollPosition();
        chm->ClearUrlDataCache();
        chm->RestoreSplitPosition(chm->CurrentPageNo(), chm->GetZoomVirtual(), scroll, true);
    }
}

static void RefreshPdfSplit(MainWindow* win) {
    auto* split = GetPdfSplit(win->hwndPdfSplit);
    if (!split || !split->model) return;
    DisplayModel* model = split->model;
    gRenderCache->CancelRendering(model);
    gRenderCache->KeepForDisplayModel(model, model);
    model->RenderVisibleParts();
    OverlayScrollbarRedraw(split->vertical);
    OverlayScrollbarRedraw(split->horizontal);
    split->Repaint();
}

static bool RunPdfSplitCommand(PdfSplitView* split, int cmd) {
    DisplayModel* dm = split->model;
    ChmModel* chm = split->chm;
    DocController* ctrl = split->Controller();
    if (!ctrl) return false;
    if (chm) {
        switch (cmd) {
            case CmdFindFirst:
            case CmdFindNext:
            case CmdFindPrev:
                chm->FindInCurrentPage();
                return true;
            case CmdCopySelection:
                chm->CopySelection();
                return true;
            case CmdSelectAll:
                chm->SelectAll();
                return true;
        }
    }
    switch (cmd) {
        case CmdZoomFitWidthAndContinuous:
        case CmdZoomFitPageAndSinglePage: {
            if (!dm) return true;
            bool continuous = cmd == CmdZoomFitWidthAndContinuous;
            DisplayMode mode = continuous ? DisplayMode::Continuous : DisplayMode::SinglePage;
            float zoom = continuous ? kZoomFitWidth : kZoomFitPage;
            DisplayMode currentMode = dm->GetDisplayMode();
            float currentZoom = dm->GetZoomVirtual();
            if (mode == currentMode && zoom == currentZoom) {
                if (split->previousPresetZoom == kInvalidZoom) return true;
                mode = split->previousPresetMode;
                zoom = split->previousPresetZoom;
                split->previousPresetZoom = kInvalidZoom;
            } else if (split->previousPresetZoom == kInvalidZoom) {
                split->previousPresetMode = currentMode;
                split->previousPresetZoom = currentZoom;
            }
            dm->SetDisplayMode(mode);
            dm->SetZoomVirtual(zoom, nullptr);
            UpdateToolbarViewState(split->owner);
            break;
        }
        case CmdToggleSingleFacing:
        case CmdSinglePageView:
        case CmdFacingView:
        case CmdBookView: {
            if (!dm) return true;
            bool facing = cmd == CmdFacingView || (cmd == CmdToggleSingleFacing && IsSingle(dm->GetDisplayMode()));
            DisplayMode mode = facing ? DisplayMode::Facing : DisplayMode::SinglePage;
            if (cmd == CmdBookView) mode = DisplayMode::BookView;
            split->previousPresetZoom = kInvalidZoom;
            dm->SetDisplayMode(mode, true);
            UpdateToolbarViewState(split->owner);
            break;
        }
        case CmdRotateLeft:
        case CmdRotateRight:
            if (dm) dm->RotateBy(cmd == CmdRotateLeft ? -90 : 90);
            break;
        case CmdGoToNextPage:
            ctrl->GoToNextPage();
            if (dm) {
                WindowCompareNoteUserScroll(dm);
            }
            break;
        case CmdGoToPrevPage:
            ctrl->GoToPrevPage();
            if (dm) {
                WindowCompareNoteUserScroll(dm);
            }
            break;
        case CmdGoToFirstPage:
            ctrl->GoToPage(1, true);
            if (dm) {
                WindowCompareNoteUserScroll(dm);
            }
            break;
        case CmdGoToLastPage:
            ctrl->GoToPage(ctrl->PageCount(), true);
            if (dm) {
                WindowCompareNoteUserScroll(dm);
            }
            break;
        case CmdScrollUp:
            if (dm) {
                dm->ScrollYBy(-40, true);
                WindowCompareNoteUserScroll(dm);
            } else
                chm->PassUIMsg(WM_KEYDOWN, VK_UP, 0);
            break;
        case CmdScrollDown:
            if (dm) {
                dm->ScrollYBy(40, true);
                WindowCompareNoteUserScroll(dm);
            } else
                chm->PassUIMsg(WM_KEYDOWN, VK_DOWN, 0);
            break;
        case CmdScrollLeft:
            if (dm)
                dm->ScrollXBy(-40);
            else
                chm->PassUIMsg(WM_KEYDOWN, VK_LEFT, 0);
            break;
        case CmdScrollRight:
            if (dm)
                dm->ScrollXBy(40);
            else
                chm->PassUIMsg(WM_KEYDOWN, VK_RIGHT, 0);
            break;
        case CmdScrollUpPage:
            if (dm) {
                dm->ScrollYBy(-ClientRect(split->hwnd).dy, true);
                WindowCompareNoteUserScroll(dm);
            } else
                chm->PassUIMsg(WM_KEYDOWN, VK_PRIOR, 0);
            break;
        case CmdScrollDownPage:
            if (dm) {
                dm->ScrollYBy(ClientRect(split->hwnd).dy, true);
                WindowCompareNoteUserScroll(dm);
            } else
                chm->PassUIMsg(WM_KEYDOWN, VK_NEXT, 0);
            break;
        case CmdZoomIn:
        case CmdZoomOut:
            split->previousPresetZoom = kInvalidZoom;
            ctrl->SetZoomVirtual(ctrl->GetNextZoomStep(cmd == CmdZoomIn ? kZoomMax : kZoomMin), nullptr);
            break;
        case CmdZoomFitPage:
            if (dm) dm->SetZoomVirtual(kZoomFitPage, nullptr);
            break;
        case CmdZoomFitWidth:
            if (dm) dm->SetZoomVirtual(kZoomFitWidth, nullptr);
            break;
        case CmdZoomFitContent:
            if (dm) dm->SetZoomVirtual(kZoomFitContent, nullptr);
            break;
        case CmdZoomActualSize:
            ctrl->SetZoomVirtual(100.f, nullptr);
            break;
        case CmdNavigateBack:
            ctrl->Navigate(-1);
            break;
        case CmdNavigateForward:
            ctrl->Navigate(1);
            break;
        case CmdGoToPage: {
            HWND pane = split->hwnd;
            TempStr label = ctrl->GetPageLabeTemp(ctrl->CurrentPageNo());
            AutoFreeStr result =
                Dialog_GoToPage(split->owner->hwndFrame, label, ctrl->PageCount(), !ctrl->HasPageLabels());
            if (result && GetPdfSplit(pane) == split) {
                int page = ctrl->GetPageByLabel(result.Get());
                if (ctrl->ValidPageNo(page)) {
                    ctrl->GoToPage(page, true);
                    if (dm) {
                        WindowCompareNoteUserScroll(dm);
                    }
                }
            }
            break;
        }
        default:
            return false;
    }
    return true;
}

constexpr UINT_PTR kSplitDividerTimer = 1;

static void TrackSplitDivider(PdfSplitView* split, int clientOffset) {
    Rect passive = split->AlongAxis(WindowRect(split->hwnd));
    Rect active = split->AlongAxis(WindowRect(split->owner->hwndCanvas));
    Rect left = split->primaryInSecondPane ? passive : active;
    Rect right = split->primaryInSecondPane ? active : passive;
    int width = right.Right() - left.x;
    int minimum = DpiScale(split->hwnd, 160);
    if (width < minimum * 2) return;
    int leftWidth = limitValue(passive.x + clientOffset - split->dividerGrabOffset - left.x, minimum, width - minimum);
    // Keep the pixel width. Routing it back through the 0..1000 share rounds
    // by a pixel and the two panes bounce.
    split->dragFirstPanePx = leftWidth;
    split->pendingFirstPaneShare = MulDiv(leftWidth, 1000, width);
}

static RECT SplitDividerRect(const PdfSplitView* split, RECT divider) {
    if (split->stacked) {
        LONG thickness = std::min(divider.bottom - divider.top, (LONG)DpiScale(split->hwnd, 2));
        if (split->primaryInSecondPane) {
            divider.top = divider.bottom - thickness;
        } else {
            divider.bottom = divider.top + thickness;
        }
    } else if (split->primaryInSecondPane) {
        divider.left = divider.right - 1;
    } else {
        divider.right = divider.left + 1;
    }
    return divider;
}

static void DrawSplitDividerLine(PdfSplitView* split) {
    Rect screen = ClientRect(split->hwnd);
    if (screen.IsEmpty()) {
        return;
    }
    HDC hdc = GetDC(split->hwnd);
    if (!hdc) {
        return;
    }
    RECT divider = SplitDividerRect(split, ToRECT(screen));
    ScopedGdiObj<HBRUSH> line(CreateSolidBrush(ThemeSidebarSeparatorColor(SidebarSeparatorState::Normal)));
    FillRect(hdc, &divider, line);
    ReleaseDC(split->hwnd, hdc);
}

static void ResizeSplitPanesDuringDrag(PdfSplitView* split) {
    if (split->dragFirstPanePx < 0) {
        return;
    }
    auto* win = split->owner;
    Rect passive = split->AlongAxis(WindowRect(split->hwnd));
    Rect active = split->AlongAxis(WindowRect(win->hwndCanvas));
    Rect left = split->primaryInSecondPane ? passive : active;
    Rect right = split->primaryInSecondPane ? active : passive;
    int width = right.Right() - left.x;
    int minimum = DpiScale(split->hwnd, 160);
    if (width < minimum * 2) return;
    int leftWidth = limitValue(split->dragFirstPanePx, minimum, width - minimum);
    split->firstPaneShare = split->pendingFirstPaneShare;
    if (left.dx == leftWidth) {
        return;
    }
    Rect first = split->AlongAxis({left.x, left.y, leftWidth, left.dy});
    Rect second = split->AlongAxis({left.x + leftWidth, left.y, width - leftWidth, right.dy});
    POINT firstOrigin{first.x, first.y};
    ScreenToClient(win->hwndFrame, &firstOrigin);
    POINT secondOrigin{second.x, second.y};
    ScreenToClient(win->hwndFrame, &secondOrigin);
    DeferWinPosHelper resize;
    HWND leftHwnd = split->primaryInSecondPane ? split->hwnd : win->hwndCanvas;
    HWND rightHwnd = split->primaryInSecondPane ? win->hwndCanvas : split->hwnd;
    // Don't let Windows copy the old pixels into the new size. That blit is
    // the bright empty frame between scaled paints.
    resize.MoveWindow(leftHwnd, firstOrigin.x, firstOrigin.y, first.dx, first.dy, FALSE, SWP_NOCOPYBITS);
    resize.MoveWindow(rightHwnd, secondOrigin.x, secondOrigin.y, second.dx, second.dy, FALSE, SWP_NOCOPYBITS);
    resize.End();
    // Standard scrollbars are child windows. The pane's left edge moves with
    // the divider, so a bar left at its old client position slides into the page.
    UpdateOverlayScrollbarPositions(win);
    OverlayScrollbarUpdatePos(split->vertical);
    OverlayScrollbarUpdatePos(split->horizontal);
    if (split->stacked) {
        // Top/bottom keeps the same width, so the frozen width-scaled frame never
        // changes and the page waits for mouse-up. Lay the new height out now.
        if (win->hwndCanvas) {
            UpdateWindow(win->hwndCanvas);
        }
        UpdateWindow(split->hwnd);
        DrawSplitDividerLine(split);
        return;
    }
    // Scrollbar moves can invalidate the pane after WM_SIZE already painted.
    // Paint again so that invalidate is not left to show a blank frame.
    if (win->hwndCanvas) {
        PaintSplitDragPreviewNow(win->hwndCanvas, win->pdfSplitDragFrame);
    }
    PaintSplitDragPreviewNow(split->hwnd, split->dragScaleFrame);
    DrawSplitDividerLine(split);
}

static bool IsSplitDividerHit(const PdfSplitView* split, int x) {
    if (x < 0) return false;
    if (!split->primaryInSecondPane) return x < DpiScale(split->hwnd, 8);
    return x >= split->Extent(ClientRect(split->hwnd).Size()) - DpiScale(split->hwnd, split->stacked ? 8 : 24);
}

static LRESULT CALLBACK PdfSplitWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* split = new PdfSplitView;
        split->owner = (MainWindow*)((CREATESTRUCTW*)lp)->lpCreateParams;
        split->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)split);
    }
    auto* split = GetPdfSplit(hwnd);
    if (!split) return DefWindowProcW(hwnd, msg, wp, lp);
    DisplayModel* dm = split->model;
    switch (msg) {
        case WM_DESTROY:
            if (split->chm) split->chm->RemoveParentHwnd();
            break;
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            if (split->owner->hwndPdfSplit == hwnd) split->owner->hwndPdfSplit = nullptr;
            KillTimer(hwnd, kSplitDividerTimer);
            OverlayScrollbarDestroy(split->vertical);
            OverlayScrollbarDestroy(split->horizontal);
            delete split->paintBuffer;
            delete split->lastCompleteFrame;
            delete split->dragScaleFrame;
            delete dm;
            delete split->chm;
            delete split;
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE: {
            Size size = ClientRect(hwnd).Size();
            if (split->draggingDivider && !split->stacked) {
                // Zoom the frozen frame in paint. Relayout here starts a new
                // fit-width render that lands a moment later and the page jumps.
                // Pin the bars before that paint, or the child scrollbar keeps
                // the previous width and rides in with the divider.
                // Top/bottom falls through and lays out at the new height, same
                // as the page does after the button is released.
                OverlayScrollbarUpdatePos(split->vertical);
                OverlayScrollbarUpdatePos(split->horizontal);
                PaintSplitDragPreviewNow(hwnd, split->dragScaleFrame);
                DrawSplitDividerLine(split);
                return 0;
            }
            if (split->chmHost) {
                Rect host = split->ChmHostRect(size);
                MoveWindow(split->chmHost, host.x, host.y, host.dx, host.dy, TRUE);
            }
            if (dm && size.dx > 0 && size.dy > 0 && size != dm->totalViewPortSize) {
                dm->SetViewPortSize(size);
                split->Repaint();
            }
            return 0;
        }
        case WM_SETCURSOR: {
            POINT mouse{};
            GetCursorPos(&mouse);
            ScreenToClient(hwnd, &mouse);
            if (split->draggingDivider || IsSplitDividerHit(split, split->Axis({mouse.x, mouse.y}))) {
                SetCursor(LoadCursorW(nullptr, split->stacked ? IDC_SIZENS : IDC_SIZEWE));
                return TRUE;
            }
            break;
        }
        case WM_LBUTTONDOWN:
            if (IsSplitDividerHit(split, split->Axis({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}))) {
                split->draggingDivider = true;
                split->settlePreview = false;
                split->dragFirstPanePx = -1;
                delete split->dragScaleFrame;
                split->dragScaleFrame = nullptr;
                // Left/right scales a frozen frame because fit-width zoom changes
                // with every pixel. Top/bottom keeps that width, so it lays out live.
                if (!split->stacked) {
                    split->dragScaleFrame =
                        ClonePaintFrame(hwnd, split->lastCompleteFrame ? split->lastCompleteFrame : split->paintBuffer);
                }
                if (split->owner) {
                    split->owner->pdfSplitDividerDragging = !split->stacked;
                    split->owner->pdfSplitSettlePaint = false;
                    delete split->owner->pdfSplitDragFrame;
                    split->owner->pdfSplitDragFrame = nullptr;
                    if (!split->stacked) {
                        split->owner->pdfSplitDragFrame =
                            ClonePaintFrame(split->owner->hwndCanvas, split->owner->buffer);
                    }
                }
                int boundary = split->primaryInSecondPane ? split->Extent(ClientRect(hwnd).Size()) : 0;
                split->dividerGrabOffset = split->Axis({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}) - boundary;
                split->pendingFirstPaneShare = split->firstPaneShare;
                SetCapture(hwnd);
                SetTimer(hwnd, kSplitDividerTimer, 25, nullptr);
                return 0;
            }
            [[fallthrough]];
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_CONTEXTMENU:
            if (dm) {
                POINT mouse{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                if (msg != WM_CONTEXTMENU) ClientToScreen(hwnd, &mouse);
                if (ActivateSplitPageCanvas(split)) {
                    HWND canvas = split->owner->hwndCanvas;
                    if (msg != WM_CONTEXTMENU) ScreenToClient(canvas, &mouse);
                    return SendMessageW(canvas, msg, msg == WM_CONTEXTMENU ? (WPARAM)canvas : wp,
                                        MAKELPARAM(mouse.x, mouse.y));
                }
            } else if (msg == WM_LBUTTONDOWN) {
                SetFocus(hwnd);
                return 0;
            }
            break;
        case WM_SETFOCUS:
            if (split->chm) SetActivePdfPane(split, true);
            return 0;
        case WM_MOUSEMOVE:
            if (split->draggingDivider) {
                TrackSplitDivider(split, split->Axis({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}));
                return 0;
            }
            break;
        case WM_TIMER:
            if (wp == kSplitDividerTimer && split->draggingDivider) {
                ResizeSplitPanesDuringDrag(split);
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (split->draggingDivider) {
                TrackSplitDivider(split, split->Axis({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}));
                ResizeSplitPanesDuringDrag(split);
                ReleaseCapture();
            }
            return 0;
        case WM_CANCELMODE:
            if (GetCapture() == hwnd) ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            KillTimer(hwnd, kSplitDividerTimer);
            if (split->draggingDivider) {
                split->draggingDivider = false;
                split->dragFirstPanePx = -1;
                // Keep the scaled frames until a paint covers the whole pane.
                // Deleting them first lets a page-sized update leave the preview beside the new page.
                split->settlePreview = split->dragScaleFrame != nullptr;
                if (split->owner) {
                    split->owner->pdfSplitDividerDragging = false;
                    split->owner->pdfSplitSettlePaint = split->owner->pdfSplitDragFrame != nullptr;
                }
                // The drag preview was a scaled copy of the starting frame.
                // Fit both panes once, at the width where the divider stopped.
                if (dm && ClientRect(hwnd).dx > 0 && ClientRect(hwnd).dy > 0) {
                    dm->SetViewPortSize(ClientRect(hwnd).Size());
                }
                if (split->chmHost) {
                    Rect host = split->ChmHostRect(ClientRect(hwnd).Size());
                    MoveWindow(split->chmHost, host.x, host.y, host.dx, host.dy, TRUE);
                }
                split->Repaint();
                if (split->owner && split->owner->IsDocLoaded()) {
                    split->owner->UpdateCanvasSize();
                    ScheduleRepaint(split->owner, 0);
                }
                // Paint now, and cover the whole client. A later page-only update
                // would leave the drag image in the margin.
                InvalidateRect(hwnd, nullptr, FALSE);
                UpdateWindow(hwnd);
                if (split->owner && split->owner->hwndCanvas) {
                    InvalidateRect(split->owner->hwndCanvas, nullptr, FALSE);
                    UpdateWindow(split->owner->hwndCanvas);
                }
            }
            return 0;
        case WM_MOUSEWHEEL:
            if (split->chm) {
                SetActivePdfPane(split, true);
                if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
                    return RunPdfSplitCommand(split, GET_WHEEL_DELTA_WPARAM(wp) > 0 ? CmdZoomIn : CmdZoomOut);
                }
                return split->chm->PassUIMsg(msg, wp, lp);
            }
            if (dm) {
                split->wheelDelta += GET_WHEEL_DELTA_WPARAM(wp);
                const int steps = split->wheelDelta / WHEEL_DELTA;
                split->wheelDelta %= WHEEL_DELTA;
                if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
                    for (int i = 0; i < abs(steps); i++) RunPdfSplitCommand(split, steps > 0 ? CmdZoomIn : CmdZoomOut);
                } else if (steps) {
                    dm->ScrollYBy(-DpiScale(hwnd, 80) * steps, true);
                    WindowCompareNoteUserScroll(dm);
                }
            }
            return 0;
        case WM_MOUSEHWHEEL:
            if (split->chm) {
                SetActivePdfPane(split, true);
                return split->chm->PassUIMsg(msg, wp, lp);
            }
            if (dm) {
                dm->ScrollXBy(GET_WHEEL_DELTA_WPARAM(wp) / 3);
            }
            return 0;
        case WM_VSCROLL:
        case WM_HSCROLL: {
            bool vert = msg == WM_VSCROLL;
            auto* bar = vert ? split->vertical : split->horizontal;
            if (!dm || !bar || !IsOverlayScrollbarActive(bar)) return 0;
            bool byPage = vert && split->UsesPageScroll();
            SCROLLINFO si{sizeof(si), SIF_ALL};
            OverlayScrollbarGetInfo(bar, &si);
            int target = si.nPos;
            int line = byPage ? 1 : DpiScale(hwnd, 24);
            switch (LOWORD(wp)) {
                case SB_LINEUP:
                    target -= line;
                    break;
                case SB_LINEDOWN:
                    target += line;
                    break;
                case SB_PAGEUP:
                    target -= (int)si.nPage;
                    break;
                case SB_PAGEDOWN:
                    target += (int)si.nPage;
                    break;
                case SB_TOP:
                    target = si.nMin;
                    break;
                case SB_BOTTOM:
                    target = si.nMax;
                    break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION:
                    target = si.nTrackPos;
                    break;
                default:
                    return 0;
            }
            target = limitValue(target, si.nMin, std::max(si.nMin, si.nMax - (int)si.nPage + 1));
            if (byPage) {
                if (target != si.nPos) {
                    dm->GoToPage(target + 1, false);
                }
                WindowCompareNoteUserScroll(dm);
            } else if (vert) {
                dm->ScrollYTo(target);
                WindowCompareNoteUserScroll(dm);
            } else {
                dm->ScrollXTo(target);
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC target = BeginPaint(hwnd, &ps);
            Rect screen = ClientRect(hwnd);
            if (screen.IsEmpty()) {
                EndPaint(hwnd, &ps);
                return 0;
            }
            if (split->draggingDivider && !split->stacked && !split->chm) {
                PaintSplitDragPreview(target, split->dragScaleFrame, screen.Size());
                RECT divider = SplitDividerRect(split, ToRECT(screen));
                ScopedGdiObj<HBRUSH> line(CreateSolidBrush(ThemeSidebarSeparatorColor(SidebarSeparatorState::Normal)));
                FillRect(target, &divider, line);
                EndPaint(hwnd, &ps);
                return 0;
            }
            if (!split->chm && (!split->paintBuffer || split->paintBuffer->rect != screen)) {
                delete split->paintBuffer;
                split->paintBuffer = new DoubleBuffer(hwnd, screen);
            }
            DoubleBuffer* buffer = split->paintBuffer;
            HDC dc = buffer && buffer->HasBitmap() ? buffer->GetDC() : target;
            RECT client = ToRECT(screen);
            ScopedGdiObj<HBRUSH> bg(CreateSolidBrush(ThemeCanvasBackgroundColor()));
            FillRect(dc, &client, bg);
            bool complete = true;
            bool drewPage = false;
            if (dm) {
                COLORREF pageBg;
                ThemeDocumentColors(pageBg);
                ScopedGdiObj<HBRUSH> paper(CreateSolidBrush(pageBg));
                for (int page = dm->visibleScanFrom; page >= 1 && page <= dm->visibleScanTo; ++page) {
                    auto* info = dm->GetPageInfo(page);
                    if (!info || info->visibleRatio == 0.f) continue;
                    drewPage = true;
                    Rect bounds = info->pageOnScreen.Intersect(screen);
                    RECT rect = ToRECT(bounds);
                    FillRect(dc, &rect, paper);
                    bool stale = false;
                    if (gRenderCache->Paint(dc, bounds, dm, page, info, &stale) != 0) {
                        complete = false;
                    } else {
                        // Ebook marks are painted on top of the page. PDF marks are already in the tile.
                        WindowTab* tab = split->tab ? split->tab : split->owner->CurrentTab();
                        EbookAnnotationsPaintPage(tab, dc, dm, page);
                    }
                }
            }
            if (buffer && buffer->HasBitmap()) {
                DoubleBuffer* previous = split->lastCompleteFrame;
                // Tiles are not ready. Keep the same width-scaled frame the drag just showed,
                // on the whole pane. Stretching the old frame to fill the window, then painting
                // only the new page, leaves that stretch behind as a ghost.
                bool holdPreview = split->settlePreview && split->dragScaleFrame && dm && !complete;
                if (holdPreview) {
                    HDC raw = GetDC(hwnd);
                    if (raw) {
                        PaintSplitDragPreview(raw, split->dragScaleFrame, screen.Size());
                        ReleaseDC(hwnd, raw);
                    }
                    DrawSplitDividerLine(split);
                    EndPaint(hwnd, &ps);
                    return 0;
                }
                HDC present = target;
                HDC raw = nullptr;
                if (split->settlePreview) {
                    // BeginPaint is clipped to the update region. The drag image sits outside it.
                    raw = GetDC(hwnd);
                    if (raw) {
                        present = raw;
                    }
                }
                buffer->Flush(present, split->settlePreview ? nullptr : &ps.rcPaint);
                if (raw) {
                    ReleaseDC(hwnd, raw);
                }
                if (complete && drewPage) {
                    split->lastCompleteFrame = buffer;
                    split->paintBuffer = previous;
                }
                if (split->settlePreview) {
                    split->settlePreview = false;
                    delete split->dragScaleFrame;
                    split->dragScaleFrame = nullptr;
                }
            }
            RECT divider = SplitDividerRect(split, client);
            ScopedGdiObj<HBRUSH> line(CreateSolidBrush(ThemeSidebarSeparatorColor(SidebarSeparatorState::Normal)));
            FillRect(target, &divider, line);
            if (split->active || split->primaryInSecondPane) {
                if (split->stacked)
                    divider.right = std::min(divider.right, (LONG)DpiScale(hwnd, 24));
                else
                    divider.bottom = std::min(divider.bottom, (LONG)DpiScale(hwnd, 24));
                ScopedGdiObj<HBRUSH> focus(CreateSolidBrush(ThemeSidebarSeparatorColor(SidebarSeparatorState::Active)));
                FillRect(target, &divider, focus);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void ClosePdfSplit(MainWindow* win, bool keepActivePosition) {
    WindowCompareOnSplitClosing(win);
    HWND pane = win->hwndPdfSplit;
    if (!pane) return;
    auto* split = GetPdfSplit(pane);
    DisplayModel* primary = win->AsFixed();
    ChmModel* primaryChm = win->AsChm();
    bool transfer = keepActivePosition && split && split->active && IsWindowVisible(pane);
    bool transferChm = transfer && primaryChm && split->chm;
    bool transferPage = transfer && primary && split->model;
    ScrollState scroll{};
    Point chmScroll{};
    int chmPage = 0;
    int rotation = 0;
    DisplayMode mode = DisplayMode::Automatic;
    float zoom = 0.f;
    if (transferPage) {
        scroll = split->model->GetScrollState();
        zoom = split->model->GetZoomVirtual();
        mode = split->model->GetDisplayMode();
        rotation = split->model->GetRotation();
    } else if (transferChm) {
        chmPage = split->chm->CurrentPageNo();
        chmScroll = split->chm->GetScrollPosition();
        zoom = split->chm->GetZoomVirtual();
    }
    if (transferPage || transferChm) {
        SetFocus(win->hwndFrame);
    }
    int command = split ? split->Command() : CmdTogglePdfSplit;
    DestroyWindow(pane);
    SetToolbarButtonCheckedState(win, command, false);
    RelayoutFrame(win, false);
    if (transferPage) {
        primary->SetDisplayMode(mode);
        if (rotation != primary->GetRotation()) primary->Relayout(zoom, rotation);
        primary->SetZoomVirtual(zoom, nullptr);
        primary->SetScrollState(scroll);
    } else if (transferChm) {
        primaryChm->RestoreSplitPosition(chmPage, zoom, chmScroll, false);
    }
    if (win->ctrl) UpdateToolbarCurrentPageText(win, win->ctrl->CurrentPageNo());
    UpdateToolbarViewState(win);
}

static void SuspendPdfSplit(MainWindow* win) {
    auto* split = GetPdfSplit(win->hwndPdfSplit);
    if (!split) return;
    // The tab strip can select the next tab and clear win->ctrl before this call.
    WindowTab* tab = split->tab;
    if (IsWindowTabValid(tab) && split->Controller()) {
        auto& state = tab->splitView;
        state.firstPaneShare = split->firstPaneShare;
        state.stacked = split->stacked;
        state.primaryInSecondPane = split->primaryInSecondPane;
        state.chmRightActive = split->active;
        state.otherZoom = split->Controller()->GetZoomVirtual();
        if (auto* primary = tab->AsFixed(); primary && split->model) {
            ScrollState a = primary->GetScrollState();
            ScrollState b = split->model->GetScrollState();
            state.primaryPage = a.page;
            state.primaryX = a.x;
            state.primaryY = a.y;
            state.otherPage = b.page;
            state.otherX = b.x;
            state.otherY = b.y;
            state.otherMode = split->model->GetDisplayMode();
            state.otherRotation = split->model->GetRotation();
        } else if (auto* chm = tab->AsChm(); chm && split->chm) {
            Point a = chm->GetScrollPosition();
            Point b = split->chm->GetScrollPosition();
            state.primaryPage = chm->CurrentPageNo();
            state.primaryX = a.x;
            state.primaryY = a.y;
            state.otherPage = split->chm->CurrentPageNo();
            state.otherX = b.x;
            state.otherY = b.y;
        }
    }
    ClosePdfSplit(win, false);
}

static void OpenPdfSplit(MainWindow* win, const WindowTab::SplitViewState* restore, bool stacked) {
    auto* primary = win->AsFixed();
    auto* chm = win->AsChm();
    // CHM tabs keep the split buttons visible but disabled.
    if (!primary || chm || win->presentation) return;
    static const WCHAR* className = L"SumatraPdfSplitView";
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = PdfSplitWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = className;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
    Rect canvas = ClientRect(win->hwndCanvas);
    if ((stacked ? canvas.dy : canvas.dx) < DpiScale(win->hwndFrame, 320) || canvas.IsEmpty()) return;
    HWND pane = CreateWindowExW(0, className, L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0,
                                stacked ? canvas.dx : canvas.dx / 2, stacked ? canvas.dy / 2 : canvas.dy,
                                win->hwndFrame, nullptr, instance, win);
    if (!pane) return;
    auto* split = GetPdfSplit(pane);
    split->tab = win->CurrentTab();
    split->stacked = stacked;
    if (restore) {
        split->firstPaneShare = restore->firstPaneShare;
        split->pendingFirstPaneShare = restore->firstPaneShare;
        split->primaryInSecondPane = primary && restore->primaryInSecondPane;
    }
    if (chm) {
        Point scroll = chm->GetScrollPosition();
        split->chm = ChmModel::Create(chm->GetFilePath(), split);
        Rect host = split->ChmHostRect(ClientRect(pane).Size());
        split->chmHost = CreateWindowExW(0, L"Static", nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, host.x, host.y,
                                         host.dx, host.dy, pane, nullptr, instance, nullptr);
        if (!split->chm || !split->chmHost || !split->chm->SetParentHwnd(split->chmHost)) {
            DestroyWindow(pane);
            return;
        }
        win->hwndPdfSplit = pane;
        RelayoutFrame(win, false);
        if (restore) {
            chm->RestoreSplitPosition(restore->primaryPage, chm->GetZoomVirtual(),
                                      {(int)restore->primaryX, (int)restore->primaryY}, true);
            SetActivePdfPane(split, restore->chmRightActive);
            split->chm->RestoreSplitPosition(restore->otherPage, restore->otherZoom,
                                             {(int)restore->otherX, (int)restore->otherY}, true);
        } else {
            split->chm->RestoreSplitPosition(chm->CurrentPageNo(), chm->GetZoomVirtual(), scroll, true);
        }
        return;
    }
    ScrollState scroll = primary->GetScrollState();
    if (restore && primary->ValidPageNo(restore->primaryPage))
        scroll = ScrollState(restore->primaryPage, restore->primaryX, restore->primaryY);
    float zoom = primary->GetZoomVirtual();
    split->vertical = OverlayScrollbarCreate(pane, OverlayScrollbar::Type::Vert, ScrollbarsOverlayMode());
    split->horizontal = OverlayScrollbarCreate(pane, OverlayScrollbar::Type::Horz, ScrollbarsOverlayMode());
    win->hwndPdfSplit = pane;
    // Lay out both windows before deriving any page coordinates for the new pane.
    RelayoutFrame(win, false);
    Size size = ClientRect(pane).Size();
    EngineBase* engine = primary->GetEngine();
    engine->AddRef();
    split->model = new DisplayModel(engine, split);
    auto* secondary = split->model;
    ScrollState otherScroll = scroll;
    otherScroll.x = -1;
    DisplayMode mode = primary->GetDisplayMode();
    int rotation = primary->GetRotation();
    if (restore) {
        otherScroll =
            ScrollState(std::clamp(restore->otherPage, 1, engine->PageCount()), restore->otherX, restore->otherY);
        mode = restore->otherMode;
        rotation = restore->otherRotation;
        if (IsValidZoom(restore->otherZoom)) zoom = restore->otherZoom;
    }
    secondary->SetInitialViewSettings(mode, otherScroll.page, size, DpiGetForHwnd(pane));
    secondary->Relayout(zoom, rotation);
    if (!restore) {
        if (auto* page = secondary->GetPageInfo(otherScroll.page); page && page->pos.dx > size.dx)
            secondary->Relayout(kZoomFitWidth, rotation);
    }
    secondary->SetScrollState(otherScroll);
    secondary->RenderVisibleParts();
    split->Repaint();
    primary->SetScrollState(scroll);
    UpdateToolbarCurrentPageText(win, primary->CurrentPageNo());
}

static void RestorePdfSplit(MainWindow* win, WindowTab* tab) {
    if (win->hwndPdfSplit || win->ctrl != tab->ctrl || !tab->splitView.otherPage) return;
    if (tab->AsChm()) {
        tab->splitView = {};
        return;
    }
    OpenPdfSplit(win, &tab->splitView, tab->splitView.stacked);
    if (win->hwndPdfSplit) tab->splitView = {};
}

static void TogglePdfSplit(MainWindow* win, bool stacked) {
    if (win->AsChm()) {
        return;
    }
    if (auto* split = GetPdfSplit(win->hwndPdfSplit)) {
        if (split->stacked == stacked) {
            ClosePdfSplit(win, true);
        } else {
            split->stacked = stacked;
            RelayoutFrame(win, false);
        }
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (tab && tab->splitView.otherPage) {
        tab->splitView.stacked = stacked;
        RestorePdfSplit(win, tab);
    } else {
        OpenPdfSplit(win, nullptr, stacked);
    }
}

static void ClipRestoredWindowChildrenToRoundCorners(MainWindow* win);
static void UpdateRestoredWindowRoundRgn(MainWindow* win);
static void ClipFullscreenOverflowToMonitor(HWND hwnd);
static bool RectIsMaximizedMonitorOverflow(const RECT& wr);

static bool WindowHasFileTabs(MainWindow* win) {
    if (!win) {
        return false;
    }
    for (WindowTab* tab : win->Tabs()) {
        if (!tab->IsAboutTab()) {
            return true;
        }
    }
    return false;
}

static bool IsLayoutStateEq(LayoutState* s1, LayoutState* s2) {
    return s1->rc == s2->rc && s1->presentation == s2->presentation && s1->tabsInTitlebar == s2->tabsInTitlebar &&
           s1->isFullScreen == s2->isFullScreen && s1->tabsVisible == s2->tabsVisible &&
           s1->isToolbarVisible == s2->isToolbarVisible && s1->tocVisible == s2->tocVisible &&
           s1->showFavorites == s2->showFavorites && s1->showMenuBarRebar == s2->showMenuBarRebar &&
           s1->hasFileTabs == s2->hasFileTabs;
}

static void RelayoutFrame(MainWindow* win, bool updateToolbars, int sidebarDx) {
    // Ordinary moves keep the same frame-relative grab point. Only layout
    // changes require querying window/tab geometry again on the next move.
    win->tabDragAnchorValid = false;
    Rect rc = ClientRect(win->hwndFrame);
    // don't relayout while the window is minimized
    if (rc.IsEmpty()) {
        return;
    }
    // splitter window doubles as the mouse hit area, so scale it with DPI to
    // stay grabbable on high-density displays (visual line is drawn by the
    // splitter itself, centered inside this band)
    int splitterDx = kSplitterDx;
    int splitterDy = DpiScale(win->hwndFrame, kSplitterDy);
    // build a snapshot of all state that affects layout
    MainWindow::LayoutState curState;
    curState.rc = rc;
    curState.presentation = (int)win->presentation;
    curState.tabsInTitlebar = win->tabsInTitlebar;
    curState.isFullScreen = win->isFullScreen;
    curState.tabsVisible = win->tabsVisible;
    curState.isToolbarVisible = win->isToolbarVisible;
    curState.tocVisible = win->tocVisible;
    curState.showFavorites = gGlobalPrefs->showFavorites;
    curState.showMenuBarRebar = IsShowingMenuBarRebar(win);
    curState.hasFileTabs = WindowHasFileTabs(win);

    // skip redundant relayouts when all layout-affecting state is unchanged
    if (IsLayoutStateEq(&curState, &win->lastLayoutState) && updateToolbars && sidebarDx == -1) {
        return;
    }
    // only cache for default calls; non-default calls (sidebar dragging etc.)
    // must not prevent a subsequent default call from running
    if (updateToolbars && sidebarDx == -1) {
        win->lastLayoutState = curState;
    } else {
        win->lastLayoutState = {};
    }
    if (gRedrawLog) {
        RECT r = ToRECT(rc);
        LogRedraw("RelayoutFrame", win->hwndFrame, &r);
    }

    if (PM_BLACK_SCREEN == win->presentation || PM_WHITE_SCREEN == win->presentation) {
        // make the black/white canvas cover the entire window
        if (win->hwndPdfSplit) {
            ShowWindow(win->hwndPdfSplit, SW_HIDE);
            SetToolbarButtonCheckedState(win, GetPdfSplit(win->hwndPdfSplit)->Command(), false);
        }
        MoveWindow(win->hwndCanvas, rc);
        return;
    }

    // inset by border for resize hit-testing (only with custom caption, not when maximized/fullscreen)
    // Exit clears those flags before the window leaves the monitor. Insetting
    // then paints a 1px frame border on the shared screen edge.
    bool stillMonitor = WindowRect(win->hwndFrame) == GetFullscreenRect(win->hwndFrame);
    if (win->tabsInTitlebar && !IsZoomed(win->hwndFrame) && !win->isFullScreen && !win->presentation && !stillMonitor) {
        rc.x += kFrameBorderSize;
        // top border is kFrameBorderSize - 1 because 1px is already NC area
        // (WM_NCCALCSIZE keeps 1px NC to prevent DWM transparent flash)
        rc.y += kFrameBorderSize - 1;
        rc.dx -= 2 * kFrameBorderSize;
        // bottom resize is handled via WM_NCCALCSIZE NC band + WM_NCHITTEST; don't
        // inset content here or WM_PAINT fills opaque chrome over DWM rounded corners.
        rc.dy -= kFrameBorderSize - 1;
    }

    // Live splitter drag: move windows only (no page Relayout / SETREDRAW).
    // Never copy old client pixels to the new geometry. In particular, the
    // TreeView's non-client scrollbar and the splitter line otherwise get
    // copied to every intermediate x position and remain as vertical trails.
    // ScheduledSidebarRelayout coalesces the mouse flood and presents one
    // complete frame immediately, so repaint starvation isn't an issue here.
    bool liveSidebarDrag = (sidebarDx > 0) && gSidebarSplitterWrapSuspended;
    // NOCOPYBITS keeps the tree scrollbar from smearing, but it also leaves
    // the pixels just uncovered by a rightward drag black until the next
    // paint. The canvas keeps its bits so the page slides with the splitter.
    uint livePosFlags = liveSidebarDrag ? (SWP_NOCOPYBITS | SWP_NOREDRAW) : 0;

    // Avoid a hide/show cycle on every interactive resize step. Hiding a child
    // erases the canvas under it at once, outside the step's single paint.
    if (!win->inSizeMove && !liveSidebarDrag) {
        OverlayScrollbarHide(win->overlayScrollV);
        OverlayScrollbarHide(win->overlayScrollH);
    }

    // WM_SETREDRAW changes WS_VISIBLE on the top-level window. Toggling it
    // on every interactive resize makes DWM discard/present the frame again,
    // causing flashes. Let the deferred child moves repaint normally instead.
    bool suppressIntermediateRedraws =
        !win->suppressFrameRedraw && !liveSidebarDrag && !win->inSizeMove && IsWindowVisible(win->hwndFrame);
    if (suppressIntermediateRedraws) {
        // suppress intermediate repaints during relayout
        // WM_SETREDRAW(FALSE) clears WS_VISIBLE. During the first seconds after
        // startup the shell then minimizes the frame and leaves it there.
        SendMessageW(win->hwndFrame, WM_SETREDRAW, FALSE, 0);
        LONG_PTR frameStyle = GetWindowLongPtrW(win->hwndFrame, GWL_STYLE);
        if ((frameStyle & WS_VISIBLE) == 0) {
            SetWindowLongPtrW(win->hwndFrame, GWL_STYLE, frameStyle | WS_VISIBLE);
        }
    }

    DeferWinPosHelper dh;
    bool moveToolbars = updateToolbars;

    // Tabbar and toolbar at the top
    if (!win->presentation && !win->isFullScreen) {
        if (win->tabsInTitlebar) {
            bool showingMenuBar = IsMenubarVisible() && IsShowingMenuBarRebar(win);
            // Add a visible gap above the caption for window dragging.
            // Skip when menu bar is showing (it goes all the way to the top).
            if (!IsZoomed(win->hwndFrame) && !showingMenuBar) {
                rc.y += kCaptionTopPadding;
                rc.dy -= kCaptionTopPadding;
            }
            int tabHeight = GetTabbarHeight(win->hwndFrame);
            int captionHeight = tabHeight + 2;
            bool hasFileTabs = WindowHasFileTabs(win);
            if (showingMenuBar) {
                int menuBarDy = (int)SendMessageW(win->hwndMenuReBar, RB_GETBARHEIGHT, 0, 0) + 1;
                // menu bar row + optional tabs row
                captionHeight = menuBarDy + (hasFileTabs ? tabHeight : 0);
            }
            Rect oldCaption = win->captionRect;
            bool tabsShown = win->tabsCtrl && win->tabsCtrl->IsVisible();
            bool wantTabs = showingMenuBar ? hasFileTabs : win->tabsVisible;
            win->captionRect = {rc.x, rc.y, rc.dx, captionHeight};
            // Sidebar and document-load paths call RelayoutFrame(false). The
            // caption still changes height when the home page opens a file, so
            // the menu bar and tab row have to move even if toolbars are skipped.
            if (updateToolbars || oldCaption != win->captionRect || tabsShown != wantTabs) {
                RelayoutCaption(win);
            }
            if (oldCaption != win->captionRect) {
                // The rows below the caption have to follow the new height.
                // RelayoutFrame(false) otherwise leaves the toolbar where the
                // tab row now sits.
                moveToolbars = true;
                Rect dirty = oldCaption;
                dirty = dirty.Union(win->captionRect);
                RECT r = ToRECT(dirty);
                InvalidateRect(win->hwndFrame, &r, TRUE);
            }
            rc.y += captionHeight;
            rc.dy -= captionHeight;
        } else if (win->tabsVisible) {
            int tabHeight = GetTabbarHeight(win->hwndFrame);
            if (updateToolbars) {
                dh.SetWindowPos(win->tabsCtrl->hwnd, nullptr, rc.x, rc.y, rc.dx, tabHeight, SWP_NOZORDER);
            }
            rc.y += tabHeight;
            rc.dy -= tabHeight;
        }
    }
    bool showMenuRebar =
        IsMenubarVisible() && IsShowingMenuBarRebar(win) && (!win->tabsInTitlebar || win->isFullScreen);
    if (showMenuRebar) {
        // menu bar rebar in client area (non-titlebar case, or fullscreen where there's no titlebar)
        int menuBarDy = (int)SendMessageW(win->hwndMenuReBar, RB_GETBARHEIGHT, 0, 0) + 1;
        if (moveToolbars) {
            dh.SetWindowPos(win->hwndMenuReBar, nullptr, rc.x, rc.y, rc.dx, menuBarDy, SWP_NOZORDER);
        }
        rc.y += menuBarDy;
        rc.dy -= menuBarDy;
    }
    if (win->isToolbarVisible) {
        int barDy = (int)SendMessageW(win->hwndReBar, RB_GETBARHEIGHT, 0, 0);
        if (barDy <= 0) {
            barDy = WindowRect(win->hwndReBar).dy;
        }
        // One device pixel, same weight as the search field's 1px stroke.
        // The toolbar child fills the rebar, so the line has to sit in the frame.
        int sep = 1;
        if (moveToolbars) {
            dh.SetWindowPos(win->hwndReBar, nullptr, rc.x, rc.y, rc.dx, barDy, SWP_NOZORDER);
        }
        rc.y += barDy + sep;
        rc.dy -= barDy + sep;
    }
    if (moveToolbars) {
        // The overlay stays visible without taking this band, so the page does not jump.
        if (win->isToolbarVisible) {
            ShowWindow(win->hwndReBar, SW_SHOW);
        } else if (win->fullscreenToolbarOverlay && win->isFullScreen && !win->presentation) {
            ShowWindow(win->hwndReBar, SW_SHOWNA);
        } else {
            ShowWindow(win->hwndReBar, SW_HIDE);
        }
    }

    // One sidebar column. Favorites is a view inside hwndTocBox, not a second pane.
    bool favVisible = false;
    bool tocVisible = win->tocVisible;
    if (tocVisible || favVisible) {
        Size toc = ClientRect(win->hwndTocBox).Size();
        if (sidebarDx > 0) {
            toc = Size(sidebarDx, rc.y);
        }
        if (0 == toc.dx) {
            // TODO: use saved sidebarDx from saved preferences?
            toc.dx = rc.dx / 4;
        }
        // make sure that the sidebar is never too wide or too narrow
        // note: requires that the main frame is at least 2 * kSidebarMinDx
        //       wide (cf. OnFrameGetMinMaxInfo)
        int sidebarMinDx = SidebarColumnMinDx(win);
        int sidebarMaxDx = std::max(sidebarMinDx, rc.dx / 2);
        toc.dx = limitValue(toc.dx, sidebarMinDx, sidebarMaxDx);

        toc.dy = 0;
        if (tocVisible) {
            if (!favVisible) {
                toc.dy = rc.dy;
            } else {
                toc.dy = gGlobalPrefs->tocDy;
                if (toc.dy > 0) {
                    toc.dy = limitValue(gGlobalPrefs->tocDy, 0, rc.dy);
                } else {
                    toc.dy = rc.dy / 2; // default value
                }
            }
        }

        if (tocVisible && favVisible) {
            toc.dy = limitValue(toc.dy, kTocMinDy, rc.dy - kTocMinDy);
        }

        if (tocVisible) {
            Rect rToc(rc.TL(), toc);
            dh.MoveWindow(win->hwndTocBox, rToc, livePosFlags);
            if (favVisible) {
                Rect rSplitV(rc.x, rc.y + toc.dy, toc.dx, splitterDy);
                dh.MoveWindow(win->favSplitter->hwnd, rSplitV, livePosFlags);
                toc.dy += splitterDy;
            }
        }
        if (favVisible) {
            Rect rFav(rc.x, rc.y + toc.dy, toc.dx, rc.dy - toc.dy);
            dh.MoveWindow(win->hwndFavBox, rFav, livePosFlags);
        }
        Rect rSplitH(rc.x + toc.dx, rc.y, splitterDx, rc.dy);
        dh.MoveWindow(win->sidebarSplitter->hwnd, rSplitH, livePosFlags);

        rc.x += toc.dx + splitterDx;
        rc.dx -= toc.dx + splitterDx;
    }

    // Copy the page. Dropping those bits is what opens a black band on the
    // canvas side while the sidebar grows to the right.
    HWND split = win->hwndPdfSplit;
    auto* splitView = GetPdfSplit(split);
    bool showSplit = splitView && !win->presentation && splitView->Extent(rc.Size()) >= DpiScale(win->hwndFrame, 320);
    if (split) {
        if (showSplit) {
            int minimum = DpiScale(win->hwndFrame, 160);
            Rect first = splitView->AlongAxis(rc);
            Rect second = first;
            first.dx = limitValue(MulDiv(first.dx, splitView->firstPaneShare, 1000), minimum, first.dx - minimum);
            second.x += first.dx;
            second.dx -= first.dx;
            bool swapped = splitView->primaryInSecondPane;
            dh.MoveWindow(split, splitView->AlongAxis(swapped ? first : second), livePosFlags | SWP_NOCOPYBITS);
            rc = splitView->AlongAxis(swapped ? second : first);
        }
    }
    dh.MoveWindow(win->hwndCanvas, rc.x, rc.y, rc.dx, rc.dy, TRUE, livePosFlags);

    dh.End();
    if (win->fullscreenToolbarOverlay) {
        SyncFullscreenToolbarOverlay(win);
    }
    if (split) {
        bool visibilityChanged = (IsWindowVisible(split) != FALSE) != showSplit;
        ShowWindow(split, showSplit ? SW_SHOWNA : SW_HIDE);
        if (visibilityChanged) {
            SetToolbarButtonCheckedState(win, splitView->Command(), showSplit);
            UpdateToolbarViewState(win);
        }
        UpdatePdfSplitScrollbars(win);
        if (showSplit) InvalidateRect(split, nullptr, FALSE);
    }

    if (!liveSidebarDrag && GetDocumentLoadingNotification(win->hwndFrame, win->hwndCanvas)) {
        RaiseDocumentLoadingNotification(win->hwndFrame, win->hwndCanvas);
    }

    if (suppressIntermediateRedraws) {
        // re-enable redraw and invalidate once
        SendMessageW(win->hwndFrame, WM_SETREDRAW, TRUE, 0);
        // RDW_ALLCHILDREN ensures notification windows (children of canvas) also repaint
        RedrawWindow(win->hwndCanvas, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        RedrawWindow(win->hwndFrame, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME);
    }
    if (liveSidebarDrag) {
        // Geometry is final. The CopyBits moves above already shifted each
        // window's on-screen pixels and the system invalidated the exposed
        // strips. This pass (a) erase-invalidates the containers so vacated
        // strips (e.g. where a scrollbar used to be) repaint with the sidebar
        // background and (b) re-arms the trees' native non-client scrollbar
        // frame at its new edge, which child invalidation does not cover. No
        // RDW_UPDATENOW: Windows merges these update regions between mouse
        // moves and paints through the normal WM_PAINT / WM_NCPAINT cycle.
        if (tocVisible) {
            RedrawWindow(win->hwndTocBox, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
            if (win->tocTreeView) {
                RedrawWindow(win->tocTreeView->hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
            }
        }
        if (favVisible) {
            RedrawWindow(win->hwndFavBox, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
            if (win->favTreeView && win->favTreeView->hwnd) {
                RedrawWindow(win->favTreeView->hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
            }
        }
        // The canvas repaints through its own WM_SIZE -> UpdateCanvasSize ->
        // InvalidateRect pipeline (coalesced by the message loop), just like
        // a main-window resize; no forced repaint per mouse move.
    } else if (tocVisible) {
        // Native tree controls already buffer their paint. Do not force a
        // separate erase pass through all children on every resize step.
        UINT flags = RDW_INVALIDATE | RDW_ALLCHILDREN;
        if (!win->inSizeMove) flags |= RDW_ERASE;
        RedrawWindow(win->hwndTocBox, nullptr, nullptr, flags);
    }
    if (!liveSidebarDrag && favVisible) {
        UINT flags = RDW_INVALIDATE | RDW_ALLCHILDREN;
        if (!win->inSizeMove) flags |= RDW_ERASE;
        RedrawWindow(win->hwndFavBox, nullptr, nullptr, flags);
    }
    if (!liveSidebarDrag && (tocVisible || favVisible)) {
        InvalidateRect(win->sidebarSplitter->hwnd, nullptr, TRUE);
    }
    if (!liveSidebarDrag && tocVisible && favVisible) {
        InvalidateRect(win->favSplitter->hwnd, nullptr, TRUE);
    }
    if (moveToolbars && win->isToolbarVisible) {
        RedrawWindow(win->hwndReBar, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    if (moveToolbars && IsShowingMenuBarRebar(win) && !win->tabsInTitlebar) {
        RedrawWindow(win->hwndMenuReBar, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    if (moveToolbars && win->tabsInTitlebar && !win->isFullScreen) {
        RECT r = ToRECT(win->captionRect);
        InvalidateRect(win->hwndFrame, &r, FALSE);
        if (win->hwndMenuReBar && IsWindowVisible(win->hwndMenuReBar)) {
            RedrawWindow(win->hwndMenuReBar, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
        }
        if (win->tabsCtrl && win->tabsCtrl->IsVisible()) {
            RedrawWindow(win->tabsCtrl->hwnd, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE);
        }
    }

    // TODO: if a document with ToC and a broken document are loaded
    //       and the first document is closed with the ToC still visible,
    //       we have tocVisible but !win->ctrl
    // Skip during live sidebar drag (sidebarDx != -1): page did not change and
    // selection work adds cost on every mouse move.
    if (tocVisible && win->ctrl && sidebarDx == -1) {
        // the ToC selection may change due to resizing
        // (and SetSidebarVisibility relies on this for initialization)
        UpdateTocSelection(win, win->ctrl->CurrentPageNo());
    }
    if (sidebarDx == -1 && !liveSidebarDrag && tocVisible) {
        SyncSidebarColumnWidth(win);
    }

    // reposition overlay scrollbars after relayout (they were hidden at the
    // start to prevent stale positioning); skip during fullscreen transitions
    // where EndFrameRedrawSuppression handles this
    if (!win->suppressFrameRedraw && !liveSidebarDrag) {
        UpdateOverlayScrollbarPositions(win);
    }

    if (updateToolbars && win->isToolbarVisible && win->hwndToolbar) {
        int pageCount = win->ctrl ? win->ctrl->PageCount() : -1;
        UpdateToolbarPageText(win, pageCount);
        if (NeedsFindUI(win)) {
            UpdateToolbarFindText(win);
        }
    }
    // The frame and toolbar have their final bounds.
    if (win->hwndToolbarFind) {
        ToolbarFindLayout(win);
    }
    ClipRestoredWindowChildrenToRoundCorners(win);
    UpdateRestoredWindowRoundRgn(win);
}

static void BeginFrameRedrawSuppression(MainWindow* win) {
    if (win->suppressFrameRedraw) {
        return;
    }
    win->suppressFrameRedraw = true;
    bool wasVisible = (GetWindowLongPtrW(win->hwndFrame, GWL_STYLE) & WS_VISIBLE) != 0;
    SendMessageW(win->hwndFrame, WM_SETREDRAW, FALSE, 0);
    if (!wasVisible) {
        return;
    }
    LONG_PTR frameStyle = GetWindowLongPtrW(win->hwndFrame, GWL_STYLE);
    if ((frameStyle & WS_VISIBLE) == 0) {
        SetWindowLongPtrW(win->hwndFrame, GWL_STYLE, frameStyle | WS_VISIBLE);
    }
}

static void EndFrameRedrawSuppression(MainWindow* win) {
    if (!win->suppressFrameRedraw) {
        return;
    }
    win->suppressFrameRedraw = false;
    SendMessageW(win->hwndFrame, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(win->hwndCanvas, nullptr, FALSE);
    RedrawWindow(win->hwndFrame, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
}

static void UpdateOverlayScrollbarPositions(MainWindow* win) {
    if (win->overlayScrollV) {
        OverlayScrollbarUpdatePos(win->overlayScrollV);
    }
    if (win->overlayScrollH) {
        OverlayScrollbarUpdatePos(win->overlayScrollH);
    }
}

static void FrameOnSize(MainWindow* win, int, int) {
    UpdateWindowFrameBorderColor(win);
    RelayoutFrame(win);
    // re-anchor the floating find bar over the (possibly moved) search icon
    FindBarReposition(win);
    FindWindowReposition(win);
    // The read-aloud bar is a canvas child. A frame resize that does not
    // change the canvas size still leaves it at the fullscreen bottom.
    ReadAloudBarUpdate(win);

    if (win->presentation || win->isFullScreen) {
        Rect fullscreen = GetFullscreenRect(win->hwndFrame);
        Rect rect = WindowRect(win->hwndFrame);
        // Windows XP sometimes seems to change the window size on it's own
        if (rect != fullscreen && rect != GetVirtualScreenRect()) {
            MoveWindow(win->hwndFrame, fullscreen);
        }
    }
}

void RelayoutWindow(MainWindow* win) {
    RelayoutFrame(win);
}

void SetCurrentLanguageAndRefreshUI(const char* langCode) {
    if (!langCode) {
        return;
    }
    langCode = trans::ValidateLangCode(langCode);
    if (!langCode) {
        logf("SetCurrentLanguageAndRefreshUI: unknown lang code\n");
        return;
    }
    SetCurrentLang(langCode);

    for (MainWindow* win : gWindows) {
        RebuildMenuBarForWindow(win);
        UpdateWindowRtlLayout(win);
        UpdateToolbarSidebarText(win);
        if (win->tocLabelWithClose) win->tocLabelWithClose->Layout();
        if (win->favLabelWithClose) win->favLabelWithClose->Layout();
        HWND sidebarWindows[] = {win->hwndTocBox, win->hwndFavBox, win->hwndSidebarThumbs, win->hwndAiSidebar};
        for (HWND hwnd : sidebarWindows) {
            if (hwnd) {
                RedrawWindow(hwnd, nullptr, nullptr,
                             RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME | RDW_UPDATENOW);
            }
        }
        // Translated labels move the page controls. Erase their old positions
        // and repaint every child, including the clipped page edit control.
        if (win->hwndReBar) {
            RedrawWindow(win->hwndReBar, nullptr, nullptr,
                         RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        }
        HideSelectionToolbar(win);
    }

    UpdateHomeTabTitles();
    HomePageOnLanguageChangedAll();

    SaveSettings();
}

static void OnMenuChangeLanguage(HWND hwnd) {
    const char* newLangCode = Dialog_ChangeLanguge(hwnd, trans::GetCurrentLangCode());
    SetCurrentLanguageAndRefreshUI(newLangCode);
}

static void OnMenuViewShowHideToolbar(MainWindow* win) {
    // Presentation keeps its own hidden toolbar. Fullscreen F8 switches Always and Auto-hide
    // and leaves the windowed "show toolbar" setting alone. Never is only in Options.
    if (win->isFullScreen && !win->presentation) {
        const char* next = GetFullscreenToolbarMode() == FullscreenToolbarMode::Always ? "AutoHide" : "Always";
        str::ReplaceWithCopy(&gGlobalPrefs->fullscreenToolbarMode, next);
        SaveSettings();
        for (MainWindow* w : gWindows) {
            if (w->isFullScreen && !w->presentation) {
                ApplyFullscreenToolbarMode(w);
            }
        }
        return;
    }
    gGlobalPrefs->showToolbar = !gGlobalPrefs->showToolbar;
    for (MainWindow* w : gWindows) {
        ShowOrHideToolbar(w);
    }
}

static void OnMenuChangeBackgroundColor(MainWindow* win) {
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->ctrl) {
        return;
    }
    auto* engine = tab->GetEngine();
    bool isImage = engine && engine->IsImageCollection();
    bool isCbx = engine && engine->kind == kindEngineComicBooks;
    bool isEbook = engine && engine->kind == kindEngineMupdf && !EngineMupdfIsFixedPageDocument(engine);

    COLORREF curColor = tab->bgColor;
    bool isCur = (curColor != kColorUnset);
    bool isCheckered = (curColor == kColorUnset);

    // if tab has no per-doc color, check global settings for the appropriate type
    if (!isCur) {
        COLORREF bg;
        ThemeDocumentColors(bg);
        curColor = bg;
        isCheckered = false;
    }

    const char* allFilesLabel = "For all &PDF files";
    if (isCbx) {
        allFilesLabel = "For all &comic books";
    } else if (isImage) {
        allFilesLabel = "For all &images";
    } else if (isEbook) {
        allFilesLabel = "For all &ebooks";
    }

    BgColorResult result;
    if (!Dialog_ChangeBackgroundColor(win->hwndFrame, curColor, isCheckered, allFilesLabel, result)) {
        return;
    }

    const char* colorStr;
    if (result.isCheckered) {
        colorStr = "checkered";
    } else {
        colorStr = SerializeColorTemp(result.color);
    }
    COLORREF newColor = result.isCheckered ? kColorUnset : result.color;

    if (result.applyToAllFiles) {
        if (isCbx) {
            str::ReplaceWithCopy(&gGlobalPrefs->comicBookUI.windowBgCol, colorStr);
            gGlobalPrefs->comicBookUI.windowBgColParsed.wasParsed = false;
        } else if (isImage) {
            str::ReplaceWithCopy(&gGlobalPrefs->imageUI.windowBgCol, colorStr);
            gGlobalPrefs->imageUI.windowBgColParsed.wasParsed = false;
        } else if (isEbook) {
            str::ReplaceWithCopy(&gGlobalPrefs->eBookUI.windowBgCol, colorStr);
            gGlobalPrefs->eBookUI.windowBgColParsed.wasParsed = false;
        } else {
            str::ReplaceWithCopy(&gGlobalPrefs->fixedPageUI.windowBgCol, colorStr);
            gGlobalPrefs->fixedPageUI.windowBgColParsed.wasParsed = false;
        }
        // clear per-file override so it inherits the global setting
        FileState* fs = gFileHistory.FindByPath(tab->filePath);
        if (fs) {
            str::ReplaceWithCopy(&fs->bgCol, "");
        }
        tab->bgColor = kColorUnset;
        tab->bgColorCheckered = false;
        SaveSettings();
    } else {
        // apply to this file only
        FileState* fs = gFileHistory.FindByPath(tab->filePath);
        if (fs) {
            str::ReplaceWithCopy(&fs->bgCol, colorStr);
            fs->bgColParsed.wasParsed = false;
        }
        tab->bgColor = newColor;
        tab->bgColorCheckered = result.isCheckered;
        SaveSettings();
    }
    // trigger repaint
    InvalidateRect(win->hwndCanvas, nullptr, TRUE);
}

static void OnMenuChangeScrollbar(HWND hwnd) {
    if (Dialog_ChangeScrollbar(hwnd)) {
        UpdateFixedPageScrollbarsVisibility();
    }
}

#if 0 // note: was used in OpenAdvancedOptions()
static void OpenFileWithTextEditor(const char* path) {
    Vec<TextEditor*> editors;
    DetectTextEditors(editors);
    const char* cmd = editors[0]->openFileCmd;

    char* cmdLine = BuildOpenFileCmd(cmd, path, 1, 1);
    logf("OpenFileWithTextEditor: '%s'\n", cmdLine);
    char* appDir = GetSelfExeDirTemp();
    AutoCloseHandle process(LaunchProcess(cmdLine, appDir));
    str::Free(cmdLine);
}
#endif

static void OpenAdvancedOptions() {
    if (!CanAccessDisk() || !HasPermission(Perm::SavePreferences)) {
        return;
    }

    // TODO: disable/hide the menu item when there's no prefs file
    //       (happens e.g. when run in portable mode from a CD)?
    TempStr path = GetSettingsPathTemp();
    LaunchFileIfExists(path);
}

static void ShowOptionsDialog(HWND hwnd, int initialPage = 0) {
    if (!HasPermission(Perm::SavePreferences)) {
        return;
    }

    bool useTabsBefore = gGlobalPrefs->useTabs;
    bool noHomeTabBefore = gGlobalPrefs->noHomeTab;
    bool checkForUpdatesBefore = gGlobalPrefs->checkForUpdates;
    bool treeWrapLabelsBefore = gGlobalPrefs->treeWrapLabels;
    bool showToolbarBefore = gGlobalPrefs->showToolbar;
    AutoFreeStr fullscreenToolbarModeBefore(str::Dup(gGlobalPrefs->fullscreenToolbarMode));
    bool showAnnotToolbarButtonsBefore = gGlobalPrefs->showAnnotToolbarButtons;
    bool showEbookToolbarButtonsBefore = gGlobalPrefs->showEbookToolbarButtons;
    bool showDisplayToolbarButtonsBefore = gGlobalPrefs->showDisplayToolbarButtons;
    bool showReadingToolbarButtonsBefore = gGlobalPrefs->showReadingToolbarButtons;
    bool showMenubarWithTabsBefore = gGlobalPrefs->showMenubarWithTabs;
    bool searchUIFloatingBefore = gGlobalPrefs->searchUIFloating;
    bool reloadModifiedBefore = gGlobalPrefs->reloadModifiedDocuments;
    AutoFreeStr scrollbarsBefore(str::Dup(gGlobalPrefs->scrollbars));
    AutoFreeStr themeBefore(str::Dup(gGlobalPrefs->theme));
    AutoFreeStr documentColorModeBefore(str::Dup(gGlobalPrefs->documentColorMode));
    AutoFreeStr treeFontNameBefore(str::Dup(gGlobalPrefs->treeFontName));
    AutoFreeStr ebookLatinFontBefore(str::Dup(gGlobalPrefs->eBookUI.fontFamily));
    AutoFreeStr ebookCjkFontBefore(str::Dup(gGlobalPrefs->eBookUI.cjkFontFamily));
    float ebookFontSizeBefore = gGlobalPrefs->eBookUI.fontSize;
    float ebookDefaultSizeBefore = gGlobalPrefs->eBookUI.defaultFontSize;
    bool ebookOverrideFontBefore = gGlobalPrefs->eBookUI.overrideBookFont;
    int treeFontSizeBefore = gGlobalPrefs->treeFontSize;
    int tabFontSizeBefore = gGlobalPrefs->tabFontSize;
    int tabBarHeightBefore = gGlobalPrefs->tabBarHeight;
    int customScreenDpiBefore = gGlobalPrefs->customScreenDPI;
    bool fullPathInTitleBefore = gGlobalPrefs->fullPathInTitle;
    bool autoOcrScanPagesBefore = gGlobalPrefs->autoOcrScanPages;

    INT_PTR dialogResult = Dialog_Settings(hwnd, gGlobalPrefs, initialPage);
    if (dialogResult == IDC_OPEN_ADVANCED_OPTIONS) {
        OpenAdvancedOptions();
        return;
    }
    if (IDOK != dialogResult) {
        return;
    }

    RefreshAskAiSettings();

    if (!autoOcrScanPagesBefore && gGlobalPrefs->autoOcrScanPages) {
        if (MainWindow* ocrWin = FindMainWindowByHwnd(hwnd)) {
            WindowTab* ocrTab = ocrWin->CurrentTab();
            if (ocrTab && EnableAutoOcrIfTextlessScanPdf(ocrTab)) {
                UpdateAutoOcrToolbarButton(ocrWin);
                if (ocrWin->ctrl) {
                    OcrScheduleForPage(ocrWin, ocrWin->ctrl->CurrentPageNo());
                }
            }
        }
    }

    if (!SettingsRememberOpenedFiles()) {
        gFileHistory.Clear(true);
        DeleteThumbnailCacheDirectory();
    }
    bool themeChanged = !str::EqI(themeBefore, gGlobalPrefs->theme);
    bool documentColorsChanged = !str::EqI(documentColorModeBefore, gGlobalPrefs->documentColorMode);
    if (themeChanged) {
        SetCurrentThemeFromSettings();
    }
    if (documentColorsChanged && !themeChanged) {
        SetPdfDocumentColorMode(str::EqI(gGlobalPrefs->documentColorMode, "original") ? PdfDocumentColorMode::Light
                                                                                      : PdfDocumentColorMode::Auto);
        UpdateDocumentColors();
    }
    bool ebookFontChanged = ebookFontSizeBefore != gGlobalPrefs->eBookUI.fontSize ||
                            ebookDefaultSizeBefore != gGlobalPrefs->eBookUI.defaultFontSize ||
                            ebookOverrideFontBefore != gGlobalPrefs->eBookUI.overrideBookFont ||
                            !EbookLatinFontFamiliesEquivalent(ebookLatinFontBefore, gGlobalPrefs->eBookUI.fontFamily) ||
                            !EbookCjkFontFamiliesEquivalent(ebookCjkFontBefore, gGlobalPrefs->eBookUI.cjkFontFamily);
    if (ebookFontChanged) {
        ApplyEbookFontSettingsFromPrefs();
        UpdateAfterEbookFontChange();
    }
    if (gGlobalPrefs->checkForUpdates != checkForUpdatesBefore) {
        RefreshAutomaticUpdateChecks();
    }

    bool treeFontChanged =
        treeFontSizeBefore != gGlobalPrefs->treeFontSize || !str::EqI(treeFontNameBefore, gGlobalPrefs->treeFontName);
    bool tabChromeChanged =
        tabFontSizeBefore != gGlobalPrefs->tabFontSize || tabBarHeightBefore != gGlobalPrefs->tabBarHeight;
    if (treeFontChanged || gGlobalPrefs->treeWrapLabels != treeWrapLabelsBefore) {
        for (MainWindow* win : gWindows) {
            int frameDpi = win->frameDpi > 0 ? win->frameDpi : DpiGet(win->hwndFrame);
            if (win->tocTreeView && win->tocTreeView->hwnd) {
                int tocDpi = win->tocSidebarDpi > 0 ? win->tocSidebarDpi : frameDpi;
                HFONT font = GetAppTreeFontForDpi(tocDpi);
                if (treeFontChanged && win->tocFilterEdit) {
                    ReCreateTocFilterEdit(win, font);
                }
                ReCreateTocTreeView(win, font, tocDpi);
            }
            if (win->favTreeView && win->favTreeView->hwnd) {
                int favDpi = win->favSidebarDpi > 0 ? win->favSidebarDpi : frameDpi;
                ReCreateFavTreeView(win, GetAppTreeFontForDpi(favDpi), favDpi);
            }
        }
    }
    if (tabChromeChanged || treeFontChanged) {
        for (MainWindow* win : gWindows) {
            if (win->tabsCtrl) {
                win->tabsCtrl->SetFont(GetAppTabFontForHwnd(win->hwndFrame));
                UpdateTabWidth(win);
                win->tabsCtrl->LayoutTabs();
            }
            RelayoutWindow(win);
        }
    }

    bool restartRequired = gGlobalPrefs->useTabs != useTabsBefore || gGlobalPrefs->noHomeTab != noHomeTabBefore ||
                           gGlobalPrefs->customScreenDPI != customScreenDpiBefore;
    if (restartRequired) {
        SaveSettings();
        int answer =
            AppMessageBoxW(hwnd, ToWStrTemp(_TRA("These changes require restarting the application. Restart now?")),
                           ToWStrTemp(_TRA("Restart required")), MB_ICONINFORMATION | MB_YESNO | MbRtlReadingMaybe());
        if (answer == IDYES) {
            RestartApplication();
        }
        return;
    }

    bool toolbarLayoutChanged = gGlobalPrefs->showAnnotToolbarButtons != showAnnotToolbarButtonsBefore ||
                                gGlobalPrefs->showEbookToolbarButtons != showEbookToolbarButtonsBefore ||
                                gGlobalPrefs->showDisplayToolbarButtons != showDisplayToolbarButtonsBefore ||
                                gGlobalPrefs->showReadingToolbarButtons != showReadingToolbarButtonsBefore;
    bool toolbarVisibilityChanged = gGlobalPrefs->showToolbar != showToolbarBefore;
    bool fullscreenToolbarModeChanged = !str::EqI(fullscreenToolbarModeBefore, gGlobalPrefs->fullscreenToolbarMode);
    bool menuVisibilityChanged = gGlobalPrefs->showMenubarWithTabs != showMenubarWithTabsBefore;
    bool searchUiChanged = gGlobalPrefs->searchUIFloating != searchUIFloatingBefore;
    for (MainWindow* win : gWindows) {
        if (toolbarLayoutChanged) {
            ReCreateToolbar(win);
        }
        if (toolbarVisibilityChanged || toolbarLayoutChanged || fullscreenToolbarModeChanged) {
            ShowOrHideToolbar(win);
        }
        if (menuVisibilityChanged) {
            RebuildMenuBarForWindow(win);
            UpdateMainWindowNativeChrome(win);
        }
        if (searchUiChanged) {
            if (gGlobalPrefs->searchUIFloating) {
                ShowDetailedSearchWindow(win);
            } else if (IsFindWindowVisible(win)) {
                ToolbarFindCloseDetailed(win, false);
            }
        }
        win->RedrawAll(true);
        if (gGlobalPrefs->fullPathInTitle != fullPathInTitleBefore) {
            SetFrameTitleForTab(win->CurrentTab(), true);
        }
    }
    if (!str::Eq(scrollbarsBefore, gGlobalPrefs->scrollbars)) {
        UpdateFixedPageScrollbarsVisibility();
    }
    if (gGlobalPrefs->reloadModifiedDocuments != reloadModifiedBefore) {
        for (MainWindow* win : gWindows) {
            for (WindowTab* tab : win->Tabs()) {
                FileWatcherUnsubscribe(tab->watcher);
                tab->watcher = nullptr;
                if (gGlobalPrefs->reloadModifiedDocuments && tab->filePath && tab->IsDocLoaded()) {
                    auto fn = MkFunc0(ScheduleReloadTab, tab);
                    tab->watcher = FileWatcherSubscribe(tab->filePath, fn, true);
                }
            }
        }
    }
    if (!SettingsUseTabs()) {
        for (MainWindow* w : gWindows) {
            SetTabsInTitlebar(w, false);
        }
    }
    SaveSettings();
}

// TODO: should use currently active window, but most of the time
// there's only one window
void MaybeRedrawHomePage() {
    if (!gWindows.empty() && gWindows.at(0)->IsCurrentTabAbout()) {
        gWindows.at(0)->RedrawAll(true);
    }
}

static void ShowOptionsDialog(MainWindow* win, int initialPage = 0) {
    ShowOptionsDialog(win->hwndFrame, initialPage);
    MaybeRedrawHomePage();
}

void ShowOptionsDialogAtPage(MainWindow* win, int page) {
    if (win) {
        ShowOptionsDialog(win, page);
    }
}

// toggles 'show pages continuously' state
static void ToggleContinuousView(MainWindow* win) {
    if (!win->IsDocLoaded()) {
        return;
    }

    DisplayMode newMode = win->ctrl->GetDisplayMode();
    switch (newMode) {
        case DisplayMode::SinglePage:
        case DisplayMode::Continuous:
            newMode = IsContinuous(newMode) ? DisplayMode::SinglePage : DisplayMode::Continuous;
            break;
        case DisplayMode::Facing:
        case DisplayMode::ContinuousFacing:
            newMode = IsContinuous(newMode) ? DisplayMode::Facing : DisplayMode::ContinuousFacing;
            break;
        case DisplayMode::BookView:
        case DisplayMode::ContinuousBookView:
            newMode = IsContinuous(newMode) ? DisplayMode::BookView : DisplayMode::ContinuousBookView;
            break;
    }
    SwitchToDisplayMode(win, newMode);
}

static void ToggleMangaMode(MainWindow* win) {
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return;
    }
    dm->SetDisplayR2L(!dm->GetDisplayR2L());
    ScrollState state = dm->GetScrollState();
    dm->Relayout(dm->GetZoomVirtual(), dm->GetRotation());
    dm->SetScrollState(state);
}

static Point GetSelectionCenter(MainWindow* win) {
    bool hasSelection = win->showSelection && win->CurrentTab()->selectionOnPage;
    if (!hasSelection) {
        return {};
    }
    DisplayModel* dm = win->AsFixed();
    Rect selRect;
    for (SelectionOnPage& sel : *win->CurrentTab()->selectionOnPage) {
        selRect = selRect.Union(sel.GetRect(dm));
    }

    Rect rc = ClientRect(win->hwndCanvas);
    Point pt;
    pt.x = 2 * selRect.x + selRect.dx - rc.dx / 2;
    pt.y = 2 * selRect.y + selRect.dy - rc.dy / 2;
    pt.x = limitValue(pt.x, selRect.x, selRect.x + selRect.dx);
    pt.y = limitValue(pt.y, selRect.y, selRect.y + selRect.dy);
    return pt;
}

static Point GetFirstVisiblePageTopLeft(MainWindow* win) {
    DisplayModel* dm = win->AsFixed();
    int page = dm->FirstVisiblePageNo();
    PageInfo* pageInfo = dm->GetPageInfo(page);
    if (!pageInfo) {
        return {};
    }
    Rect visible = pageInfo->pageOnScreen.Intersect(win->canvasRc);
    return visible.TL();
}

static Point GetCanvasCenter(MainWindow* win) {
    Rect rc = ClientRect(win->hwndCanvas);
    auto x = rc.x + (rc.dx / 2);
    auto y = rc.y + (rc.dy / 2);
    return {x, y};
}

static bool IsPointOnPage(DisplayModel* dm, Point& pt) {
    if (!dm) {
        return false;
    }
    if (pt.IsEmpty()) {
        return false;
    }
    int pageNo = dm->GetPageNoByPoint(pt);
    if (!dm->ValidPageNo(pageNo)) {
        return false;
    }
    if (!dm->PageVisible(pageNo)) {
        return false;
    }
    return true;
}

static bool gZoomAroundCenterCanvas = true;

static Point GetSmartZoomPos(MainWindow* win, Point suggestdPoint) {
    // zoom around current selection takes precedence
    DisplayModel* dm = win->AsFixed();
    Point pt = GetSelectionCenter(win);
    if (IsPointOnPage(dm, pt)) {
        return pt;
    }
    // suggestedPoint is typically a current mouse position
    if (IsPointOnPage(dm, suggestdPoint)) {
        return suggestdPoint;
    }
    // or towards the top-left-most part of the first visible page
    // TODO: something better, like center of the screen?
    if (gZoomAroundCenterCanvas) {
        pt = GetCanvasCenter(win);
    } else {
        pt = GetFirstVisiblePageTopLeft(win);
    }
    if (IsPointOnPage(dm, pt)) {
        return pt;
    }
    return {};
}

void ShowZoomNotification(MainWindow* win, float zoomLevel) {
    // don't show zoom info if showing page info
    NotificationWnd* wnd = GetNotificationForGroup(win->hwndCanvas, kNotifPageInfo);
    if (wnd) {
        return;
    }
    TempStr msg = BuildZoomString(zoomLevel);
    wnd = GetNotificationForGroup(win->hwndCanvas, kNotifZoom);
    if (wnd) {
        NotificationUpdateMessage(wnd, msg, 2000);
        return;
    }
    NotificationCreateArgs args;
    args.groupId = kNotifZoom;
    args.timeoutMs = 2000;
    args.hwndParent = win->hwndCanvas;
    args.msg = msg;
    ShowNotification(args);
}

// if suggestedPoint is provided, it's position on canvas and we'll try to preserve that point after zoom
// if suggestedPoint is nullptr we'll try to pick a smart point to zoom around if smartZoom is true
void SmartZoom(MainWindow* win, float newZoom, Point* suggestedPoint, bool smartZoom) {
    if (!win->IsDocLoaded()) {
        return;
    }
    // Toolbar/keyboard zoom should not be overwritten by a deferred wheel flick.
    CancelPendingWheelZoom(win);
    Point* pt = suggestedPoint;

    Point ptSmart;
    if (smartZoom) {
        ptSmart = GetSmartZoomPos(win, ptSmart);
        if (!ptSmart.IsEmpty()) {
            pt = &ptSmart;
        }
    }
    if (newZoom < 0) {
        // if newZoom is one of kZoomFit* constants, we don't do smartZoom
        // TODO: shouldn't happen if !smartZoom
        pt = nullptr;
    }

    win->ctrl->SetZoomVirtual(newZoom, pt);
    if (EngineUsesReadestWindowPage(win->CurrentTab()->GetEngine())) {
        ApplyReadestEbookPage(win);
    }
    UpdateToolbarState(win);
    ShowZoomNotification(win, newZoom);
}

/* Zoom document in window 'hwnd' to zoom level 'zoom'.
   'zoom' is given as a floating-point number, 1.0 is 100%, 2.0 is 200% etc.
*/
static void OnMenuZoom(MainWindow* win, int menuId) {
    if (!win->IsDocLoaded()) {
        return;
    }

    float zoom = ZoomMenuItemToZoom(menuId);
    SmartZoom(win, zoom, nullptr, true);
}

static void ChangeZoomLevel(MainWindow* win, float newZoom, bool pagesContinuously) {
    if (!win->IsDocLoaded()) {
        return;
    }

    float zoom = win->ctrl->GetZoomVirtual();
    DisplayMode mode = win->ctrl->GetDisplayMode();
    DisplayMode newMode = pagesContinuously ? DisplayMode::Continuous : DisplayMode::SinglePage;

    // A preset changes mode and zoom together. Paginate once with both final
    // values, even when the requested mode was already selected.
    EngineBase* engine = win->CurrentTab()->GetEngine();
    bool preset =
        EngineUsesReadestWindowPage(engine) && !EbookLayoutSizeIsUserOverride() && !win->changingEbookFitPreset;
    if (preset) {
        win->changingEbookFitPreset = true;
        win->CurrentTab()->readestColumnsUserLocked = true;
    }
    defer {
        if (preset && IsMainWindowValid(win)) {
            win->changingEbookFitPreset = false;
            ApplyReadestEbookPage(win);
        }
    };

    if (mode != newMode || zoom != newZoom) {
        float prevZoom = win->CurrentTab()->prevZoomVirtual;
        DisplayMode prevMode = win->CurrentTab()->prevDisplayMode;

        if (mode != newMode) {
            SwitchToDisplayMode(win, newMode);
        }
        OnMenuZoom(win, CmdIdFromVirtualZoom(newZoom));

        // remember the previous values for when the toolbar button is unchecked
        if (kInvalidZoom == prevZoom) {
            win->CurrentTab()->prevZoomVirtual = zoom;
            win->CurrentTab()->prevDisplayMode = mode;
        } else {
            // keep the rememberd values when toggling between the two toolbar buttons
            win->CurrentTab()->prevZoomVirtual = prevZoom;
            win->CurrentTab()->prevDisplayMode = prevMode;
        }
    } else if (win->CurrentTab()->prevZoomVirtual != kInvalidZoom) {
        float prevZoom = win->CurrentTab()->prevZoomVirtual;
        SwitchToDisplayMode(win, win->CurrentTab()->prevDisplayMode);
        SmartZoom(win, prevZoom, nullptr, true);
    }
}

static void FocusPageNoEdit(HWND hwndPageEdit) {
    if (HwndIsFocused(hwndPageEdit)) {
        SendMessageW(hwndPageEdit, WM_SETFOCUS, 0, 0);
    } else {
        HwndSetFocus(hwndPageEdit);
    }
}

static void OnMenuGoToPage(MainWindow* win) {
    if (!win->IsDocLoaded()) {
        return;
    }

    // Don't show a dialog if we don't have to - use the Toolbar instead
    if (gGlobalPrefs->showToolbar && !win->isFullScreen && !win->presentation) {
        FocusPageNoEdit(win->hwndPageEdit);
        return;
    }

    auto* ctrl = win->ctrl;
    TempStr label = ctrl->GetPageLabeTemp(ctrl->CurrentPageNo());
    AutoFreeStr newPageLabel = Dialog_GoToPage(win->hwndFrame, label, ctrl->PageCount(), !ctrl->HasPageLabels());
    if (!newPageLabel) {
        return;
    }

    int newPageNo = ctrl->GetPageByLabel(newPageLabel.Get());
    if (ctrl->ValidPageNo(newPageNo)) {
        ctrl->GoToPage(newPageNo, true);
        if (DisplayModel* dm = ctrl->AsFixed()) {
            WindowCompareNoteUserScroll(dm);
        }
    }
}

// One shot after the window is actually visible. Marking during the first
// ShowWindow is ignored, so the topmost taskbar keeps covering the bottom edge.
static constexpr UINT_PTR kFullscreenTaskbarBehindTimerId = 0x106;
// Theme-change reaffirm must not mark a window the user has already left.
static bool gFullscreenShellMarkRequiresActive = false;

static void SettleFullscreenOverTaskbar(HWND hwnd) {
    if (!hwnd || !IsWindowVisible(hwnd)) {
        return;
    }
    // Drop topmost before the shell mark. Releasing it after the mark puts
    // the taskbar back on top.
    CoverTopmostThenRelease(hwnd);
    MarkShellFullscreenWindow(hwnd, true);
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetTimer(hwnd, kFullscreenTaskbarBehindTimerId, 100, nullptr);
}

static void ApplyFullscreenZOrder(HWND hwnd) {
    SettleFullscreenOverTaskbar(hwnd);
}

static bool FullscreenFrameIsActive(HWND hwnd) {
    HWND fg = GetForegroundWindow();
    if (!fg || !hwnd) {
        return false;
    }
    HWND fgRoot = GetAncestor(fg, GA_ROOTOWNER);
    return fg == hwnd || fgRoot == hwnd || IsChild(hwnd, fg);
}

static void ReaffirmFullscreenShellAfterThemeChange(MainWindow* win) {
    if (!win || (!win->isFullScreen && !win->presentation)) {
        return;
    }
    HWND hwnd = win->hwndFrame;
    if (!hwnd || !IsWindowVisible(hwnd) || IsIconic(hwnd) || !FullscreenFrameIsActive(hwnd)) {
        return;
    }
    Rect want = GetFullscreenRect(hwnd);
    if (WindowRect(hwnd) != want) {
        SetWindowPos(hwnd, nullptr, want.x, want.y, want.dx, want.dy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    MarkShellFullscreenWindow(hwnd, true);
    gFullscreenShellMarkRequiresActive = true;
    SetTimer(hwnd, kFullscreenTaskbarBehindTimerId, 100, nullptr);
}

static Rect PlacementNormalRect(HWND hwnd);
static void KeepPlacementNormalRect(HWND hwnd, Rect normal);

void EnterFullScreen(MainWindow* win, bool presentation) {
    if (!HasPermission(Perm::FullscreenAccess) || gPluginMode) {
        return;
    }

    if (!IsWindowVisible(win->hwndFrame)) {
        return;
    }

    if (presentation ? win->presentation : win->isFullScreen) {
        return;
    }

    ReportIf(presentation ? win->isFullScreen : win->presentation);
    // Captured before SW_SHOWNORMAL drops WS_MAXIMIZE. Exit fullscreen uses it
    // to return to a maximized window instead of the monitor-sized rect.
    win->fullscreenRestoreMaximized = IsZoomed(win->hwndFrame) && !IsIconic(win->hwndFrame);
    Rect savedNormal = PlacementNormalRect(win->hwndFrame);
    if (presentation) {
        ReportIf(!win->ctrl);
        if (!win->IsDocLoaded()) {
            return;
        }

        if (IsZoomed(win->hwndFrame)) {
            win->windowStateBeforePresentation = WIN_STATE_MAXIMIZED;
        } else {
            win->windowStateBeforePresentation = WIN_STATE_NORMAL;
        }
    }

    // Save window style and rect before hiding anything, since
    // SetMenu(nullptr) can alter the window style bits.
    long ws = GetWindowLong(win->hwndFrame, GWL_STYLE);
    if (!presentation || !win->isFullScreen) {
        win->nonFullScreenWindowStyle = ws;
    }
    if (win->fullscreenRestoreMaximized && !savedNormal.IsEmpty()) {
        win->nonFullScreenFrameRect = savedNormal;
    } else {
        win->nonFullScreenFrameRect = WindowRect(win->hwndFrame);
        if (savedNormal.IsEmpty()) {
            savedNormal = win->nonFullScreenFrameRect;
        }
    }

    // Hide the maximized overflow before the caption comes off. Then remove
    // the caption and thick frame, and only after that set the fullscreen flag
    // that sizes the window to the monitor.
    BeginFrameRedrawSuppression(win);
    ClipFullscreenOverflowToMonitor(win->hwndFrame);
    ws &= ~(WS_CAPTION | WS_THICKFRAME);
    SetWindowLong(win->hwndFrame, GWL_STYLE, ws);
    SetWindowPos(win->hwndFrame, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ClipFullscreenOverflowToMonitor(win->hwndFrame);
    if (presentation) {
        win->presentation = PM_ENABLED;
        // hack: this tells OnMouseMove() to hide cursor immediately
        win->dragPrevPos = Point(-2, -3);
    } else {
        win->isFullScreen = true;
    }
    UpdateRestoredWindowRoundRgn(win);

    // Hide the sidebar before the window is shown at fullscreen size.
    // TODO: make showFavorites a per-window pref
    bool showFavoritesTmp = gGlobalPrefs->showFavorites;
    if (presentation && (win->tocVisible || gGlobalPrefs->showFavorites)) {
        SetSidebarVisibility(win, false, false, false);
    }

    // Set state flags; RelayoutFrame (triggered by SetWindowPos/WM_SIZE)
    // will handle the actual showing/hiding of toolbar and tabs.
    // Only Always reserves toolbar space. Auto-hide is an overlay after entry.
    FullscreenToolbarHideOverlay(win);
    bool showToolbarInFS =
        !presentation && gGlobalPrefs->showToolbar && GetFullscreenToolbarMode() == FullscreenToolbarMode::Always;
    bool showMenubarInFS = !presentation && gGlobalPrefs->fullscreen.showMenubar;
    win->isToolbarVisible = showToolbarInFS;
    if (!presentation && gGlobalPrefs->showToolbar && GetFullscreenToolbarMode() == FullscreenToolbarMode::AutoHide) {
        SetTimer(win->hwndFrame, kFullscreenToolbarTimerId, 100, nullptr);
    }
    win->tabsCtrl->SetIsVisible(false);

    // always remove native menu in fullscreen (WS_CAPTION is stripped, so SetMenu won't work)
    SetMenu(win->hwndFrame, nullptr);
    if (showMenubarInFS) {
        // use rebar-based menu bar which renders in the client area
        CreateMenuBarRebar(win);
    } else {
        DestroyMenuBarRebar(win);
    }

    // remove window styles that add to non-client area.
    // Drop an existing maximize first. Its placement is the work area, and
    // SetWindowPos will not grow it over the taskbar. IsZoomed() after the
    // style bit is cleared is not reliable: SetWindowLong caches GWL_STYLE
    // until SWP_FRAMECHANGED, so a maximized window skips SW_SHOWNORMAL and
    // keeps the work-area placement. A later caption refresh then uncovers
    // the taskbar. The flag above was captured before any of that.
    if (win->fullscreenRestoreMaximized) {
        ShowWindow(win->hwndFrame, SW_SHOWNORMAL);
    }
    ws &= ~WS_MAXIMIZE;
    SetWindowLong(win->hwndFrame, GWL_STYLE, ws);
    ws |= WS_MAXIMIZE;
    Rect rect = GetFullscreenRect(win->hwndFrame);

    UpdateWindowFrameBorderColor(win);
    // disable DWM rounded corners and border for true edge-to-edge fullscreen
    dwm::SetWindowRoundedCorners(win->hwndFrame, false);

    SetWindowLong(win->hwndFrame, GWL_STYLE, ws);
    // Cover leftover topmost tray widgets (Win11 volume HUD, Qt notify
    // windows) while sizing. Do not keep WS_EX_TOPMOST: that blocks Alt+Tab.
    uint flags = SWP_FRAMECHANGED | SWP_NOACTIVATE;
    SetWindowPos(win->hwndFrame, HWND_TOPMOST, rect.x, rect.y, rect.dx, rect.dy, flags);
    UpdateRestoredWindowRoundRgn(win);

    if (presentation) {
        win->ctrl->SetInPresentation(true);
    }

    // Make sure that no toolbar/sidebar keeps the focus
    HwndSetFocus(win->hwndFrame);
    // restore gGlobalPrefs->showFavorites changed by SetSidebarVisibility()
    gGlobalPrefs->showFavorites = showFavoritesTmp;
    EndFrameRedrawSuppression(win);
    // Hide the old toolbar icon before the bar is measured, so the search
    // field and the new window buttons share one layout.
    UpdateFullscreenToolbarButton(win);
    // ensure layout is correct after fullscreen transition
    RelayoutFrame(win);
    // show menu bar rebar after layout positions it correctly
    ShowMenuBarRebar(win);

    if (gGlobalPrefs->preventSleepInFullscreen) {
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
    }
    UpdateFullscreenToolbarButton(win);
    if (WindowRect(win->hwndFrame) != rect) {
        SetWindowPos(win->hwndFrame, nullptr, rect.x, rect.y, rect.dx, rect.dy,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    KeepPlacementNormalRect(win->hwndFrame, savedNormal);
    ApplyFullscreenZOrder(win->hwndFrame);
    // Ask again once the shell has created the taskbar button.
    SetTimer(win->hwndFrame, kFullscreenTaskbarBehindTimerId, 50, nullptr);
    PersistWindowState(win);
}

static Rect PlacementNormalRect(HWND hwnd) {
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    if (!GetWindowPlacement(hwnd, &wp)) {
        return {};
    }
    return ToRect(wp.rcNormalPosition);
}

// Fullscreen SetWindowPos can replace rcNormalPosition with the monitor rect.
// Put the pre-fullscreen restored size back so a later restore returns there.
static void KeepPlacementNormalRect(HWND hwnd, Rect normal) {
    if (!hwnd || normal.IsEmpty()) {
        return;
    }
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    if (!GetWindowPlacement(hwnd, &wp)) {
        return;
    }
    RECT rc = ToRECT(normal);
    if (EqualRect(&wp.rcNormalPosition, &rc)) {
        return;
    }
    wp.rcNormalPosition = rc;
    SetWindowPlacement(hwnd, &wp);
}

// A normal window saved while it still covered the monitor (fullscreen left
// WS_MAXIMIZE set, then cleared without moving) is taller than the work area.
// Pull it inside so the canvas bottom, and the read-aloud bar, sit above the taskbar.
static Rect FrameRectInsideWorkArea(HWND hwnd, Rect rect) {
    Rect work = GetWorkAreaRect(rect, hwnd);
    if (work.dx <= 0 || work.dy <= 0) {
        return rect;
    }
    if (rect.dx > work.dx) {
        rect.dx = work.dx;
    }
    if (rect.dy > work.dy) {
        rect.dy = work.dy;
    }
    return ShiftRectToWorkArea(rect, hwnd, true);
}

void ExitFullScreen(MainWindow* win, bool toMaximized) {
    if (!win->isFullScreen && !win->presentation) {
        return;
    }
    if (gGlobalPrefs->preventSleepInFullscreen) {
        SetThreadExecutionState(ES_CONTINUOUS);
    }

    bool wasPresentation = PM_DISABLED != win->presentation;
    if (wasPresentation) {
        win->presentation = PM_DISABLED;
        if (win->IsDocLoaded()) {
            win->ctrl->SetInPresentation(false);
        }
        // re-enable the auto-hidden cursor
        KillTimer(win->hwndCanvas, kHideCursorTimerID);
        SetCursorCached(IDC_ARROW);
        // ensure that no ToC is shown when entering presentation mode the next time
        for (WindowTab* tab : win->Tabs()) {
            tab->showTocPresentation = false;
        }
    } else {
        win->isFullScreen = false;
    }

    BeginFrameRedrawSuppression(win);
    // Restoring the caption lets DWM draw its 1px border. While the window
    // still covers the monitor, that border sits on the shared screen edge.
    // The canvas pixels stay the page color; the line is only in the composition.
    dwm::SetWindowBorderColor(win->hwndFrame, (COLORREF)DWMWA_COLOR_NONE);
    // ShowWindow(SW_SHOWMAXIMIZED) does not go through the SC_MAXIMIZE
    // handler, so that handler's transition disable does not run. Keep
    // transitions off until the maximized overflow is clipped and redrawn.
    BOOL disableTransitions = TRUE;
    dwm::SetWindowAttribute(win->hwndFrame, DWMWA_TRANSITIONS_FORCEDISABLED, &disableTransitions,
                            sizeof(disableTransitions));
    // Drop the overlay before the windowed toolbar is restored from ShouldShowToolbar.
    FullscreenToolbarHideOverlay(win);
    bool tocVisible = win->CurrentTab() && win->CurrentTab()->showToc;
    SetSidebarVisibility(win, tocVisible, gGlobalPrefs->showFavorites, false);

    if (win->tabsVisible) {
        win->tabsCtrl->SetIsVisible(true);
    }
    win->isToolbarVisible = ShouldShowToolbar(win);
    if (win->isToolbarVisible) {
        ShowWindow(win->hwndReBar, SW_SHOW);
    }
    // destroy any fullscreen menu rebar before restoring normal menu
    DestroyMenuBarRebar(win);
    if (IsMenubarVisible()) {
        if (win->tabsInTitlebar) {
            CreateMenuBarRebar(win);
        } else {
            SyncNativeMenuBar(win);
        }
    }

    // Keep the fullscreen DWM border off until the window leaves the monitor.
    // Restoring it here draws a 1px border on the shared screen edge.
    // UpdateWindowFrameBorderColor restores the border after the resize.

    // The maximize button always lands on a maximized window. The fullscreen
    // button returns to whichever state was current before entering.
    bool wantMaximized = toMaximized || win->fullscreenRestoreMaximized;
    long style = win->nonFullScreenWindowStyle;
    // Fullscreen re-adds WS_MAXIMIZE after sizing the window to the monitor.
    // ShowWindow(SW_SHOWMAXIMIZED) does not move a window that is already
    // maximized, so the client would stay monitor-tall: the canvas (and the
    // read-aloud bar at its bottom) would remain under the taskbar. Clear the
    // bit first, the same way enter drops a work-area maximize before covering
    // the monitor. ShowWindow below applies a real maximize onto the work area.
    style &= ~WS_MAXIMIZE;
    SetWindowLong(win->hwndFrame, GWL_STYLE, style);
    // A close may already have hidden the frame. Showing it again flashes a
    // window the user just dismissed.
    uint frameFlags = SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE;
    if (!IsWindowVisible(win->hwndFrame)) {
        SetWindowPos(win->hwndFrame, HWND_NOTOPMOST, 0, 0, 0, 0, frameFlags);
    } else if (wantMaximized) {
        // Commit the cleared WS_MAXIMIZE before ShowWindow. Otherwise the
        // window is already maximized to the monitor and SW_SHOWMAXIMIZED
        // does not move it onto the work area.
        SetWindowPos(win->hwndFrame, HWND_NOTOPMOST, 0, 0, 0, 0, frameFlags);
        dwm::SetWindowBorderColor(win->hwndFrame, (COLORREF)DWMWA_COLOR_NONE);
        ShowWindow(win->hwndFrame, SW_SHOWMAXIMIZED);
        dwm::SetWindowBorderColor(win->hwndFrame, (COLORREF)DWMWA_COLOR_NONE);
        // The maximized rect extends onto the neighbor. Hide that overflow
        // before redraw is turned back on.
        ClipFullscreenOverflowToMonitor(win->hwndFrame);
    } else {
        // Fullscreen left WS_MAXIMIZE set. A size change is ignored until that
        // is dropped, and SWP_NOSIZE while dropping it keeps the monitor rect.
        // Restore first, then commit the pre-fullscreen rect with the caption.
        ShowWindow(win->hwndFrame, SW_RESTORE);
        Rect dst = FrameRectInsideWorkArea(win->hwndFrame, win->nonFullScreenFrameRect);
        SetWindowPos(win->hwndFrame, HWND_NOTOPMOST, dst.x, dst.y, dst.dx, dst.dy, SWP_NOACTIVATE | SWP_FRAMECHANGED);
        UpdateRestoredWindowRoundRgn(win);
    }
    dwm::SetWindowBorderColor(win->hwndFrame, (COLORREF)DWMWA_COLOR_NONE);
    // A nested SC_MAXIMIZE can turn transitions back on. Leave them off until
    // the exit redraw below.
    disableTransitions = TRUE;
    dwm::SetWindowAttribute(win->hwndFrame, DWMWA_TRANSITIONS_FORCEDISABLED, &disableTransitions,
                            sizeof(disableTransitions));
    // TODO: this ReportIf() fires in pre-release e.g. 64011
    // ReportIf(WindowRect(win.hwndFrame) != win.nonFullScreenFrameRect);
    // WM_SIZE may have laid out the still monitor-sized client from the frame
    // change above, and it does not run at all when that client rect is unchanged.
    // Lay out from the final frame (work area, minus the toolbar). The read-aloud
    // bar is a canvas child and keeps its old bottom coordinate when the canvas shrinks.
    win->lastLayoutState = {};
    RelayoutFrame(win);
    ReadAloudBarUpdate(win);
    // show menu bar rebar after layout positions it correctly
    ShowMenuBarRebar(win);
    EndFrameRedrawSuppression(win);
    // A theme change while fullscreen skips the caption update. Apply it now
    // that the real frame is back, so exit does not keep the previous theme.
    if (UseDarkModeLib()) {
        if (ThemeUsesDarkChrome()) {
            DarkMode::setDarkTitleBarEx(win->hwndFrame, true);
            DarkMode::setWindowMenuBarSubclass(win->hwndFrame);
            InstallDarkMenuBarTheme(win->hwndFrame);
        } else {
            DarkMode::setDarkTitleBarEx(win->hwndFrame, false);
            DarkMode::removeWindowMenuBarSubclass(win->hwndFrame);
            if (!win->tabsInTitlebar) {
                dwm::ResetWindowCaptionColors(win->hwndFrame);
            }
        }
    }
    UpdateWindowFrameBorderColor(win);
    UpdateFullscreenToolbarButton(win);
    KillTimer(win->hwndFrame, kFullscreenTaskbarBehindTimerId);
    MarkShellFullscreenWindow(win->hwndFrame, false);
    win->fullscreenRestoreMaximized = false;
    // Region and maximize changes during the exit can replace rcNormalPosition
    // with the monitor rect. Put the pre-fullscreen restored size back.
    KeepPlacementNormalRect(win->hwndFrame, win->nonFullScreenFrameRect);
    PersistWindowState(win);
    // Caption theme and the restored placement can change the client after the
    // layout above. Lay out once more from that client and anchor the bar.
    win->lastLayoutState = {};
    RelayoutFrame(win);
    KeepPlacementNormalRect(win->hwndFrame, win->nonFullScreenFrameRect);
    ReadAloudBarUpdate(win);
    disableTransitions = FALSE;
    dwm::SetWindowAttribute(win->hwndFrame, DWMWA_TRANSITIONS_FORCEDISABLED, &disableTransitions,
                            sizeof(disableTransitions));
}

void OnCaptionDoubleClick(MainWindow* win) {
    if (!win || !win->hwndFrame || win->presentation) {
        return;
    }
    HWND hwnd = win->hwndFrame;
    if (win->isFullScreen) {
        ToggleFullScreen(win, false);
        return;
    }
    // Maximized double-click restores the last normal size. Fullscreen stays
    // on the fullscreen button, so the dragged window size is reachable again.
    if (IsZoomed(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
        return;
    }
    ShowWindow(hwnd, SW_MAXIMIZE);
}

void ToggleFullScreen(MainWindow* win, bool presentation) {
    bool enterFullScreen = presentation ? !win->presentation : !win->isFullScreen;

    if (win->presentation || win->isFullScreen) {
        ExitFullScreen(win);
    } else {
        RememberDefaultWindowPosition(win);
    }

    if (enterFullScreen && (!presentation || win->IsDocLoaded())) {
        EnterFullScreen(win, presentation);
    }
    // Startup restore calls EnterFullScreen directly and must not rewrite the
    // session. A user toggle already has the documents loaded.
    if (!win->preserveSavedWindowState) {
        SaveSettings();
    }
}

static void TogglePresentationMode(MainWindow* win) {
    // only DisplayModel currently supports an actual presentation mode
    ToggleFullScreen(win, win->AsFixed() != nullptr);
}

// make sure that idx falls within <0, max-1> inclusive range
// negative numbers wrap from the end
static int wrapIdx(int idx, int max) {
    for (; idx < 0; idx += max) {
        idx += max;
    }
    return idx % max;
}

void AdvanceFocus(MainWindow* win) {
    // Tab order: Frame -> Page -> Find -> ToC -> Favorites -> Frame -> ...

    bool hasToolbar = ShouldShowToolbar(win) && win->IsDocLoaded();
    int direction = IsShiftPressed() ? -1 : 1;

    const int MAX_WINDOWS = 6;
    HWND tabOrder[MAX_WINDOWS] = {win->hwndFrame};
    int nWindows = 1;
    if (hasToolbar && IsWindowVisible(win->hwndPageEdit)) {
        tabOrder[nWindows++] = win->hwndPageEdit;
    }
    if (hasToolbar && NeedsFindUI(win)) {
        tabOrder[nWindows++] = win->hwndFindEdit;
    }
    if (hasToolbar && !win->toolbarOverflow.IsEmpty()) tabOrder[nWindows++] = win->hwndToolbar;
    if (win->tocLoaded && win->tocVisible) {
        tabOrder[nWindows++] = win->tocTreeView->hwnd;
    }
    if (gGlobalPrefs->showFavorites) {
        tabOrder[nWindows++] = win->favTreeView->hwnd;
    }
    ReportIf(nWindows > MAX_WINDOWS);

    // find the currently focused element
    HWND focused = GetFocus();
    int i = 0;
    while (i < nWindows) {
        if (tabOrder[i] == focused) {
            break;
        }
        i++;
    }
    // if it's not in the tab order, start at the beginning
    if (i == nWindows) {
        i = wrapIdx(-direction, nWindows);
    }
    // focus the next available element
    i = wrapIdx(i + direction, nWindows);
    HwndSetFocus(tabOrder[i]);
}

// allow to distinguish a '/' caused by VK_DIVIDE (rotates a document)
// from one typed on the main keyboard (focuses the find textbox)
static bool gIsDivideKeyDown = false;

static bool ChmForwardKey(WPARAM key) {
    if ((VK_LEFT == key) || (VK_RIGHT == key)) {
        return true;
    }
    if ((VK_UP == key) || (VK_DOWN == key)) {
        return true;
    }
    if ((VK_HOME == key) || (VK_END == key)) {
        return true;
    }
    if ((VK_PRIOR == key) || (VK_NEXT == key)) {
        return true;
    }
    if ((VK_MULTIPLY == key) || (VK_DIVIDE == key)) {
        return true;
    }
    return false;
}

static bool IsChmTab(WindowTab* tab) {
    if (!tab || !tab->IsDocLoaded()) {
        return false;
    }
    if (tab->AsChm()) {
        return true;
    }
    DisplayModel* dm = tab->AsFixed();
    return dm && dm->GetEngineType() == kindEngineChm;
}

static Annotation* GetAnnotionUnderCursor(WindowTab* tab, Annotation* annot) {
    DisplayModel* dm = tab->AsFixed();
    if (!dm) return nullptr;
    Point pt = HwndGetCursorPos(tab->win->hwndCanvas);
    if (pt.IsEmpty()) return nullptr;
    int pageNoUnderCursor = dm->GetPageNoByPoint(pt);
    if (pageNoUnderCursor <= 0) {
        return nullptr;
    }
    annot = dm->GetAnnotationAtPos(pt, annot);
    return annot;
}

static bool FrameOnKeydown(MainWindow* win, WPARAM key, LPARAM lp) {
    // TODO: how does this interact with new accelerators?
    if (PM_BLACK_SCREEN == win->presentation || PM_WHITE_SCREEN == win->presentation) {
        // black/white screen is disabled on any unmodified key press in FrameOnChar
        return true;
    }

    if (VK_ESCAPE == key) {
        if (HandwrittenSignatureIsPlacing(win)) {
            HandwrittenSignatureCancelPlace(win);
        }
        if (win->ocrRegionPending || win->mouseAction == MouseAction::OcrRegion) {
            OcrCancelRegionSelect(win);
        }
        CancelDrag(win);
        return true;
    }

    /* Ctrl toggles annotation hand cursor — refresh without waiting for mouse move. */
    if (VK_CONTROL == key && win->hwndCanvas && win->mouseAction == MouseAction::None) {
        SendMessageW(win->hwndCanvas, WM_SETCURSOR, (WPARAM)win->hwndCanvas, MAKELPARAM(HTCLIENT, 0));
    }

    bool isCtrl = IsCtrlPressed();
    bool isShift = IsShiftPressed();
    if (VK_DELETE == key && win->IsCurrentTabAbout() && !HwndIsFocused(win->hwndHomeSearch)) {
        HomePageRemoveSelectionFromHistory(win);
        return true;
    }
    if (!win->IsDocLoaded()) {
        return false;
    }

    DisplayModel* dm = win->AsFixed();

    // some of the chm key bindings are different than the rest and we
    // need to make sure we don't break them
    bool isChm = win->AsChm();
    // TODO: not sure how this interacts with accelerators
#if 0
    bool isPageUp = (isCtrl && (VK_UP == key));
    if (!isChm) {
        isPageUp |= (VK_PRIOR == key) && !isCtrl;
    }

    bool isPageDown = (isCtrl && (VK_DOWN == key));
    if (!isChm) {
        isPageDown |= (VK_NEXT == key) && !isCtrl;
    }
#endif
    if (isChm) {
        if (ChmForwardKey(key)) {
            win->AsChm()->PassUIMsg(WM_KEYDOWN, key, lp);
            return true;
        }
    }
    // lf("key=%d,%c,shift=%d\n", key, (char)key, (int)WasKeyDown(VK_SHIFT));

    if (VK_MULTIPLY == key && dm) {
        // logf("VK_MULTIPLY\n");
        dm->RotateBy(90);
    } else if (VK_DIVIDE == key && dm) {
        // logf("VK_DIVIDE\n");
        dm->RotateBy(-90);
        gIsDivideKeyDown = true;
    } else if (VK_DELETE == key && !isCtrl && !isShift) {
        if (IsPdfAnnotContentsEditFocused() || IsEbookAnnotContentsEditFocused()) {
            return false;
        }
        WindowTab* tab = win->CurrentTab();
        if (tab && tab->selectedEbookAnnotation) {
            if (EbookAnnotationsDelete(tab, tab->selectedEbookAnnotation)) {
                UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow);
                MainWindowRerender(win);
            }
        } else if (tab && tab->selectedAnnotation) {
            DeleteAnnotationAndUpdateUI(tab, tab->selectedAnnotation);
        }
    } else {
        return false;
    }

    return true;
}

static WCHAR SingleCharLowerW(WCHAR c) {
    WCHAR buf[2] = {c, 0};
    CharLowerBuffW(buf, 1);
    return buf[0];
}

static void OnFrameKeyEsc(MainWindow* win) {
    if (DismissFindResults(win) || AbortFinding(win, true)) {
        return;
    }
    if (RemoveNotificationsForGroup(win->hwndCanvas, kNotifPersistentWarning)) {
        return;
    }
    if (RemoveNotificationsForGroup(win->hwndCanvas, kNotifPageInfo)) {
        return;
    }
    if (RemoveNotificationsForGroup(win->hwndCanvas, kNotifCursorPos)) {
        return;
    }
    if (RemoveNotificationsForGroup(win->hwndCanvas, kNotifZoom)) {
        return;
    }
    if (win->showSelection) {
        ClearSearchResult(win);
        ToolbarUpdateStateForWindow(win, false);
        return;
    }
    if (gGlobalPrefs->escToExit && CanCloseWindow(win)) {
        CloseWindow(win, true, false);
        return;
    }
    if (win->presentation || win->isFullScreen) {
        ToggleFullScreen(win, win->presentation != PM_DISABLED);
        return;
    }
}

static void OnFrameKeyB(MainWindow* win) {
    auto* ctrl = win->ctrl;
    bool isSinglePage = IsSingle(ctrl->GetDisplayMode());

    DisplayModel* dm = win->AsFixed();
    if (dm && !isSinglePage) {
        bool forward = !IsShiftPressed();
        int currPage = ctrl->CurrentPageNo();
        bool isVisible = dm->FirstBookPageVisible();
        if (forward) {
            isVisible = dm->LastBookPageVisible();
        }
        if (isVisible) {
            return;
        }

        DisplayMode newMode = DisplayMode::BookView;
        if (IsBookView(ctrl->GetDisplayMode())) {
            newMode = DisplayMode::Facing;
        }
        SwitchToDisplayMode(win, newMode, true);

        if (forward && currPage >= ctrl->CurrentPageNo() && (currPage > 1 || newMode == DisplayMode::BookView)) {
            ctrl->GoToNextPage();
        } else if (!forward && currPage <= ctrl->CurrentPageNo()) {
            win->ctrl->GoToPrevPage();
        }
    } else if (false && !isSinglePage) {
        // "e-book view": flip a single page
        bool forward = !IsShiftPressed();
        int nextPage = ctrl->CurrentPageNo() + (forward ? 1 : -1);
        if (ctrl->ValidPageNo(nextPage)) {
            ctrl->GoToPage(nextPage, false);
        }
    } else if (win->presentation) {
        win->ChangePresentationMode(PM_BLACK_SCREEN);
    }
}

static void AddUniquePageNo(Vec<int>& v, int pageNo) {
    for (auto n : v) {
        if (n == pageNo) {
            return;
        }
    }
    v.Append(pageNo);
}

// create one or more annotations from current selection
// returns last created annotations
static Annotation* MakeAnnotationsFromSelection(WindowTab* tab, AnnotCreateArgs* args, bool useRememberedStyle = true,
                                                const COLORREF* forceColor = nullptr) {
    // converts current selection to annotation (or back to regular text
    // if it's already an annotation)
    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return nullptr;
    }
    auto engine = dm->GetEngine();
    bool supportsAnnots = EngineSupportsAnnotations(engine);
    MainWindow* win = tab->win;
    bool ok = supportsAnnots && win->showSelection && tab->selectionOnPage;
    if (!ok) {
        return nullptr;
    }

    Vec<SelectionOnPage>* s = tab->selectionOnPage;
    Vec<int> pageNos;
    for (auto& sel : *s) {
        int pageNo = sel.pageNo;
        if (!dm->ValidPageNo(pageNo)) {
            continue;
        }
        AddUniquePageNo(pageNos, pageNo);
    }
    if (pageNos.empty()) {
        return 0;
    }

    if (args->setContentToSelection) {
        bool isTextOnlySelection = false;
        args->content = GetSelectedTextTemp(tab, "\r\n", isTextOnlySelection);
    }

    struct CreatedMarkup {
        int pageNo = 0;
        Annotation* annot = nullptr;
    };
    Vec<CreatedMarkup> created;
    for (auto pageNo : pageNos) {
        Vec<RectF> rects;
        for (auto& sel : *s) {
            if (pageNo != sel.pageNo) {
                continue;
            }
            rects.Append(sel.rect);
        }
        if (args->annotType == AnnotationType::Highlight && dm->textSelection->result.len > 0) {
            PreparePdfHighlightRects(rects, engine, pageNo, PageHasVerticalGlyphLayout(engine, pageNo));
        }
        if (dm->textSelection->result.len > 0 && !EngineMupdfPageUsesOcrText(engine, pageNo) &&
            !PageHasVerticalGlyphLayout(engine, pageNo)) {
            PreparePdfNativeLineRects(rects, args->annotType, engine, pageNo);
        }
        if ((args->annotType == AnnotationType::Underline || args->annotType == AnnotationType::Squiggly) &&
            dm->textSelection->result.len > 0 && EngineMupdfPageUsesOcrText(engine, pageNo)) {
            PreparePdfOcrUnderlineRects(rects, engine, pageNo, PageHasVerticalGlyphLayout(engine, pageNo),
                                        args->annotType == AnnotationType::Squiggly);
        }
        Annotation* annot = EngineMupdfCreateAnnotation(engine, pageNo, PointF{}, args);
        if (!annot) {
            // TODO: leaking if created annots before
            return nullptr;
        }
        SetQuadPointsAsRect(annot, rects, dm->textSelection->result.len > 0);
        if (useRememberedStyle) {
            ApplyRememberedPdfDrawStyle(annot);
        }
        // An explicit swatch wins over the type's last color, then becomes that last color.
        if (forceColor) {
            ForceAnnotationColor(annot, *forceColor);
        }
        RememberPdfDrawStyle(annot);
        annot->bounds = GetBounds(annot);
        created.Append(CreatedMarkup{pageNo, annot});
    }
    UpdateAnnotationsList(tab->editAnnotsWindow);

    // copy selection to clipboard so that user can use Ctrl-V to set contents
    if (args->copyToClipboard) {
        CopySelectionToClipboard(win);
    }
    // Drop the blue selection before the first paint, the way EPUB markup does.
    // Drawing the bright mark on top of the selection and then wiping the blue
    // blends the two colors for a frame.
    DeleteOldSelectionInfo(win, true);
    ToolbarUpdateStateForWindow(win, true);
    Annotation* annot = nullptr;
    for (auto& item : created) {
        annot = item.annot;
        MainWindowRerenderAnnotationChange(win, item.pageNo, IsPdfTextMarkupAnnotation(annot) ? annot : nullptr);
    }
    return annot;
}

static void ToggleCursorPositionInDoc(MainWindow* win) {
    // "cursor position" tip: make figuring out the current
    // cursor position in cm/in/pt possible (for exact layouting)
    if (!win->AsFixed()) {
        return;
    }
    auto notif = GetNotificationForGroup(win->hwndCanvas, kNotifCursorPos);
    if (!notif) {
        NotificationCreateArgs args;
        args.hwndParent = win->hwndCanvas;
        args.groupId = kNotifCursorPos;
        args.shrinkLimit = 0.7f;
        args.timeoutMs = 0;
        notif = ShowNotification(args);
        cursorPosUnit = MeasurementUnit::pt;
    } else {
        switch (cursorPosUnit) {
            case MeasurementUnit::pt:
                cursorPosUnit = MeasurementUnit::mm;
                break;
            case MeasurementUnit::mm:
                cursorPosUnit = MeasurementUnit::in;
                break;
            case MeasurementUnit::in:
                cursorPosUnit = MeasurementUnit::pt;
                RemoveNotificationsForGroup(win->hwndCanvas, kNotifCursorPos);
                return;
            default:
                ReportIf(true);
        }
    }
    Point pt = HwndGetCursorPos(win->hwndCanvas);
    UpdateCursorPositionHelper(win, pt, notif);
}

static void FrameOnChar(MainWindow* win, WPARAM key, LPARAM info = 0) {
    if (PM_BLACK_SCREEN == win->presentation || PM_WHITE_SCREEN == win->presentation) {
        win->ChangePresentationMode(PM_ENABLED);
        return;
    }

    bool isCtrl = IsCtrlPressed();
    bool isAlt = IsAltPressed();

    if (key >= 0x100 && info && !isCtrl && !isAlt) {
        // determine the intended keypress by scan code for non-Latin keyboard layouts
        uint vk = MapVirtualKeyW((info >> 16) & 0xFF, MAPVK_VSC_TO_VK);
        if ('A' <= vk && vk <= 'Z') {
            key = vk;
        }
    }

    switch (key) {
        case VK_ESCAPE:
            OnFrameKeyEsc(win);
            return;
        case VK_TAB:
            AdvanceFocus(win);
            break;
    }

    if (!win->IsDocLoaded()) {
        return;
    }

    if (IsCharUpperW((WCHAR)key)) {
        key = (WPARAM)SingleCharLowerW((WCHAR)key);
    }

    DocController* ctrl = win->ctrl;

    switch (key) {
        // per https://en.wikipedia.org/wiki/Keyboard_layout
        // almost all keyboard layouts allow to press either
        // '+' or '=' unshifted (and one of them is also often
        // close to '-'); the other two alternatives are for
        // the major exception: the two Swiss layouts
        case '+':
        case '=':
        case 0xE0:
        case 0xE4: {
            HwndSendCommand(win->hwndFrame, CmdZoomIn);
        } break;
        case '-': {
            HwndSendCommand(win->hwndFrame, CmdZoomOut);
        } break;
        case '/':
            if (!gIsDivideKeyDown) {
                FindFirst(win);
            }
            gIsDivideKeyDown = false;
            break;
        case 'b':
            OnFrameKeyB(win);
            break;
    }
}

static bool FrameOnSysChar(MainWindow* win, WPARAM key) {
    // use Alt+1 to Alt+8 for selecting the first 8 tabs and Alt+9 for the last tab
    if (win->tabsVisible && ('1' <= key && key <= '9')) {
        TabsSelect(win, key < '9' ? (int)(key - '1') : win->TabCount() - 1);
        return true;
    }
    // Alt + Space opens a sys menu
    if (key == ' ') {
        OpenSystemMenu(win);
        return true;
    }
    return false;
}

bool IsSidebarSplitterLiveDrag() {
    return gSidebarSplitterWrapSuspended;
}

bool IsSidebarSplitterHit(MainWindow* win, HWND sourceHwnd, POINT pt) {
    if (!win || !win->sidebarSplitter || !win->sidebarSplitter->hwnd || !IsWindowEnabled(win->hwndFrame) ||
        GetAncestor(sourceHwnd, GA_ROOT) != win->hwndFrame) {
        return false;
    }
    RECT rc{};
    GetWindowRect(win->sidebarSplitter->hwnd, &rc);
    // A small logical tolerance helps grab the one-pixel line. Cursor artwork
    // is not a hit target: accessibility cursor sizes can make it very wide.
    int reach = DpiScale(win->hwndFrame, 2);
    if (pt.y < rc.top || pt.y >= rc.bottom || pt.x < rc.left - reach || pt.x >= rc.right + reach) {
        return false;
    }
    if (PtInRect(&rc, pt)) {
        return true;
    }
    HWND tree = win->tocTreeView ? win->tocTreeView->hwnd : nullptr;
    HWND fav = win->favTreeView ? win->favTreeView->hwnd : nullptr;
    HWND bodies[] = {tree, fav, win->hwndSidebarThumbs, win->hwndCanvas};
    // Never borrow the native scrollbars' nonclient pixels for resizing.
    for (HWND body : bodies) {
        if (!body || !(GetWindowLongW(body, GWL_STYLE) & WS_VISIBLE)) {
            continue;
        }
        RECT outer{}, client{};
        GetWindowRect(body, &outer);
        GetClientRect(body, &client);
        MapWindowPoints(body, HWND_DESKTOP, (POINT*)&client, 2);
        if (PtInRect(&outer, pt) && !PtInRect(&client, pt)) {
            return false;
        }
    }
    // Header buttons, search edits, calibration controls and embedded editors
    // own their pixels, even when flush against the divider.
    if (win->hwndTocBox) {
        POINT local = pt;
        ScreenToClient(win->hwndTocBox, &local);
        RECT toc{};
        GetClientRect(win->hwndTocBox, &toc);
        if (PtInRect(&toc, local)) {
            if (TocCalibBarVisible(win) && local.y >= toc.bottom - TocCalibBarDy(win)) {
                return false;
            }
            HWND child = ChildWindowFromPointEx(win->hwndTocBox, local, CWP_SKIPINVISIBLE);
            if (child && child != win->hwndTocBox && child != tree && child != fav && child != win->hwndSidebarThumbs) {
                return false;
            }
        }
    }
    return sourceHwnd == win->hwndFrame || sourceHwnd == win->hwndTocBox || sourceHwnd == win->hwndCanvas ||
           sourceHwnd == tree || sourceHwnd == fav || sourceHwnd == win->hwndSidebarThumbs ||
           sourceHwnd == win->sidebarSplitter->hwnd;
}

bool HandleSidebarSplitterHit(MainWindow* win, HWND sourceHwnd, UINT msg, LPARAM lp) {
    if (!win || !win->sidebarSplitter || !win->sidebarSplitter->hwnd || !IsWindowVisible(win->sidebarSplitter->hwnd)) {
        return false;
    }
    // Owned dialogs can resolve to this MainWindow too. Only intercept mouse
    // messages from the frame itself or its child controls, never its popups.
    if (!IsWindowEnabled(win->hwndFrame) || GetAncestor(sourceHwnd, GA_ROOT) != win->hwndFrame) {
        return false;
    }
    POINT pt{};
    if (msg == WM_LBUTTONDOWN || msg == WM_MOUSEMOVE) {
        pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(sourceHwnd, &pt);
    } else if (msg == WM_NCLBUTTONDOWN || msg == WM_NCMOUSEMOVE) {
        pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    } else {
        GetCursorPos(&pt);
    }
    static HWND cursorOwner = nullptr;
    if (!IsSidebarSplitterHit(win, sourceHwnd, pt)) {
        if (cursorOwner && GetCapture() != cursorOwner) {
            // Some custom header controls have no class cursor. Leaving a
            // virtual hit strip must not leave the resize cursor stuck there.
            if (GetCursor() == LoadCursorW(nullptr, IDC_SIZEWE)) {
                SetCursorCached(IDC_ARROW);
            }
            cursorOwner = nullptr;
        }
        return false;
    }
    cursorOwner = win->sidebarSplitter->hwnd;
    SetCursorCached(IDC_SIZEWE);
    if (msg == WM_LBUTTONDOWN || msg == WM_NCLBUTTONDOWN) {
        ScreenToClient(win->sidebarSplitter->hwnd, &pt);
        SendMessageW(win->sidebarSplitter->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(pt.x, pt.y));
        // A synthetic child-window button message does not make the normal
        // mouse dispatcher transfer capture ownership for us. Do it
        // explicitly after routing the synthetic click, so every following
        // move reaches Splitter::WndProc and
        // enters the existing live-drag (scrollbar-hide/coalesced-paint) path.
        SetCapture(win->sidebarSplitter->hwnd);
        return GetCapture() == win->sidebarSplitter->hwnd;
    }
    return true;
}

void SetSidebarColumnDx(MainWindow* win, int dx) {
    if (!win || !win->hwndFrame || dx <= 0) {
        return;
    }
    Rect rFrame = ClientRect(win->hwndFrame);
    int minDx = SidebarColumnMinDx(win);
    int maxDx = std::max(minDx, rFrame.dx / 2);
    int requested = dx;
    dx = limitValue(dx, minDx, maxDx);
    if (win->sidebarWidthIsAi) {
        // A narrow frame clamps the column. Don't remember that clamp as the AI width.
        if (requested <= maxDx) {
            win->aiSidebarDx = dx;
        }
    } else {
        gGlobalPrefs->sidebarDx = dx;
        win->plainSidebarDx = dx;
    }
    RelayoutFrame(win, false, dx);
}

// Bookmarks and AI can remember different widths after the user drags the
// splitter. Switching into AI must not invent a wider default — keep the
// current column until AI has been sized in this session.
static void SyncSidebarColumnWidth(MainWindow* win) {
    if (!win || !win->hwndTocBox || !win->hwndFrame || !win->tocVisible) {
        return;
    }
    bool ai = CurrentSidebarView(win) == SidebarView::Ai;
    if (ai == win->sidebarWidthIsAi) {
        return;
    }
    int cur = ClientRect(win->hwndTocBox).dx;
    if (win->sidebarWidthIsAi && cur > 0) {
        win->aiSidebarDx = cur;
    }
    if (!win->sidebarWidthIsAi && cur > 0) {
        win->plainSidebarDx = cur;
    }
    win->sidebarWidthIsAi = ai;
    int want = 0;
    if (ai) {
        want = win->aiSidebarDx > 0 ? win->aiSidebarDx : cur;
    } else {
        want = win->plainSidebarDx > 0 ? win->plainSidebarDx : gGlobalPrefs->sidebarDx;
    }
    if (want > 0 && want != cur) {
        SetSidebarColumnDx(win, want);
    }
}

void EnsureSidebarDxAtLeast(MainWindow* win, int minDx) {
    if (!win || !win->hwndTocBox || !win->hwndFrame || minDx <= 0) {
        return;
    }
    Rect rFrame = ClientRect(win->hwndFrame);
    Rect rToc = ClientRect(win->hwndTocBox);
    int maxDx = std::max(minDx, rFrame.dx / 2);
    if (rToc.dx >= minDx) {
        return;
    }
    int dx = limitValue(minDx, kSidebarMinDx, maxDx);
    gGlobalPrefs->sidebarDx = dx;
    RelayoutFrame(win, false, dx);
}

// TOC drag perf profiling (SUMATRA_TOC_DRAG_LOG=1): aggregate relayout
// timings across one splitter drag, logged once at drag end. Cheap QPC reads
// per move; also feeds the synthetic drag bench (SUMATRA_TOC_DRAG_BENCH).
struct TocDragPerf {
    int moves = 0;
    double relayoutMs = 0;
    double maxRelayoutMs = 0;
};
static TocDragPerf gTocDragPerf;
static int gTocDragStartDx = -1;
static int gTocDragLastDx = -1;

static bool TocDragLogEnabled() {
    static int cached = -1;
    if (cached < 0) {
        cached = (GetEnvironmentVariableA("SUMATRA_TOC_DRAG_LOG", nullptr, 0) > 0 ||
                  GetEnvironmentVariableA("SUMATRA_TOC_DRAG_BENCH", nullptr, 0) > 0)
                     ? 1
                     : 0;
    }
    return cached != 0;
}

static double TocDragQpcMs(LARGE_INTEGER from, LARGE_INTEGER to) {
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    return (double)(to.QuadPart - from.QuadPart) * 1000.0 / (double)freq.QuadPart;
}

static void TocDragLogSummary(int dxStart, int dxEnd, bool sbarVisible) {
    if (!TocDragLogEnabled() || gTocDragPerf.moves == 0) {
        return;
    }
    int n = gTocDragPerf.moves;
    logfa("TOC-DRAG moves=%d dx=%d->%d sbar=%d relayout avg=%.2fms max=%.2fms", n, dxStart, dxEnd, sbarVisible ? 1 : 0,
          gTocDragPerf.relayoutMs / n, gTocDragPerf.maxRelayoutMs);
}

// Mouse input can arrive much faster than a full document relayout and paint.
// Keep only the newest requested width and let the message queue perform at
// most one resize per pump iteration. This mirrors upstream's
// ScheduleUiUpdate() splitter path without pulling in its larger UI-state
// refactor.
static void ScheduleSidebarRelayout(MainWindow* win, int sidebarDx) {
    win->pendingSidebarDx = sidebarDx;
    if (win->sidebarRelayoutPending) {
        return;
    }
    win->sidebarRelayoutPending = true;
    // Coalesce the mouse flood. RelayoutFrame only moves windows during this
    // drag; the expensive document layout still happens once on mouse-up.
    PostMessageW(win->hwndFrame, WM_SIDEBAR_RELAYOUT, 0, 0);
}

// Frame client area above the sidebar column: caption, tabs and toolbar.
static Rect SidebarDragChromeRect(MainWindow* win) {
    Rect frame = ClientRect(win->hwndFrame);
    Rect toc = MapRectToWindow(WindowRect(win->hwndTocBox), HWND_DESKTOP, win->hwndFrame);
    return Rect(frame.x, frame.y, frame.dx, std::max(0, toc.y - frame.y));
}

static void RunScheduledSidebarRelayout(MainWindow* win) {
    if (!win || !win->sidebarRelayoutPending) {
        return;
    }
    int sidebarDx = win->pendingSidebarDx;
    win->sidebarRelayoutPending = false;
    win->pendingSidebarDx = -1;
    if (!gSidebarSplitterWrapSuspended || sidebarDx <= 0) {
        return;
    }
    if (sidebarDx == ClientRect(win->hwndTocBox).dx) {
        return;
    }
    Rect oldHairline = GetToolbarContentHairlineRect(win);
    RelayoutFrame(win, false, sidebarDx);

    HWND sidebarBoxes[] = {win->hwndTocBox, win->hwndFavBox};
    Rect area = MapRectToWindow(WindowRect(win->hwndCanvas), HWND_DESKTOP, win->hwndFrame);
    for (HWND box : sidebarBoxes) {
        if (box && IsWindowVisible(box)) {
            area = area.Union(MapRectToWindow(WindowRect(box), HWND_DESKTOP, win->hwndFrame));
        }
    }
    RECT rc = ToRECT(area);
    RedrawWindow(win->hwndFrame, &rc, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    // The caption, tabs and toolbar keep their geometry; they are repainted
    // once when the drag finishes instead of on every step. The toolbar
    // window reaches below the rebar, into the area invalidated above.
    RECT chrome = ToRECT(SidebarDragChromeRect(win));
    RedrawWindow(win->hwndFrame, &chrome, nullptr, RDW_VALIDATE | RDW_ALLCHILDREN);
    if (win->hwndReBar) {
        RedrawWindow(win->hwndReBar, nullptr, nullptr, RDW_VALIDATE | RDW_ALLCHILDREN);
    }
    // The frame owns the one-pixel row below the rebar. Invalidate it
    // after validating the rest of the chrome so the old left edge erases.
    Rect hairline = oldHairline.Union(GetToolbarContentHairlineRect(win));
    if (!hairline.IsEmpty()) {
        RECT line = ToRECT(hairline);
        InvalidateRect(win->hwndFrame, &line, TRUE);
    }

    // Each child reaches the screen as soon as it has painted, so a composition
    // can land in the middle of this step. The trees take far longer to draw
    // than everything else: render them first so that the paint pass below
    // only copies pixels. Then paint the sidebar, whose header buttons and
    // scrollbar must stay with the splitter, followed by the splitter and
    // finally the canvas, starting right after a composition.
    for (TreeView* tv : {win->tocTreeView, win->favTreeView}) {
        if (tv && tv->hwnd && IsWindowVisible(tv->hwnd)) {
            CustomTreeViewPrerender(tv->hwnd);
        }
    }
    dwm::Flush();
    for (HWND box : sidebarBoxes) {
        if (box && IsWindowVisible(box)) {
            RedrawWindow(box, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
        }
    }
    UpdateWindow(win->sidebarSplitter->hwnd);
    RedrawWindow(win->hwndFrame, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
}

// SUMATRA_COPY_BENCH=<file> automation: select all text, run it through the
// copy path (paragraph merging per settings), write the UTF-8 result to the
// file and quit. Dispatched from the message loop after the document layout.
static void RunCopyBench(MainWindow* win) {
    if (!win || !gCopyBenchOutPath) {
        return;
    }
    static bool gCopyBenchDone = false;
    if (gCopyBenchDone) {
        return;
    }
    gCopyBenchDone = true;
    OnSelectAll(win);
    bool isTextOnlySelection = false;
    WindowTab* tab = win->CurrentTab();
    TempStr selText = tab ? GetSelectedTextTemp(tab, "\r\n", isTextOnlySelection, true) : nullptr;
    if (selText) {
        file::WriteFile(gCopyBenchOutPath, selText);
        str::Free(selText);
    }
    PostMessageW(win->hwndFrame, WM_CLOSE, 0, 0);
}

static void OnSidebarSplitterMove(Splitter::MoveEvent* ev) {
    Splitter* splitter = ev->w;
    HWND hwnd = splitter->hwnd;
    MainWindow* win = FindMainWindowByHwnd(hwnd);

    Point pcur = HwndGetCursorPos(win->hwndFrame);
    int sidebarDx = pcur.x - splitter->grabOffsetX;

    // make sure to keep this in sync with the calculations in RelayoutFrame
    // note: without the min/max(..., rToc.dx), the sidebar will be
    //       stuck at its width if it accidentally got too wide or too narrow
    Rect rFrame = ClientRect(win->hwndFrame);
    Rect rToc = ClientRect(win->hwndTocBox);
    int minDx = SidebarColumnMinDx(win);
    if (CurrentSidebarView(win) == SidebarView::Bookmarks && TocCalibIsActive(win) && win->tocTreeView &&
        win->tocTreeView->hwnd) {
        // Keep printed/pdf fields + title readable while calibrating.
        minDx = std::max(minDx, TocCalibPreferredSidebarDx(win->tocTreeView->hwnd));
    }
    int maxDx = std::max(rFrame.dx / 2, rToc.dx);
    bool inRange = sidebarDx >= minDx && sidebarDx <= maxDx;
    if (!inRange) {
        ev->resizeAllowed = false;
    }

    if (!ev->finishedDragging) {
        sidebarDx = limitValue(sidebarDx, minDx, maxDx);
        if (sidebarDx == rToc.dx && !gSidebarSplitterWrapSuspended) {
            return;
        }
        if (!gSidebarSplitterWrapSuspended) {
            // Native sidebar scrollbars are non-client pixels and leave
            // trails when their window moves rapidly. Hide them for the whole
            // width drag; the splitter remains visible as the resize cue.
            SetSidebarScrollbarMasksVisible(win, true);
            gSidebarWidthDragScrollbarsHidden = true;
            SuspendTreeWrapLiveResizeForWindow(win);
            gSidebarSplitterWrapSuspended = true;
            gTocDragPerf = {};
            gTocDragStartDx = rToc.dx;
        }
        if (win->sidebarWidthIsAi) {
            win->aiSidebarDx = sidebarDx;
        } else {
            gGlobalPrefs->sidebarDx = sidebarDx;
            win->plainSidebarDx = sidebarDx;
        }
        ScheduleSidebarRelayout(win, sidebarDx);
        return;
    }

    // Drag finished. Must always finalize, even when the cursor released out
    // of range: at max sidebar width the cursor sits on the splitter bar,
    // which is kSplitterDx px to the RIGHT of the toc edge, so sidebarDx is
    // legitimately > maxDx here. Skipping the finalization leaves the layout
    // at the last in-range mouse position (and stale TOC wrap heights).
    int finalDx = limitValue(sidebarDx, minDx, maxDx);
    if (win->sidebarWidthIsAi) {
        win->aiSidebarDx = finalDx;
    } else {
        gGlobalPrefs->sidebarDx = finalDx;
        win->plainSidebarDx = finalDx;
    }
    if (gSidebarSplitterWrapSuspended) {
        // Supersede any queued intermediate width. The posted message becomes
        // a harmless no-op after this synchronous final pass.
        win->sidebarRelayoutPending = false;
        win->pendingSidebarDx = -1;
        bool sbarWasVisible = win->tocTreeView && WindowHasVisibleVScrollbar(win->tocTreeView->hwnd);
        TocDragLogSummary(gTocDragStartDx, gTocDragLastDx, sbarWasVisible);
        // Final pass keeps live-drag semantics: RelayoutFrame must not send
        // WM_SETREDRAW to the frame, because DefWindowProc implements that
        // message on a top-level window by clearing WS_VISIBLE, which makes
        // Explorer drop the taskbar button (~1s) even though the window keeps
        // painting on screen.
        RelayoutFrame(win, false, finalDx);
        gSidebarSplitterWrapSuspended = false;
        UpdateOverlayScrollbarPositions(win);
        win->UpdateCanvasSize();
        ResumeTreeWrapLiveResizeAndFlush(win);
        if (gSidebarWidthDragScrollbarsHidden) {
            gSidebarWidthDragScrollbarsHidden = false;
            SetSidebarScrollbarMasksVisible(win, false);
        }
        RedrawWindow(win->hwndTocBox, nullptr, nullptr,
                     RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
        RedrawWindow(win->sidebarSplitter->hwnd, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW);
        RECT chrome = ToRECT(SidebarDragChromeRect(win));
        RedrawWindow(win->hwndFrame, &chrome, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
    } else {
        RelayoutFrame(win, false, finalDx);
        // Click without move: still ensure heights match final width.
        FlushTocTreeWrapHeights(win);
        FlushFavTreeWrapHeights(win);
    }
}

static void OnFavSplitterMove(Splitter::MoveEvent* ev) {
    Splitter* splitter = ev->w;
    HWND hwnd = splitter->hwnd;
    MainWindow* win = FindMainWindowByHwnd(hwnd);

    Point pcur = HwndGetCursorPos(win->hwndCanvas);
    int tocDy = pcur.y; // without splitter

    // make sure to keep this in sync with the calculations in RelayoutFrame
    Rect rFrame = ClientRect(win->hwndFrame);
    Rect rToc = ClientRect(win->hwndTocBox);
    ReportIf(rToc.dx != ClientRect(win->hwndFavBox).dx);
    int minDy = std::min(kTocMinDy, rToc.dy);
    int maxDy = std::max(rFrame.dy - kTocMinDy, rToc.dy);
    bool inRange = tocDy >= minDy && tocDy <= maxDy;
    if (!inRange) {
        ev->resizeAllowed = false;
    }
    if (!ev->finishedDragging) {
        if (!inRange) {
            // out of range mid-drag: keep the last valid layout
            return;
        }
        gGlobalPrefs->tocDy = tocDy;
        if (!gSidebarSplitterWrapSuspended) {
            SuspendTreeWrapLiveResizeForWindow(win);
            gSidebarSplitterWrapSuspended = true;
        }
        RelayoutFrame(win, false, rToc.dx);
        return;
    }
    // Drag finished. Must always finalize, even when the cursor released out
    // of range (same issue as the sidebar splitter: the cursor rests on the
    // splitter bar, just outside the valid toc range).
    gGlobalPrefs->tocDy = limitValue(tocDy, minDy, maxDy);
    if (gSidebarSplitterWrapSuspended) {
        // Same as the sidebar splitter: keep live-drag semantics for the final
        // pass so the frame never receives WM_SETREDRAW (it clears WS_VISIBLE
        // on a top-level window and makes Explorer drop the taskbar button).
        RelayoutFrame(win, false, rToc.dx);
        gSidebarSplitterWrapSuspended = false;
        UpdateOverlayScrollbarPositions(win);
        win->UpdateCanvasSize();
        ResumeTreeWrapLiveResizeAndFlush(win);
    } else {
        RelayoutFrame(win, false, rToc.dx);
        FlushTocTreeWrapHeights(win);
        FlushFavTreeWrapHeights(win);
    }
}

// Synthetic splitter-drag benchmark (SUMATRA_TOC_DRAG_BENCH="totalPx,stepPx";
// implies logging): drives the exact live-drag code path (RelayoutFrame) with
// synthetic widths once after a document's TOC loads, to A/B measure
// scrollbar vs. no-scrollbar cost without real mouse input.
static void MaybeRunTocDragBench(MainWindow* win) {
    static bool done = false;
    if (done || !win || !win->tocLoaded || !win->tocVisible || !win->tocTreeView) {
        return;
    }
    char buf[64] = {0};
    if (GetEnvironmentVariableA("SUMATRA_TOC_DRAG_BENCH", buf, dimof(buf)) == 0) {
        return;
    }
    done = true;
    int totalPx = atoi(buf);
    char* comma = strchr(buf, ',');
    int stepPx = comma ? atoi(comma + 1) : 8;
    if (totalPx <= 0 || stepPx <= 0) {
        return;
    }
    char expandBuf[8] = {0};
    bool expandAll = GetEnvironmentVariableA("SUMATRA_TOC_DRAG_EXPAND", expandBuf, dimof(expandBuf)) > 0;
    if (expandAll) {
        // CASE B: expanded tree => many items + native scrollbar visible
        win->tocTreeView->ExpandAll();
    }
    // The bench fires right after the TOC loads, which is often before the
    // async first-page renders finish. Without a wait the drag exercises the
    // frozen-paint path over an empty (background-only) buffer and the frames
    // look blank even though the fix works. Wait (default 3s), then pump
    // messages so completed renders paint into the buffer before dragging.
    char delayBuf[32] = {0};
    int delayMs = 3000;
    if (GetEnvironmentVariableA("SUMATRA_TOC_DRAG_DELAY_MS", delayBuf, dimof(delayBuf)) > 0) {
        delayMs = atoi(delayBuf);
    }
    if (delayMs > 0) {
        logfa("TOC-DRAG-BENCH wait %d ms for first render", delayMs);
        Sleep(delayMs);
        ULONGLONG until = GetTickCount64() + 1500;
        MSG delayMsg;
        while (GetTickCount64() < until) {
            while (PeekMessageW(&delayMsg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&delayMsg);
                DispatchMessageW(&delayMsg);
            }
            Sleep(30);
        }
    }
    logfa("TOC-DRAG-BENCH begin sbar=%d expand=%d dx0=%d", WindowHasVisibleVScrollbar(win->tocTreeView->hwnd) ? 1 : 0,
          expandAll ? 1 : 0, WindowRect(win->hwndTocBox).dx);
    for (int pass = 0; pass < 2; pass++) {
        // pass 0: grow by totalPx, pass 1: shrink back
        int dir = (pass == 0) ? 1 : -1;
        int dx0 = WindowRect(win->hwndTocBox).dx;
        gTocDragPerf = {};
        gTocDragStartDx = dx0;
        gTocDragLastDx = dx0;
        SuspendTreeWrapLiveResizeForWindow(win);
        gSidebarSplitterWrapSuspended = true;
        SetSidebarScrollbarMasksVisible(win, true);
        int target = dx0 + dir * totalPx;
        int dx = dx0;
        while (true) {
            int next = dx + dir * stepPx;
            bool last = (dir > 0) ? (next >= target) : (next <= target);
            if (last) {
                next = target;
            }
            dx = next;
            LARGE_INTEGER t0;
            QueryPerformanceCounter(&t0);
            RelayoutFrame(win, false, dx);
            LARGE_INTEGER t1;
            QueryPerformanceCounter(&t1);
            gTocDragPerf.moves++;
            double ms = TocDragQpcMs(t0, t1);
            gTocDragPerf.relayoutMs += ms;
            if (ms > gTocDragPerf.maxRelayoutMs) {
                gTocDragPerf.maxRelayoutMs = ms;
            }
            gTocDragLastDx = dx;
            // pump pending messages between synthetic moves so WM_PAINT /
            // WM_SIZE are processed like during a real drag
            MSG benchMsg;
            while (PeekMessageW(&benchMsg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&benchMsg);
                DispatchMessageW(&benchMsg);
            }
            if (last) {
                break;
            }
        }
        bool sbar = WindowHasVisibleVScrollbar(win->tocTreeView->hwnd);
        TocDragLogSummary(gTocDragStartDx, gTocDragLastDx, sbar);
        // finalize exactly like a real drag end
        gSidebarSplitterWrapSuspended = false;
        RelayoutFrame(win, false, dx);
        win->UpdateCanvasSize();
        ResumeTreeWrapLiveResizeAndFlush(win);
        SetSidebarScrollbarMasksVisible(win, false);
    }
    logfa("TOC-DRAG-BENCH end");
}

static void DeferredReloadTocTree(MainWindow* win) {
    if (!IsMainWindowValid(win) || win->isBeingClosed || !win->ctrl || !win->tocVisible) return;
    LoadTocTree(win);
    // Chapter counting and font reload rebuild the tree from the top. Put the
    // current chapter back in view; LoadTocTree clears the last synced page.
    if (win->tocLoaded && win->ctrl) {
        UpdateTocSelection(win, win->ctrl->CurrentPageNo());
    }
}

static void DeferredLoadTocTree(MainWindow* win) {
    if (!IsMainWindowValid(win) || win->isBeingClosed) {
        return;
    }
    if (!win->tocVisible || win->tocLoaded) {
        return;
    }
    // Posted uitasks run before WM_PAINT. Paint the page and the sidebar
    // paper first. Otherwise a large GetToc() leaves the sidebar showing the
    // previous full-width page (a clipped ghost).
    if (win->hwndCanvas) {
        UpdateWindow(win->hwndCanvas);
    }
    if (win->hwndTocBox) {
        UpdateWindow(win->hwndTocBox);
    }
    WindowTab* tab = win->CurrentTab();
    EngineBase* engine = tab ? tab->GetEngine() : nullptr;
    TocTree* cached = engine ? engine->PeekCachedToc() : nullptr;
    // GetToc() on a stale MuPDF engine deletes the tree currToc still aliases.
    // Compare the published cache instead of rebuilding it.
    if (tab && engine && engine->kind == kindEngineMupdf && tab->currToc && tab->currToc != cached) {
        tab->currToc = nullptr;
    }
    if (tab && tab->currToc && cached && tab->currToc == cached) {
        RestoreTocTreeForTab(win);
    } else {
        LoadTocTree(win);
    }
    if (win->tocLoaded && win->ctrl) {
        UpdateTocSelection(win, win->ctrl->CurrentPageNo());
        RefreshSidebarDpiFonts(win);
    }
    UpdateTocFilterForDocumentLoading(win);
    MaybeRunTocDragBench(win);
    RaiseDocumentLoadingNotification(win->hwndFrame, win->hwndCanvas);
    if (IsFindUIVisible(win)) {
        RefreshFindSearchBlockedStatus(win);
    }
}

void SetSidebarVisibility(MainWindow* win, bool tocVisible, bool showFavorites, bool relayout) {
    if (gPluginMode || !CanAccessDisk()) {
        showFavorites = false;
    }

    if (!win->IsDocLoaded()) {
        tocVisible = false;
        showFavorites = false;
    }

    if (PM_BLACK_SCREEN == win->presentation || PM_WHITE_SCREEN == win->presentation) {
        tocVisible = false;
        showFavorites = false;
    }

    bool column = tocVisible || showFavorites;
    WindowTab* tab = win->CurrentTab();
    if (column && tab) {
        if (showFavorites && !tocVisible) {
            tab->sidebarView = (int)SidebarView::Favorites;
        }
        SidebarView view = FallbackSidebarView(win, (SidebarView)tab->sidebarView);
        if (!SidebarViewAvailable(win, view)) {
            column = false;
        } else {
            tab->sidebarView = (int)view;
        }
    }

    bool bookmarksOn = column && tab && (SidebarView)tab->sidebarView == SidebarView::Bookmarks;
    bool sidebarWasVisible = win->tocVisible;
    if (bookmarksOn && !win->tocLoaded) {
        // Defer TreeView population so the first page can paint before a large
        // bookmark list is inserted. GetToc() is preferably pre-warmed on the
        // load thread (see LoadDocumentAsync); this post only attaches the UI.
        auto fn = MkFunc0<MainWindow>(
            tab && tab->reloadForEbookFontChange ? DeferredReloadTocTree : DeferredLoadTocTree, win);
        uitask::Post(fn, "DeferredLoadToc");
    }

    if (!tab) {
        ReportIf(column);
    } else if (!win->presentation) {
        tab->showToc = column;
    } else if (PM_ENABLED == win->presentation) {
        tab->showTocPresentation = column;
    }
    win->tocVisible = column;
    // Opening the bookmark sidebar should land on the current chapter, even if
    // the tree stayed loaded and the page did not change while it was hidden.
    if (bookmarksOn && !sidebarWasVisible) {
        win->tocLastSyncedPageNo = 0;
    }
    if (column) {
        SyncSidebarColumnWidth(win);
    }

    // Favorites lives in the same column. A true flag here splits the sidebar in two.
    gGlobalPrefs->showFavorites = false;
    bool thumbsOn = column && tab && (SidebarView)tab->sidebarView == SidebarView::Thumbnails;
    bool favsOn = column && tab && (SidebarView)tab->sidebarView == SidebarView::Favorites;
    SetToolbarButtonCheckedState(win, CmdToggleBookmarks, bookmarksOn);
    SetToolbarButtonCheckedState(win, CmdToggleThumbnails, thumbsOn);
    SetToolbarButtonCheckedState(win, CmdFavoriteToggle, favsOn);

    bool focusInToc = win->tocTreeView && HwndIsFocused(win->tocTreeView->hwnd);
    bool focusInFav = win->favTreeView && HwndIsFocused(win->favTreeView->hwnd);
    bool focusInThumbs = win->hwndSidebarThumbs && HwndIsFocused(win->hwndSidebarThumbs);
    if (!column && (focusInToc || focusInFav || focusInThumbs)) {
        HwndSetFocus(win->hwndFrame);
    }

    // Position sidebar/canvas before showing TOC. While loading, the canvas is
    // full-width; showing TOC first leaves it overlapping the canvas (and any
    // loading notification child) until RelayoutFrame shrinks the canvas.
    if (relayout) {
        RelayoutFrame(win, false);
    }

    HwndSetVisibility(win->sidebarSplitter->hwnd, column);
    HwndSetVisibility(win->hwndTocBox, column);
    win->sidebarSplitter->isLive = true;

    HwndSetVisibility(win->favSplitter->hwnd, false);
    HwndSetVisibility(win->hwndFavBox, false);
    win->favSplitter->isLive = false;

    ApplySidebarViewLayout(win);
    // Reaffirm the shell mark only. The topmost/not-topmost switch flashes the taskbar.
    if (win->isFullScreen || win->presentation) {
        MarkShellFullscreenWindow(win->hwndFrame, true);
    }

    if (relayout && column) {
        RedrawWindow(win->hwndTocBox, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
        // Paint the paper now. The bookmark fill is posted and runs before the
        // normal WM_PAINT, so an unpainted sidebar keeps the page pixels.
        if (win->hwndTocBox) {
            UpdateWindow(win->hwndTocBox);
        }
        InvalidateRect(win->sidebarSplitter->hwnd, nullptr, TRUE);
        UpdateTocFilterForDocumentLoading(win);
        if (GetDocumentLoadingNotification(win->hwndFrame, win->hwndCanvas)) {
            RaiseDocumentLoadingNotification(win->hwndFrame, win->hwndCanvas);
        }
    }
}

// if url-encoded s is bigger than a reasonable URL path,
// we don't want to fail but truncate and encode less
static TempStr URLEncodeMayTruncateTemp(const char* s) {
    constexpr int kMaxURLLen = 1500;

    HRESULT hr;
    DWORD diff;
    WCHAR buf[kMaxURLLen + 1]{};
    DWORD flags = URL_ESCAPE_AS_UTF8;
    TempWStr ws = ToWStrTemp(s);
    // we can't predict the length of encoded string so we try
    // with increasingly smaller input strings, from 1500 down to 1000
    int maxLen = kMaxURLLen;
    for (int i = 0; i < 10; i++) {
        if (str::Leni(ws) >= maxLen) {
            ws[maxLen - 1] = 0;
        }
        DWORD cchSizeInOut = kMaxURLLen;
        hr = UrlEscapeW(ws, buf, &cchSizeInOut, flags);
        if (SUCCEEDED(hr)) {
            return ToUtf8Temp(buf);
        }
        // cchSizeInOut involves url-encoded characters
        // we can reduce ws by less characters than that
        // but don't know how many, so we use conservative guess
        diff = cchSizeInOut - kMaxURLLen;
        if (diff > 10) {
            diff = (diff * 2) / 3;
        }
        if ((int)diff >= maxLen) {
            // can't reduce further
            return nullptr;
        }
        maxLen -= diff;
    }
    return nullptr;
}

constexpr const char* kUserLangStr = "${userlang}";
constexpr const char* kSelectionStr = "${selection}";

// https://github.com/sumatrapdfreader/sumatrapdf/issues/4368
// for Google translate tl= arg seems to be ISO-639 lang code
// and we seem to use ISO-3166 country code
// this translates between them but is a heuristic that might be wrong
// https://en.wikipedia.org/wiki/List_of_ISO_3166_country_codes
// https://en.wikipedia.org/wiki/List_of_ISO_639_language_codes

// first entry is value in gLangCodes, second is ISO 639 lang code
// I made it manually by looking at trans_lang.go and
// https://en.wikipedia.org/wiki/List_of_ISO_639_language_codes
// but not fully and it might be incorrect anyway wrt. to other translation websites
static const char* gLangsMap = "am\0hy\0by\0be\0ca-xv\0ca\0cz\0cs\0kr\0ko\0vn\0vi\0cn\0zh-CN\0tw\0zh-TW\0";
static const char* GetISO639LangCodeFromLang(const char* lang) {
    int idx = seqstrings::StrToIdx(gLangsMap, lang);
    if (idx < 0 || idx % 2 != 0) {
        return lang;
    }
    lang = seqstrings::IdxToStr(gLangsMap, idx + 1);
    return lang;
}

static void LaunchBrowserWithSelection(WindowTab* tab, const char* urlPattern) {
    if (!tab || !HasPermission(Perm::InternetAccess) || !HasPermission(Perm::CopySelection)) {
        return;
    }

#if 0 // TODO: get selection from Chm
    if (tab->AsChm()) {
        tab->AsChm()->CopySelection();
        return;
    }
#endif

    // TODO: limit the size of the selection to e.g. 1 kB?
    bool isTextOnlySelectionOut; // if false, a rectangular selection
    TempStr selText = GetSelectedTextTemp(tab, "\n", isTextOnlySelectionOut);
    if (!selText) {
        return;
    }
    TempStr encodedSelection = URLEncodeMayTruncateTemp(selText);
    // ${userLang} and and ${selectin} are typed by user in settings file
    // to be shomewhat resilient against typos, we'll accept a different case
    const char* lang = trans::GetCurrentLangCode();
    if (str::Eq(lang, "kr")) {
        lang = "ko";
    }
    auto contryCode = GetISO639LangCodeFromLang(lang);
    TempStr uri = str::ReplaceNoCaseTemp(urlPattern, kUserLangStr, contryCode);
    uri = str::ReplaceNoCaseTemp(uri, kSelectionStr, encodedSelection);
    LaunchBrowserWithReuse(uri);
}

enum class DoubaoPromptKind {
    Word,
    Sentence,
    Chinese,
};

static bool Utf8DecodeOne(const char*& s, char32_t* cpOut) {
    if (!s || !*s || !cpOut) {
        return false;
    }
    u8 c0 = (u8)s[0];
    if (c0 < 0x80) {
        *cpOut = c0;
        s += 1;
        return true;
    }
    if ((c0 & 0xE0) == 0xC0 && s[1]) {
        *cpOut = ((c0 & 0x1F) << 6) | ((u8)s[1] & 0x3F);
        s += 2;
        return true;
    }
    if ((c0 & 0xF0) == 0xE0 && s[1] && s[2]) {
        *cpOut = ((c0 & 0x0F) << 12) | (((u8)s[1] & 0x3F) << 6) | ((u8)s[2] & 0x3F);
        s += 3;
        return true;
    }
    if ((c0 & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) {
        *cpOut = ((c0 & 0x07) << 18) | (((u8)s[1] & 0x3F) << 12) | (((u8)s[2] & 0x3F) << 6) | ((u8)s[3] & 0x3F);
        s += 4;
        return true;
    }
    *cpOut = c0;
    s += 1;
    return true;
}

static bool IsCjkIdeograph(char32_t cp) {
    return (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0x3400 && cp <= 0x4DBF) || (cp >= 0xF900 && cp <= 0xFAFF);
}

static bool IsLatinLetter(char32_t cp) {
    return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z');
}

static bool SelectionContainsCjk(const char* s) {
    const char* p = s;
    while (p && *p) {
        char32_t cp = 0;
        if (!Utf8DecodeOne(p, &cp)) {
            break;
        }
        if (IsCjkIdeograph(cp)) {
            return true;
        }
    }
    return false;
}

static bool SelectionIsSingleWord(const char* s) {
    if (!s || !*s) {
        return false;
    }
    const char* p = s;
    int letterCount = 0;
    while (*p) {
        if (str::IsWs(*p)) {
            return false;
        }
        char32_t cp = 0;
        if (!Utf8DecodeOne(p, &cp)) {
            break;
        }
        if (cp == '-' || cp == '\'' || cp == '.') {
            continue;
        }
        if (IsLatinLetter(cp)) {
            letterCount++;
            continue;
        }
        return false;
    }
    return letterCount > 0 && letterCount <= 48;
}

static DoubaoPromptKind ClassifyDoubaoSelection(const char* s) {
    char* trimmed = str::Dup(s);
    str::TrimWSInPlace(trimmed, str::TrimOpt::Both);
    defer {
        str::Free(trimmed);
    };
    if (str::IsEmpty(trimmed)) {
        return DoubaoPromptKind::Sentence;
    }
    if (SelectionContainsCjk(trimmed)) {
        return DoubaoPromptKind::Chinese;
    }
    if (SelectionIsSingleWord(trimmed)) {
        return DoubaoPromptKind::Word;
    }
    return DoubaoPromptKind::Sentence;
}

static TempStr BuildDoubaoPromptTemp(const char* selection, DoubaoPromptKind kind) {
    char* trimmed = str::Dup(selection);
    str::TrimWSInPlace(trimmed, str::TrimOpt::Both);
    defer {
        str::Free(trimmed);
    };
    switch (kind) {
        case DoubaoPromptKind::Word:
            return str::FormatTemp("%s\n%s",
                                   _TRA("Please look up this word and give phonetic transcription, "
                                        "pronunciation, definition, examples, and mnemonics:"),
                                   trimmed);
        case DoubaoPromptKind::Chinese:
            return str::FormatTemp("%s\n%s", _TRA("Please explain what the following Chinese text means:"), trimmed);
        case DoubaoPromptKind::Sentence:
            return str::FormatTemp("%s\n%s",
                                   _TRA("Please translate this sentence and analyze its syntax and difficult "
                                        "vocabulary:"),
                                   trimmed);
    }
    return str::FormatTemp("%s", trimmed);
}

static AiChatService ActiveAiChatService() {
    if (!gGlobalPrefs) {
        return AiChatService::Doubao;
    }
    const char* p = gGlobalPrefs->aiChatProvider;
    if (str::EqI(p, "deepseek")) {
        return AiChatService::DeepSeek;
    }
    if (str::EqI(p, "chatgpt")) {
        return AiChatService::ChatGPT;
    }
    return AiChatService::Doubao;
}

static void AnalyzeSelectionWithDoubao(WindowTab* tab) {
    if (!tab || !tab->win || !gGlobalPrefs->enableAskAI || !HasPermission(Perm::InternetAccess) ||
        !HasPermission(Perm::CopySelection)) {
        return;
    }

    bool isTextOnlySelectionOut;
    TempStr selText = GetSelectedTextTemp(tab, "\n", isTextOnlySelectionOut);
    if (!selText) {
        return;
    }

    DisplayModel* dm = tab->AsFixed();
    if (dm && !gDisableDocumentRestrictions && !dm->GetEngine()->AllowsCopyingText()) {
        NotificationCreateArgs args;
        args.hwndParent = tab->win->hwndCanvas;
        args.msg = _TRA("Copying text was denied");
        args.timeoutMs = 3000;
        ShowNotification(args);
        return;
    }

    DoubaoPromptKind kind = ClassifyDoubaoSelection(selText);
    TempStr prompt = BuildDoubaoPromptTemp(selText, kind);
    if (!prompt) {
        return;
    }

    // Prefer in-app API panel when AiToc API is configured; otherwise open web chat.
    AiTocApiConfig cfg;
    cfg.baseUrl = gGlobalPrefs->aiTocApiBaseUrl;
    cfg.key = gGlobalPrefs->aiTocApiKey;
    cfg.model = gGlobalPrefs->aiTocApiModel;
    if (AiTocApiIsConfigured(cfg)) {
        AskAiSelectionInTab(tab->win, tab, selText, prompt);
        return;
    }

    AiChatService service = ActiveAiChatService();
    LaunchAiChatWithPromptAsync(service, prompt);

    NotificationCreateArgs args;
    args.hwndParent = tab->win->hwndCanvas;
    args.msg = _TRA("Question sent to AI.");
    args.timeoutMs = 5000;
    ShowNotification(args);
}

// TODO: rather arbitrary divide of responsibility between this and CopySelectionToClipboard()
static void CopySelectionInTabToClipboard(WindowTab* tab, bool singleParagraph) {
    // Don't break the shortcut for text boxes
    if (!tab || !tab->win) {
        return;
    }
    if (HwndIsFocused(tab->win->hwndFindEdit) || HwndIsFocused(tab->win->hwndPageEdit)) {
        SendMessageW(GetFocus(), WM_COPY, 0, 0);
        return;
    }
    if (!HasPermission(Perm::CopySelection)) {
        return;
    }
    if (tab->AsChm()) {
        tab->AsChm()->CopySelection();
        return;
    }
    if (tab->selectionOnPage) {
        CopySelectionToClipboard(tab->win, singleParagraph);
        DeleteOldSelectionInfo(tab->win, true);
        ScheduleRepaint(tab->win, 0);
        return;
    }
    if (tab->AsFixed()) {
        NotificationCreateArgs args;
        args.hwndParent = tab->win->hwndCanvas;
        args.msg = _TRA("Select content with Ctrl+left mouse button");
        args.timeoutMs = 2000;
        ShowNotification(args);
    }
}

static void OnMenuCustomZoom(MainWindow* win) {
    if (!win->IsDocLoaded()) {
        return;
    }

    float virtZoom = win->ctrl->GetZoomVirtual();
    if (!Dialog_CustomZoom(win->hwndFrame, IsChmTab(win->CurrentTab()), &virtZoom)) {
        return;
    }
    SmartZoom(win, virtZoom, nullptr, true);
}

// this is a directory for not important data, like downloaded symbols
// this directory is the same for installed / portable etc. versions
TempStr GetNotImportantDataDirTemp() {
    TempStr dir = GetSpecialFolderTemp(CSIDL_LOCAL_APPDATA, false);
    if (!dir) {
        return nullptr;
    }
    return path::JoinTemp(dir, "SumatraPDF-data");
}

TempStr GetLogFilePathTemp() {
    TempStr dir = GetNotImportantDataDirTemp();
    if (!dir) {
        return nullptr;
    }
    // TODO: maybe use unique name
    return path::JoinTemp(dir, "sumatra-log.txt");
}

// separate directory for each build number / type
TempStr GetVerDirNameTemp(const char* prefix) {
    auto variant = gIsPreReleaseBuild ? "prerel" : "rel";
    if (gIsDebugBuild) {
        variant = "dbg";
    }
    auto bits = IsProcess64() ? "64" : "32";
    if (IsArmBuild()) {
        bits = "arm64";
    }
    auto ver = CURR_VERSION_STRA; // 3.6.16105 for pre-release,  3.5.2 for release
    // TODO: something different for store build?
    return str::FormatTemp("%s%s-%s-%s", prefix, variant, ver, bits);
}

TempStr GetCrashInfoDirTemp() {
    TempStr dataDir = GetNotImportantDataDirTemp();
    TempStr dirName = GetVerDirNameTemp("crashinfo-");
    return path::JoinTemp(dataDir, dirName);
}

void ShowLogFileSmart() {
    TempStr path = gLogFilePath;
    if (path == nullptr) {
        path = GetLogFilePathTemp();
    }
    WriteCurrentLogToFile(path);
    LaunchFileIfExists(path);
}

struct ListPrintersResult {
    HWND hwndParent;
    char* text;
};

static void ListPrintersShowResult(ListPrintersResult* d) {
    RemoveNotificationsForGroup(d->hwndParent, kNotifActionResponse);
    ShowTextInWindow("SumatraPDF - Printers", d->text);
    str::Free(d->text);
    delete d;
}

static void ListPrintersThread(HWND* hwndPtr) {
    StrBuilder out;
    GetPrintersInfo(out);
    auto d = new ListPrintersResult{*hwndPtr, str::Dup(out.CStr())};
    delete hwndPtr;
    uitask::Post(MkFunc0<ListPrintersResult>(ListPrintersShowResult, d));
}

void ReopenLastClosedFile(MainWindow* win) {
    char* path = PopRecentlyClosedDocument();
    if (!path) {
        return;
    }
    LoadArgs args(path, win);
    SetUserOpenActivateExisting(args);
    LoadDocument(&args);
}

void CopyFilePath(WindowTab* tab) {
    if (!tab) {
        return;
    }
    const char* path = tab->filePath;
    CopyTextToClipboard(path);
}

Kind kNotifClearHistory = "clearHistry";

struct ClearHistoryData {
    MainWindow* win = nullptr;
    int nFiles = 0;
};

static void ClearHistoryFinish(ClearHistoryData* d) {
    AutoDelete delData(d);
    MainWindow* win = d->win;
    if (!IsMainWindowValid(win)) {
        return;
    }
    RemoveNotificationsForGroup(win->hwndCanvas, kNotifClearHistory);
    HwndRepaintNow(win->hwndCanvas);
    TempStr msg2 = str::FormatTemp(_TRA("Cleared history of %d files, deleted thumbnails."), d->nFiles);
    ShowTemporaryNotification(win->hwndCanvas, msg2, kNotif5SecsTimeOut);
}

static void ClearHistoryAsync(ClearHistoryData* d) {
    DeleteThumbnailCacheDirectory();
    TempStr symDir = GetCrashInfoDirTemp();
    dir::RemoveAll(symDir);
    auto fn = MkFunc0<ClearHistoryData>(ClearHistoryFinish, d);
    uitask::Post(fn, "TaksClearHistoryAsyncPart");
    DestroyTempAllocator();
}

void ClearHistory(MainWindow* win) {
    if (!win) {
        // TODO: find current active MainWindow ?
        return;
    }

    // TODO: what is relation between gFileHistory and gGlobalPrefs->fileStates?
    int nFiles = 0;
    if (gFileHistory.states) {
        nFiles = gFileHistory.states->Size();
    }
    gFileHistory.Clear(false);

    /*
    Vec<FileState*>* files = gGlobalPrefs->fileStates;
    int nFiles = 0;
    if (files) {
        nFiles = files->Size();
        DeleteVecMembers(*files);
        delete files;
    }
    gGlobalPrefs->fileStates = new Vec<FileState*>();
    if (gGlobalPrefs->sessionData) {
        DeleteVecMembers(*gGlobalPrefs->sessionData);
        delete gGlobalPrefs->sessionData;
    }
    gGlobalPrefs->sessionData = new Vec<SessionData*>();
    */

    SaveSettings();

    const char* msg = _TRA("Clearing history...");
    NotificationCreateArgs args;
    args.groupId = kNotifClearHistory;
    args.hwndParent = win->hwndCanvas;
    args.timeoutMs = kNotif5SecsTimeOut;
    ShowNotification(args);
    auto data = new ClearHistoryData;
    data->win = win;
    data->nFiles = nFiles;
    auto fn = MkFunc0<ClearHistoryData>(ClearHistoryAsync, data);
    RunAsync(fn, "ClearHistoryAsync");
}

static void TogglePredictiveRender(MainWindow* win) {
    gPredictiveRender = !gPredictiveRender;
    NotificationCreateArgs args;
    args.hwndParent = win->hwndCanvas;
    args.msg = gPredictiveRender ? "Enabled predictive render" : "Disabled predictie render";
    args.timeoutMs = 3000;
    ShowNotification(args);
}

static void DownloadDebugSymbols() {
    TempStr msg = (TempStr) "Symbols were already downloaded";

    bool ok = AreSymbolsDownloaded(gSymbolsDir);
    if (ok) {
        goto ShowMessage;
    }
    ok = CrashHandlerDownloadSymbols();
    if (!ok) {
        msg = (TempStr) "Failed to download symbols";
        goto ShowMessage;
    }
    msg = str::FormatTemp("Downloaded symbols to %s", gSymbolsDir);
    {
        bool didInitializeDbgHelp = InitializeDbgHelp(false);
        ReportIfFast(!didInitializeDbgHelp);
    }
ShowMessage:
    MessageBoxWarning(nullptr, msg, "Downloading symbols");
}

// try to trigger a crash due to corrupting allocator
// this is a different kind of a crash than just referencing invalid memory
// as corrupted memory migh prevent crash handler from working
// this can be used to test that crash handler still works
// TODO: maybe corrupt some more
void DebugCorruptMemory() {
    if (!gIsDebugBuild) {
        return;
    }
    char* s = (char*)malloc(23);
    char* d = (char*)malloc(34);
    free(s);
    free(d);
    // this triggers ntdll.dll!RtlReportCriticalFailure()
    // cppcheck-suppress doubleFree
    free(s);
}

static bool ExtractFiles(lzma::SimpleArchive* archive, const char* destDir) {
    logf("ExtractFiles(): dir '%s'\n", destDir);
    lzma::FileInfo* fi;
    u8* uncompressed;
    bool ok;

    int nFiles = archive->filesCount;

    for (int i = 0; i < nFiles; i++) {
        fi = &archive->files[i];
        uncompressed = lzma::GetFileDataByIdx(archive, i, nullptr);

        if (!uncompressed) {
            logf("ExtractFiles: lzma::GetFileDataByIdx() failed\n");
            return false;
        }
        TempStr filePath = path::JoinTemp(destDir, fi->name);
        ok = dir::CreateForFile(filePath);
        if (!ok) {
            logf("ExtractFiles: dir::CreateForFile(%s) failed\n", filePath);
            free(uncompressed);
            return false;
        }

        ByteSlice d = {uncompressed, fi->uncompressedSize};
        ok = file::WriteFile(filePath, d);
        free(uncompressed);
        if (!ok) {
            logf("ExtractFiles: lzma::Write(%s) failed\n", filePath);
            return false;
        }
        logf("  extracted '%s'\n", filePath);
    }

    return true;
}

constexpr const char* kManualIndex = "SumatraPDF-documentation.html";

static LoadedDataResource gManualArchiveData;
static lzma::SimpleArchive gManualArchive{};
static SimpleBrowserWindow* gManualBrowserWindow = nullptr;
static bool gUseOurWindowForManual = false;

static void OnDestroyManualBrowserWindow(Wnd::DestroyEvent*) {
    gManualBrowserWindow = nullptr;
}

void DeleteManualBrowserWindow() {
    delete gManualBrowserWindow;
}

static void OpenManualAtFile(const char* htmlFileName) {
    TempStr dataDir = GetNotImportantDataDirTemp();
    TempStr dirName = GetVerDirNameTemp("crashinfo-");
    TempStr dir = path::JoinTemp(dataDir, dirName);
    TempStr htmlFilePath = path::JoinTemp(dir, htmlFileName);
    // in debug build we force extraction because those could be stale files
    bool ok = !gIsDebugBuild && file::Exists(htmlFilePath);
    if (ok) {
        logf("OpenManualAtFile: '%s' already exists\n", htmlFilePath);
        goto OpenFileInBrowser;
    }

    ok = gManualArchive.filesCount > 0;
    if (!ok) {
        ok = LockDataResource(IDR_MANUAL_PAK, &gManualArchiveData);
        if (!ok) {
            logf("OpenManualAtFile(): LockDataResource() failed\n");
            return;
        }
        auto data = gManualArchiveData.data;
        auto size = gManualArchiveData.dataSize;
        ok = lzma::ParseSimpleArchive(data, (size_t)size, &gManualArchive);
        if (!ok) {
            logf("OpenManualAtFile: lzma:ParseSimpleArchive() failed\n");
            return;
        }
        logf("OpenManualAtFile(): opened manual.dat, %d files\n", gManualArchive.filesCount);
        ok = gManualArchive.filesCount > 0;
        if (!ok) {
            return;
        }
    }
    dir::CreateAll(dir);
    // on error, ExtractFiles() shows error message itself
    ok = ExtractFiles(&gManualArchive, dir);
    if (!ok) {
        return;
    }
OpenFileInBrowser:
    TempStr url = str::JoinTemp("file://", htmlFilePath);

    if (gUseOurWindowForManual) {
        if (gManualBrowserWindow) {
            // re-use existing manual window
            gManualBrowserWindow->webView->Navigate(url);
            return;
        }
        if (!gManualBrowserWindow) {
            // try to launch in our window
            SimpleBrowserCreateArgs args;
            args.title = "SumatraPDF Documentation";
            args.url = url;
            // TODO: dataDir
            gManualBrowserWindow = SimpleBrowserWindowCreate(args);
            if (gManualBrowserWindow != nullptr) {
                auto fn = MkFunc1Void<Wnd::DestroyEvent*>(OnDestroyManualBrowserWindow);
                gManualBrowserWindow->onDestroy = fn;
                return;
            }
        }
    }
    // couldn't create WebView2 window so fallback to default web browser
    SumatraLaunchBrowser(url);
}

static void SetAnnotCreateArgsFromCommand(AnnotCreateArgs& args, CustomCommand* cmd) {
    args.copyToClipboard = GetCommandBoolArg(cmd, kCmdArgCopyToClipboard, false);
    args.setContentToSelection = GetCommandBoolArg(cmd, kCmdArgSetContent, false);

    auto col = GetCommandArg(cmd, kCmdArgColor);
    if (col && col->colorVal.parsedOk) {
        args.col = col->colorVal;
    }

    auto bgCol = GetCommandArg(cmd, kCmdArgBgColor);
    if (bgCol && bgCol->colorVal.parsedOk) {
        args.bgCol = bgCol->colorVal;
    }

    auto interiorCol = GetCommandArg(cmd, kCmdArgInteriorColor);
    if (interiorCol && interiorCol->colorVal.parsedOk) {
        args.interiorCol = interiorCol->colorVal;
    }

    args.opacity = GetCommandIntArg(cmd, kCmdArgOpacity, 100);
    setMinMax(args.opacity, 0, 100);

    args.textSize = GetCommandIntArg(cmd, kCmdArgTextSize, -1);
    if (args.textSize >= 0) {
        // set some reasonable limits
        setMinMax(args.textSize, 5, 128);
    }

    args.borderWidth = GetCommandIntArg(cmd, kCmdArgBorderWidth, -1);
    if (args.borderWidth >= 0) {
        // set some reasonable limits
        setMinMax(args.borderWidth, 0, 128);
    }
}

static void SetAnnotCreateArgs(AnnotCreateArgs& args, CustomCommand* cmd) {
    if (cmd && (cmd->id != cmd->origId)) {
        // a command definition doesn't use values from settings
        // must specify everything explicitly
        SetAnnotCreateArgsFromCommand(args, cmd);
        return;
    }
    auto& a = gGlobalPrefs->annotations;
    ParsedColor* col = nullptr;
    ParsedColor* bgCol = nullptr;
    auto typ = args.annotType;
    if (typ == AnnotationType::Text || typ == AnnotationType::Caret) {
        col = GetParsedColor(a.textIconColor, a.textIconColorParsed);
    } else if (typ == AnnotationType::Underline) {
        col = GetParsedColor(a.underlineColor, a.underlineColorParsed);
    } else if (typ == AnnotationType::Highlight) {
        col = GetParsedColor(a.highlightColor, a.highlightColorParsed);
    } else if (typ == AnnotationType::Squiggly) {
        col = GetParsedColor(a.squigglyColor, a.squigglyColorParsed);
    } else if (typ == AnnotationType::StrikeOut) {
        col = GetParsedColor(a.strikeOutColor, a.strikeOutColorParsed);
    } else if (typ == AnnotationType::FreeText) {
        col = GetParsedColor(a.freeTextColor, a.freeTextColorParsed);
        bgCol = GetParsedColor(a.freeTextBackgroundColor, a.freeTextBackgroundColorParsed);
        if (bgCol && bgCol->parsedOk) {
            args.bgCol = *bgCol;
        }
        args.opacity = a.freeTextOpacity;
        args.textSize = a.freeTextSize;
        args.borderWidth = a.freeTextBorderWidth;
    } else {
        logf("SetAnnotCreateArgs: unexpected type %d for default prefs color\n", (int)typ);
        // ReportIf(true);
    }
    if (col && col->parsedOk) {
        args.col = *col;
    }
}

static COLORREF GetEbookAnnotationColor(AnnotationType type, const AnnotCreateArgs& args, CustomCommand* cmd) {
    if (cmd && cmd->id != cmd->origId && args.col.parsedOk) {
        return args.col.col;
    }
    if (args.col.parsedOk) {
        return args.col.col;
    }
    AnnotCreateArgs prefsArgs{type};
    SetAnnotCreateArgs(prefsArgs, nullptr);
    if (prefsArgs.col.parsedOk) {
        return prefsArgs.col.col;
    }
    if (type == AnnotationType::FreeText) {
        return RGB(0, 0, 0);
    }
    if (type == AnnotationType::Caret) {
        return GetDefaultAnnotationColor(AnnotationType::Text);
    }
    if (type == AnnotationType::Stamp || type == AnnotationType::Line || type == AnnotationType::Square ||
        type == AnnotationType::Circle || type == AnnotationType::Ink || type == AnnotationType::PolyLine) {
        return RGB(255, 0, 0);
    }
    return GetDefaultAnnotationColor(type);
}

static void PasteImageFromClipboard(MainWindow* win) {
    if (!OpenClipboard(nullptr)) {
        return;
    }
    HBITMAP hbmp = (HBITMAP)GetClipboardData(CF_BITMAP);
    if (!hbmp) {
        CloseClipboard();
        return;
    }
    // create GDI+ bitmap from clipboard HBITMAP
    Gdiplus::Bitmap gdipBmp(hbmp, nullptr);
    CloseClipboard();

    if (gdipBmp.GetWidth() == 0 || gdipBmp.GetHeight() == 0) {
        return;
    }

    // get Downloads folder
    WCHAR* downloadsW = nullptr;
    HRESULT hr = SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &downloadsW);
    if (FAILED(hr) || !downloadsW) {
        CoTaskMemFree(downloadsW);
        return;
    }
    TempStr downloadsDir = ToUtf8Temp(downloadsW);
    CoTaskMemFree(downloadsW);

    // generate unique path: clipboard.png, clipboard.1.png, etc.
    TempStr basePath = path::JoinTemp(downloadsDir, "clipboard.png");
    TempStr destPath = MakeUniqueFilePathTemp(basePath);

    // save as PNG
    CLSID pngClsid = GetGdiPlusEncoderClsid(L"image/png");
    TempWStr destW = ToWStrTemp(destPath);
    Gdiplus::Status status = gdipBmp.Save(destW, &pngClsid, nullptr);
    if (status != Gdiplus::Ok) {
        return;
    }

    // load the saved file
    if (win) {
        LoadArgs args(destPath, win);
        StartLoadDocument(&args);
    }
}

static void TocItemToText(StrBuilder& s, TocItem* item, int level) {
    while (item) {
        if (item->title) {
            for (int i = 0; i < level; i++) {
                s.AppendChar('\t');
            }
            s.Append(item->title);
            s.AppendChar('\n');
        }
        if (item->child) {
            int nextLevel = item->title ? level + 1 : level;
            TocItemToText(s, item->child, nextLevel);
        }
        item = item->next;
    }
}

static LRESULT FrameOnCommand(MainWindow* win, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    int cmdId = LOWORD(wp);
    bool openAnnotationEdit = false;

    // Save-annotations prompt: only the toolbar moon may act on the frame.
    if (SaveAnnotationsPromptIsOpen() && cmdId != CmdToggleLightDarkTheme) {
        SetForegroundWindow(gSaveAnnotationsPromptHwnd);
        return 0;
    }
    if (win && (cmdId == CmdTogglePdfSplit || cmdId == CmdToggleStackedSplit)) {
        TogglePdfSplit(win, cmdId == CmdToggleStackedSplit);
        SetToolbarButtonCheckedState(win, CmdTogglePdfSplit, IsReadingSplitChecked(win, CmdTogglePdfSplit));
        SetToolbarButtonCheckedState(win, CmdToggleStackedSplit, IsReadingSplitChecked(win, CmdToggleStackedSplit));
        return 0;
    }
    if (win && GetActivePdfPageController(win) != win->ctrl) {
        auto* split = GetPdfSplit(win->hwndPdfSplit);
        if (split && RunPdfSplitCommand(split, cmdId)) return 0;
    }

    if (cmdId >= 0xF000) {
        // handle system menu messages for the Window menu (needed for Tabs in Titlebar)
        return SendMessageW(hwnd, WM_SYSCOMMAND, wp, lp);
    }

    if (win && HandleMenuBarCommand(win, cmdId)) {
        return 0;
    }

    if (win && HandleReadAloudMenuCommand(win, cmdId)) {
        return 0;
    }

    if (CanAccessDisk()) {
        // check if the menuId belongs to an entry in the list of
        // recently opened files and load the referenced file if it does
        if ((cmdId >= CmdFileHistoryFirst) && (cmdId <= CmdFileHistoryLast)) {
            int idx = cmdId - (int)CmdFileHistoryFirst;
            FileState* state = gFileHistory.Get(idx);
            if (state) {
                LoadArgs args(state->filePath, win);
                SetUserOpenActivateExisting(args);
                LoadDocument(&args);
            }
            return 0;
        }
    }

    // 10 submenus max with 10 items each max (=100) plus generous buffer => 200
    static_assert(CmdFavoriteLast - CmdFavoriteFirst == 256, "wrong number of favorite menu ids");
    if ((cmdId >= CmdFavoriteFirst) && (cmdId <= CmdFavoriteLast)) {
        GoToFavoriteByMenuId(win, cmdId);
        return 0;
    }

    if (!win || win->isBeingClosed) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    WindowTab* tab = win->CurrentTab();
    if (!win->IsCurrentTabAbout()) {
        if (CmdOpenWithKnownExternalViewerFirst < cmdId && cmdId < CmdOpenWithKnownExternalViewerLast) {
            ViewWithKnownExternalViewer(tab, cmdId);
            return 0;
        }
    }

    auto* ctrl = win->ctrl;
    DisplayModel* dm = win->AsFixed();

    Annotation* lastCreatedAnnot = nullptr;

    CustomCommand* cmd = FindCustomCommand(cmdId);
    if (cmd != nullptr) {
        cmdId = cmd->origId;
    }

    AnnotationType annotType = CmdIdToAnnotationType(cmdId);

    // most of them require a win, the few exceptions are no-ops
    switch (cmdId) {
        case CmdViewWithExternalViewer: {
            const char* cmdLine = GetCommandStringArg(cmd, kCmdArgCommandLine, nullptr);
            if (!cmdLine || !CanAccessDisk() || !tab || !file::Exists(tab->filePath)) {
                return 0;
            }
            const char* filter = GetCommandStringArg(cmd, kCmdArgFilter, nullptr);
            RunWithExe(tab, cmdLine, filter);
            return 0;
        }

        case CmdSetTheme: {
            auto theme = GetCommandStringArg(cmd, kCmdArgTheme, nullptr);
            if (theme) {
                SetTheme(theme);
                SaveSettings();
            }
            return 0;
        }

        case CmdPickEbookLatinFont:
            ShowEbookFontPicker(win->hwndFrame, false);
            return 0;

        case CmdPickEbookCjkFont:
            ShowEbookFontPicker(win->hwndFrame, true);
            return 0;

        case CmdSetEbookLatinFont: {
            const char* family = GetCommandStringArg(cmd, kCmdArgFontFamily, nullptr);
            if (!family || !HasPermission(Perm::SavePreferences)) {
                return 0;
            }
            const char* canonical = NormalizeEbookLatinFontFamily(family);
            if (EbookLatinFontFamiliesEquivalent(GetEbookLatinFontFamily(), canonical)) {
                return 0;
            }
            str::ReplaceWithCopy(&gGlobalPrefs->eBookUI.fontFamily, canonical);
            ApplyEbookFontSettingsFromPrefs();
            SaveSettings();
            UpdateAfterEbookFontChange();
            return 0;
        }

        case CmdSetEbookCjkFont: {
            const char* family = GetCommandStringArg(cmd, kCmdArgFontFamily, nullptr);
            if (!family || !HasPermission(Perm::SavePreferences)) {
                return 0;
            }
            const char* canonical = NormalizeEbookCjkFontFamily(family);
            if (EbookCjkFontFamiliesEquivalent(GetEbookCjkFontFamily(), canonical)) {
                return 0;
            }
            str::ReplaceWithCopy(&gGlobalPrefs->eBookUI.cjkFontFamily, canonical);
            str::Free(gGlobalPrefs->eBookUI.cjkFontFile);
            gGlobalPrefs->eBookUI.cjkFontFile = nullptr;
            ApplyEbookFontSettingsFromPrefs();
            SaveSettings();
            UpdateAfterEbookFontChange();
            return 0;
        }

        case CmdEbookFontSizeDecrease:
            RequestEbookFontSizeChange(win, -1);
            return 0;

        case CmdEbookFontSizeIncrease:
            RequestEbookFontSizeChange(win, 1);
            return 0;

        case CmdEbookFontSizeReset:
            RequestEbookFontSizeReset(win);
            return 0;

        case CmdEpubParagraphLayout:
            ToggleEpubParagraphLayout(win);
            return 0;

        case CmdSelectionHandler: {
            // TODO: handle kCmdArgExe
            auto url = GetCommandStringArg(cmd, kCmdArgURL, nullptr);
            if (!url) {
                return 0;
            }
            // try to auto-fix url
            bool isValidURL = (str::Find(url, "://") != nullptr);
            if (!isValidURL) {
                url = str::JoinTemp("https://", url);
            }
            LaunchBrowserWithSelection(tab, url);
            return 0;
        }

        case CmdExec: {
            auto filter = GetCommandStringArg(cmd, kCmdArgFilter, nullptr);
            auto cmdLine = GetCommandStringArg(cmd, kCmdArgExe, nullptr);
            if (cmdLine == nullptr) {
                return 0;
            }
            RunWithExe(tab, cmdLine, filter);
            return 0;
        }

        case CmdNewWindow:
            CreateAndShowMainWindow(nullptr);
            break;

        case CmdTabGroupSave:
            ShowSaveTabGroupDialog(win);
            break;

        case CmdTabGroupRestore:
            ShowOpenTabGroupDialog(win);
            break;

        case CmdDuplicateInNewWindow:
            DuplicateInNewWindow(win);
            break;

        case CmdDuplicateInNewTab:
            DuplicateInNewTab(win);
            break;

        case CmdOpenFile:
            OpenFile(win);
            break;

        case CmdShowInFolder:
            ShowCurrentFileInFolder(win);
            break;

        case CmdOpenPrevFileInFolder:
        case CmdOpenNextFileInFolder:
            if (!win->IsCurrentTabAbout()) {
                // folder browsing should also work when an error page is displayed,
                // so special-case it before the win->IsDocLoaded() check
                bool forward = cmdId == CmdOpenNextFileInFolder;
                OpenNextPrevFileInFolder(win, forward);
            }
            break;

        case CmdRenameFile:
            RenameCurrentFile(win);
            break;

        case CmdDeleteFile:
            DeleteCurrentFile(win);
            break;

        case CmdSaveAs:
            SaveCurrentFileAs(win);
            break;

        case CmdExportPageImages:
            ExportPageImages(win);
            break;

        case CmdPrint:
            PrintCurrentFile(win);
            break;

        case CmdCopyFilePath:
            CopyFilePath(tab);
            break;

        case CmdCommandPalette: {
            const char* mode = nullptr;
            if (cmd) {
                mode = GetCommandStringArg(cmd, kCmdArgMode, nullptr);
            }
            RunCommandPalette(win, mode, 0);
        } break;

        case CmdClearHistory:
            ClearHistory(win);
            break;

        case CmdHomePageRemoveMissingFiles:
            HomePageRemoveMissingFiles(win);
            break;

        case CmdReopenLastClosedFile:
            ReopenLastClosedFile(win);
            break;

        case CmdShowLog:
            ShowLogFileSmart();
            break;

        case CmdCaptureRegionForAskAi:
        case CmdCapturePageRegion: {
            bool askAi = cmdId == CmdCaptureRegionForAskAi;
            if (win->AsFixed() && HasPermission(Perm::CopySelection) &&
                (!askAi || (gGlobalPrefs->enableAskAI && HasPermission(Perm::InternetAccess)))) {
                SetAnnotCreateTool(win, 0);
                CancelDrag(win);
                win->imageRegionPending = true;
                win->imageRegionForAskAi = askAi;
                HwndSetFocus(win->hwndFrame);
                SetCursorCached(IDC_CROSS);
            }
            break;
        }

        case CmdScreenshot:
            TakeScreenshots();
            break;

        case CmdSetScreenshotHotkey:
            ShowSetScreenshotHotkeyDialog(win->hwndFrame);
            break;

        case CmdCropImage:
            ShowImageEditWindow(win, ImageEditMode::Crop);
            break;

        case CmdResizeImage:
            ShowImageEditWindow(win, ImageEditMode::Resize);
            break;

        case CmdConvertImageToPdf:
            ShowImageEditWindow(win, ImageEditMode::Save, nullptr, nullptr, true);
            break;

        case CmdPasteClipboardImage:
            PasteImageFromClipboard(win);
            break;

        case CmdListPrinters: {
            NotificationCreateArgs nargs;
            nargs.hwndParent = win->hwndCanvas;
            nargs.msg = _TRA("Collecting list of printers");
            ShowNotification(nargs);
            auto data = new HWND(win->hwndCanvas);
            RunAsync(MkFunc0<HWND>(ListPrintersThread, data), "ListPrinters");
            break;
        }

        case CmdNextTab:
        case CmdPrevTab: {
            bool reverse = cmdId == CmdPrevTab;
            TabsOnCtrlTab(win, reverse);
        } break;

        case CmdNextTabSmart:
        case CmdPrevTabSmart: {
            if (win && win->TabCount() > 1) {
                int advance = cmdId == CmdNextTabSmart ? 1 : -1;
                RunCommandPalette(win, kPalettePrefixTabs, advance);
            }
        } break;

        case CmdMoveTabRight:
        case CmdMoveTabLeft: {
            int dir = (cmdId == CmdMoveTabRight) ? 1 : -1;
            MoveTab(win, dir);
        } break;

        case CmdCloseAllTabs: {
            CloseAllTabs(win);
            break;
        }
        case CmdCloseOtherTabs:
        case CmdCloseTabsToTheRight:
        case CmdCloseTabsToTheLeft: {
            Vec<WindowTab*> toCloseOther;
            Vec<WindowTab*> toCloseRight;
            Vec<WindowTab*> toCloseLeft;
            CollectTabsToClose(win, tab, toCloseOther, toCloseRight, toCloseLeft);
            Vec<WindowTab*>& toClose = toCloseOther;
            if (cmdId == CmdCloseTabsToTheRight) {
                toClose = toCloseRight;
            }
            if (cmdId == CmdCloseTabsToTheLeft) {
                toClose = toCloseLeft;
            }
            for (WindowTab* t : toClose) {
                CloseTab(t, false);
            }
        } break;

        case CmdExit:
            OnMenuExit();
            break;

        case CmdReloadDocument:
            ReloadDocument(win, false);
            break;

        case CmdCreateShortcutToFile:
            CreateLnkShortcut(win);
            break;

        case CmdZoomFitWidthAndContinuous:
            ChangeZoomLevel(win, kZoomFitWidth, true);
            break;

        case CmdZoomFitPageAndSinglePage:
            ChangeZoomLevel(win, kZoomFitPage, false);
            break;

        case CmdZoomOut:
        case CmdZoomIn: {
            if (!win->IsDocLoaded()) {
                return 0;
            }
            // Ctrl+/- steps 5% of the current zoom. Fit modes leave the preset
            // ladder; the wheel still uses ZoomIncrement / ZoomLevels.
            float curr = ctrl->GetZoomVirtual(true);
            float zoom;
            if (curr > 0) {
                float factor = (cmdId == CmdZoomIn) ? 1.05f : (1.f / 1.05f);
                zoom = curr * factor;
                if (zoom < kZoomMin) {
                    zoom = kZoomMin;
                }
                if (zoom > kZoomMax) {
                    zoom = kZoomMax;
                }
            } else {
                float towards = (cmdId == CmdZoomIn) ? kZoomMax : kZoomMin;
                zoom = ctrl->GetNextZoomStep(towards);
            }
            Point mousePos = HwndGetCursorPos(win->hwndCanvas);
            SmartZoom(win, zoom, &mousePos, true);
        } break;

        case CmdZoom6400:
        case CmdZoom3200:
        case CmdZoom1600:
        case CmdZoom800:
        case CmdZoom400:
        case CmdZoom200:
        case CmdZoom150:
        case CmdZoom125:
        case CmdZoom100:
        case CmdZoom50:
        case CmdZoom25:
        case CmdZoom12_5:
        case CmdZoom8_33:
        case CmdZoomFitPage:
        case CmdZoomFitWidth:
        case CmdZoomFitContent:
        case CmdZoomShrinkToFit:
        case CmdZoomActualSize:
            OnMenuZoom(win, cmdId);
            break;

        case CmdZoomCustom: {
            if (cmd && cmd->firstArg) {
                float virtZoom = cmd->firstArg->floatVal;
                SmartZoom(win, virtZoom, nullptr, true);
            } else {
                OnMenuCustomZoom(win);
            }
        } break;

        case CmdSinglePageView:
            SwitchToDisplayMode(win, DisplayMode::SinglePage, true);
            break;

        case CmdToggleSingleFacing:
            if (win->IsDocLoaded() && !win->AsChm()) {
                DisplayMode mode = win->ctrl->GetDisplayMode();
                SwitchToDisplayMode(win, IsSingle(mode) ? DisplayMode::Facing : DisplayMode::SinglePage, true);
            }
            break;

        case CmdFacingView:
            SwitchToDisplayMode(win, DisplayMode::Facing, true);
            break;

        case CmdBookView:
            SwitchToDisplayMode(win, DisplayMode::BookView, true);
            break;

        case CmdToggleContinuousView:
            ToggleContinuousView(win);
            break;

        case CmdToggleMangaMode:
            ToggleMangaMode(win);
            break;

        case CmdToggleToolbar:
            OnMenuViewShowHideToolbar(win);
            break;

        case CmdChangeScrollbar:
            OnMenuChangeScrollbar(win->hwndFrame);
            break;

        case CmdChangeBackgroundColor:
            OnMenuChangeBackgroundColor(win);
            break;

        case CmdToggleUseTabs:
            gGlobalPrefs->useTabs = !gGlobalPrefs->useTabs;
            SaveSettings();
            RestartApplication();
            break;

        case CmdToggleTabsMru:
            gGlobalPrefs->tabsMru = !gGlobalPrefs->tabsMru;
            break;

        case CmdReadAloud: {
            if (!tab) {
                break;
            }

            bool isSpeaking = TtsIsSpeaking();
            bool canContinue = CanContinueReadAloud(tab);

            // EPUB 3 media overlays: the publisher's narration when this location has it
            if (MediaOverlayTabHasNarration(tab)) {
                if (isSpeaking) {
                    ReadAloudStopRememberPos();
                }
                if (MediaOverlayHandleReadAloud(tab)) {
                    ToolbarUpdateStateForWindow(win, true);
                    break;
                }
            }
            MediaOverlayStop();

            if (PdfPageAudioOwnsToolbarSpeaker(tab)) {
                if (isSpeaking) {
                    ReadAloudStopRememberPos();
                }
                PdfPageAudioHandleReadAloud(tab);
                ToolbarUpdateStateForWindow(win, true);
                break;
            }
            PdfPageAudioStop();

            if (isSpeaking) {
                ReadAloudStopRememberPos();
                ToolbarUpdateStateForWindow(win, true);
            } else if (canContinue) {
                ReadAloudContinueInTab(tab);
            } else {
                ReadAloudInTab(tab);
            }
            break;
        }

        case CmdPauseReadAloud: {
            if (!(PdfPageAudioIsPlayingInTab(tab) && PdfPageAudioHandleReadAloud(tab))) {
                MediaOverlayPause();
                ReadAloudStopRememberPos();
            }
            ToolbarUpdateStateForWindow(win, true);
            break;
        }

        case CmdContinueReadAloud: {
            if (PdfPageAudioCanContinueInTab(tab) && PdfPageAudioHandleReadAloud(tab)) {
                ToolbarUpdateStateForWindow(win, true);
                break;
            }
            if (MediaOverlayTabHasNarration(tab) && !MediaOverlayIsPlayingInTab(tab) &&
                MediaOverlayHandleReadAloud(tab)) {
                ToolbarUpdateStateForWindow(win, true);
                break;
            }
            if (!TtsIsSpeaking()) {
                ReadAloudContinueInTab(tab);
            }
            break;
        }

        case CmdStopReadAloud:
            MediaOverlayStop();
            PdfPageAudioStop();
            ReadAloudPlaybackStop();
            if (win) {
                ToolbarUpdateStateForWindow(win, true);
            }
            break;

        case CmdReadAloudFromTopPage:
            ReadAloudStartFromTop(win, tab);
            break;

        case CmdReadAloudSelection:
            ReadAloudStartSelection(win, tab);
            break;

        case CmdReadAloudFromCursor:
            ReadAloudStartFromCursor(win, tab);
            break;

        case CmdSaveAnnotations: {
            if (tab && EbookAnnotationsHasUnsavedChanges(tab)) {
                FlushEbookAnnotationEdits(tab);
                EbookAnnotationsRetrySave(tab);
            }
            SaveAnnotationsToExistingFile(tab);
            break;
        }

        case CmdToggleFrequentlyRead: {
            gGlobalPrefs->showStartPage = !gGlobalPrefs->showStartPage;
            win->RedrawAll(true);
            break;
        }

        case CmdInvokeInverseSearch: {
            InvokeInverseSearch(tab);
            break;
        }

        case CmdSaveAnnotationsNewFile: {
            SaveAnnotationsToMaybeNewPdfFile(tab);
            break;
        }

        case CmdToggleMenuBar: {
            ToggleMenuBar(win, false);
            break;
        }

        case CmdToggleWindowsPreviewer: {
            PreviousInstallationInfo info;
            GetPreviousInstallInfo(&info);
            TempStr installDir = info.installationDir;
            bool allUsers = info.allUsers;
            if (!installDir && PreviewDllAvailableBesideExe()) {
                installDir = GetSelfExeDirTemp();
                allUsers = false;
            }
            if (installDir) {
                if (IsPreviewInstalled()) {
                    UnRegisterPreviewer();
                } else {
                    RegisterPreviewer(allUsers, installDir);
                }
            }
            break;
        }

        case CmdToggleWindowsSearchFilter: {
            PreviousInstallationInfo info;
            GetPreviousInstallInfo(&info);
            if (info.installationDir) {
                if (IsSearchFilterInstalled()) {
                    UnRegisterSearchFilter();
                } else {
                    RegisterSearchFilter(info.allUsers, info.installationDir);
                }
            }
            break;
        }

        case CmdChangeLanguage:
            OnMenuChangeLanguage(win->hwndFrame);
            break;

        case CmdToggleBookmarks:
        case CmdToggleTableOfContents:
            ToggleTocBox(win);
            break;

        case CmdToggleThumbnails:
            ShowOrToggleSidebarView(win, SidebarView::Thumbnails);
            break;

        case CmdScrollUpHalfPage: {
            if (win->IsCurrentTabAbout()) {
                HomePageOnVScroll(win, SB_PAGEUP);
                return 0;
            }
            if (!win->IsDocLoaded()) {
                return 0;
            }
            bool isCont = IsContinuous(win->ctrl->GetDisplayMode());
            int currentPos = CanvasGetScrollPos(win, SB_VERT);
            SendMessageW(win->hwndCanvas, WM_VSCROLL, SB_HALF_PAGEUP, 0);
            if (isCont && CanvasGetScrollPos(win, SB_VERT) == currentPos) {
                win->ctrl->GoToPrevPage(true);
            }
            if (DisplayModel* fixed = win->AsFixed()) {
                WindowCompareNoteUserScroll(fixed);
            }
        } break;

        // TODO: do I need both CmdScrollUpPage and CmdGoToPrevPage
        case CmdScrollUpPage: {
            if (win->IsCurrentTabAbout()) {
                HomePageOnVScroll(win, SB_PAGEUP);
                return 0;
            }
            if (!win->IsDocLoaded()) {
                return 0;
            }
            int currentPos = CanvasGetScrollPos(win, SB_VERT);
            if (win->ctrl->GetZoomVirtual() != kZoomFitContent) {
                SendMessageW(win->hwndCanvas, WM_VSCROLL, SB_PAGEUP, 0);
            }
            if (CanvasGetScrollPos(win, SB_VERT) == currentPos) {
                win->ctrl->GoToPrevPage(true);
            }
            if (DisplayModel* fixed = win->AsFixed()) {
                WindowCompareNoteUserScroll(fixed);
            }
        } break;

        case CmdScrollDown:
        case CmdScrollUp: {
            if (win->IsCurrentTabAbout()) {
                HomePageOnVScroll(win, cmdId == CmdScrollUp ? SB_LINEUP : SB_LINEDOWN);
                return 0;
            }
            if (!win->IsDocLoaded()) {
                return 0;
            }
            if (dm && dm->NeedVScroll() && dm->GetZoomVirtual() != kZoomFitContent) {
                int n = GetCommandIntArg(cmd, kCmdArgN, 1);
                WPARAM dir = (cmdId == CmdScrollUp) ? SB_LINEUP : SB_LINEDOWN;
                for (int i = 0; i < n; i++) {
                    SendMessageW(win->hwndCanvas, WM_VSCROLL, dir, 0);
                }
            } else {
                // in single page view or fit content, scrolls by page
                if (cmdId == CmdScrollUp) {
                    win->ctrl->GoToPrevPage(true);
                } else {
                    win->ctrl->GoToNextPage();
                }
            }
            if (DisplayModel* fixed = win->AsFixed()) {
                WindowCompareNoteUserScroll(fixed);
            }
        } break;

        case CmdGoToPrevPage:
        case CmdGoToNextPage: {
            if (!win->IsDocLoaded()) {
                return 0;
            }
            int n = GetCommandIntArg(cmd, kCmdArgN, 1);
            for (int i = 0; i < n; i++) {
                if (cmdId == CmdGoToPrevPage) {
                    ctrl->GoToPrevPage();
                } else {
                    ctrl->GoToNextPage();
                }
            }
            if (DisplayModel* fixed = win->AsFixed()) {
                WindowCompareNoteUserScroll(fixed);
            }
            break;
        }

        case CmdScrollDownHalfPage: {
            if (win->IsCurrentTabAbout()) {
                HomePageOnVScroll(win, SB_PAGEDOWN);
                return 0;
            }
            if (!win->IsDocLoaded()) {
                return 0;
            }
            bool isCont = IsContinuous(win->ctrl->GetDisplayMode());
            int currentPos = CanvasGetScrollPos(win, SB_VERT);
            SendMessageW(win->hwndCanvas, WM_VSCROLL, SB_HALF_PAGEDOWN, 0);
            if (isCont && CanvasGetScrollPos(win, SB_VERT) == currentPos) {
                win->ctrl->GoToNextPage();
            }
            if (DisplayModel* fixed = win->AsFixed()) {
                WindowCompareNoteUserScroll(fixed);
            }
        } break;

        case CmdScrollDownPage: {
            if (win->IsCurrentTabAbout()) {
                // Enter opens the home-page selection. Page Down still scrolls.
                if (!HwndIsFocused(win->hwndHomeSearch) && HomePageSelectedCount(win) > 0) {
                    HomePageOpenSelection(win);
                    return 0;
                }
                HomePageOnVScroll(win, SB_PAGEDOWN);
                return 0;
            }
            if (!win->IsDocLoaded()) {
                return 0;
            }
            int currentPos = CanvasGetScrollPos(win, SB_VERT);
            if (win->ctrl->GetZoomVirtual() != kZoomFitContent) {
                SendMessageW(win->hwndCanvas, WM_VSCROLL, SB_PAGEDOWN, 0);
            }
            if (CanvasGetScrollPos(win, SB_VERT) == currentPos) {
                win->ctrl->GoToNextPage();
            }
            if (DisplayModel* fixed = win->AsFixed()) {
                WindowCompareNoteUserScroll(fixed);
            }
        } break;

        // TODO: rename CmdScrollLeftOrPrevPage
        case CmdScrollLeft: {
            if (!win->IsDocLoaded()) {
                return 0;
            }
            if (dm && dm->NeedHScroll()) {
                SendMessageW(win->hwndCanvas, WM_HSCROLL, SB_LINELEFT, 0);
            } else {
                win->ctrl->GoToPrevPage();
                if (DisplayModel* fixed = win->AsFixed()) {
                    WindowCompareNoteUserScroll(fixed);
                }
            }
        } break;

        case CmdScrollLeftPage: {
            SendMessageW(win->hwndCanvas, WM_HSCROLL, SB_PAGELEFT, 0);
        } break;

        case CmdScrollRight: {
            if (!win->IsDocLoaded()) {
                return 0;
            }
            if (dm && dm->NeedHScroll()) {
                SendMessageW(win->hwndCanvas, WM_HSCROLL, SB_LINERIGHT, 0);
            } else {
                win->ctrl->GoToNextPage();
                if (DisplayModel* fixed = win->AsFixed()) {
                    WindowCompareNoteUserScroll(fixed);
                }
            }
        } break;

        case CmdScrollRightPage: {
            SendMessageW(win->hwndCanvas, WM_HSCROLL, SB_PAGERIGHT, 0);
        } break;

        case CmdGoToFirstPage:
            if (win->IsCurrentTabAbout()) {
                HomePageOnVScroll(win, SB_TOP);
                return 0;
            }
            if (!win->IsDocLoaded()) {
                return 0;
            }
            ctrl->GoToFirstPage();
            if (DisplayModel* fixed = win->AsFixed()) {
                WindowCompareNoteUserScroll(fixed);
            }
            break;

        case CmdGoToLastPage:
            if (win->IsCurrentTabAbout()) {
                HomePageOnVScroll(win, SB_BOTTOM);
                return 0;
            }
            if (!win->IsDocLoaded()) {
                return 0;
            }
            if (!ctrl->GoToLastPage()) {
                SendMessageW(win->hwndCanvas, WM_VSCROLL, SB_BOTTOM, 0);
            }
            if (DisplayModel* fixed = win->AsFixed()) {
                WindowCompareNoteUserScroll(fixed);
            }
            break;

        case CmdGoToPage:
            OnMenuGoToPage(win);
            break;

        case CmdTogglePresentationMode:
            TogglePresentationMode(win);
            break;

        case CmdToggleFullscreen:
            ToggleFullScreen(win);
            break;

        case CmdRotateLeft:
            if (dm) {
                dm->RotateBy(-90);
            }
            break;

        case CmdRotateRight:
            if (dm) {
                dm->RotateBy(90);
            }
            break;

        case CmdDeskewPage:
            if (dm && EngineMupdfCanAdjustPageView(dm->GetEngine())) {
                int pageNo = dm->CurrentPageNo();
                EngineBase* engine = dm->GetEngine();
                float cur = EngineMupdfGetPageDeskewDeg(engine, pageNo);
                const char* deskewMsg = nullptr;
                if (cur != 0.f) {
                    // Undo a wrong auto/manual correction; re-running detect
                    // would just re-apply the same bad angle.
                    EngineMupdfSetPageDeskewDeg(engine, pageNo, 0.f);
                    deskewMsg = _TRA("Deskew cleared.");
                } else {
                    float deg = EngineMupdfDeskewPage(engine, pageNo);
                    deskewMsg = _TRA("This page is not skewed.");
                    if (deg != 0.f) {
                        deskewMsg = str::FormatTemp(_TRA("Deskewed by %.1f degrees."), deg);
                    }
                    if (fabsf(fabsf(deg) - 90.f) <= 1.f) {
                        ScrollState state = dm->GetScrollState();
                        dm->Relayout(dm->GetZoomVirtual(), dm->GetRotation());
                        dm->SetScrollState(state);
                    }
                }
                gRenderCache->CancelRendering(dm);
                gRenderCache->Invalidate(dm, pageNo, engine->PageMediabox(pageNo));
                win->RedrawAll(true);
                // Refresh tab red-dot / Save enablement; never auto-save.
                ToolbarUpdateStateForWindow(win, false);
                ShowTemporaryNotification(win->hwndCanvas, deskewMsg);
            }
            break;

        case CmdDeskewAllScannedPages:
            if (dm) {
                StartDeskewAllScannedPages(win);
            }
            break;

        case CmdFindFirst:
            if (win->IsCurrentTabAbout()) {
                HomePageFocusSearch(win);
            } else {
                FindFirst(win);
            }
            break;

        case CmdFindNext:
            FindNext(win);
            break;

        case CmdFindPrev:
            FindPrev(win);
            break;

        case CmdFindToggleMatchCase:
            FindToggleMatchCase(win);
            break;

        case CmdFindToggleMatchWholeWord:
            FindToggleMatchWholeWord(win);
            break;

        case CmdFindNextSel:
            FindSelection(win, TextSearch::Direction::Forward);
            break;

        case CmdFindPrevSel:
            FindSelection(win, TextSearch::Direction::Backward);
            break;

        case CmdHelpVisitWebsite:
            SumatraLaunchBrowser(kPlusRepoURL);
            break;

        case CmdHelpOpenManual:
            OpenManualAtFile(kManualIndex);
            break;

        case CmdHelpOpenKeyboardShortcuts:
            OpenPlusShortcuts();
            break;

        case CmdHelpOpenManualOnWebsite:
            OpenPlusManual();
            break;

        case CmdContributeTranslation:
            SumatraLaunchBrowser(kContributeTranslationsURL);
            break;

        case CmdHelpAbout:
            ShowAboutWindow(win);
            break;

        case CmdCheckUpdate:
            StartAsyncUpdateCheck(win, UpdateCheck::UserInitiated);
            break;

        case CmdOptions:
            ShowOptionsDialog(win);
            break;

        case CmdAdvancedOptions:
        case CmdAdvancedSettings:
            OpenAdvancedOptions();
            break;

        case CmdAssociateCommonFileTypes: {
            TempStr exePath = GetSelfExePathTemp();
            if (!str::IsEmpty(exePath)) {
                WriteExtendedFileExtensionInfo(HKEY_CURRENT_USER, exePath);
            }
            bool launched = LaunchFileShell("ms-settings:defaultapps?registeredAppUser=SumatraPDF");
            if (!launched) {
                CreateProcessHelper("control.exe", "/name Microsoft.DefaultPrograms");
            }
            break;
        }

        case CmdSendByEmail:
            SendAsEmailAttachment(tab, win->hwndFrame);
            break;

        case CmdProperties: {
            ShowProperties(win->hwndFrame, win->ctrl);
            break;
        }

        case CmdPdShowInfo: {
            if (tab && tab->filePath && CouldBePDFDoc(tab)) {
                if (tab->hwndPDFInfo && IsWindow(tab->hwndPDFInfo)) {
                    SetForegroundWindow(tab->hwndPDFInfo);
                } else {
                    TempStr info = EngineMupdfGetPdfInfo(tab->filePath);
                    if (info) {
                        tab->hwndPDFInfo = ShowTextInWindow("PDF Info", info, &tab->hwndPDFInfo);
                    }
                }
            }
            break;
        }

        case CmdShowErrors: {
            EngineBase* engine = dm ? dm->GetEngine() : nullptr;
            if (engine && engine->errors.Size() > 0) {
                char* text = Join(&engine->errors, "");
                ShowTextInWindow(_TRA("Error"), text);
                str::Free(text);
            }
            break;
        }

        case CmdTocLocateCurrentChapter:
            LocateCurrentTocItem(win);
            break;

        case CmdDocumentShowOutline: {
            if (tab && tab->ctrl && tab->ctrl->HasToc()) {
                if (tab->hwndPDFOutline && IsWindow(tab->hwndPDFOutline)) {
                    SetForegroundWindow(tab->hwndPDFOutline);
                } else if (tab->filePath && CouldBePDFDoc(tab)) {
                    TempStr outline = EngineMupdfGetPdfOutline(tab->filePath);
                    if (outline) {
                        tab->hwndPDFOutline = ShowTextInWindow("Document Outline", outline, &tab->hwndPDFOutline);
                    }
                } else {
                    TocTree* tocTree = tab->ctrl->GetToc();
                    if (tocTree && tocTree->root) {
                        StrBuilder s;
                        TocItemToText(s, tocTree->root, 0);
                        tab->hwndPDFOutline = ShowTextInWindow("Document Outline", s.CStr(), &tab->hwndPDFOutline);
                    }
                }
            }
            break;
        }

        case CmdPdfBake:
            ShowPdfBakeDialog(win);
            break;

        case CmdPdfCompress:
            ShowPdfCompressDialog(win);
            break;

        case CmdPdfScanEnhance:
            ShowPdfScanEnhanceDialog(win);
            break;

        case CmdPdfDecompress:
            ShowPdfDecompressDialog(win);
            break;

        case CmdPdfDeletePages:
            ShowPdfDeletePageDialog(win);
            break;

        case CmdDeleteCurrentPage:
            DeleteCurrentPdfPage(win);
            break;

        case CmdPdfExtractPages:
            ShowPdfExtractPagesDialog(win);
            break;

        case CmdPdfRotatePages:
            ShowPdfRotatePagesDialog(win);
            break;

        case CmdPdfEncrypt:
            ShowPdfEncryptDialog(win);
            break;

        case CmdPdfDecrypt:
            ShowPdfDecryptDialog(win);
            break;

        case CmdPdfRemovePermissions:
            ShowPdfRemovePermissionsDialog(win);
            break;

        case CmdOfficeChangePassword:
            ShowOfficeChangePasswordDialog(win);
            break;

        case CmdOfficeRemovePassword:
            ShowOfficeRemovePasswordDialog(win);
            break;

        case CmdDocumentExtractText:
            ShowPdfExtractTextDialog(win);
            break;

        case CmdOcrCurrentPage: {
            int pageNo = win->currPageNo;
            if (pageNo < 1 && win->ctrl) {
                pageNo = win->ctrl->CurrentPageNo();
            }
            OcrScheduleForPage(win, pageNo, true);
            break;
        }

        case CmdOcrDocument:
            OcrRerunAllPages(win, false);
            break;

        case CmdOcrReRecognizeAllPages:
            OcrRerunAllPages(win, true);
            break;

        case CmdToggleAutoOcr:
            if (tab) {
                tab->autoOcrOn = !tab->autoOcrOn;
                UpdateAutoOcrToolbarButton(win);
                if (gGlobalPrefs && gGlobalPrefs->rememberStatePerDocument && tab->filePath) {
                    FileState* fs = gFileHistory.FindByName(tab->filePath, nullptr);
                    if (fs) {
                        fs->autoOcrOn = tab->autoOcrOn;
                        SaveSettings();
                    }
                }
                if (tab->autoOcrOn && win->ctrl) {
                    OcrScheduleForPage(win, win->ctrl->CurrentPageNo());
                } else if (!tab->autoOcrOn) {
                    OcrCancelAuto(win);
                }
            }
            break;

        case CmdOcrRegion:
            OcrBeginRegionSelect(win);
            break;

        case CmdOcrCancel:
            OcrCancelQueued(win);
            break;

        case CmdToggleOcrAutoSave:
            if (gGlobalPrefs) {
                gGlobalPrefs->ocrAutoSave = !gGlobalPrefs->ocrAutoSave;
                SaveSettings();
            }
            break;

        case CmdToggleOcrDeskew:
            if (gGlobalPrefs) {
                gGlobalPrefs->ocrDeskew = !gGlobalPrefs->ocrDeskew;
                SaveSettings();
            }
            break;

        case CmdSaveSearchablePdf:
            SaveSearchablePdfAs(win, true);
            break;

        case CmdOcrFullDocumentModeFast:
            if (gGlobalPrefs) {
                str::ReplaceWithCopy(&gGlobalPrefs->ocrFullDocumentMode, "fast");
                SaveSettings();
            }
            break;

        case CmdOcrFullDocumentModeAccurate:
            if (gGlobalPrefs) {
                str::ReplaceWithCopy(&gGlobalPrefs->ocrFullDocumentMode, "accurate");
                SaveSettings();
            }
            break;

        case CmdMoveFrameFocus:
            if (!HwndIsFocused(win->hwndFrame)) {
                HwndSetFocus(win->hwndFrame);
            } else if (win->tocVisible) {
                HwndSetFocus(win->tocTreeView->hwnd);
            }
            break;

        case CmdTranslateSelectionWithGoogle:
            LaunchBrowserWithSelection(
                tab, "https://translate.google.com/?op=translate&sl=auto&tl=${userlang}&text=${selection}");
            break;

        case CmdTranslateSelectionWithDeepL: {
            // Note: we don't know if selected string is English but I don't know
            // how to get deepl.com to auto-detect language
            const char* lang = trans::GetCurrentLangCode();
            const char* uri = "https://www.deepl.com/translator#en/${userlang}/${selection}";
            if (str::Eq(lang, "en")) {
                // it's pointless to translate from English to English
                // this format will hopefully trigger auto-detection of user languge by deepl.com
                uri = "https://www.deepl.com/translator#en/${selection}";
            }
            LaunchBrowserWithSelection(tab, uri);
        } break;

        case CmdSearchSelectionWithGoogle:
            LaunchBrowserWithSelection(tab, "https://www.google.com/search?q=${selection}");
            break;

        case CmdSearchSelectionWithBing:
            LaunchBrowserWithSelection(tab, "https://www.bing.com/search?q=${selection}");
            break;

        case CmdSearchSelectionWithWikipedia:
            LaunchBrowserWithSelection(tab, "https://wikipedia.org/w/index.php?search=${selection}");
            break;

        case CmdSearchSelectionWithGoogleScholar:
            LaunchBrowserWithSelection(tab, "https://scholar.google.com/scholar?q=${selection}");
            break;

        case CmdSearchSelectionWithYoudaoDict:
            LaunchBrowserWithSelection(tab, "https://dict.youdao.com/result?word=${selection}&lang=en");
            break;

        case CmdAnalyzeSelectionWithDoubao:
            AnalyzeSelectionWithDoubao(tab);
            break;

        case CmdOpenAskAi:
            OpenEmptyAskAi(win);
            break;

        case CmdTranslateSelection:
            TranslateSelectionInTab(win, tab);
            break;

        case CmdLookupSelection:
            LookupSelectionInTab(win, tab);
            break;

        case CmdCopySelection:
        case CmdCopySelectionAsSingleParagraph:
            CopySelectionInTabToClipboard(
                tab, cmdId == CmdCopySelectionAsSingleParagraph || gGlobalPrefs->copySelectionAsSingleParagraph);
            break;

        case CmdSelectAll:
            OnSelectAll(win);
            break;

        case CmdDebugToggleRtl:
            gForceRtl = !gForceRtl;
            for (auto w : gWindows) {
                UpdateWindowRtlLayout(w);
            }
            break;

        case CmdDebugDownloadSymbols:
            DownloadDebugSymbols();
            break;

        case CmdDebugTogglePredictiveRender:
            TogglePredictiveRender(win);
            break;

        case CmdToggleLinks:
            gGlobalPrefs->showLinks = !gGlobalPrefs->showLinks;
            for (auto& w : gWindows) {
                w->RedrawAll(true);
            }
            break;

        case CmdToggleShowAnnotations:
            if (tab) {
                tab->hideAnnotations = !tab->hideAnnotations;
                EngineBase* engine = tab->GetEngine();
                if (engine) {
                    engine->hideAnnotations = tab->hideAnnotations;
                }
                ClearPdfMarkupOverlays(tab);
                MainWindowRerender(win);
                if (DisplayModel* fixed = win->AsFixed()) {
                    fixed->RenderVisibleParts();
                }
            }
            break;

        case CmdShowAnnotations:
            if (tab && tab->hideAnnotations) {
                tab->hideAnnotations = false;
                EngineBase* engine = tab->GetEngine();
                if (engine) {
                    engine->hideAnnotations = false;
                }
                ClearPdfMarkupOverlays(tab);
                MainWindowRerender(win);
                if (DisplayModel* fixed = win->AsFixed()) {
                    fixed->RenderVisibleParts();
                }
            }
            break;

        case CmdHideAnnotations:
            if (tab && !tab->hideAnnotations) {
                tab->hideAnnotations = true;
                EngineBase* engine = tab->GetEngine();
                if (engine) {
                    engine->hideAnnotations = true;
                }
                ClearPdfMarkupOverlays(tab);
                MainWindowRerender(win);
                if (DisplayModel* fixed = win->AsFixed()) {
                    fixed->RenderVisibleParts();
                }
            }
            break;

#if defined(DEBUG)
        case CmdDebugTestApp:
            extern void TestApp(HINSTANCE hInstance);
            extern void TestBrowser();
            // TestApp(GetModuleHandle(nullptr));
            TestBrowser();
            break;

        case CmdDebugStartStressTest: {
            if (!win) {
                return 0;
            }

            // TODO: ideally would ask user for the cmd-line args but this will do
            Flags f;
            // f.stressTestPath = str::Dup("C:\\Users\\kjk\\!sumatra\\all formats");
            f.stressTestPath = str::Dup("D:\\sumstress");
            f.stressRandomizeFiles = true;
            f.stressTestMax = 25;
            StartStressTest(&f, win);
        } break;

        case CmdDebugShowNotif: {
            {
                NotificationCreateArgs args;
                args.hwndParent = win->hwndCanvas;
                args.groupId = kNotifPersistentWarning;
                args.msg = "This is a second notification\nMy friend.";
                args.warning = false;
                args.timeoutMs = kNotifDefaultTimeOut;
                ShowNotification(args);
            }
            {
                NotificationCreateArgs args;
                args.hwndParent = win->hwndCanvas;
                args.groupId = kNotifAdHoc;
                args.msg = "This is a second notification\nMy friend.";
                args.warning = false;
                args.timeoutMs = 0;
                ShowNotification(args);
            }

            {
                NotificationCreateArgs args;
                args.hwndParent = win->hwndCanvas;
                args.msg = "This is a notification";
                args.groupId = kNotifAdHoc;
                args.warning = true;
                args.timeoutMs = 0;
                ShowNotification(args);
            }

            {
                NotificationCreateArgs args;
                args.hwndParent = win->hwndCanvas;
                args.groupId = kNotifAdHoc;
                args.warning = false;
                args.timeoutMs = 0;
                auto wnd = ShowNotification(args);
                UpdateNotificationProgress(wnd, "Progress", 50);
            }
        } break;

        case CmdDebugCrashMe:
            CrashMe();
            break;

        case CmdDebugCorruptMemory:
            DebugCorruptMemory();
            break;
#endif

        case CmdFavoriteAdd:
            if (!TryAddPdfTocFromSelection(win)) {
                AddFavoriteForCurrentPage(win);
            }
            break;

        case CmdPdfTocAddAfter:
        case CmdPdfTocAddChild:
        case CmdPdfTocEdit:
        case CmdPdfTocDelete:
        case CmdPdfTocMoveUp:
        case CmdPdfTocMoveDown:
        case CmdPdfTocPromote:
        case CmdPdfTocDemote:
            HandlePdfTocEditCommand(win, cmdId);
            break;

        case CmdExtractPdfToc:
            // Debug extraction must never rewrite the source PDF. It writes
            // the collected OCR lines and decision trace next to that file.
            if (gCli && gCli->extractTocDebug) {
                HandleExtractPdfTocCommand(win, true, false);
            } else {
                ShowTocExtraction(win);
            }
            break;

        case CmdAiRecognizePdfToc:
            StartAiTocProofOfConcept(win);
            break;

        case CmdPdfTocCalibrate:
            StartTocCalibFromExisting(win);
            break;

        case CmdPdfTocSetCurrentPage:
            HandlePdfTocSetCurrentPage(win);
            break;

        case CmdPdfTocFindInBody:
            HandlePdfTocFindInBody(win);
            break;

        case CmdPdfTocApplyOffsetBelow:
            TocCalibApplyOffsetBelow(win);
            break;

        case CmdPdfTocDeleteInvalid:
            TocDeleteInvalidBookmarks(win);
            break;

        case CmdPdfTocReplaceFromSelection:
            TryReplacePdfTocFromSelection(win);
            break;

        case CmdFavoriteDel:
            if (win->IsDocLoaded()) {
                auto path = ctrl->GetFilePath();
                DelFavorite(path, win->currPageNo);
            }
            break;

        case CmdFavoriteToggle:
            ToggleFavorites(win);
            break;

        case CmdTogglePageInfo: {
            // "page info" tip: make figuring out current page and
            // total pages count a one-key action (unless they're already visible)
            TogglePageInfoHelper(win);
        } break;

        case CmdInvertColors: {
            gGlobalPrefs->fixedPageUI.invertColors ^= true;
            UpdateDocumentColors();
            UpdateControlsColors(win);
            // UpdateUiForCurrentTab(win);
            SaveSettings();
            break;
        }

        case CmdDisplayFilter: {
            ToggleDisplayFilterActive(win);
            break;
        }

        case CmdDisplayFilterLight:
        case CmdDisplayFilterStandard:
        case CmdDisplayFilterStrong: {
            int strength = kDisplayFilterStrengthStandard;
            if (cmdId == CmdDisplayFilterLight) {
                strength = kDisplayFilterStrengthLight;
            } else if (cmdId == CmdDisplayFilterStrong) {
                strength = kDisplayFilterStrengthStrong;
            }
            SetDisplayFilterStrength(win, strength);
            break;
        }

        case CmdTogglePreservePdfImages: {
            if (GetPdfDocumentColorMode() != PdfDocumentColorMode::Auto) {
                SetPdfDocumentColorMode(PdfDocumentColorMode::Auto);
            }
            SetPreservePdfImagesInDarkMode(!GetPreservePdfImagesInDarkMode());
            UpdateDocumentColors(true);
            for (MainWindow* w : gWindows) {
                UpdatePdfDocumentColorModeToolbarButton(w);
            }
            UpdateControlsColors(win);
            break;
        }

        case CmdToggleJoinSplitPdfImages: {
            if (!gGlobalPrefs) {
                break;
            }
            gGlobalPrefs->fixedPageUI.joinSplitPdfImages = !gGlobalPrefs->fixedPageUI.joinSplitPdfImages;
            SaveSettings();
            // Page map is built at open; reload so display page count updates.
            ReloadDocument(win, false);
            break;
        }

        case CmdToggleAntiAlias: {
            gGlobalPrefs->disableAntiAlias ^= true;
            for (auto* w : gWindows) {
                DisplayModel* fixedModel = w->AsFixed();
                if (fixedModel) {
                    fixedModel->GetEngine()->disableAntiAlias = gGlobalPrefs->disableAntiAlias;
                }
            }
            RerenderFixedPage();
            SaveSettings();
            break;
        }

        case CmdToggleEngineeringDrawingEnhance: {
            DisplayModel* fixedDm = win->AsFixed();
            if (fixedDm) {
                EngineMupdfToggleCadEnhance(fixedDm->GetEngine());
                RerenderFixedPage();
            }
            break;
        }

        case CmdToggleSmoothScroll: {
            gGlobalPrefs->smoothScroll = !gGlobalPrefs->smoothScroll;
            SaveSettings();
            break;
        }

            // removed: CmdToggleHideScrollbar (replaced by CmdChangeScrollbar)

        case CmdToggleScrollbarInSinglePage:
            gGlobalPrefs->scrollbarInSinglePage = !gGlobalPrefs->scrollbarInSinglePage;
            UpdateFixedPageScrollbarsVisibility();
            SaveSettings();
            break;

        case CmdToggleLazyLoading:
            gGlobalPrefs->lazyLoading = !gGlobalPrefs->lazyLoading;
            SaveSettings();
            break;

        case CmdToggleEscToExit:
            gGlobalPrefs->escToExit = !gGlobalPrefs->escToExit;
            SaveSettings();
            break;

        case CmdToggleReuseInstance:
            gGlobalPrefs->reuseInstance = !gGlobalPrefs->reuseInstance;
            SaveSettings();
            break;

        case CmdToggleChmUI: {
            gGlobalPrefs->chmUI.useFixedPageUI = !gGlobalPrefs->chmUI.useFixedPageUI;
            SaveSettings();
            if (IsChmTab(tab)) {
                ReloadDocument(win, false);
            }
            return 0;
        }

        case CmdToggleTips: {
            gGlobalPrefs->showTips = !gGlobalPrefs->showTips;
            SaveSettings();
            tab = win->CurrentTab();
            if (!tab || tab->IsAboutTab()) {
                win->RedrawAll(true);
            }
            break;
        }

        case CmdNavigateBack:
            if (ctrl) {
                ctrl->Navigate(-1);
            }
            break;

        case CmdNavigateForward:
            if (ctrl) {
                ctrl->Navigate(1);
            }
            break;

        case CmdToggleZoom:
            win->ToggleZoom();
            break;

        case CmdToggleCursorPosition:
            ToggleCursorPositionInDoc(win);
            break;

        case CmdPresentationBlackBackground:
            if (win->presentation) {
                win->ChangePresentationMode(PM_BLACK_SCREEN);
            }
            break;
        case CmdPresentationWhiteBackground:
            if (win->presentation) {
                win->ChangePresentationMode(PM_WHITE_SCREEN);
            }
            break;

        case CmdClose: {
            CloseCurrentTab(win, false /* quitIfLast */);
            break;
        }

        case CmdCloseCurrentDocument: {
            gDontSaveSettings = true;
            CloseCurrentTab(win, true /* quitIfLast */);
            gDontSaveSettings = false;
            SaveSettings();
            break;
        }

        case CmdEditAnnotations: {
            if (!tab) return 0;
            if (EbookAnnotationsSupported(tab) && dm) {
                Point pt = HwndGetCursorPos(win->hwndCanvas);
                if (lp != 0) {
                    pt.x = GET_X_LPARAM(lp);
                    pt.y = GET_Y_LPARAM(lp);
                }
                EbookAnnotation* annotation = EbookAnnotationsGetAt(tab, dm, pt);
                ShowEditEbookAnnotationsWindow(tab, annotation);
                return 0;
            }
            Annotation* annot = nullptr;
            Point pt = HwndGetCursorPos(win->hwndCanvas);
            if (lp != 0) {
                // when sending from Menu.cpp mouse position is encoded as LPARAM
                pt.x = GET_X_LPARAM(lp);
                pt.y = GET_Y_LPARAM(lp);
                // MapWindowPoints(win->hwndCanvas, HWND_DESKTOP, &pt, 1);
            }
            int pageNoUnderCursor = dm->GetPageNoByPoint(pt);
            if (pageNoUnderCursor > 0) {
                annot = dm->GetAnnotationAtPos(pt, nullptr);
            }
            if (annot && AnnotationSupportsMediaPlayback(annot->type)) {
                annot = nullptr;
            }
            ShowEditAnnotationsWindow(tab, annot);
            return 0;
        }

        case CmdGoToPrevAnnotation:
            if (tab) {
                GoToAdjacentAnnotation(tab, -1);
            }
            return 0;
        case CmdGoToNextAnnotation:
            if (tab) {
                GoToAdjacentAnnotation(tab, 1);
            }
            return 0;

        case CmdDeleteAnnotation: {
            if (!tab) return 0;
            // The context menu passes the right-click point. By the time Delete
            // runs, the cursor is on the menu, so a signature that is not the
            // selected annotation would otherwise be missed.
            Point click{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            bool fromContextMenu = lp != 0;
            if (EbookAnnotationsSupported(tab) && dm) {
                Point pt = fromContextMenu ? click : HwndGetCursorPos(win->hwndCanvas);
                if (EbookAnnotationsDeleteAt(tab, dm, pt)) {
                    UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow);
                    // Ebook marks are drawn on top of the page. Repainting the
                    // current tile drops the deleted one immediately.
                    RefreshAnnotationOverlay(win);
                    return 0;
                }
            }
            Annotation* annot = nullptr;
            if (fromContextMenu && dm) {
                annot = dm->GetAnnotationAtPos(click, nullptr);
            }
            if (!annot) {
                annot = tab->selectedAnnotation;
            }
            if (!annot) {
                annot = GetAnnotionUnderCursor(tab, nullptr);
            }
            if (!annot) return 0;
            DeleteAnnotationAndUpdateUI(tab, annot);
            return 0;
        } break;

        case CmdCreateCover: {
            if (!CoverAnnotationsSupported(tab)) return 0;
            ClearPdfAnnotationInteraction(tab);
            SetAnnotCreateTool(win, 0);
            auto type = AnnotationType::Cover;
            COLORREF toolbarColor = 0;
            bool toolbarColorSet = SelectionToolbarConsumeMarkupColor(&toolbarColor);
            COLORREF color = toolbarColorSet ? toolbarColor : MarkupColorOrDefault(type);
            EbookAnnotation* cover = EbookAnnotationsCreateFromSelection(tab, type, color);
            if (cover && toolbarColorSet) {
                RememberMarkupColor(type, color);
            }
            if (cover) {
                DeleteOldSelectionInfo(win, true);
                SetHoveredCover(tab, nullptr);
                UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow, nullptr);
                RefreshPdfCoverAnnotationsList(tab);
                InvalidateRect(win->hwndCanvas, nullptr, FALSE);
            }
            return 0;
        }
        case CmdToggleCovers:
            if (CoverAnnotationsSupported(tab)) {
                ToggleCoverVisibility(tab);
            }
            return 0;
        case CmdChangeCoverColor: {
            EbookAnnotation* cover = CoverAnnotationsGetAt(tab, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            if (!cover) return 0;
            static COLORREF colors[16]{};
            CHOOSECOLORW picker{};
            picker.lStructSize = sizeof(picker);
            picker.hwndOwner = win->hwndFrame;
            picker.rgbResult = EbookAnnotationGetColor(cover);
            picker.lpCustColors = colors;
            picker.Flags = CC_RGBINIT | CC_FULLOPEN | CC_ANYCOLOR;
            if (ChooseColorW(&picker) && IsMainWindowValid(win) && win->CurrentTab() == tab &&
                EbookAnnotationSetColor(tab, cover, picker.rgbResult)) {
                RememberMarkupColor(AnnotationType::Cover, picker.rgbResult);
                RefreshPdfCoverAnnotationsList(tab);
                InvalidateRect(win->hwndCanvas, nullptr, FALSE);
            }
            return 0;
        }
        case CmdDeleteCover:
            if (tab && CoverAnnotationsDeleteAt(tab, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)})) {
                SetHoveredCover(tab, nullptr);
                UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow, nullptr);
                RefreshPdfCoverAnnotationsList(tab);
                InvalidateRect(win->hwndCanvas, nullptr, FALSE);
            }
            return 0;

        case CmdCreateAnnotHighlight:
            [[fallthrough]];
        case CmdCreateAnnotSquiggly:
            [[fallthrough]];
        case CmdCreateAnnotStrikeOut:
            [[fallthrough]];
        case CmdCreateAnnotUnderline: {
            if (!win || !tab) {
                return 0;
            }
            ClearPdfAnnotationInteraction(tab);
            SetAnnotCreateTool(win, 0);
            AnnotCreateArgs args{annotType};
            SetAnnotCreateArgs(args, cmd);
            COLORREF toolbarColor = 0;
            bool toolbarColorSet = SelectionToolbarConsumeMarkupColor(&toolbarColor);
            if (toolbarColorSet) {
                args.col.col = toolbarColor;
                args.col.parsedOk = true;
            }
            if (EbookAnnotationsSupported(tab)) {
                COLORREF color = toolbarColorSet ? toolbarColor : GetEbookAnnotationColor(annotType, args, cmd);
                EbookAnnotation* annotation = EbookAnnotationsCreateFromSelection(tab, annotType, color);
                if (annotation && toolbarColorSet && EbookAnnotationSetColor(tab, annotation, toolbarColor)) {
                    RememberMarkupColor(annotType, toolbarColor);
                }
                DeleteOldSelectionInfo(win, true);
                UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow, annotation);
                MainWindowRerender(win);
                bool showEditor = cmd ? GetCommandBoolArg(cmd, kCmdArgOpenEdit, false) : IsShiftPressed();
                if (annotation && showEditor) {
                    ShowEditEbookAnnotationsWindow(tab, annotation, EditAnnotFocus::Edit);
                }
                return 0;
            }
            bool builtinStyle = !cmd || cmd->id == cmd->origId;
            lastCreatedAnnot =
                MakeAnnotationsFromSelection(tab, &args, builtinStyle, toolbarColorSet ? &toolbarColor : nullptr);
            if (cmd) {
                // for custom commands must explicitly provide "openedit" argument
                openAnnotationEdit = GetCommandBoolArg(cmd, kCmdArgOpenEdit, false);
            } else {
                // for built-in shortcuts, Shift opens edit window
                openAnnotationEdit = IsShiftPressed();
            }
        } break;

        case CmdAddHandwrittenSignature:
            HandwrittenSignatureOpen(win);
            return 0;

            // Note: duplicated in OnWindowContextMenu because slightly different handling
        case CmdCreateAnnotText:
            [[fallthrough]];
        case CmdCreateAnnotFreeText:
            [[fallthrough]];
        case CmdCreateAnnotStamp:
            [[fallthrough]];
        case CmdCreateAnnotCaret:
            [[fallthrough]];
        case CmdCreateAnnotSquareOutline:
        case CmdCreateAnnotSquare:
            [[fallthrough]];
        case CmdCreateAnnotLine:
            [[fallthrough]];
        case CmdCreateAnnotPolyLine:
            [[fallthrough]];
        case CmdCreateAnnotCircle:
            [[fallthrough]];
        case CmdCreateAnnotInk: {
            if (!win || !tab || !dm) {
                return 0;
            }
            HWND cmdHwnd = (HWND)lp;
            bool outline = cmdId == CmdCreateAnnotSquareOutline;
            bool fromToolbar = cmdHwnd == win->hwndToolbar || lp == 0;
            if (fromToolbar &&
                (cmdId == CmdCreateAnnotFreeText || cmdId == CmdCreateAnnotText || cmdId == CmdCreateAnnotSquare ||
                 outline || cmdId == CmdCreateAnnotCircle || cmdId == CmdCreateAnnotLine ||
                 cmdId == CmdCreateAnnotPolyLine || cmdId == CmdCreateAnnotInk || cmdId == CmdCreateAnnotStamp)) {
                bool canQuickAnnot = EbookAnnotationsSupported(tab);
                if (!canQuickAnnot) {
                    EngineBase* engine = dm->GetEngine();
                    canQuickAnnot = engine && EngineSupportsAnnotations(engine);
                }
                if (canQuickAnnot) {
                    SetAnnotCreateTool(win, cmdId);
                    return 0;
                }
                UpdateAnnotToolToolbarButtons(win);
                return 0;
            }
            Point pt = HwndGetCursorPos(win->hwndCanvas);
            if (lp != 0) {
                pt.x = GET_X_LPARAM(lp);
                pt.y = GET_Y_LPARAM(lp);
            }
            if (EbookAnnotationsSupported(tab)) {
                AnnotCreateArgs args{annotType};
                SetAnnotCreateArgs(args, cmd);
                COLORREF color = GetEbookAnnotationColor(annotType, args, cmd);
                EbookAnnotation* annotation =
                    EbookAnnotationsCreateAt(tab, dm, pt, outline ? AnnotationType::SquareOutline : annotType, color);
                if (annotation) {
                    // Creating from a context menu must not inherit a stale
                    // canvas drag. A later left click either opens the editor
                    // or begins an ordinary press-and-drag move.
                    win->ebookAnnotationBeingDragged = nullptr;
                    win->ebookAnnotationDragPending = nullptr;
                    ClearMouseState(win);
                    UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow, nullptr);
                    MainWindowRerender(win);
                    if (annotType == AnnotationType::FreeText) {
                        StartEbookFreeTextInPlaceEdit(win, annotation);
                    }
                }
                return 0;
            }
            EngineBase* engine = dm->GetEngine();
            if (!engine) {
                return 0;
            }
            if (!EngineSupportsAnnotations(engine)) {
                return 0;
            }
            int pageNoUnderCursor = dm->GetPageNoByPoint(pt);
            if (pageNoUnderCursor < 0) {
                if (!cmd) return 0;
                // this is a case of custom command invoked by clicking toolbar button
                // in which case we don't know where to place the annotation
                // so we guess it as y = 20 px of hwndFrame and x being in the middle of window
                // it's a heuristic so might not be what user expects
                // TODO: ideally creating those annotations should be more visual
                // i.e. we start interactive process of creating an annotation via mouse
                auto r = WindowRect(win->hwndCanvas);
                pt.x = r.dx / 2;
                pt.y = 20;
                pageNoUnderCursor = dm->GetPageNoByPoint(pt);
                if (pageNoUnderCursor < 0) return 0;
            }
            PointF ptOnPage = dm->CvtFromScreen(pt, pageNoUnderCursor);
            MapWindowPoints(win->hwndCanvas, HWND_DESKTOP, &pt, 1);
            AnnotCreateArgs args{outline ? AnnotationType::SquareOutline : annotType};
            SetAnnotCreateArgs(args, cmd);
            lastCreatedAnnot = EngineMupdfCreateAnnotation(engine, pageNoUnderCursor, ptOnPage, &args);
            if (lastCreatedAnnot && (!cmd || cmd->id == cmd->origId)) {
                ApplyRememberedPdfDrawStyle(lastCreatedAnnot);
            }
            if (lastCreatedAnnot) {
                RememberPdfDrawStyle(lastCreatedAnnot);
            }
            openAnnotationEdit = GetCommandBoolArg(cmd, kCmdArgOpenEdit, false);
        } break;

        case CmdSelectNextTheme:
            SelectNextTheme();
            break;

        case CmdToggleLightDarkTheme:
            ToggleLightDarkTheme();
            SaveSettings();
            break;

        case CmdSetDocumentImageDarkAuto:
        case CmdSetDocumentImageDarkOriginal:
        case CmdSetDocumentImageDarkTone:
            if (NeedsDocumentColorModeUI(win) && ThemePageUsesDarkPaper()) {
                PdfImageDarkStrategy strategy = PdfImageDarkStrategy::Auto;
                if (cmdId == CmdSetDocumentImageDarkOriginal) {
                    strategy = PdfImageDarkStrategy::Original;
                } else if (cmdId == CmdSetDocumentImageDarkTone) {
                    strategy = PdfImageDarkStrategy::Tone;
                }
                SetPdfImageDarkStrategy(strategy);
                if (GetPdfDocumentColorMode() == PdfDocumentColorMode::Light) {
                    SetPdfDocumentColorMode(PdfDocumentColorMode::Auto);
                }
                UpdateDocumentColors(true);
                for (MainWindow* w : gWindows) {
                    UpdatePdfDocumentColorModeToolbarButton(w);
                }
                SaveSettings();
            }
            break;

        case CmdSetPdfDocumentColorModeAuto:
        case CmdSetPdfDocumentColorModeBlack:
        case CmdSetPdfDocumentColorModeLight:
            if (NeedsDocumentColorModeUI(win)) {
                PdfDocumentColorMode mode = PdfDocumentColorMode::Auto;
                if (cmdId == CmdSetPdfDocumentColorModeLight) {
                    mode = PdfDocumentColorMode::Light;
                } else if (cmdId == CmdSetPdfDocumentColorModeBlack) {
                    mode = GetPdfDocumentColorMode() == PdfDocumentColorMode::Light ? PdfDocumentColorMode::Auto
                                                                                    : PdfDocumentColorMode::Light;
                }
                SetPdfDocumentColorMode(mode);
                UpdateDocumentColors(true);
                for (MainWindow* w : gWindows) {
                    UpdatePdfDocumentColorModeToolbarButton(w);
                }
                SaveSettings();
            }
            break;

        case CmdToggleDoubleClickWordLookup:
            gGlobalPrefs->enableDoubleClickWordLookup = !gGlobalPrefs->enableDoubleClickWordLookup;
            if (!gGlobalPrefs->enableDoubleClickWordLookup) {
                CloseWordLookup(true);
            }
            UpdateDoubleClickWordLookupToolbarButton(win);
            SaveSettings();
            break;

        case CmdToggleInverseSearch:
            // https://github.com/sumatrapdfreader/sumatrapdf/issues/5289
            // allow to temporarily disable invoking tex inverse search
            // with left mouse click
            extern bool gDisableInteractiveInverseSearch;
            gDisableInteractiveInverseSearch = !gDisableInteractiveInverseSearch;
            break;

        default:
            return DefWindowProc(hwnd, msg, wp, lp);
    }
    if (!lastCreatedAnnot) {
        return 0;
    }
    UpdateAnnotationsList(tab->editAnnotsWindow);

    EditAnnotFocus focusTarget = EditAnnotFocus::Default;
    if (GetCommandBoolArg(cmd, kCmdArgFocusEdit, false)) {
        focusTarget = EditAnnotFocus::Edit;
    } else if (GetCommandBoolArg(cmd, kCmdArgFocusList, false)) {
        focusTarget = EditAnnotFocus::List;
    }

    if (openAnnotationEdit) {
        ShowEditAnnotationsWindow(tab, lastCreatedAnnot, focusTarget);
        return 0;
    }

    // proper action for a given annotation type
    switch (lastCreatedAnnot->type) {
        case AnnotationType::Highlight:
        case AnnotationType::Squiggly:
        case AnnotationType::StrikeOut:
        case AnnotationType::Underline: {
            ToolbarUpdateStateForWindow(win, false);
            return 0;
        }
        case AnnotationType::FreeText: {
            StartFreeTextInPlaceEdit(win, lastCreatedAnnot);
            return 0;
        } break;
    }

    // A mark made from a menu or shortcut is finished. Click it later to edit.
    MainWindowRerenderAnnotationChange(win, lastCreatedAnnot->pageNo, lastCreatedAnnot);
    ToolbarUpdateStateForWindow(win, false);
    return 0;
}

// minimum size of the window
constexpr LONG kWinMinDx = 500;
constexpr LONG kWinMinDy = 320;

static LRESULT OnFrameGetMinMaxInfo(HWND hwnd, MINMAXINFO* info) {
    // limit windows min width to prevent render loop when siderbar is too big
    info->ptMinTrackSize.x = kWinMinDx - kSidebarMinDx + gGlobalPrefs->sidebarDx;
    info->ptMinTrackSize.y = kWinMinDy;
    // A maximized window is otherwise clamped to the work area. Fullscreen
    // keeps that style, so a sidebar click would uncover the taskbar.
    MainWindow* win = FindMainWindowByHwnd(hwnd);
    if (win && (win->isFullScreen || win->presentation)) {
        Rect fs = GetFullscreenRect(hwnd);
        info->ptMaxPosition.x = fs.x;
        info->ptMaxPosition.y = fs.y;
        info->ptMaxSize.x = fs.dx;
        info->ptMaxSize.y = fs.dy;
        info->ptMaxTrackSize.x = fs.dx;
        info->ptMaxTrackSize.y = fs.dy;
    }
    return 0;
}

// --- Caption code (moved from Caption.cpp) ---

#define UNDOCUMENTED_MENU_CLASS_NAME L"#32768"
#define DO_NOT_REOPEN_MENU_TIMER_ID 1
#define DO_NOT_REOPEN_MENU_DELAY_IN_MS 1
#define CBS_INACTIVE 5
#define NON_CLIENT_BAND 1

static HMENU GetUpdatedSystemMenu(HWND hwnd, bool changeDefaultItem) {
    HMENU menu = GetSystemMenu(hwnd, FALSE);
    SetWindowStyle(hwnd, WS_VISIBLE, false);

    bool maximized = IsZoomed(hwnd);
    EnableMenuItem(menu, SC_SIZE, maximized ? MF_GRAYED : MF_ENABLED);
    EnableMenuItem(menu, SC_MOVE, maximized ? MF_GRAYED : MF_ENABLED);
    EnableMenuItem(menu, SC_MINIMIZE, MF_ENABLED);
    EnableMenuItem(menu, SC_MAXIMIZE, maximized ? MF_GRAYED : MF_ENABLED);
    EnableMenuItem(menu, SC_CLOSE, MF_ENABLED);
    EnableMenuItem(menu, SC_RESTORE, maximized ? MF_ENABLED : MF_GRAYED);
    if (changeDefaultItem) {
        SetMenuDefaultItem(menu, maximized ? SC_RESTORE : SC_MAXIMIZE, FALSE);
    } else {
        SetMenuDefaultItem(menu, SC_CLOSE, FALSE);
    }

    SetWindowStyle(hwnd, WS_VISIBLE, true);
    return menu;
}

static void TrackCaptionPopupMenu(MainWindow* win, HMENU menu, Rect btnRect);

void OpenSystemMenu(MainWindow* win) {
    Rect r = win->captionBtn[CB_MENU].rect;
    HMENU systemMenu = GetUpdatedSystemMenu(win->hwndFrame, false);
    TrackCaptionPopupMenu(win, systemMenu, r);
}

static int CaptionButtonAt(MainWindow* win, HWND hwnd, Point pt) {
    UnmirrorRtl(hwnd, pt);
    for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
        if (win->captionBtn[i].visible && win->captionBtn[i].rect.Contains(pt)) {
            return i;
        }
    }
    return -1;
}

static bool CaptionButtonsOnFrame(MainWindow* win) {
    return win && win->tabsInTitlebar && !win->isFullScreen && !win->presentation;
}

static HWND CaptionButtonHost(MainWindow* win) {
    if (win->isFullScreen && !win->presentation && win->hwndToolbar) {
        return win->hwndToolbar;
    }
    return win->hwndFrame;
}

constexpr int kCaptionButtonHoverAccent = 8;
constexpr int kCaptionButtonPushedAccent = 12;

static bool CaptionButtonsActive(MainWindow* win) {
    return !win->captionBtn[CB_MINIMIZE].inactive;
}

static COLORREF CaptionSysButtonHotBg(COLORREF chromeBg) {
    return AccentColor(chromeBg, kCaptionButtonHoverAccent);
}

static COLORREF CaptionSysButtonPushedBg(COLORREF chromeBg) {
    return AccentColor(chromeBg, kCaptionButtonPushedAccent);
}

static Color CaptionInactiveIconColor(COLORREF chromeBg, COLORREF textCol) {
    auto mix = [](int fg, int bg) { return (fg * 42 + bg * 58) / 100; };
    return Color(mix(GetRValue(textCol), GetRValue(chromeBg)), mix(GetGValue(textCol), GetGValue(chromeBg)),
                 mix(GetBValue(textCol), GetBValue(chromeBg)));
}

static void RepaintButton(HWND, int btnIdx, MainWindow* win) {
    HWND host = CaptionButtonHost(win);
    if (win->captionBtn[btnIdx].visible) {
        RECT rc = ToRECT(win->captionBtn[btnIdx].rect);
        InvalidateRect(host, &rc, FALSE);
    } else {
        InvalidateRect(host, nullptr, FALSE);
    }
}

static void ClearAllHighlights(MainWindow* win) {
    for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
        if (win->captionBtn[i].highlighted || win->captionBtn[i].pressed) {
            win->captionBtn[i].highlighted = false;
            win->captionBtn[i].pressed = false;
            RepaintButton(win->hwndFrame, i, win);
        }
    }
}

// Modal dialogs must not open via an extra PostMessage hop after a popup menu:
// that loses foreground activation, so DialogBox disables the frame while the
// dialog stays behind it (freeze + beep). Queue while the menu is live; flush
// with a direct DialogBox call right after TrackPopupMenu returns.
static int gCaptionMenuTrackDepth = 0;
static void FlushPendingReadAloudDialogs(MainWindow* win);

static void TrackCaptionPopupMenu(MainWindow* win, HMENU menu, Rect btnRect) {
    SetForegroundWindow(win->hwndFrame);

    Rect anchor = MapLtrClientRectToScreen(win->hwndFrame, btnRect);
    uint flags = TPM_LEFTALIGN | TPM_TOPALIGN | TPM_VERTICAL;
    int x = anchor.x;
    int y = anchor.y + anchor.dy;
    if (IsUIRtl()) {
        x = anchor.x + anchor.dx;
        flags = TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_VERTICAL | TPM_LAYOUTRTL;
    }

    // rcExclude must cover the activating control so the opening click doesn't
    // dismiss the popup immediately (especially on mixed-DPI / PerMonitorV2).
    Rect exclude = anchor;
    exclude.Inflate(DpiScale(win->hwndFrame, 4), DpiScale(win->hwndFrame, 4));

    TPMPARAMS tpm{};
    tpm.cbSize = sizeof(TPMPARAMS);
    tpm.rcExclude = ToRECT(exclude);

    gCaptionMenuTrackDepth++;
    TrackPopupMenuEx(menu, flags, x, y, win->hwndFrame, &tpm);
    gCaptionMenuTrackDepth--;

    // Win32 menu tracking requires this so the next menu can receive input.
    PostMessageW(win->hwndFrame, WM_NULL, 0, 0);
    FlushPendingReadAloudDialogs(win);
}

static void MenuBarAsPopupMenu(MainWindow* win, Rect btnRect) {
    if (!win->menu || GetMenuItemCount(win->menu) <= 0) {
        RebuildMenuBarForWindow(win);
    }
    HMENU popup = BuildMenubarPopupMenu(win);
    if (GetMenuItemCount(popup) <= 0) {
        DestroyMenu(popup);
        return;
    }

    // Retarget win->menu while tracking so UpdateAppMenu / checkmarks / File
    // rebuild apply to this tree. Destroy the whole popup afterward.
    HMENU savedMenu = win->menu;
    win->menu = popup;
    MenuRefreshStateForWindow(win);
    MarkMenuOwnerDraw(popup, false, false);
    TrackCaptionPopupMenu(win, popup, btnRect);
    win->menu = savedMenu;

    FreeMenuOwnerDrawInfoData(popup, true);
    DestroyMenu(popup);
}

static void HandleCaptionClick(MainWindow* win, int btnIdx) {
    switch (btnIdx) {
        case CB_MINIMIZE:
            PostMessageW(win->hwndFrame, WM_SYSCOMMAND, SC_MINIMIZE, 0);
            break;
        case CB_MAXIMIZE:
            // From fullscreen this is "go to a maximized window", not restore.
            if (win->isFullScreen) {
                ExitFullScreen(win, true);
                if (!win->preserveSavedWindowState) {
                    SaveSettings();
                }
            } else {
                PostMessageW(win->hwndFrame, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
            }
            break;
        case CB_RESTORE:
            PostMessageW(win->hwndFrame, WM_SYSCOMMAND, SC_RESTORE, 0);
            break;
        case CB_FULLSCREEN:
            ToggleFullScreen(win, false);
            break;
        case CB_CLOSE:
            PostMessageW(win->hwndFrame, WM_SYSCOMMAND, SC_CLOSE, 0);
            break;
        case CB_MENU: {
            BOOL hadTimer = KillTimer(win->hwndFrame, DO_NOT_REOPEN_MENU_TIMER_ID);
            if (!hadTimer && !win->isMenuOpen) {
                Rect r = win->captionBtn[CB_MENU].rect;
                win->isMenuOpen = true;
                RepaintButton(win->hwndFrame, CB_MENU, win);
                MenuBarAsPopupMenu(win, r);
                win->isMenuOpen = false;
                RepaintButton(win->hwndFrame, CB_MENU, win);
                SetTimer(win->hwndFrame, DO_NOT_REOPEN_MENU_TIMER_ID, DO_NOT_REOPEN_MENU_DELAY_IN_MS, nullptr);
            }
            HwndSetFocus(win->hwndFrame);
            break;
        }
    }
}

// Windows 11 caption buttons are 46px wide with a 10px Segoe Fluent glyph.
// Height still fills this caption row. Buttons sit flush, the same as the system.
constexpr int kCaptionButtonWidthDip = 46;
constexpr int kCaptionButtonGapDip = 0;
constexpr int kTabsButtonGapDip = 32;
constexpr int kCaptionChromeGlyphDip = 10;

static CaptionSysButtonKind CaptionSysButtonKindFromId(MainWindow* win, int button);

static int CaptionSysButtonWidth(HWND hwnd) {
    return DpiScale(hwnd, kCaptionButtonWidthDip);
}

static void LayoutCaptionSysButtons(MainWindow* win, Rect& rc, int btnY, int btnDy, bool maximized) {
    int btnDx = CaptionSysButtonWidth(win->hwndFrame);
    int gap = DpiScale(win->hwndFrame, kCaptionButtonGapDip);
    bool placed = false;
    auto place = [&](int id, bool visible) {
        if (!visible) {
            win->captionBtn[id].visible = false;
            return;
        }
        if (placed) {
            rc.dx -= gap;
        }
        int x = rc.x + rc.dx - btnDx;
        win->captionBtn[id].rect = {x, btnY, btnDx, btnDy};
        win->captionBtn[id].visible = true;
        rc.dx -= btnDx;
        placed = true;
    };

    // Minimize, maximize/restore, fullscreen, close. Maximize and restore share one slot.
    bool showFullscreen = !gPluginMode && HasPermission(Perm::FullscreenAccess);
    place(CB_CLOSE, true);
    place(CB_FULLSCREEN, showFullscreen);
    if (placed) {
        rc.dx -= gap;
    }
    int x = rc.x + rc.dx - btnDx;
    win->captionBtn[CB_RESTORE].rect = {x, btnY, btnDx, btnDy};
    win->captionBtn[CB_RESTORE].visible = maximized;
    win->captionBtn[CB_MAXIMIZE].rect = {x, btnY, btnDx, btnDy};
    win->captionBtn[CB_MAXIMIZE].visible = !maximized;
    rc.dx -= btnDx;
    placed = true;
    place(CB_MINIMIZE, true);
}

static const char* WindowButtonTipText(MainWindow* win, int button) {
    switch (button) {
        case CB_MINIMIZE:
            return _TRA("Minimize");
        case CB_MAXIMIZE:
            return _TRA("Maximize");
        case CB_RESTORE:
            return _TRA("Restore window");
        case CB_FULLSCREEN:
            return win->isFullScreen ? _TRA("Exit Fullscreen (Esc)") : _TRA("Toggle Fullscreen (F11)");
        case CB_CLOSE:
            return _TRA("Close");
    }
    return nullptr;
}

void UpdateWindowCaptionButtonTooltips(MainWindow* win) {
    if (!win) {
        return;
    }
    HWND host = nullptr;
    if (win->isFullScreen && !win->presentation && win->hwndToolbar) {
        host = win->hwndToolbar;
    } else if (CaptionButtonsOnFrame(win)) {
        host = win->hwndFrame;
    }
    if (!host) {
        delete win->windowBtnTip;
        win->windowBtnTip = nullptr;
        win->windowBtnTipHost = nullptr;
        for (int i = 0; i < CB_BTN_COUNT; i++) {
            win->windowBtnTipId[i] = 0;
        }
        return;
    }
    if (win->windowBtnTip && win->windowBtnTipHost != host) {
        delete win->windowBtnTip;
        win->windowBtnTip = nullptr;
        for (int i = 0; i < CB_BTN_COUNT; i++) {
            win->windowBtnTipId[i] = 0;
        }
    }
    if (!win->windowBtnTip) {
        win->windowBtnTip = new Tooltip();
        Tooltip::CreateArgs args;
        args.parent = host;
        win->windowBtnTip->Create(args);
        win->windowBtnTipHost = host;
    }
    for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
        const char* text = WindowButtonTipText(win, i);
        bool want = text && win->captionBtn[i].visible;
        if (!want) {
            if (win->windowBtnTipId[i]) {
                win->windowBtnTip->Delete(win->windowBtnTipId[i]);
                win->windowBtnTipId[i] = 0;
            }
            continue;
        }
        Rect rc = win->captionBtn[i].rect;
        if (!win->windowBtnTipId[i]) {
            win->windowBtnTipId[i] = win->windowBtnTip->Add(text, rc, false);
        } else {
            win->windowBtnTip->Update(win->windowBtnTipId[i], text, rc, false);
        }
    }
}

static bool IsFullscreenToolbarWindowButton(int id) {
    return id == CB_MINIMIZE || id == CB_MAXIMIZE || id == CB_FULLSCREEN || id == CB_CLOSE;
}

int FullscreenToolbarWindowButtonsDx(MainWindow* win) {
    if (!win || !win->isFullScreen || win->presentation || !win->hwndToolbar) {
        return 0;
    }
    HWND hwnd = win->hwndToolbar;
    int w = CaptionSysButtonWidth(hwnd);
    int gap = DpiScale(hwnd, kCaptionButtonGapDip);
    return 4 * w + 3 * gap;
}

void LayoutFullscreenToolbarWindowButtons(MainWindow* win) {
    if (!win || !win->hwndToolbar || !win->isFullScreen || win->presentation) {
        return;
    }
    RECT trc{};
    GetClientRect(win->hwndToolbar, &trc);
    int btnDx = CaptionSysButtonWidth(win->hwndToolbar);
    int btnDy = trc.bottom - trc.top;
    if (btnDx < 1 || btnDy < 1) {
        return;
    }
    int x = trc.right;
    int gap = DpiScale(win->hwndToolbar, kCaptionButtonGapDip);
    bool placed = false;
    auto place = [&](int id) {
        if (placed) {
            x -= gap;
        }
        x -= btnDx;
        win->captionBtn[id].id = id;
        win->captionBtn[id].rect = {x, 0, btnDx, btnDy};
        win->captionBtn[id].visible = true;
        placed = true;
    };
    win->captionBtn[CB_MENU].visible = false;
    win->captionBtn[CB_RESTORE].visible = false;
    place(CB_CLOSE);
    place(CB_FULLSCREEN);
    place(CB_MAXIMIZE);
    place(CB_MINIMIZE);
    UpdateWindowCaptionButtonTooltips(win);
    InvalidateRect(win->hwndToolbar, nullptr, FALSE);
}

void PaintFullscreenToolbarWindowButtons(MainWindow* win, HDC hdc) {
    if (!win || !hdc || !win->isFullScreen || win->presentation) {
        return;
    }
    int glyph = DpiScale(win->hwndToolbar ? win->hwndToolbar : win->hwndFrame, kCaptionChromeGlyphDip);
    int ids[] = {CB_MINIMIZE, CB_MAXIMIZE, CB_FULLSCREEN, CB_CLOSE};
    for (int id : ids) {
        ButtonInfo* bi = &win->captionBtn[id];
        if (!bi->visible) {
            continue;
        }
        DrawCaptionSysButton(hdc, CaptionSysButtonKindFromId(win, id), bi->rect, ThemeChromeBackgroundColor(),
                             ThemeWindowTextColor(), glyph, bi->highlighted, bi->pressed, !bi->inactive);
    }
}

bool OnFullscreenToolbarWindowButtonMsg(MainWindow* win, HWND hwnd, UINT msg, WPARAM, LPARAM lp) {
    if (!win || !win->isFullScreen || win->presentation) {
        return false;
    }
    Point pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    int btnIdx = CaptionButtonAt(win, hwnd, pt);
    bool onButton = IsFullscreenToolbarWindowButton(btnIdx);
    if (msg == WM_MOUSEMOVE) {
        bool allowHover = CaptionButtonsActive(win);
        for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
            bool windowBtn = IsFullscreenToolbarWindowButton(i);
            bool shouldHighlight = allowHover && windowBtn && i == btnIdx;
            if (win->captionBtn[i].highlighted != shouldHighlight) {
                win->captionBtn[i].highlighted = shouldHighlight;
                RepaintButton(hwnd, i, win);
            }
        }
        if (onButton && allowHover) {
            TrackMouseLeave(hwnd);
        }
        return false;
    }
    if (msg == WM_MOUSELEAVE) {
        ClearAllHighlights(win);
        return false;
    }
    if (msg == WM_LBUTTONDBLCLK) {
        return onButton;
    }
    if (msg == WM_LBUTTONDOWN) {
        if (!onButton || !CaptionButtonsActive(win)) {
            return false;
        }
        win->captionBtn[btnIdx].pressed = true;
        RepaintButton(hwnd, btnIdx, win);
        SetCapture(hwnd);
        return true;
    }
    if (msg == WM_LBUTTONUP) {
        // The toolbar captures the mouse for its own buttons. That capture is not
        // ours; eating the button-up here drops the toolbar's WM_COMMAND.
        int pressedId = -1;
        for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
            if (!win->captionBtn[i].pressed || !IsFullscreenToolbarWindowButton(i)) {
                continue;
            }
            win->captionBtn[i].pressed = false;
            RepaintButton(hwnd, i, win);
            pressedId = i;
        }
        if (pressedId < 0) {
            return false;
        }
        if (GetCapture() == hwnd) {
            ReleaseCapture();
        }
        if (pressedId == btnIdx) {
            HandleCaptionClick(win, pressedId);
        }
        return true;
    }
    return false;
}

void RelayoutCaption(MainWindow* win) {
    for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
        win->captionBtn[i].id = i;
    }
    Rect rc = win->captionRect;
    bool maximized = IsZoomed(win->hwndFrame);
    bool showingMenuBar = IsMenubarVisible() && IsShowingMenuBarRebar(win);
    int tabHeight = GetTabbarHeight(win->hwndFrame);

    if (showingMenuBar) {
        // Two-row layout:
        //   Row 1 (top): menu bar rebar, [drag area], min/max/close
        //   Row 2: tabs, [drag area]
        // Menu bar goes all the way to the top for compactness.

        // Get menu bar natural height; RB_GETBARHEIGHT underreports by 1px without WS_BORDER
        int menuBarDy = (int)SendMessageW(win->hwndMenuReBar, RB_GETBARHEIGHT, 0, 0) + 1;

        int row1Y = rc.y;
        int row2Y = rc.y + menuBarDy;

        int btnDy = menuBarDy;
        LayoutCaptionSysButtons(win, rc, row1Y, btnDy, maximized);

        // CB_MENU hidden when menu bar rebar is showing
        win->captionBtn[CB_MENU].rect = {rc.x, row1Y, menuBarDy, menuBarDy};
        win->captionBtn[CB_MENU].visible = false;

        // Menu bar rebar in row 1, natural width
        int menuBarWidth = rc.dx; // default: fill available
        if (win->hwndMenuToolbar) {
            int btnCount = (int)SendMessageW(win->hwndMenuToolbar, TB_BUTTONCOUNT, 0, 0);
            if (btnCount > 0) {
                RECT lastBtn;
                SendMessageW(win->hwndMenuToolbar, TB_GETITEMRECT, btnCount - 1, (LPARAM)&lastBtn);
                int naturalWidth = lastBtn.right + GetSystemMetrics(SM_CXBORDER) * 2;
                if (naturalWidth < rc.dx) {
                    menuBarWidth = naturalWidth;
                }
            }
        }

        bool hasFileTabs = WindowHasFileTabs(win);

        DeferWinPosHelper dh;
        dh.SetWindowPos(win->hwndMenuReBar, nullptr, rc.x, row1Y, menuBarWidth, menuBarDy, SWP_NOZORDER);

        if (hasFileTabs) {
            // Row 2: tabs
            win->tabsCtrl->SetIsVisible(true);
            dh.SetWindowPos(win->tabsCtrl->hwnd, nullptr, rc.x, row2Y, rc.dx, tabHeight, SWP_NOZORDER);
        } else {
            // no file tabs: hide tab bar, single-row caption
            win->tabsCtrl->SetIsVisible(false);
        }
        dh.End();
    } else {
        // Single-row layout (original)
        int btnDy = rc.y + rc.dy;
        LayoutCaptionSysButtons(win, rc, 0, btnDy, maximized);

        // tabs fill the full caption height (rc.dy)
        int tabDy = rc.dy;
        rc.y += rc.dy - tabDy;

        win->captionBtn[CB_MENU].rect = {rc.x, rc.y, tabDy, tabDy};
        win->captionBtn[CB_MENU].visible = true;
        rc.x += tabDy;
        rc.dx -= tabDy;

        // leave a gap between the tab bar and the minimize button
        rc.dx -= DpiScale(win->hwndFrame, kTabsButtonGapDip);

        DeferWinPosHelper dh;
        dh.SetWindowPos(win->tabsCtrl->hwnd, nullptr, rc.x, rc.y, rc.dx, tabDy, SWP_NOZORDER);
        dh.End();
    }

    UpdateTabWidth(win);
    UpdateWindowCaptionButtonTooltips(win);

    for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
        if (win->captionBtn[i].visible) {
            RECT r = ToRECT(win->captionBtn[i].rect);
            InvalidateRect(win->hwndFrame, &r, FALSE);
        }
    }
}

static CaptionSysButtonKind CaptionSysButtonKindFromId(MainWindow* win, int button) {
    switch (button) {
        case CB_MINIMIZE:
            return CaptionSysButtonKind::Minimize;
        case CB_MAXIMIZE:
            return CaptionSysButtonKind::Maximize;
        case CB_RESTORE:
            return CaptionSysButtonKind::Restore;
        case CB_FULLSCREEN:
            return (win && win->isFullScreen) ? CaptionSysButtonKind::ExitFullscreen
                                              : CaptionSysButtonKind::EnterFullscreen;
        case CB_CLOSE:
            return CaptionSysButtonKind::Close;
    }
    return CaptionSysButtonKind::Close;
}

static void DrawCaptionButton(MainWindow* win, HDC hdc, ButtonInfo* bi) {
    int button = bi->id;
    if (!bi->visible) {
        return;
    }
    Rect rButton = bi->rect;
    Rect rc = rButton;

    bool isSysButton = (button == CB_MINIMIZE || button == CB_MAXIMIZE || button == CB_RESTORE ||
                        button == CB_FULLSCREEN || button == CB_CLOSE);

    int stateId;
    if (bi->pressed) {
        stateId = CBS_PUSHED;
    } else if (bi->highlighted) {
        stateId = CBS_HOT;
    } else if (bi->inactive) {
        stateId = CBS_INACTIVE;
    } else {
        stateId = CBS_NORMAL;
    }

    Graphics gfx(hdc);
    gfx.SetSmoothingMode(Gdiplus::SmoothingModeNone);

    if (isSysButton) {
        DrawCaptionSysButton(hdc, CaptionSysButtonKindFromId(win, button), rc, ThemeChromeBackgroundColor(),
                             ThemeWindowTextColor(), DpiScale(win->hwndFrame, kCaptionChromeGlyphDip),
                             stateId == CBS_HOT, stateId == CBS_PUSHED, stateId != CBS_INACTIVE);
    } else if (button == CB_MENU) {
        COLORREF bgc = ThemeChromeBackgroundColor();
        SolidBrush bgBrMenu(GdiRgbFromCOLORREF(bgc));
        gfx.FillRectangle(&bgBrMenu, rButton.x, rButton.y, rButton.dx, rButton.dy);

        if (win->isMenuOpen) {
            stateId = CBS_PUSHED;
        }
        bool isHot = (stateId == CBS_HOT) || win->isMenuOpen;
        bool isPushed = (stateId == CBS_PUSHED) || win->isMenuOpen;
        bool isInactive = (stateId == CBS_INACTIVE);
        if (!isInactive && (isHot || isPushed)) {
            COLORREF hotBg = isPushed ? CaptionSysButtonPushedBg(bgc) : CaptionSysButtonHotBg(bgc);
            SolidBrush hotBr(GdiRgbFromCOLORREF(hotBg));
            gfx.FillRectangle(&hotBr, rButton.x, rButton.y, rButton.dx, rButton.dy);
        }

        COLORREF tc = ThemeWindowTextColor();
        Color menuIconCol;
        if (isInactive) {
            menuIconCol = CaptionInactiveIconColor(bgc, tc);
        } else {
            menuIconCol = Color(GetRValue(tc), GetGValue(tc), GetBValue(tc));
        }
        // Snap the bars to whole pixels so all three have identical edges at fractional DPI.
        int stroke = std::max(1, MulDiv(rc.dy, 1, 32));
        int width = std::max(3, MulDiv(rc.dx, 2, 5));
        int gap = std::max(stroke + 1, MulDiv(rc.dy, 1, 7));
        int x = rc.x + (rc.dx - width) / 2;
        int y = rc.y + (rc.dy - stroke) / 2;
        SolidBrush bars(menuIconCol);
        for (int row = -1; row <= 1; row++) {
            gfx.FillRectangle(&bars, x, y + row * gap, width, stroke);
        }
    }
}

static WCHAR gMenuAccelPressed = 0;

static bool SetMaximizedClientRectToWorkArea(RECT* r) {
    HMONITOR monitor = MonitorFromRect(r, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!monitor || !GetMonitorInfoW(monitor, &mi)) {
        return false;
    }

    *r = mi.rcWork;
    return true;
}

// A maximized window extends a few pixels past the monitor, including onto
// the neighboring monitor. Restore clears WS_MAXIMIZE before the rect shrinks,
// and that leftover rect must not be treated as an ordinary window.
static bool RectIsMaximizedMonitorOverflow(const RECT& wr) {
    HMONITOR monitor = MonitorFromRect(&wr, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!monitor || !GetMonitorInfoW(monitor, &mi)) {
        return false;
    }
    int frameX = GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
    int frameY = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
    int limit = (frameX > frameY ? frameX : frameY) + 4;
    int overL = mi.rcMonitor.left - wr.left;
    int overT = mi.rcMonitor.top - wr.top;
    int overR = wr.right - mi.rcMonitor.right;
    int overB = wr.bottom - mi.rcWork.bottom;
    if (overL < 1 || overT < 1 || overR < 1 || overB < 0) {
        return false;
    }
    if (overL > limit || overT > limit || overR > limit || overB > limit) {
        return false;
    }
    return wr.bottom <= mi.rcMonitor.bottom;
}

// A maximized window rect extends past the monitor, including onto the
// neighboring monitor. Fullscreen must not give the client that overflow
// while the window is still that rect. The settled fullscreen rect is the
// monitor, so the intersection leaves that client unchanged.
static void SetFullscreenClientRectToMonitor(RECT* r) {
    HMONITOR monitor = MonitorFromRect(r, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!monitor || !GetMonitorInfoW(monitor, &mi)) {
        return;
    }
    RECT clipped{};
    if (IntersectRect(&clipped, r, &mi.rcMonitor)) {
        *r = clipped;
    }
}

// Win11 corner radius is ~8 DIP. Clip painting to that curve so the custom
// caption does not square off the DWM rounded corners.
static int RestoredWindowCornerRadius(HWND hwnd) {
    int r = DpiScale(hwnd, 8);
    if (r < 1) {
        r = 1;
    }
    return r;
}

static HRGN CreateRestoredWindowRoundRgn(HWND hwnd, int width, int height) {
    if (!hwnd || IsZoomed(hwnd) || width < 2 || height < 2) {
        return nullptr;
    }
    int r = RestoredWindowCornerRadius(hwnd);
    return CreateRoundRectRgn(0, 0, width + 1, height + 1, r * 2, r * 2);
}

static bool HwndHasWindowRgn(HWND hwnd) {
    RECT rc{};
    return hwnd && GetWindowRgnBox(hwnd, &rc) != ERROR;
}

// SetWindowRgn(..., TRUE) repaints immediately. During a fullscreen exit that
// repaint shows the maximized overflow on the neighboring monitor, even while
// WM_SETREDRAW is off. Leave the repaint to EndFrameRedrawSuppression.
static BOOL FrameRegionRedraw(HWND hwnd) {
    MainWindow* win = FindMainWindowByHwnd(hwnd);
    if (win && win->suppressFrameRedraw) {
        return FALSE;
    }
    return TRUE;
}

static void ClearHwndWindowRgn(HWND hwnd) {
    if (HwndHasWindowRgn(hwnd)) {
        SetWindowRgn(hwnd, nullptr, FrameRegionRedraw(hwnd));
    }
}

static bool HwndOverlapsRestoredWindowCorner(HWND frame, HWND child, int radius) {
    RECT frc{};
    RECT crc{};
    if (!GetWindowRect(frame, &frc) || !GetWindowRect(child, &crc)) {
        return false;
    }
    RECT corners[4] = {
        {frc.left, frc.top, frc.left + radius, frc.top + radius},
        {frc.right - radius, frc.top, frc.right, frc.top + radius},
        {frc.left, frc.bottom - radius, frc.left + radius, frc.bottom},
        {frc.right - radius, frc.bottom - radius, frc.right, frc.bottom},
    };
    for (RECT& corner : corners) {
        RECT hit{};
        if (IntersectRect(&hit, &crc, &corner)) {
            return true;
        }
    }
    return false;
}

// Canvas and sidebar children sit 1px inside the frame, so they still cover the
// 8 DIP corner arcs. Clip those children to the window curve.
static void ClipHwndToRestoredWindowCorners(MainWindow* win, HWND hwnd) {
    if (!win || !hwnd) {
        return;
    }
    HWND frame = win->hwndFrame;
    bool round =
        win->tabsInTitlebar && !win->isFullScreen && !win->presentation && !IsZoomed(frame) && !IsIconic(frame);
    if (!round || !IsWindowVisible(hwnd)) {
        ClearHwndWindowRgn(hwnd);
        return;
    }
    int radius = RestoredWindowCornerRadius(frame);
    if (!HwndOverlapsRestoredWindowCorner(frame, hwnd, radius)) {
        ClearHwndWindowRgn(hwnd);
        return;
    }
    RECT frc{};
    RECT crc{};
    GetWindowRect(frame, &frc);
    GetWindowRect(hwnd, &crc);
    HRGN rgn = CreateRoundRectRgn(frc.left - crc.left, frc.top - crc.top, frc.right - crc.left + 1,
                                  frc.bottom - crc.top + 1, radius * 2, radius * 2);
    if (!rgn) {
        return;
    }
    if (!SetWindowRgn(hwnd, rgn, TRUE)) {
        DeleteObject(rgn);
    }
}

// A maximized rect extends past the monitor. Hide that overflow before the
// caption comes off, and keep it hidden until the window rect is the monitor.
static void ClipFullscreenOverflowToMonitor(HWND hwnd) {
    if (!hwnd) {
        return;
    }
    Rect current = WindowRect(hwnd);
    Rect vis = current.Intersect(GetFullscreenRect(hwnd));
    Rect normal = PlacementNormalRect(hwnd);
    if (vis.IsEmpty() || vis == current) {
        ClearHwndWindowRgn(hwnd);
    } else {
        RECT have{};
        int wantL = vis.x - current.x;
        int wantT = vis.y - current.y;
        int wantR = vis.Right() - current.x;
        int wantB = vis.Bottom() - current.y;
        if (GetWindowRgnBox(hwnd, &have) != ERROR && have.left == wantL && have.top == wantT && have.right == wantR &&
            have.bottom == wantB) {
            if (!normal.IsEmpty()) {
                KeepPlacementNormalRect(hwnd, normal);
            }
            return;
        }
        HRGN rgn = CreateRectRgn(wantL, wantT, wantR, wantB);
        if (rgn && !SetWindowRgn(hwnd, rgn, FrameRegionRedraw(hwnd))) {
            DeleteObject(rgn);
        }
    }
    if (!normal.IsEmpty()) {
        KeepPlacementNormalRect(hwnd, normal);
    }
}

// DWM does not clip this custom caption to rounded corners, so the frame
// itself uses a rounded region while the window is restored.
static void UpdateRestoredWindowRoundRgn(MainWindow* win) {
    if (!win || !win->hwndFrame) {
        return;
    }
    HWND hwnd = win->hwndFrame;
    bool round = win->tabsInTitlebar && !win->isFullScreen && !win->presentation && !IsZoomed(hwnd) && !IsIconic(hwnd);
    // SetWindowRgn can rewrite WINDOWPLACEMENT. Keep the restored size so a
    // later caption double-click still has a small window to return to.
    Rect normal = PlacementNormalRect(hwnd);
    Rect current = WindowRect(hwnd);
    if (win->isFullScreen || win->presentation) {
        ClipFullscreenOverflowToMonitor(hwnd);
        return;
    }
    RECT currentRc = ToRECT(current);
    if (RectIsMaximizedMonitorOverflow(currentRc)) {
        // Restore drops the maximized state while the window rect is still the
        // overflow rect. Keep that overflow off the neighboring monitor.
        ClipFullscreenOverflowToMonitor(hwnd);
        return;
    }
    // Exit clears the fullscreen flag before the window leaves the monitor.
    // A restored round region sized to that monitor rect moves with the window
    // when maximize shifts the origin onto the neighbor.
    if (current == GetFullscreenRect(hwnd)) {
        ClearHwndWindowRgn(hwnd);
        return;
    }
    if (!round) {
        ClearHwndWindowRgn(hwnd);
    } else if (current.dx >= 2 && current.dy >= 2) {
        int radius = RestoredWindowCornerRadius(hwnd);
        HRGN rgn = CreateRoundRectRgn(0, 0, current.dx + 1, current.dy + 1, radius * 2, radius * 2);
        if (rgn && !SetWindowRgn(hwnd, rgn, FrameRegionRedraw(hwnd))) {
            DeleteObject(rgn);
        }
    }
    if (IsZoomed(hwnd) && !normal.IsEmpty()) {
        KeepPlacementNormalRect(hwnd, normal);
    } else if (!IsZoomed(hwnd) && !win->isFullScreen && !win->presentation && WindowRect(hwnd) != current) {
        SetWindowPos(hwnd, nullptr, current.x, current.y, current.dx, current.dy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static void ClipRestoredWindowChildrenToRoundCorners(MainWindow* win) {
    if (!win || !win->hwndFrame) {
        return;
    }
    ClipHwndToRestoredWindowCorners(win, win->hwndCanvas);
    ClipHwndToRestoredWindowCorners(win, win->hwndTocBox);
    ClipHwndToRestoredWindowCorners(win, win->hwndFavBox);
    ClipHwndToRestoredWindowCorners(win, win->hwndSidebarThumbs);
    ClipHwndToRestoredWindowCorners(win, win->hwndAiSidebar);
    ClipHwndToRestoredWindowCorners(win, win->hwndPdfSplit);
    if (win->sidebarSplitter) {
        ClipHwndToRestoredWindowCorners(win, win->sidebarSplitter->hwnd);
    }
    if (win->favSplitter) {
        ClipHwndToRestoredWindowCorners(win, win->favSplitter->hwnd);
    }
    if (win->overlayScrollV) {
        ClipHwndToRestoredWindowCorners(win, win->overlayScrollV->hwnd);
    }
    if (win->overlayScrollH) {
        ClipHwndToRestoredWindowCorners(win, win->overlayScrollH->hwnd);
    }
}

// After children are clipped to the curve, fill the corner squares with chrome
// and stroke the rounded border so the arc stays visible. Clip to the curve so
// the pixels outside it stay unpainted.
static void PaintRestoredWindowRoundBorder(HWND hwnd, HDC hdc, const RECT& clientRc, int cornerR) {
    if (!hwnd || !hdc || IsZoomed(hwnd) || cornerR < 1) {
        return;
    }
    HRGN round = CreateRoundRectRgn(0, -1, clientRc.right + 1, clientRc.bottom + 2, cornerR * 2, cornerR * 2);
    if (round) {
        ExtSelectClipRgn(hdc, round, RGN_AND);
    }
    HBRUSH chrome = CreateSolidBrush(ThemeChromeBackgroundColor());
    RECT corners[4] = {
        {0, -1, cornerR, cornerR - 1},
        {clientRc.right - cornerR, -1, clientRc.right, cornerR - 1},
        {0, clientRc.bottom + 1 - cornerR, cornerR, clientRc.bottom + 1},
        {clientRc.right - cornerR, clientRc.bottom + 1 - cornerR, clientRc.right, clientRc.bottom + 1},
    };
    for (RECT& corner : corners) {
        FillRect(hdc, &corner, chrome);
    }
    DeleteObject(chrome);

    HPEN pen = CreatePen(PS_SOLID, 1, ThemeFrameBorderColor());
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    RoundRect(hdc, 0, -1, clientRc.right, clientRc.bottom + 1, cornerR * 2, cornerR * 2);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
    if (round) {
        DeleteObject(round);
    }
}

// Undocumented messages. The theme sends them to draw the standard caption
// and frame. A custom caption already owns that area, so the native draw
// flashes the system caption color and title text.
constexpr UINT kWmNcUahDrawCaption = 0x00AE;
constexpr UINT kWmNcUahDrawFrame = 0x00AF;

// Exit clears fullscreen before the window leaves the monitor. The 1px NC
// strip is still the monitor edge then, and painting it gray flashes a line.
static bool FrameStillCoversMonitor(HWND hwnd) {
    return hwnd && WindowRect(hwnd) == GetFullscreenRect(hwnd);
}

static LRESULT CustomCaptionFrameProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, bool* callDef, MainWindow* win) {
    switch (msg) {
        case WM_SETTINGCHANGE:
            if (wp == SPI_SETNONCLIENTMETRICS) {
                RelayoutCaption(win);
            }
            break;

        case WM_SETTEXT: {
            // DefWindowProc stores the title, then paints the standard caption.
            // Keep the title for the taskbar and skip that paint.
            bool wasVisible = (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE) != 0;
            bool restoreRedraw = !win->suppressFrameRedraw;
            if (restoreRedraw) {
                SendMessageW(hwnd, WM_SETREDRAW, FALSE, 0);
                if (wasVisible) {
                    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
                    if ((style & WS_VISIBLE) == 0) {
                        SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_VISIBLE);
                    }
                }
            }
            LRESULT setTextRes = DefWindowProcW(hwnd, WM_SETTEXT, wp, lp);
            if (restoreRedraw) {
                SendMessageW(hwnd, WM_SETREDRAW, TRUE, 0);
            }
            *callDef = false;
            return setTextRes;
        }

        case kWmNcUahDrawCaption:
        case kWmNcUahDrawFrame:
            *callDef = false;
            return 0;

        case WM_NCPAINT: {
            if (win && (win->isFullScreen || win->presentation || FrameStillCoversMonitor(hwnd))) {
                *callDef = false;
                return 0;
            }
            // paint the 1px NC strips at top/bottom with the correct color
            HDC hdc = GetWindowDC(hwnd);
            if (hdc) {
                Rect wr = WindowRect(hwnd);
                // window DC is in window coordinates (origin at top-left of window)
                HRGN clip = CreateRestoredWindowRoundRgn(hwnd, wr.dx, wr.dy);
                if (clip) {
                    SelectClipRgn(hdc, clip);
                }
                HBRUSH br = CreateSolidBrush(ThemeFrameBorderColor());
                RECT rcTop = {0, 0, wr.dx, 1};
                FillRect(hdc, &rcTop, br);
                if (!IsZoomed(hwnd)) {
                    RECT rcBottom = {0, wr.dy - 1, wr.dx, wr.dy};
                    FillRect(hdc, &rcBottom, br);
                }
                DeleteObject(br);
                if (clip) {
                    SelectClipRgn(hdc, nullptr);
                    DeleteObject(clip);
                }
                ReleaseDC(hwnd, hdc);
            }
            *callDef = false;
            return 0;
        }

        case WM_ERASEBKGND:
            if (!win->isFullScreen && !win->presentation) {
                // WM_PAINT draws the caption background and buttons together
                // from a buffer, and fills the remaining exposed frame gaps.
                // Erasing first makes the menu glyph disappear
                // between resize paints.
                *callDef = false;
                return TRUE;
            }
            break;

        case WM_PAINT: {
            if (win->isFullScreen || win->presentation) {
                break; // no custom caption painting in fullscreen
            }
            if (FrameStillCoversMonitor(hwnd)) {
                PAINTSTRUCT ps;
                BeginPaint(hwnd, &ps);
                EndPaint(hwnd, &ps);
                *callDef = false;
                return 0;
            }
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            LogRedraw("WM_PAINT", hwnd, &ps.rcPaint);

            Rect cr = win->captionRect;
            // captionArea spans from (0,0) to include the border on top/left
            Rect captionArea = {0, 0, cr.x + cr.dx, cr.y + cr.dy};
            DoubleBuffer buffer(hwnd, captionArea);
            HDC memDC = buffer.GetDC();
            RECT clientRc{};
            GetClientRect(hwnd, &clientRc);
            int cornerR = DpiScale(hwnd, 8);
            if (cornerR < 1) {
                cornerR = 1;
            }
            // Client origin sits 1px below the window top, so shift the window curve into client space.
            HRGN captionClip = nullptr;
            if (!IsZoomed(hwnd) && clientRc.right > 1 && clientRc.bottom > 1) {
                captionClip =
                    CreateRoundRectRgn(0, -1, clientRc.right + 1, clientRc.bottom + 2, cornerR * 2, cornerR * 2);
                if (captionClip) {
                    SelectClipRgn(memDC, captionClip);
                }
            }
            {
                HBRUSH brCap = CreateSolidBrush(ThemeChromeBackgroundColor());
                RECT rcFill = ToRECT(captionArea);
                FillRect(memDC, &rcFill, brCap);
                DeleteObject(brCap);
            }
            for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
                DrawCaptionButton(win, memDC, &win->captionBtn[i]);
            }
            if (captionClip) {
                SelectClipRgn(memDC, nullptr);
                DeleteObject(captionClip);
            }
            buffer.Flush(hdc);

            // paint the 3px border outside the caption area
            // (WS_CLIPCHILDREN prevents painting over child windows)
            {
                RECT rcCaption = ToRECT(captionArea);
                ExcludeClipRect(hdc, rcCaption.left, rcCaption.top, rcCaption.right, rcCaption.bottom);
                HRGN frameClip = nullptr;
                if (!IsZoomed(hwnd) && clientRc.right > 1 && clientRc.bottom > 1) {
                    frameClip =
                        CreateRoundRectRgn(0, -1, clientRc.right + 1, clientRc.bottom + 2, cornerR * 2, cornerR * 2);
                    if (frameClip) {
                        ExtSelectClipRgn(hdc, frameClip, RGN_AND);
                    }
                }
                HBRUSH brBorder = CreateSolidBrush(ThemeFrameBorderColor());
                FillRect(hdc, &ps.rcPaint, brBorder);
                DeleteObject(brBorder);
                if (!IsZoomed(hwnd)) {
                    PaintRestoredWindowRoundBorder(hwnd, hdc, clientRc, cornerR);
                }
                if (frameClip) {
                    DeleteObject(frameClip);
                }
                // The chrome fill above covers the 1px gap under the toolbar.
                PaintToolbarContentHairline(win, hdc);
            }

            EndPaint(hwnd, &ps);
            *callDef = false;
            return 0;
        }

        case WM_NCACTIVATE:
            for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
                win->captionBtn[i].inactive = wp == FALSE;
                if (wp == FALSE) {
                    win->captionBtn[i].highlighted = false;
                    win->captionBtn[i].pressed = false;
                }
            }
            if (!IsIconic(hwnd)) {
                RECT rc = ToRECT(win->captionRect);
                if (!ThemeUsesDarkChrome()) {
                    rc.bottom += NON_CLIENT_BAND;
                }
                uint flags = RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW;
                RedrawWindow(hwnd, &rc, nullptr, flags);
                *callDef = false;
                return TRUE;
            }
            break;

        case WM_TIMER:
            if (wp == DO_NOT_REOPEN_MENU_TIMER_ID) {
                KillTimer(hwnd, DO_NOT_REOPEN_MENU_TIMER_ID);
                *callDef = false;
                return 0;
            }
            if (wp == kFindStatusAnimateTimerId) {
                FindStatusAnimateTimerFired(win);
                *callDef = false;
                return 0;
            }
            if (wp == kFindStatusCompleteFlashTimerId) {
                FindStatusCompleteFlashTimerFired(win);
                *callDef = false;
                return 0;
            }
            if (wp == kHomeSearchDebounceTimerId) {
                KillTimer(hwnd, kHomeSearchDebounceTimerId);
                if (win->IsCurrentTabAbout()) {
                    HomePageApplySearchFilter(win);
                }
                *callDef = false;
                return 0;
            }
            break;

        case WM_THEMECHANGED:
            break;

        case WM_NCCALCSIZE: {
            RECT* r = wp == TRUE ? &((NCCALCSIZE_PARAMS*)lp)->rgrc[0] : (RECT*)lp;
            bool isFullScreen = win->isFullScreen || win->presentation;
            // Exit clears fullscreen while the window is still the monitor.
            // A 1px NC inset then exposes the top row, and that row flashes.
            bool monitorSized = ToRect(*r) == GetFullscreenRect(hwnd) || FrameStillCoversMonitor(hwnd);
            if (IsZoomed(hwnd) && !isFullScreen && !monitorSized) {
                // The maximized outer frame extends beyond the work area. Global
                // system metrics can still describe the old monitor during a
                // cross-DPI move, leaving an unpainted row at the screen edge.
                // The proposed rect identifies the destination monitor reliably.
                if (!SetMaximizedClientRectToWorkArea(r)) {
                    int frameX = GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                    int frameY = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                    r->left += frameX;
                    r->top += frameY;
                    r->right -= frameX;
                    r->bottom -= frameY;
                }
            } else if (isFullScreen || monitorSized) {
                // EnterFullScreen sets the fullscreen flag before the window
                // leaves the maximized overflow rect. Keep the client on the
                // monitor for that interval, and after the window is the monitor.
                SetFullscreenClientRectToMonitor(r);
            } else {
                // Restore can leave the maximized overflow rect after IsZoomed
                // is already false. Keep the client on the monitor for that
                // interval, then apply the normal restored insets.
                bool overflow = RectIsMaximizedMonitorOverflow(*r);
                if (overflow) {
                    SetFullscreenClientRectToMonitor(r);
                }
                // keep 1px non-client area at top so DWM preserves content
                // during resize (returning 0 makes DWM clear the surface)
                r->top += 1;
                // bottom NC band lets DWM draw rounded corners above the taskbar edge
                r->bottom -= NON_CLIENT_BAND;
            }
            *callDef = false;
            return 0;
        }

        case WM_NCHITTEST: {
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            RECT wrc;
            GetWindowRect(hwnd, &wrc);

            // use a larger hit-test area than the visible border for easier resizing
            if (!IsZoomed(hwnd) && !win->isFullScreen && !win->presentation) {
                int b = kFrameResizeHitTest;
                int corner = FrameResizeCornerHitTest(hwnd);
                bool onLeft = (x - wrc.left) < b;
                bool onRight = (wrc.right - x) <= b;
                bool onTop = (y - wrc.top) < b;
                bool onBottom = (wrc.bottom - y) <= b;
                bool onLeftCorner = (x - wrc.left) < corner;
                bool onRightCorner = (wrc.right - x) <= corner;
                bool onTopCorner = (y - wrc.top) < corner;
                bool onBottomCorner = (wrc.bottom - y) <= corner;

                if (onTopCorner && onLeftCorner) {
                    *callDef = false;
                    return HTTOPLEFT;
                }
                if (onTopCorner && onRightCorner) {
                    *callDef = false;
                    return HTTOPRIGHT;
                }
                if (onBottomCorner && onLeftCorner) {
                    *callDef = false;
                    return HTBOTTOMLEFT;
                }
                if (onBottomCorner && onRightCorner) {
                    *callDef = false;
                    return HTBOTTOMRIGHT;
                }
                if (onLeft) {
                    *callDef = false;
                    return HTLEFT;
                }
                if (onRight) {
                    *callDef = false;
                    return HTRIGHT;
                }
                if (onTop) {
                    *callDef = false;
                    return HTTOP;
                }
                if (onBottom) {
                    *callDef = false;
                    return HTBOTTOM;
                }
            }

            if (CaptionButtonsOnFrame(win)) {
                Point ptClient{x, y};
                HwndScreenToClient(hwnd, ptClient);
                int btnIdx = CaptionButtonAt(win, hwnd, ptClient);
                if (btnIdx >= 0) {
                    if (btnIdx == CB_MAXIMIZE || btnIdx == CB_RESTORE) {
                        *callDef = false;
                        return HTMAXBUTTON;
                    }
                    *callDef = false;
                    return HTCLIENT;
                }
            }

            {
                Point pt{x, y};
                Rect rClient = MapRectToWindow(ClientRect(hwnd), hwnd, HWND_DESKTOP);
                Rect rCaption = MapRectToWindow(win->captionRect, hwnd, HWND_DESKTOP);
                if (rClient.Contains(pt) && pt.y < rCaption.y + rCaption.dy) {
                    *callDef = false;
                    return HTCAPTION;
                }
            }
        } break;

        case WM_NCLBUTTONDOWN:
            if (wp == HTMAXBUTTON) {
                *callDef = false;
                return 0;
            }
            break;

        case WM_NCLBUTTONDBLCLK:
            // Blank caption: restored maximizes, maximized restores, fullscreen exits.
            if (wp == HTCAPTION && !win->presentation) {
                OnCaptionDoubleClick(win);
                *callDef = false;
                return 0;
            }
            break;

        case WM_NCLBUTTONUP:
            if (wp == HTMAXBUTTON) {
                WPARAM cmd = IsZoomed(hwnd) ? SC_RESTORE : SC_MAXIMIZE;
                PostMessageW(hwnd, WM_SYSCOMMAND, cmd, 0);
                *callDef = false;
                return 0;
            }
            break;

        case WM_NCMOUSEMOVE: {
            if (!CaptionButtonsOnFrame(win)) {
                break;
            }
            int btnIdx = IsZoomed(hwnd) ? CB_RESTORE : CB_MAXIMIZE;
            if (wp == HTMAXBUTTON && CaptionButtonsActive(win)) {
                if (!win->captionBtn[btnIdx].highlighted) {
                    win->captionBtn[btnIdx].highlighted = true;
                    RepaintButton(hwnd, btnIdx, win);
                }
            } else {
                if (win->captionBtn[btnIdx].highlighted) {
                    win->captionBtn[btnIdx].highlighted = false;
                    RepaintButton(hwnd, btnIdx, win);
                }
            }
        } break;

        case WM_NCMOUSELEAVE:
            if (CaptionButtonsOnFrame(win)) {
                ClearAllHighlights(win);
            }
            break;

        case WM_MOUSEMOVE: {
            FullscreenToolbarOnMouse(hwnd);
            if (!CaptionButtonsOnFrame(win)) {
                break;
            }
            Point ptm{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            int btnIdx = CaptionButtonAt(win, hwnd, ptm);
            bool allowHover = CaptionButtonsActive(win);
            for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
                bool shouldHighlight = allowHover && (i == btnIdx);
                if (win->captionBtn[i].highlighted != shouldHighlight) {
                    win->captionBtn[i].highlighted = shouldHighlight;
                    RepaintButton(hwnd, i, win);
                }
            }
            if (btnIdx >= 0 && allowHover) {
                TrackMouseLeave(hwnd);
            }
        } break;

        case WM_MOUSELEAVE:
            if (CaptionButtonsOnFrame(win)) {
                ClearAllHighlights(win);
            }
            break;

        case WM_LBUTTONDOWN: {
            if (!CaptionButtonsOnFrame(win)) {
                break;
            }
            Point ptd{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            int btnIdx = CaptionButtonAt(win, hwnd, ptd);
            if (btnIdx >= 0 && CaptionButtonsActive(win)) {
                win->captionBtn[btnIdx].pressed = true;
                RepaintButton(hwnd, btnIdx, win);
                SetCapture(hwnd);
                *callDef = false;
                return 0;
            }
        } break;

        case WM_LBUTTONUP: {
            if (!CaptionButtonsOnFrame(win)) {
                break;
            }
            if (GetCapture() == hwnd) {
                ReleaseCapture();
            }
            Point ptu{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            int btnIdx = CaptionButtonAt(win, hwnd, ptu);
            for (int i = CB_BTN_FIRST; i < CB_BTN_COUNT; i++) {
                if (win->captionBtn[i].pressed) {
                    win->captionBtn[i].pressed = false;
                    RepaintButton(hwnd, i, win);
                    if (i == btnIdx) {
                        HandleCaptionClick(win, i);
                    }
                }
            }
            *callDef = false;
            return 0;
        }

        case WM_NCRBUTTONUP:
            if (wp == HTCAPTION) {
                HMENU menu = GetUpdatedSystemMenu(hwnd, true);
                uint flags = TPM_RIGHTBUTTON | TPM_NONOTIFY | TPM_RETURNCMD;
                if (GetSystemMetrics(SM_MENUDROPALIGNMENT)) {
                    flags |= TPM_RIGHTALIGN;
                }
                WPARAM cmd = TrackPopupMenu(menu, flags, GET_X_LPARAM(lp), GET_Y_LPARAM(lp), 0, hwnd, nullptr);
                if (cmd) {
                    PostMessageW(hwnd, WM_SYSCOMMAND, cmd, 0);
                }
                *callDef = false;
                return 0;
            }
            break;

        case WM_SYSCOMMAND:
            if (wp == SC_KEYMENU) {
                if (lp == ' ') {
                    OpenSystemMenu(win);
                    *callDef = false;
                    return 0;
                }
                if (IsShowingMenuBarRebar(win)) {
                    // activate the rebar menu bar directly
                    ActivateMenuBarByAccel(win, (WCHAR)lp);
                    *callDef = false;
                    return 0;
                }
                gMenuAccelPressed = (WCHAR)lp;
                HandleCaptionClick(win, CB_MENU);
                *callDef = false;
                return 0;
            }
            break;

        case WM_INITMENUPOPUP:
            // apply dark mode to popup menu window
            if (UseDarkModeLib() && DarkMode::isEnabled()) {
                HWND hMenuWnd = FindWindow(UNDOCUMENTED_MENU_CLASS_NAME, nullptr);
                if (hMenuWnd) {
                    DarkMode::setDarkTitleBarEx(hMenuWnd, false);
                }
            }
            ApplyEyeCarePopupMenuTheme();
            if (gMenuAccelPressed) {
                HWND hMenu = FindWindow(UNDOCUMENTED_MENU_CLASS_NAME, nullptr);
                if (hMenu) {
                    if ('a' <= gMenuAccelPressed && gMenuAccelPressed <= 'z') {
                        gMenuAccelPressed -= 'a' - 'A';
                    }
                    if ('A' <= gMenuAccelPressed && gMenuAccelPressed <= 'Z') {
                        PostMessageW(hMenu, WM_KEYDOWN, gMenuAccelPressed, 0);
                    } else {
                        PostMessageW(hMenu, WM_CHAR, gMenuAccelPressed, 0);
                    }
                }
                gMenuAccelPressed = 0;
            }
            break;

        case WM_SYSCOLORCHANGE:
            break;
    }

    *callDef = true;
    return 0;
}

// --- End caption code ---

HWND gLastActiveFrameHwnd = nullptr;

static constexpr UINT WM_TTS_EVENT = WM_APP + 0x421;

static const EdgeReadAloudVoice* ReadAloudUsesEdge() {
    return gGlobalPrefs ? FindEdgeReadAloudVoice(gGlobalPrefs->readAloudVoiceId) : nullptr;
}

static const OfflineVoice* ReadAloudUsesOfflineVoice() {
    return gGlobalPrefs ? FindOfflineVoice(gGlobalPrefs->readAloudVoiceId) : nullptr;
}
static constexpr UINT WM_MAIN_WINDOW_DPI_SETTLED = WM_APP + 0x422;

static WindowTab* gReadAloudSourceTab = nullptr;
static WindowTab* gReadAloudSessionTab = nullptr;
static WindowTab* gReadAloudWaitingForOcrTab = nullptr;
static int gReadAloudWaitingForOcrPage = 0;

static void ReadAloudShowNotif(WindowTab* tab, const char* msg);

static bool ReadAloudSpeakChunk(WindowTab* tab, const char* errMsg);
static void ReadAloudSaveVoicePref(const char* voiceId);
static void ReadAloudSaveSpeakingRatesPrefs(float zhRate, float enRate);
static void ReadAloudRestartSpeakingFromCurrentPosition(WindowTab* tab);
static TempStr TtsLangIdToLocaleNameTemp(const char* lang);

// voices are grouped by how they sound and whether they need internet:
// local natural (best, offline), local legacy (robotic SAPI "Desktop" voices),
// online and online multilingual (both need internet)
enum class TtsVoiceGroup {
    LocalNatural,
    LocalLegacy,
    Online,
    OnlineMultilingual,
};

static TtsVoiceGroup GetTtsVoiceGroup(const char* name) {
    if (str::ContainsI(name, "Multilingual")) {
        return TtsVoiceGroup::OnlineMultilingual;
    }
    if (str::ContainsI(name, "Online")) {
        return TtsVoiceGroup::Online;
    }
    if (str::ContainsI(name, "Natural")) {
        return TtsVoiceGroup::LocalNatural;
    }
    return TtsVoiceGroup::LocalLegacy;
}

//--- smart bilingual modes: pick a Chinese or English voice per chunk (local or online)

enum class SmartBilingualKind {
    Local,
    Online,
};

static char* gSmartBilingualZhVoiceId = nullptr;
static char* gSmartBilingualEnVoiceId = nullptr;
static bool gSmartBilingualResolveAttempted = false;
static SmartBilingualKind gSmartBilingualResolvedKind = SmartBilingualKind::Local;

static void InvalidateSmartBilingualVoiceCache() {
    str::FreePtr(&gSmartBilingualZhVoiceId);
    str::FreePtr(&gSmartBilingualEnVoiceId);
    gSmartBilingualResolveAttempted = false;
}

static bool TryGetSmartBilingualKind(const char* voiceId, SmartBilingualKind* out) {
    if (str::Eq(voiceId, kTtsSmartBilingualVoiceId)) {
        if (out) {
            *out = SmartBilingualKind::Local;
        }
        return true;
    }
    if (str::Eq(voiceId, kTtsSmartOnlineBilingualVoiceId)) {
        if (out) {
            *out = SmartBilingualKind::Online;
        }
        return true;
    }
    return false;
}

static bool IsSmartBilingualVoicePref() {
    return gGlobalPrefs && TryGetSmartBilingualKind(gGlobalPrefs->readAloudVoiceId, nullptr);
}

static char** SmartBilingualZhPref(SmartBilingualKind kind) {
    if (!gGlobalPrefs) {
        return nullptr;
    }
    return kind == SmartBilingualKind::Online ? &gGlobalPrefs->readAloudSmartOnlineVoiceZh
                                              : &gGlobalPrefs->readAloudSmartVoiceZh;
}

static char** SmartBilingualEnPref(SmartBilingualKind kind) {
    if (!gGlobalPrefs) {
        return nullptr;
    }
    return kind == SmartBilingualKind::Online ? &gGlobalPrefs->readAloudSmartOnlineVoiceEn
                                              : &gGlobalPrefs->readAloudSmartVoiceEn;
}

static bool IsLocalTtsVoice(const TtsVoiceInfo& voice) {
    TtsVoiceGroup group = GetTtsVoiceGroup(voice.name);
    return group == TtsVoiceGroup::LocalNatural || group == TtsVoiceGroup::LocalLegacy;
}

static bool IsOnlineTtsVoice(const TtsVoiceInfo& voice) {
    return GetTtsVoiceGroup(voice.name) == TtsVoiceGroup::Online;
}

static bool IsSmartBilingualVoiceMatch(const TtsVoiceInfo& voice, SmartBilingualKind kind) {
    return kind == SmartBilingualKind::Online ? IsOnlineTtsVoice(voice) : IsLocalTtsVoice(voice);
}

static bool VoiceLangStartsWith(const TtsVoiceInfo& voice, const char* prefix) {
    TempStr locale = TtsLangIdToLocaleNameTemp(voice.lang);
    return str::StartsWithI(locale, prefix);
}

// loads zh/en voice ids from settings; returns true if at least one is configured
static bool ResolveSmartBilingualVoices(SmartBilingualKind kind) {
    if (gSmartBilingualResolveAttempted && gSmartBilingualResolvedKind == kind) {
        return gSmartBilingualZhVoiceId || gSmartBilingualEnVoiceId;
    }
    InvalidateSmartBilingualVoiceCache();
    gSmartBilingualResolveAttempted = true;
    gSmartBilingualResolvedKind = kind;

    char** zhPref = SmartBilingualZhPref(kind);
    char** enPref = SmartBilingualEnPref(kind);
    if (zhPref && !str::IsEmpty(*zhPref)) {
        gSmartBilingualZhVoiceId = str::Dup(*zhPref);
    }
    if (enPref && !str::IsEmpty(*enPref)) {
        gSmartBilingualEnVoiceId = str::Dup(*enPref);
    }

    return gSmartBilingualZhVoiceId || gSmartBilingualEnVoiceId;
}

static bool IsMultilingualTtsVoice(const TtsVoiceInfo& voice) {
    return GetTtsVoiceGroup(voice.name) == TtsVoiceGroup::OnlineMultilingual;
}

static bool IsMultilingualVoiceId(const char* voiceId) {
    if (str::IsEmpty(voiceId) || str::Eq(voiceId, kTtsMultilingualVoiceId)) {
        return false;
    }
    Vec<TtsVoiceInfo> voices = TtsGetVoices();
    bool found = false;
    for (TtsVoiceInfo& voice : voices) {
        if (str::Eq(voice.id, voiceId) && IsMultilingualTtsVoice(voice)) {
            found = true;
            break;
        }
    }
    TtsFreeVoices(voices);
    return found;
}

// A voice chosen from the old submenu is stored as a real id. Fold that into
// the multilingual mode so the menu can show one choice plus settings.
static void NormalizeMultilingualVoicePref() {
    if (!gGlobalPrefs) {
        return;
    }
    const char* id = gGlobalPrefs->readAloudVoiceId;
    if (!IsMultilingualVoiceId(id)) {
        return;
    }
    if (str::IsEmpty(gGlobalPrefs->readAloudMultilingualVoice)) {
        str::ReplaceWithCopy(&gGlobalPrefs->readAloudMultilingualVoice, id);
    }
    str::ReplaceWithCopy(&gGlobalPrefs->readAloudVoiceId, kTtsMultilingualVoiceId);
    SaveSettings();
}

static void AutoFillMultilingualVoicePrefIfEmpty() {
    if (!gGlobalPrefs || !str::IsEmpty(gGlobalPrefs->readAloudMultilingualVoice)) {
        return;
    }
    if (IsMultilingualVoiceId(gGlobalPrefs->readAloudVoiceId)) {
        str::ReplaceWithCopy(&gGlobalPrefs->readAloudMultilingualVoice, gGlobalPrefs->readAloudVoiceId);
        return;
    }
    Vec<TtsVoiceInfo> voices = TtsGetVoices();
    for (TtsVoiceInfo& voice : voices) {
        if (IsMultilingualTtsVoice(voice)) {
            str::ReplaceWithCopy(&gGlobalPrefs->readAloudMultilingualVoice, voice.id);
            break;
        }
    }
    TtsFreeVoices(voices);
}

// fills empty zh/en prefs with the first matching voice for each language
static void AutoFillSmartBilingualVoicePrefsIfEmpty(SmartBilingualKind kind) {
    char** zhPref = SmartBilingualZhPref(kind);
    char** enPref = SmartBilingualEnPref(kind);
    if (!zhPref || !enPref) {
        return;
    }

    bool needZh = str::IsEmpty(*zhPref);
    bool needEn = str::IsEmpty(*enPref);
    if (!needZh && !needEn) {
        return;
    }

    Vec<TtsVoiceInfo> voices = TtsGetVoices();
    for (TtsVoiceInfo& voice : voices) {
        if (!IsSmartBilingualVoiceMatch(voice, kind)) {
            continue;
        }
        if (needZh && VoiceLangStartsWith(voice, "zh")) {
            str::ReplaceWithCopy(zhPref, voice.id);
            needZh = false;
        } else if (needEn && VoiceLangStartsWith(voice, "en")) {
            str::ReplaceWithCopy(enPref, voice.id);
            needEn = false;
        }
        if (!needZh && !needEn) {
            break;
        }
    }
    TtsFreeVoices(voices);
}

static constexpr float kReadAloudSpeedPresets[] = {0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f};

static bool ReadAloudSpeakingRatesEqual(float a, float b) {
    float diff = a - b;
    if (diff < 0) {
        diff = -diff;
    }
    return diff < 0.01f;
}

static float ReadAloudClampSpeakingRate(float rate) {
    return rate > 0 ? rate : 1.0f;
}

enum class ReadAloudLang {
    Unknown,
    Zh,
    En,
};

// language of the chunk being spoken; its speaking rate is the one the read-aloud bar shows
static ReadAloudLang gReadAloudChunkLang = ReadAloudLang::Unknown;

static bool ResolveActiveSmartBilingualVoices() {
    SmartBilingualKind kind;
    if (!gGlobalPrefs || !TryGetSmartBilingualKind(gGlobalPrefs->readAloudVoiceId, &kind)) {
        return false;
    }
    return ResolveSmartBilingualVoices(kind);
}

static const char* ReadAloudSmartVoiceForLang(ReadAloudLang lang) {
    if (!ResolveActiveSmartBilingualVoices()) {
        return nullptr;
    }
    if (lang == ReadAloudLang::Zh) {
        return gSmartBilingualZhVoiceId ? gSmartBilingualZhVoiceId : gSmartBilingualEnVoiceId;
    }
    if (lang == ReadAloudLang::En) {
        return gSmartBilingualEnVoiceId ? gSmartBilingualEnVoiceId : gSmartBilingualZhVoiceId;
    }
    return gSmartBilingualZhVoiceId ? gSmartBilingualZhVoiceId : gSmartBilingualEnVoiceId;
}

static bool ReadAloudSmartBilingualHasBothVoices() {
    return ResolveActiveSmartBilingualVoices() && gSmartBilingualZhVoiceId && gSmartBilingualEnVoiceId;
}

static float ReadAloudRateForLang(ReadAloudLang lang) {
    if (!gGlobalPrefs) {
        return 1.0f;
    }
    float zhRate = ReadAloudClampSpeakingRate(gGlobalPrefs->readAloudSpeakingRateZh);
    float enRate = ReadAloudClampSpeakingRate(gGlobalPrefs->readAloudSpeakingRateEn);
    if (lang == ReadAloudLang::En) {
        return enRate;
    }
    if (lang == ReadAloudLang::Zh) {
        return zhRate;
    }
    // Unknown: in smart bilingual with only one voice, follow that voice's language.
    if (IsSmartBilingualVoicePref() && ResolveActiveSmartBilingualVoices()) {
        if (gSmartBilingualEnVoiceId && !gSmartBilingualZhVoiceId) {
            return enRate;
        }
    }
    return zhRate;
}

static ReadAloudLang ReadAloudLangFromVoiceId(const char* voiceId) {
    if (str::IsEmpty(voiceId)) {
        return ReadAloudLang::Unknown;
    }
    Vec<TtsVoiceInfo> voices = TtsGetVoices();
    ReadAloudLang lang = ReadAloudLang::Unknown;
    for (TtsVoiceInfo& voice : voices) {
        if (!str::Eq(voice.id, voiceId)) {
            continue;
        }
        if (VoiceLangStartsWith(voice, "zh")) {
            lang = ReadAloudLang::Zh;
        } else if (VoiceLangStartsWith(voice, "en")) {
            lang = ReadAloudLang::En;
        }
        break;
    }
    TtsFreeVoices(voices);
    return lang;
}

static void ReadAloudApplyRateForLang(ReadAloudLang lang) {
    float rate = ReadAloudRateForLang(lang);
    if (!ReadAloudSpeakingRatesEqual(TtsGetSpeakingRate(), rate)) {
        TtsSetSpeakingRate(rate);
    }
}

static bool ReadAloudIsCjkPunctuationCp(char32_t cp) {
    // CJK/fullwidth punctuation only — not letters; treat as neutral in bilingual chunking
    return (cp >= 0x3000 && cp <= 0x303F) || (cp >= 0xFF00 && cp <= 0xFF0F) || (cp >= 0xFF1A && cp <= 0xFF20) ||
           (cp >= 0xFF3B && cp <= 0xFF40) || (cp >= 0xFF5B && cp <= 0xFF65);
}

static bool ReadAloudIsCjkLetterCp(char32_t cp) {
    if (ReadAloudIsCjkPunctuationCp(cp)) {
        return false;
    }
    // Han, kana, hangul, compatibility ideographs, halfwidth katakana
    return (cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xAC00 && cp <= 0xD7AF) ||
           (cp >= 0xFF66 && cp <= 0xFF9D);
}

static bool ReadAloudIsLatinLetterCp(char32_t cp) {
    return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || (cp >= 0xC0 && cp <= 0x24F) ||
           (cp >= 0xFF21 && cp <= 0xFF3A) || (cp >= 0xFF41 && cp <= 0xFF5A);
}

// Short English runs embedded in Chinese (e.g. "App", "Windows 11") use the Chinese
// voice; switch to English only for a long run or a complete short sentence.
// CJK/fullwidth punctuation in English text (，．？) stays neutral and does not
// trigger a Chinese voice chunk.
static constexpr int kReadAloudMinEnWordsToSwitch = 5;

static bool ReadAloudIsSentenceEndCp(char32_t cp) {
    return cp == '.' || cp == '!' || cp == '?' || cp == 0x3002 || cp == 0xFF0E || cp == 0xFF01 || cp == 0xFF1F;
}

struct ReadAloudLatinRunInfo {
    int words = 0;
    bool hitCjk = false;
    bool hasSentenceEnd = false;
};

// Scans a consecutive Latin run from p until CJK or end of text.
static ReadAloudLatinRunInfo ReadAloudAnalyzeLatinRun(const char* p) {
    ReadAloudLatinRunInfo info;
    bool inWord = false;
    while (*p) {
        char32_t cp = 0;
        if (!ReadAloudDecodeUtf8One(p, &cp)) {
            break;
        }
        if (ReadAloudIsCjkLetterCp(cp)) {
            info.hitCjk = true;
            break;
        }
        if (ReadAloudIsLatinLetterCp(cp)) {
            if (!inWord) {
                inWord = true;
                info.words++;
            }
        } else {
            inWord = false;
            if (ReadAloudIsSentenceEndCp(cp)) {
                info.hasSentenceEnd = true;
            }
        }
    }
    return info;
}

// English-primary text (no CJK ahead) always uses the English voice. Embedded runs
// switch only for a long passage or a multi-word sentence ending in . ! ?
static bool ReadAloudLatinRunWarrantsEnglishVoice(const ReadAloudLatinRunInfo& info) {
    if (!info.hitCjk) {
        return true;
    }
    if (info.words >= kReadAloudMinEnWordsToSwitch) {
        return true;
    }
    return info.hasSentenceEnd && info.words >= 2;
}

static const char* ReadAloudSkipLatinRun(const char* p) {
    char32_t cp = 0;
    while (*p) {
        const char* prev = p;
        if (!ReadAloudDecodeUtf8One(p, &cp)) {
            break;
        }
        if (ReadAloudIsCjkLetterCp(cp)) {
            return prev;
        }
    }
    return p;
}

// finds where the chunk starting at `start` should end so that it can be spoken by a
// single voice, and which language that is. respects maxLen (cut at codepoint boundary,
// preferring a space for latin text)
static int ReadAloudFindBilingualChunkEnd(const char* text, int start, int maxLen, ReadAloudLang* langOut) {
    int textLen = str::Leni(text);
    *langOut = ReadAloudLang::Unknown;
    if (start >= textLen) {
        return textLen;
    }

    ReadAloudLang lang = ReadAloudLang::Unknown;
    const char* base = text;
    const char* p = text + start;
    const char* chunkEnd = nullptr; // set when the language changes

    while (*p) {
        const char* cpStart = p;
        if ((int)(cpStart - base) - start >= maxLen) {
            chunkEnd = cpStart;
            break;
        }

        char32_t cp = 0;
        if (!ReadAloudDecodeUtf8One(p, &cp)) {
            break;
        }

        bool isCjk = ReadAloudIsCjkLetterCp(cp);
        bool isLatin = ReadAloudIsLatinLetterCp(cp);
        if (!isCjk && !isLatin) {
            continue; // neutral: digits, spaces, latin/CJK punctuation follow surrounding language
        }

        if (lang == ReadAloudLang::Unknown) {
            if (isCjk) {
                lang = ReadAloudLang::Zh;
            } else {
                ReadAloudLatinRunInfo run = ReadAloudAnalyzeLatinRun(cpStart);
                lang = ReadAloudLatinRunWarrantsEnglishVoice(run) ? ReadAloudLang::En : ReadAloudLang::Zh;
            }
            continue;
        }

        if (lang == ReadAloudLang::Zh && isLatin) {
            ReadAloudLatinRunInfo run = ReadAloudAnalyzeLatinRun(cpStart);
            if (ReadAloudLatinRunWarrantsEnglishVoice(run)) {
                chunkEnd = cpStart;
                break;
            }
            // absorb the short run: skip past it so we don't re-count for every letter
            p = ReadAloudSkipLatinRun(cpStart);
            continue;
        }

        if (lang == ReadAloudLang::En && isCjk) {
            chunkEnd = cpStart;
            break;
        }
    }

    int end;
    if (chunkEnd) {
        end = (int)(chunkEnd - base);
    } else {
        end = textLen;
    }

    // when cut by maxLen mid-text, prefer to break at a space (helps latin text;
    // Chinese has no spaces so the codepoint boundary cut above is the best we can do)
    if (end < textLen && end - start >= maxLen) {
        int spaceEnd = end;
        while (spaceEnd > start && text[spaceEnd] != ' ') {
            spaceEnd--;
        }
        if (spaceEnd > start) {
            end = spaceEnd;
        }
    }

    *langOut = lang;
    return end;
}

static void ReadAloudApplyVoiceFromSettings() {
    if (!gGlobalPrefs) {
        return;
    }
    const char* voiceId = gGlobalPrefs->readAloudVoiceId;
    if (FindEdgeReadAloudVoice(voiceId) || FindOfflineVoice(voiceId)) {
        return;
    }
    if (TryGetSmartBilingualKind(voiceId, nullptr)) {
        return;
    }
    if (str::Eq(voiceId, kTtsMultilingualVoiceId)) {
        AutoFillMultilingualVoicePrefIfEmpty();
        const char* multi = gGlobalPrefs->readAloudMultilingualVoice;
        if (!str::IsEmpty(multi)) {
            TtsSetVoiceById(multi);
            ReadAloudApplyRateForLang(ReadAloudLangFromVoiceId(multi));
        }
        return;
    }
    TtsSetVoiceById(str::IsEmpty(voiceId) ? "" : voiceId);
    ReadAloudApplyRateForLang(ReadAloudLangFromVoiceId(voiceId));
}

// True when the synthesizer is already on the voice this mode should use.
// Smart bilingual picks a voice per chunk, so it is handled there.
static bool ReadAloudSynthesizerMatchesSettings() {
    if (!gGlobalPrefs || IsSmartBilingualVoicePref()) {
        return true;
    }
    const char* mode = gGlobalPrefs->readAloudVoiceId ? gGlobalPrefs->readAloudVoiceId : "";
    const char* want = mode;
    if (str::Eq(mode, kTtsMultilingualVoiceId)) {
        want = gGlobalPrefs->readAloudMultilingualVoice ? gGlobalPrefs->readAloudMultilingualVoice : "";
    }
    return str::EqI(TtsGetVoiceId(), want ? want : "");
}

static void ReadAloudRestartSpeakingFromCurrentPosition(WindowTab* tab) {
    if (!tab || !TtsIsSpeaking() || str::IsEmpty(tab->readAloudText)) {
        return;
    }

    TtsProcessEvents();
    int chunkLen = std::max(0, tab->readAloudChunkEnd - tab->readAloudChunkStart);
    int posInChunk = std::clamp(TtsGetSpokenPosUtf8(), 0, chunkLen);
    tab->readAloudChunkEnd = tab->readAloudChunkStart + posInChunk;
    TtsStop();
    TtsProcessEvents();
    ReadAloudApplyVoiceFromSettings();
    ReadAloudSpeakChunk(tab, _TRA("No text available to read aloud"));
}

enum class ReadAloudVoiceSource {
    System,
    Offline,
    Edge
};

static constexpr const char* kReadAloudSystemDefault = "windows:default";

static ReadAloudVoiceSource ReadAloudSourceForVoice(const char* id) {
    if (FindEdgeReadAloudVoice(id)) {
        return ReadAloudVoiceSource::Edge;
    }
    return FindOfflineVoice(id) ? ReadAloudVoiceSource::Offline : ReadAloudVoiceSource::System;
}

static const char* ReadAloudSourceName(ReadAloudVoiceSource source) {
    switch (source) {
        case ReadAloudVoiceSource::Offline:
            return _TRA("Offline speech");
        case ReadAloudVoiceSource::Edge:
            return _TRA("Online speech");
        default:
            return _TRA("System speech");
    }
}

static char*& ReadAloudRememberedVoice(ReadAloudVoiceSource source) {
    switch (source) {
        case ReadAloudVoiceSource::Offline:
            return gGlobalPrefs->readAloudOfflineVoiceId;
        case ReadAloudVoiceSource::Edge:
            return gGlobalPrefs->readAloudEdgeVoiceId;
        default:
            return gGlobalPrefs->readAloudSystemVoiceId;
    }
}

static const char* ReadAloudVoiceChoice(const char* id) {
    return str::IsEmpty(id) ? kReadAloudSystemDefault : id;
}

static const char* ReadAloudEngineVoice(const char* choice) {
    return str::Eq(choice, kReadAloudSystemDefault) ? "" : choice;
}

static void ReadAloudSaveVoicePref(const char* voiceId) {
    if (!gGlobalPrefs) {
        return;
    }

    const char* newVoiceId = voiceId ? voiceId : "";
    const char* curPref = gGlobalPrefs->readAloudVoiceId ? gGlobalPrefs->readAloudVoiceId : "";
    if (str::Eq(curPref, newVoiceId)) {
        str::ReplaceWithCopy(&ReadAloudRememberedVoice(ReadAloudSourceForVoice(curPref)),
                             ReadAloudVoiceChoice(curPref));
        return;
    }
    if (FindEdgeReadAloudVoice(newVoiceId) && !HasPermission(Perm::InternetAccess)) return;

    SmartBilingualKind smartKind;
    if (TryGetSmartBilingualKind(newVoiceId, &smartKind)) {
        AutoFillSmartBilingualVoicePrefsIfEmpty(smartKind);
        InvalidateSmartBilingualVoiceCache();
        if (!ResolveSmartBilingualVoices(smartKind)) {
            return;
        }
    } else if (str::Eq(newVoiceId, kTtsMultilingualVoiceId)) {
        AutoFillMultilingualVoicePrefIfEmpty();
        if (str::IsEmpty(gGlobalPrefs->readAloudMultilingualVoice)) {
            return;
        }
    }

    auto currentSource = ReadAloudSourceForVoice(curPref);
    auto newSource = ReadAloudSourceForVoice(newVoiceId);
    if (currentSource != newSource && str::IsEmpty(ReadAloudRememberedVoice(currentSource))) {
        str::ReplaceWithCopy(&ReadAloudRememberedVoice(currentSource), ReadAloudVoiceChoice(curPref));
    }
    str::ReplaceWithCopy(&gGlobalPrefs->readAloudVoiceId, newVoiceId);
    if (const auto* offline = FindOfflineVoice(gGlobalPrefs->readAloudVoiceId)) {
        if (OfflineSpeechAvailable(*offline)) {
            TtsPrepareGeneratedPlayback();
            OfflineSpeechPrepare(*offline);
        }
    } else if (const auto* edge = FindEdgeReadAloudVoice(gGlobalPrefs->readAloudVoiceId);
               edge && HasPermission(Perm::InternetAccess)) {
        TtsPrepareGeneratedPlayback();
        EdgeSpeechPrepare(edge->shortName);
    }
    str::ReplaceWithCopy(&ReadAloudRememberedVoice(newSource), ReadAloudVoiceChoice(gGlobalPrefs->readAloudVoiceId));
    SaveSettings();

    ReadAloudRestartSpeakingFromCurrentPosition(gReadAloudSourceTab);
}

// WinRT speech synthesis is too slow for whole-document requests; speak in chunks.
static constexpr int kReadAloudMaxChunkLen = 1024;
static constexpr int kGeneratedReadAloudFirstChunkLen = 60;
static constexpr int kOnlineReadAloudFirstChunkLen = 96;
static constexpr int kGeneratedReadAloudMaxChunkLen = 216;

static int ReadAloudFindChunkEnd(const char* text, int start, int maxLen) {
    int textLen = str::Leni(text);
    if (start >= textLen) {
        return textLen;
    }

    int end = start + maxLen;
    if (end >= textLen) {
        return textLen;
    }

    while (end > start && text[end] != ' ') {
        end--;
    }
    if (end <= start) {
        end = start + maxLen;
        if (end > textLen) {
            end = textLen;
        }
    }
    return end;
}

// English voices pronounce Latin text and digits, and produce nothing for Han text.
// Skipping that text here avoids a synthesis round trip before the first audible word.
static bool ReadAloudVoiceSkipsCjk(const OfflineVoice* offline, const EdgeReadAloudVoice* edge) {
    if (offline) {
        return !str::StartsWith(offline->locale, "zh") && !str::StartsWith(offline->locale, "ja") &&
               !str::StartsWith(offline->locale, "ko");
    }
    return edge && edge->language == EdgeVoiceLanguage::English;
}

static int ReadAloudFirstSpeakable(const char* text, int start, int textLen) {
    const char* p = text + start;
    const char* stop = text + textLen;
    while (p < stop && *p) {
        const char* at = p;
        char32_t cp = 0;
        if (!ReadAloudDecodeUtf8One(p, &cp)) {
            break;
        }
        if (ReadAloudIsLatinLetterCp(cp) || (cp >= '0' && cp <= '9')) {
            return (int)(at - text);
        }
    }
    return textLen;
}

static int ReadAloudFindGeneratedChunkEnd(const char* text, int start, int maxLen) {
    const char* p = text + start;
    int end = start;
    int sentence = start;
    int word = start;
    while (*p) {
        char32_t cp = 0;
        if (!ReadAloudDecodeUtf8One(p, &cp) || p - text - start > maxLen) {
            break;
        }
        end = (int)(p - text);
        if (ReadAloudIsSentenceEndCp(cp) || cp == '\n') {
            sentence = end;
        } else if (cp == ' ') {
            word = end;
        }
    }
    if (end == start || !text[end]) {
        return end;
    }
    if (sentence - start >= maxLen / 3) {
        return sentence;
    }
    return word - start >= maxLen / 2 ? word : end;
}

static bool ReadAloudHasMoreDocumentPages(WindowTab* tab) {
    if (!tab || tab->readAloudBuiltEndPage <= 0) {
        return false;
    }
    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return false;
    }
    if (tab->readAloudBuiltEndPage < dm->PageCount()) {
        return true;
    }
    EngineBase* engine = dm->GetEngine();
    return engine && EngineIsProgressiveEbookLoading(engine);
}

static bool ReadAloudEnsureDocumentTextExtended(WindowTab* tab) {
    if (!tab || tab->readAloudBuiltEndPage <= 0) {
        return false;
    }
    // Old page numbers point at different text until the highlight is rebuilt.
    if (tab->readAloudLayoutStale) {
        return false;
    }
    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return false;
    }

    int pageCount = dm->PageCount();
    if (tab->readAloudBuiltEndPage >= pageCount) {
        return false;
    }

    int textLen = str::Leni(tab->readAloudText);
    int remaining = textLen - tab->readAloudChunkEnd;
    int spokenPage = 0;
    if (tab->readAloudHighlight && tab->readAloudHighlight->len > 0) {
        int absPos = tab->readAloudHighlightBase + tab->readAloudChunkEnd;
        if (absPos >= tab->readAloudHighlight->len) {
            absPos = tab->readAloudHighlight->len - 1;
        }
        if (absPos >= 0) {
            spokenPage = tab->readAloudHighlight->locs[absPos].pageNo;
        }
    }
    bool nearBuiltEnd = spokenPage > 0 && spokenPage >= tab->readAloudBuiltEndPage - 1;
    if (remaining >= kReadAloudMaxChunkLen * 2 && !nearBuiltEnd) {
        return false;
    }

    int nextStart = tab->readAloudBuiltEndPage + 1;
    int nextEnd = nextStart + kReadAloudLookaheadPages - 1;
    if (nextEnd > pageCount) {
        nextEnd = pageCount;
    }

    if (!tab->readAloudHighlight) {
        tab->readAloudHighlight = new ReadAloudHighlightMap{};
    }

    if (tab->autoOcrOn) {
        // Pages after the visible one may not have been recognized yet. Building
        // a large batch would treat those pages as empty and permanently skip
        // them, so recognize and append one page at a time. Continue past a
        // genuinely blank page instead of ending the read-aloud session.
        EngineBase* engine = dm->GetEngine();
        for (int pageNo = nextStart; pageNo <= pageCount; pageNo++) {
            int beforeLen = str::Leni(tab->readAloudText);
            bool appended =
                ReadAloudHighlightAppendDocumentPages(dm, pageNo, pageNo, tab->readAloudHighlight, &tab->readAloudText);
            if (appended && str::Leni(tab->readAloudText) > beforeLen) {
                tab->readAloudBuiltEndPage = pageNo;
                return true;
            }
            if (!engine->WasOcrTried(pageNo) || OcrPageIsPending(engine, pageNo)) {
                gReadAloudWaitingForOcrTab = tab;
                gReadAloudWaitingForOcrPage = pageNo;
                OcrScheduleForPage(tab->win, pageNo);
                return false;
            }
            tab->readAloudBuiltEndPage = pageNo;
        }
        return false;
    }

    int beforeLen = str::Leni(tab->readAloudText);
    if (!ReadAloudHighlightAppendDocumentPages(dm, nextStart, nextEnd, tab->readAloudHighlight, &tab->readAloudText)) {
        return false;
    }

    tab->readAloudBuiltEndPage = nextEnd;
    if (str::Leni(tab->readAloudText) > beforeLen) {
        return true;
    }
    // The lookahead pages were blank. Keep walking so a figure page does not
    // end the session while later pages still have text.
    if (tab->readAloudBuiltEndPage < dm->PageCount()) {
        return ReadAloudEnsureDocumentTextExtended(tab);
    }
    return false;
}

static bool ReadAloudBuildInitialText(WindowTab* tab, DisplayModel* dm, int startPage, int startGlyph, int& endPage,
                                      ReadAloudHighlightMap& map, StrBuilder& cleaned) {
    endPage = startPage;
    if (tab->autoOcrOn) {
        // Leave later pages for incremental asynchronous OCR extension.
        return ReadAloudHighlightBuildFromDocument(dm, startPage, startGlyph, endPage, &map, cleaned);
    }
    if (ReadAloudUsesEdge() || ReadAloudUsesOfflineVoice()) {
        if (ReadAloudHighlightBuildFromDocument(dm, startPage, startGlyph, endPage, &map, cleaned) &&
            !cleaned.IsEmpty()) {
            return true;
        }
        // A blank page or an end-of-page cursor can still have text on the following page.
        ReadAloudHighlightFree(&map);
        cleaned.Reset();
    }
    endPage = std::min(startPage + kReadAloudLookaheadPages - 1, dm->PageCount());
    return ReadAloudHighlightBuildFromDocument(dm, startPage, startGlyph, endPage, &map, cleaned);
}

static bool ReadAloudHasMoreChunks(WindowTab* tab) {
    if (!tab || str::IsEmpty(tab->readAloudText)) {
        return ReadAloudHasMoreDocumentPages(tab);
    }
    if (tab->readAloudChunkEnd < str::Leni(tab->readAloudText)) {
        return true;
    }
    return ReadAloudHasMoreDocumentPages(tab);
}

static void ReadAloudFinishSession(WindowTab* tab, MainWindow* win) {
    if (!tab) {
        return;
    }

    if (tab->win) {
        ReadAloudHighlightTimerStop(tab->win);
        InvalidateRect(tab->win->hwndCanvas, nullptr, FALSE);
    }
    str::FreePtr(&tab->readAloudText);
    tab->readAloudResumePos = -1;
    tab->readAloudChunkStart = 0;
    tab->readAloudChunkEnd = 0;
    tab->readAloudBuiltEndPage = 0;
    tab->readAloudStartPage = 0;
    tab->readAloudStartGlyph = 0;
    if (tab->readAloudHighlight) {
        ReadAloudHighlightFree(tab->readAloudHighlight);
        delete tab->readAloudHighlight;
        tab->readAloudHighlight = nullptr;
    }
    tab->readAloudHighlightBase = 0;
    tab->readAloudAutoScroll = false;
    tab->readAloudAutoScrollHold = false;
    tab->readAloudAutoScrollHoldPageNo = -1;
    tab->readAloudAutoScrollHoldLineY = -1.f;
    tab->readAloudLayoutStale = false;
    tab->readAloudStaleScanPages = -1;
    tab->readAloudScope = 0;
    if (gReadAloudWaitingForOcrTab == tab) {
        gReadAloudWaitingForOcrTab = nullptr;
        gReadAloudWaitingForOcrPage = 0;
    }
    ReadAloudClearSourceTab();
    if (gReadAloudSessionTab == tab) {
        gReadAloudSessionTab = nullptr;
    }
    if (win) {
        ToolbarUpdateStateForWindow(win, true);
    }
    ReadAloudBarUpdate(tab->win ? tab->win : win);
}

struct DeferredReadAloudResyncData {
    MainWindow* win = nullptr;
    WindowTab* tab = nullptr;
};

static void DeferredReadAloudResync(DeferredReadAloudResyncData* d) {
    AutoDelete del(d);
    if (!IsMainWindowValid(d->win) || !d->tab) {
        return;
    }
    RefreshReadAloudAfterLayout(d->tab, d->win);
}

static void ResyncReadAloudAfterLayoutChange(WindowTab* tab, MainWindow* win) {
    if (!tab || str::IsEmpty(tab->readAloudText) || !tab->readAloudHighlight) {
        return;
    }
    RefreshReadAloudAfterLayout(tab, win);
}

void RemapAnchorsAfterReflow(WindowTab* tab, MainWindow* win) {
    if (!tab) {
        return;
    }
    RefreshTextSelectionAfterLayoutChange(tab, win);
    ResyncReadAloudAfterLayoutChange(tab, win);
    EbookAnnotationsInvalidateLayoutCaches(tab);
}

static void ScheduleReadAloudResyncAfterLayoutChange(MainWindow* win, WindowTab* tab) {
    if (!tab || str::IsEmpty(tab->readAloudText) || !tab->readAloudHighlight) {
        return;
    }
    auto d = new DeferredReadAloudResyncData;
    d->win = win;
    d->tab = tab;
    uitask::Post(MkFunc0<DeferredReadAloudResyncData>(DeferredReadAloudResync, d), "ResyncReadAloudAfterLayout");
}

static void ReadAloudPrepareRestart(WindowTab* tab, MainWindow* win) {
    if (!tab) {
        return;
    }

    // Start preparation before document extraction instead of putting it on the
    // first synthesis request's critical path.
    if (const auto* offline = ReadAloudUsesOfflineVoice()) {
        TtsPrepareGeneratedPlayback();
        OfflineSpeechPrepare(*offline);
    } else if (const auto* edge = ReadAloudUsesEdge()) {
        TtsPrepareGeneratedPlayback();
        if (HasPermission(Perm::InternetAccess)) EdgeSpeechPrepare(edge->shortName);
    }

    TtsProcessEvents();
    if (TtsIsSpeaking()) {
        TtsStop();
    }
    TtsProcessEvents();
    ReadAloudFinishSession(tab, win);
}

static bool ReadAloudSpeakChunk(WindowTab* tab, const char* errMsg) {
    if (!tab) {
        return false;
    }

    const auto* edge = ReadAloudUsesEdge();
    const OfflineVoice* offline = ReadAloudUsesOfflineVoice();
    bool generated = edge || offline;
    bool firstGenerated = generated && tab->readAloudChunkStart == tab->readAloudChunkEnd;
    // Keep the first generated utterance on the current page so playback starts
    // immediately. Later chunks prefetch the following pages.
    if (!firstGenerated) {
        ReadAloudEnsureDocumentTextExtended(tab);
    }

    if (str::IsEmpty(tab->readAloudText)) {
        if (!ReadAloudEnsureDocumentTextExtended(tab) || str::IsEmpty(tab->readAloudText)) {
            return false;
        }
    }

    int start = tab->readAloudChunkEnd;
    int textLen = str::Leni(tab->readAloudText);
    if (start >= textLen) {
        if (ReadAloudEnsureDocumentTextExtended(tab)) {
            textLen = str::Leni(tab->readAloudText);
        }
        if (start >= textLen) {
            return false;
        }
    }

    int end;
    ReadAloudLang rateLang = ReadAloudLang::Unknown;
    if (offline && !OfflineSpeechAvailable(*offline)) {
        ReadAloudShowNotif(tab, _TRA("The offline voice package is missing from the tts folder."));
        return false;
    }
    if (edge && !HasPermission(Perm::InternetAccess)) {
        ReadAloudShowNotif(tab, _TRA("Internet access is required for Edge online reading."));
        return false;
    }
    // Dictionary lookup may have pointed the synthesizer at another voice.
    // Put the configured voice back before this chunk, including the system default.
    if (!edge && !offline && !IsSmartBilingualVoicePref() && !ReadAloudSynthesizerMatchesSettings()) {
        ReadAloudApplyVoiceFromSettings();
    }
    if (IsSmartBilingualVoicePref() && ResolveActiveSmartBilingualVoices()) {
        ReadAloudLang lang = ReadAloudLang::Unknown;
        if (ReadAloudSmartBilingualHasBothVoices()) {
            end = ReadAloudFindBilingualChunkEnd(tab->readAloudText, start, kReadAloudMaxChunkLen, &lang);
        } else {
            end = ReadAloudFindChunkEnd(tab->readAloudText, start, kReadAloudMaxChunkLen);
        }
        const char* wantVoice = ReadAloudSmartVoiceForLang(lang);
        if (wantVoice && !str::EqI(TtsGetVoiceId(), wantVoice)) {
            TtsSetVoiceById(wantVoice);
        }
        rateLang = lang;
    } else {
        if (generated && ReadAloudVoiceSkipsCjk(offline, edge)) {
            int speakable = ReadAloudFirstSpeakable(tab->readAloudText, start, textLen);
            if (speakable != start) {
                logf("Read aloud: skipped %d bytes the voice cannot read\n", speakable - start);
                start = speakable;
            }
        }
        int maxLen = firstGenerated ? kGeneratedReadAloudFirstChunkLen : kGeneratedReadAloudMaxChunkLen;
        if (edge && firstGenerated) {
            maxLen = kOnlineReadAloudFirstChunkLen;
        }
        end = generated ? ReadAloudFindGeneratedChunkEnd(tab->readAloudText, start, maxLen)
                        : ReadAloudFindChunkEnd(tab->readAloudText, start, kReadAloudMaxChunkLen);
        rateLang = edge || offline ? ReadAloudLang::Unknown : ReadAloudLangFromVoiceId(TtsGetVoiceId());
    }
    ReadAloudApplyRateForLang(rateLang);
    gReadAloudChunkLang = rateLang;
    if (start >= end) {
        return false;
    }

    int chunkLen = end - start;
    TempStr chunk = str::DupTemp(tab->readAloudText + start, (size_t)chunkLen);

    // one voice at a time: text-to-speech replaces EPUB narration and page audio
    MediaOverlayStop();
    PdfPageAudioStop();
    if (!(generated ? TtsSpeakGeneratedUtf8(chunk, offline, edge) : TtsSpeakUtf8(chunk))) {
        ReadAloudShowNotif(tab, errMsg);
        return false;
    }

    tab->readAloudChunkStart = start;
    tab->readAloudChunkEnd = end;
    // Pull the next pages in while this chunk is speaking so a page boundary
    // does not stall or split the following word.
    ReadAloudEnsureDocumentTextExtended(tab);
    textLen = str::Leni(tab->readAloudText);
    // Bilingual mode can change voice/rate at the next boundary.
    int nextStart = end;
    if (generated && ReadAloudVoiceSkipsCjk(offline, edge)) {
        nextStart = ReadAloudFirstSpeakable(tab->readAloudText, nextStart, textLen);
    }
    if (!IsSmartBilingualVoicePref() && nextStart < textLen) {
        int nextEnd =
            generated ? ReadAloudFindGeneratedChunkEnd(tab->readAloudText, nextStart, kGeneratedReadAloudMaxChunkLen)
                      : ReadAloudFindChunkEnd(tab->readAloudText, nextStart, kReadAloudMaxChunkLen);
        TempStr nextChunk = str::DupTemp(tab->readAloudText + nextStart, (size_t)(nextEnd - nextStart));
        if (generated) {
            TtsQueueNextGeneratedUtf8(nextChunk);
        } else {
            TtsQueueNextUtf8(nextChunk);
        }
    }
    ToolbarUpdateStateForWindow(tab->win, true);
    InvalidateRect(tab->win->hwndCanvas, nullptr, FALSE);
    ReadAloudBarUpdate(tab->win);
    return true;
}

// A chunk can end while page numbers are still the old ones. Continue once the
// highlight has been rebuilt, without ending the session.
void ReadAloudResumeIfIdle(WindowTab* tab) {
    if (!tab || tab->readAloudLayoutStale || GetReadAloudSourceTab() != tab || TtsIsSpeaking()) {
        return;
    }
    bool moreInText = !str::IsEmpty(tab->readAloudText) && tab->readAloudChunkEnd < str::Leni(tab->readAloudText);
    if (!moreInText && !ReadAloudHasMoreDocumentPages(tab)) {
        if (gReadAloudWaitingForOcrTab != tab) {
            ReadAloudFinishSession(tab, tab->win);
        }
        return;
    }
    if (!ReadAloudSpeakChunk(tab, _TRA("No text available to read aloud")) && gReadAloudWaitingForOcrTab != tab &&
        !ReadAloudHasMoreDocumentPages(tab)) {
        ReadAloudFinishSession(tab, tab->win);
    }
}

static void RefreshReadAloudAfterLayout(WindowTab* tab, MainWindow* win) {
    if (!tab) {
        return;
    }
    bool wasStale = tab->readAloudLayoutStale;
    if (!RefreshReadAloudHighlightAfterLayoutChange(tab, win)) {
        return;
    }
    if (wasStale && !TtsIsSpeaking()) {
        ReadAloudResumeIfIdle(tab);
    }
}

void ReadAloudOnOcrPageReady(EngineBase* engine, int pageNo) {
    WindowTab* tab = gReadAloudWaitingForOcrTab;
    if (!tab || pageNo != gReadAloudWaitingForOcrPage) {
        return;
    }
    DisplayModel* dm = tab->AsFixed();
    if (!dm || dm->GetEngine() != engine || GetReadAloudSourceTab() != tab) {
        gReadAloudWaitingForOcrTab = nullptr;
        gReadAloudWaitingForOcrPage = 0;
        return;
    }

    gReadAloudWaitingForOcrTab = nullptr;
    gReadAloudWaitingForOcrPage = 0;
    ReadAloudEnsureDocumentTextExtended(tab);
    if (TtsIsSpeaking()) {
        return;
    }
    if (ReadAloudHasMoreChunks(tab)) {
        if (!ReadAloudSpeakChunk(tab, _TRA("No text available to read aloud")) && gReadAloudWaitingForOcrTab != tab) {
            ReadAloudFinishSession(tab, tab->win);
        }
    } else if (gReadAloudWaitingForOcrTab != tab) {
        ReadAloudFinishSession(tab, tab->win);
    }
}

// Global speed menu sets Chinese or English rate separately.
static void ReadAloudSaveSpeakingRatesPrefs(float zhRate, float enRate) {
    if (!gGlobalPrefs) {
        return;
    }
    zhRate = ReadAloudClampSpeakingRate(zhRate);
    enRate = ReadAloudClampSpeakingRate(enRate);
    if (ReadAloudSpeakingRatesEqual(gGlobalPrefs->readAloudSpeakingRateZh, zhRate) &&
        ReadAloudSpeakingRatesEqual(gGlobalPrefs->readAloudSpeakingRateEn, enRate)) {
        return;
    }
    gGlobalPrefs->readAloudSpeakingRateZh = zhRate;
    gGlobalPrefs->readAloudSpeakingRateEn = enRate;
    // Keep legacy field in sync as a fallback average for older settings readers.
    gGlobalPrefs->readAloudSpeakingRate = (zhRate + enRate) / 2.0f;
    SaveSettings();
    if (TtsIsSpeaking()) {
        ReadAloudRestartSpeakingFromCurrentPosition(gReadAloudSourceTab);
    } else {
        ReadAloudApplyRateForLang(ReadAloudLangFromVoiceId(TtsGetVoiceId()));
    }
}

static void ReadAloudSaveSpeakingRatePref(bool isZh, float rate) {
    float zhRate = ReadAloudClampSpeakingRate(gGlobalPrefs->readAloudSpeakingRateZh);
    float enRate = ReadAloudClampSpeakingRate(gGlobalPrefs->readAloudSpeakingRateEn);
    if (isZh) {
        zhRate = rate;
    } else {
        enRate = rate;
    }
    ReadAloudSaveSpeakingRatesPrefs(zhRate, enRate);
}

//--- Settings > Read Aloud page

static constexpr COLORREF kReadAloudDefaultHighlight = RGB(255, 255, 0);

// Changes are kept here and applied on OK; combo item data points into ownedIds.
struct ReadAloudSettingsPage {
    HWND dialog = nullptr;
    Vec<char*> ownedIds;
    char* choices[3]{};
    ReadAloudVoiceSource source = ReadAloudVoiceSource::System;
    bool voiceChanged = false;
    COLORREF highlightColor = kReadAloudDefaultHighlight;
    bool previewZh = false;
    bool previewing = false;
};

static ReadAloudSettingsPage* gReadAloudPage = nullptr;
static COLORREF gReadAloudCustomColors[16] = {};
static bool gPendingReadAloudSettings = false;
static int gRequestedReadAloudSource = -1;

static int ReadAloudPageComboAdd(HWND combo, const char* text, const char* id) {
    int idx = (int)SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)ToWStrTemp(text));
    if (idx >= 0) {
        char* s = id ? str::Dup(id) : nullptr;
        if (s) {
            gReadAloudPage->ownedIds.Append(s);
        }
        SendMessageW(combo, CB_SETITEMDATA, idx, (LPARAM)s);
    }
    return idx;
}

static const char* ReadAloudPageComboId(HWND combo) {
    int idx = (int)SendMessageW(combo, CB_GETCURSEL, 0, 0);
    if (idx < 0) {
        return nullptr;
    }
    LRESULT data = SendMessageW(combo, CB_GETITEMDATA, idx, 0);
    return data == CB_ERR ? nullptr : (const char*)data;
}

static int ReadAloudPageComboCount(HWND combo) {
    return (int)SendMessageW(combo, CB_GETCOUNT, 0, 0);
}

static void ReadAloudPageComboSelectId(HWND combo, const char* id) {
    int n = ReadAloudPageComboCount(combo);
    for (int i = 0; i < n; i++) {
        LRESULT data = SendMessageW(combo, CB_GETITEMDATA, i, 0);
        if (data != CB_ERR && data && str::Eq((const char*)data, id ? id : "")) {
            SendMessageW(combo, CB_SETCURSEL, i, 0);
            return;
        }
    }
    if (n > 0) {
        SendMessageW(combo, CB_SETCURSEL, 0, 0);
    }
}

// voice names are long ("Microsoft Xiaoxiao Online (Natural) - Chinese (Mainland)")
static void ReadAloudPageFitDropWidth(HWND combo) {
    int n = ReadAloudPageComboCount(combo);
    HDC hdc = GetDC(combo);
    if (!hdc) {
        return;
    }
    HFONT font = (HFONT)SendMessageW(combo, WM_GETFONT, 0, 0);
    HFONT oldFont = font ? (HFONT)SelectObject(hdc, font) : nullptr;
    int maxDx = 0;
    WCHAR buf[512];
    for (int i = 0; i < n; i++) {
        int len = (int)SendMessageW(combo, CB_GETLBTEXTLEN, i, 0);
        if (len <= 0 || len >= (int)dimof(buf)) {
            continue;
        }
        SendMessageW(combo, CB_GETLBTEXT, i, (LPARAM)buf);
        SIZE sz{};
        GetTextExtentPoint32W(hdc, buf, len, &sz);
        maxDx = std::max(maxDx, (int)sz.cx);
    }
    if (oldFont) {
        SelectObject(hdc, oldFont);
    }
    ReleaseDC(combo, hdc);
    int dx = maxDx + DpiScale(combo, 24);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromWindow(combo, MONITOR_DEFAULTTONEAREST), &monitor)) {
        dx = std::min(dx, (int)(monitor.rcWork.right - monitor.rcWork.left));
    }
    SendMessageW(combo, CB_SETDROPPEDWIDTH, std::max(dx, WindowRect(combo).dx), 0);
}

static TempStr ReadAloudVoiceLabelTemp(const TtsVoiceInfo& voice) {
    return str::FormatTemp("%s - %s", voice.name, TtsLangIdToLocaleNameTemp(voice.lang));
}

static void ReadAloudPageClearVoiceIds(ReadAloudSettingsPage* page) {
    for (char* id : page->ownedIds) {
        str::Free(id);
    }
    page->ownedIds.Reset();
}

static void ReadAloudPagePopulateVoices(HWND hDlg);

static void ReadAloudPagePopulateVoices(HWND hDlg) {
    ReadAloudSettingsPage* p = gReadAloudPage;
    HWND combo = GetDlgItem(hDlg, IDC_RA_VOICE_PICK);
    bool visible = IsWindowVisible(combo);
    if (visible) {
        SendMessageW(combo, WM_SETREDRAW, FALSE, 0);
    }
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    ReadAloudPageClearVoiceIds(p);
    if (p->source == ReadAloudVoiceSource::System) {
        ReadAloudPageComboAdd(combo, _TRA("System default"), kReadAloudSystemDefault);
        Vec<TtsVoiceInfo> voices = TtsGetVoices();
        for (const auto& voice : voices) {
            if (IsLocalTtsVoice(voice)) {
                ReadAloudPageComboAdd(combo, ReadAloudVoiceLabelTemp(voice), voice.id);
            }
        }
        TtsFreeVoices(voices);
    } else if (p->source == ReadAloudVoiceSource::Offline) {
        for (const auto& voice : gOfflineVoices) {
            if (voice.id && OfflineSpeechAvailable(voice)) {
                ReadAloudPageComboAdd(combo, voice.name, voice.id);
            }
        }
    } else if (HasPermission(Perm::InternetAccess)) {
        TtsPrepareGeneratedPlayback();
        const auto* edge = ReadAloudUsesEdge();
        EdgeSpeechPrepare(edge ? edge->shortName : nullptr);
        if (ConfiguredCloudSpeechVoice(1)) {
            Vec<const EdgeReadAloudVoice*> voices;
            GetJoySpeechVoices(voices);
            for (const auto* voice : voices) {
                ReadAloudPageComboAdd(combo, voice->name, voice->id);
            }
        }
        for (int i = 0; i < gEdgeReadAloudVoiceCount; i++) {
            const auto& voice = gEdgeReadAloudVoices[i];
            const char* language = voice.language == EdgeVoiceLanguage::Multilingual ? _TRA("Multilingual")
                                   : voice.language == EdgeVoiceLanguage::Chinese    ? _TRA("Chinese")
                                                                                     : _TRA("English");
            ReadAloudPageComboAdd(combo, str::FormatTemp("%s · %s", language, voice.name), voice.id);
        }
        if (const auto* voice = ConfiguredCloudSpeechVoice(0)) {
            ReadAloudPageComboAdd(combo, voice->name, voice->id);
        }
    }
    bool available = ReadAloudPageComboCount(combo) > 0;
    if (!available) {
        const char* label = p->source == ReadAloudVoiceSource::Offline ? _TRA("No offline voices installed")
                                                                       : _TRA("Online speech is unavailable");
        ReadAloudPageComboAdd(combo, label, nullptr);
    }
    ReadAloudPageComboSelectId(combo, p->choices[(int)p->source]);
    ReadAloudPageFitDropWidth(combo);
    EnableWindow(combo, available);
    EnableWindow(GetDlgItem(hDlg, IDC_RA_PREVIEW), available);
    if (visible) {
        SendMessageW(combo, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(combo, nullptr, FALSE);
    }
}

static void ReadAloudPageRememberSelection(HWND hDlg) {
    ReadAloudSettingsPage* p = gReadAloudPage;
    const char* id = ReadAloudPageComboId(GetDlgItem(hDlg, IDC_RA_VOICE_PICK));
    if (id) {
        str::ReplaceWithCopy(&p->choices[(int)p->source], id);
    }
}

void ReadAloudSettingsPageInit(HWND hDlg) {
    ReadAloudSettingsPageDestroy();
    if (!gGlobalPrefs) {
        return;
    }
    gReadAloudPage = new ReadAloudSettingsPage();
    ReadAloudSettingsPage* p = gReadAloudPage;
    p->dialog = hDlg;
    NormalizeMultilingualVoicePref();
    const char* activeVoice = gGlobalPrefs->readAloudVoiceId;
    auto activeSource = ReadAloudSourceForVoice(activeVoice);
    HWND sourceCombo = GetDlgItem(hDlg, IDC_RA_VOICE_MODE);
    for (int i = 0; i < (int)dimof(p->choices); i++) {
        auto source = (ReadAloudVoiceSource)i;
        SendMessageW(sourceCombo, CB_ADDSTRING, 0, (LPARAM)ToWStrTemp(ReadAloudSourceName(source)));
        const char* id = source == activeSource ? ReadAloudVoiceChoice(activeVoice) : ReadAloudRememberedVoice(source);
        p->choices[i] = id ? str::Dup(id) : nullptr;
    }
    p->source = activeSource;
    if (gRequestedReadAloudSource >= 0) {
        p->source = (ReadAloudVoiceSource)gRequestedReadAloudSource;
        p->voiceChanged = true;
        gRequestedReadAloudSource = -1;
    }
    SendMessageW(sourceCombo, CB_SETCURSEL, (int)p->source, 0);
    ReadAloudPageFitDropWidth(sourceCombo);
    ReadAloudPagePopulateVoices(hDlg);
    const char* uiLang = trans::GetCurrentLangCode();
    p->previewZh = str::Eq(uiLang, "cn") || str::Eq(uiLang, "tw");

    ParsedColor* col = GetPrefsColor(gGlobalPrefs->readAloudHighlightColor);
    p->highlightColor = (col && col->parsedOk) ? col->col : kReadAloudDefaultHighlight;
    CheckDlgButton(hDlg, IDC_RA_AUTO_FOLLOW, gGlobalPrefs->readAloudAutoFollow ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hDlg, IDC_RA_NARRATION_USE_AUDIO, gGlobalPrefs->narrationUseBookAudio ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hDlg, IDC_RA_NARRATION_USE_COLOR,
                   gGlobalPrefs->narrationUseBookHighlightColor ? BST_CHECKED : BST_UNCHECKED);
}

static void ReadAloudPageStopPreview() {
    ReadAloudSettingsPage* p = gReadAloudPage;
    if (!p || !p->previewing) {
        return;
    }
    p->previewing = false;
    TtsStop();
    ReadAloudApplyVoiceFromSettings();
}

static void ReadAloudPagePreview(HWND hDlg) {
    ReadAloudSettingsPage* p = gReadAloudPage;
    const char* choice = ReadAloudPageComboId(GetDlgItem(hDlg, IDC_RA_VOICE_PICK));
    if (!choice) {
        return;
    }
    const char* mode = ReadAloudEngineVoice(choice);
    const char* voiceId = mode;
    bool zh = p->previewZh;
    bool bilingual = TryGetSmartBilingualKind(mode, nullptr);
    if (bilingual) {
        if (ResolveActiveSmartBilingualVoices()) {
            voiceId = ReadAloudSmartVoiceForLang(zh ? ReadAloudLang::Zh : ReadAloudLang::En);
        } else {
            voiceId = "";
        }
    } else if (str::Eq(mode, kTtsMultilingualVoiceId)) {
        voiceId = gGlobalPrefs->readAloudMultilingualVoice;
    } else if (!str::IsEmpty(mode)) {
        zh = ReadAloudLangFromVoiceId(mode) == ReadAloudLang::Zh;
        bilingual = true;
    }
    if (!voiceId) {
        voiceId = "";
    }

    if (gReadAloudSourceTab) {
        ReadAloudStopRememberPos();
    } else {
        TtsStop();
    }
    MediaOverlayPause();
    if (const auto* voice = FindOfflineVoice(mode)) {
        const char* sample = str::Eq(voice->locale, "zh-CN") ? "这是本地离线语音。The same voice reads both languages."
                                                             : "This is how the selected offline voice sounds.";
        p->previewing = OfflineSpeechAvailable(*voice) && TtsSpeakGeneratedUtf8(sample, voice);
        return;
    }
    if (const auto* edge = FindEdgeReadAloudVoice(mode)) {
        const char* sample = "这是一段中英混读测试。The same voice reads both languages.";
        if (edge->language == EdgeVoiceLanguage::Chinese) {
            sample = "这是一段中文语音试听。";
        } else if (edge->language == EdgeVoiceLanguage::English) {
            sample = "This is how the selected English voice sounds.";
        }
        p->previewing = HasPermission(Perm::InternetAccess) && TtsSpeakGeneratedUtf8(sample, nullptr, edge);
        return;
    }

    float rate =
        ReadAloudClampSpeakingRate(zh ? gGlobalPrefs->readAloudSpeakingRateZh : gGlobalPrefs->readAloudSpeakingRateEn);
    TtsSetVoiceById(voiceId);
    TtsSetSpeakingRate(rate);
    // a bilingual voice speaks its own language; other voices read the UI language
    const char* text = _TRA("This is how the selected voice sounds.");
    if (bilingual) {
        text = zh ? "\xE8\xBF\x99\xE6\x98\xAF\xE6\x89\x80\xE9\x80\x89\xE5\xA3\xB0\xE9\x9F\xB3\xE7\x9A\x84\xE8\xAF\x95"
                    "\xE5\x90\xAC\xE3\x80\x82"
                  : "This is how the selected voice sounds.";
    }
    p->previewing = TtsSpeakUtf8(text);
}

static void ReadAloudPageChooseColor(HWND hDlg) {
    ReadAloudSettingsPage* p = gReadAloudPage;
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = hDlg;
    cc.rgbResult = p->highlightColor;
    cc.lpCustColors = gReadAloudCustomColors;
    cc.Flags = CC_RGBINIT | CC_FULLOPEN | CC_ANYCOLOR;
    if (ChooseColorW(&cc)) {
        p->highlightColor = cc.rgbResult;
        InvalidateRect(GetDlgItem(hDlg, IDC_RA_HIGHLIGHT_COLOR), nullptr, TRUE);
    }
}

struct OfflineVoiceDialog {
    const OfflineVoice* voice = nullptr;
    const OfflineVoice* preferredVoice = nullptr;
    char* source = nullptr;
    HANDLE thread = nullptr;
    HANDLE cancel = nullptr;
    volatile LONG percent = 0;
    bool download = false;
    bool installed = false;
    bool closing = false;
    bool activeVoiceRemoved = false;
};

static DWORD WINAPI InstallOfflineVoiceThread(void* arg) {
    auto* state = (OfflineVoiceDialog*)arg;
    state->installed =
        InstallOfflineVoice(*state->voice, state->source, state->download, state->cancel, &state->percent);
    DestroyTempAllocator();
    return 0;
}

static void UpdateOfflineVoiceDialog(HWND dialog, OfflineVoiceDialog* state) {
    HWND combo = GetDlgItem(dialog, IDC_OFFLINE_VOICE_PICK);
    LRESULT current = SendMessageW(combo, CB_GETCURSEL, 0, 0);
    if (current == CB_ERR) {
        return;
    }
    auto* voice = (const OfflineVoice*)SendMessageW(combo, CB_GETITEMDATA, current, 0);
    state->voice = voice;
    bool installed = OfflineSpeechInstalled(*voice);
    bool canInstall = voice->directory && !installed;
    bool online = canInstall && HasPermission(Perm::InternetAccess);
    EnableWindow(GetDlgItem(dialog, IDC_OFFLINE_VOICE_IMPORT), canInstall);
    EnableWindow(GetDlgItem(dialog, IDC_OFFLINE_VOICE_DOWNLOAD), online && OfflineVoiceCanDownload(*voice));
    EnableWindow(GetDlgItem(dialog, IDC_OFFLINE_VOICE_REMOVE), installed && HasPermission(Perm::DiskAccess));
    const char* status = _TRA("No download is configured for this voice.");
    if (installed) {
        status = _TRA("Installed");
    } else if (canInstall) {
        status = str::FormatTemp(_TRA("Not installed • %d MB"), (int)(voice->packageSize / 1000000));
    }
    HwndSetDlgItemText(dialog, IDC_OFFLINE_VOICE_STATUS, status);
}

static bool ReadAloudSourceVoiceAvailable(ReadAloudVoiceSource source, const char* choice);

static void RemoveOfflineVoiceFromDialog(HWND dialog, OfflineVoiceDialog* state) {
    const auto* voice = state->voice;
    if (!voice || !HasPermission(Perm::DiskAccess) || !OfflineSpeechInstalled(*voice)) {
        return;
    }
    TempStr prompt = str::FormatTemp(_TRA("Remove %s? You can download it again later."), voice->name);
    if (AppMessageBoxW(dialog, ToWStrTemp(prompt), ToWStrTemp(_TRA("Offline voices")),
                       MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES) {
        return;
    }
    bool active = gGlobalPrefs && str::Eq(gGlobalPrefs->readAloudVoiceId, voice->id);
    if (active) {
        ReadAloudStopRememberPos();
    }
    bool removed = RemoveOfflineSpeech(*voice);
    if (removed && gGlobalPrefs) {
        if (active) {
            auto system = ReadAloudVoiceSource::System;
            const char* remembered = ReadAloudRememberedVoice(system);
            ReadAloudSaveVoicePref(ReadAloudSourceVoiceAvailable(system, remembered) ? ReadAloudEngineVoice(remembered)
                                                                                     : "");
            state->activeVoiceRemoved = true;
        }
        if (str::Eq(gGlobalPrefs->readAloudOfflineVoiceId, voice->id)) {
            str::FreePtr(&gGlobalPrefs->readAloudOfflineVoiceId);
            SaveSettings();
        }
    }
    UpdateOfflineVoiceDialog(dialog, state);
    if (!removed) {
        HwndSetDlgItemText(dialog, IDC_OFFLINE_VOICE_STATUS, _TRA("Could not remove the offline voice. Try again."));
    }
}

static void StartOfflineVoiceInstall(HWND dialog, OfflineVoiceDialog* state, bool download) {
    if (!state->voice || state->thread || !state->voice->directory || OfflineSpeechInstalled(*state->voice)) {
        return;
    }
    WCHAR source[4096]{};
    if (download) {
        if (!HasPermission(Perm::InternetAccess) || !OfflineVoiceCanDownload(*state->voice)) {
            return;
        }
    } else {
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = dialog;
        ofn.lpstrFilter = L"Voice package (*.msix)\0*.msix\0\0";
        ofn.lpstrFile = source;
        ofn.nMaxFile = dimof(source);
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (!AppGetOpenFileNameW(&ofn)) {
            return;
        }
    }
    state->source = download ? nullptr : str::Dup(ToUtf8Temp(source));
    state->download = download;
    state->installed = false;
    InterlockedExchange(&state->percent, 0);
    state->cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (state->cancel && (download || state->source)) {
        state->thread = CreateThread(nullptr, 0, InstallOfflineVoiceThread, state, 0, nullptr);
    }
    if (!state->thread) {
        if (state->cancel) {
            CloseHandle(state->cancel);
            state->cancel = nullptr;
        }
        str::FreePtr(&state->source);
        HwndSetDlgItemText(dialog, IDC_OFFLINE_VOICE_STATUS, _TRA("Could not start voice installation."));
        return;
    }
    EnableWindow(GetDlgItem(dialog, IDC_OFFLINE_VOICE_PICK), FALSE);
    EnableWindow(GetDlgItem(dialog, IDC_OFFLINE_VOICE_IMPORT), FALSE);
    EnableWindow(GetDlgItem(dialog, IDC_OFFLINE_VOICE_DOWNLOAD), FALSE);
    EnableWindow(GetDlgItem(dialog, IDC_OFFLINE_VOICE_REMOVE), FALSE);
    SetTimer(dialog, 1, 150, nullptr);
}

static INT_PTR CALLBACK OfflineVoiceDialogProc(HWND dialog, UINT msg, WPARAM wp, LPARAM lp) {
    auto* state = (OfflineVoiceDialog*)GetWindowLongPtrW(dialog, DWLP_USER);
    if (msg == WM_INITDIALOG) {
        state = (OfflineVoiceDialog*)lp;
        SetWindowLongPtrW(dialog, DWLP_USER, (LONG_PTR)state);
        HwndSetText(dialog, _TRA("Offline voices"));
        HwndSetDlgItemText(dialog, IDC_OFFLINE_VOICE_LABEL, _TRA("&Voice:"));
        HwndSetDlgItemText(dialog, IDC_OFFLINE_VOICE_DOWNLOAD, _TRA("&Download"));
        HwndSetDlgItemText(dialog, IDC_OFFLINE_VOICE_IMPORT, _TRA("&Import MSIX..."));
        HwndSetDlgItemText(dialog, IDC_OFFLINE_VOICE_REMOVE, _TRA("De&lete"));
        HwndSetDlgItemText(dialog, IDCANCEL, _TRA("Close"));
        AppDialogUseStandardControls(dialog);
        const int buttons[] = {IDC_OFFLINE_VOICE_DOWNLOAD, IDC_OFFLINE_VOICE_IMPORT, IDC_OFFLINE_VOICE_REMOVE,
                               IDCANCEL};
        AppDialogLayoutRightButtons(dialog, buttons, dimofi(buttons));
        HWND combo = GetDlgItem(dialog, IDC_OFFLINE_VOICE_PICK);
        for (const auto& voice : gOfflineVoices) {
            WCHAR locale[80];
            const char* language =
                GetLocaleInfoEx(ToWStrTemp(voice.locale), LOCALE_SLOCALIZEDDISPLAYNAME, locale, dimof(locale))
                    ? ToUtf8Temp(locale)
                    : voice.locale;
            TempStr label = str::FormatTemp("%s — %s", language, voice.name);
            LRESULT item = SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)ToWStrTemp(label));
            if (item >= 0) {
                SendMessageW(combo, CB_SETITEMDATA, item, (LPARAM)&voice);
            }
        }
        LRESULT firstAvailable = CB_ERR;
        LRESULT preferred = CB_ERR;
        LRESULT fallback = 0;
        LRESULT count = SendMessageW(combo, CB_GETCOUNT, 0, 0);
        for (LRESULT i = 0; i < count; i++) {
            auto* voice = (const OfflineVoice*)SendMessageW(combo, CB_GETITEMDATA, i, 0);
            if (voice == state->preferredVoice) {
                preferred = i;
                break;
            }
            if (firstAvailable == CB_ERR && OfflineVoiceCanDownload(*voice) && !OfflineSpeechInstalled(*voice)) {
                firstAvailable = i;
            }
            if (voice == &gOfflineVoices[0]) {
                fallback = i;
            }
        }
        LRESULT selected = firstAvailable == CB_ERR ? fallback : firstAvailable;
        SendMessageW(combo, CB_SETCURSEL, preferred == CB_ERR ? selected : preferred, 0);
        UpdateOfflineVoiceDialog(dialog, state);
        return TRUE;
    }
    if (!state) {
        return FALSE;
    }
    if (msg == WM_TIMER && wp == 1 && state->thread) {
        if (WaitForSingleObject(state->thread, 0) != WAIT_OBJECT_0) {
            LONG percent = InterlockedCompareExchange(&state->percent, 0, 0);
            const char* message = state->closing    ? _TRA("Cancelling…")
                                  : percent >= 95   ? _TRA("Verifying and unpacking the voice…")
                                  : state->download ? str::FormatTemp(_TRA("Downloading… %d%%"), (int)percent)
                                                    : _TRA("Verifying the voice package…");
            HwndSetDlgItemText(dialog, IDC_OFFLINE_VOICE_STATUS, message);
            return TRUE;
        }
        KillTimer(dialog, 1);
        CloseHandle(state->thread);
        state->thread = nullptr;
        CloseHandle(state->cancel);
        state->cancel = nullptr;
        str::FreePtr(&state->source);
        if (state->closing) {
            EndDialog(dialog, IDCANCEL);
            return TRUE;
        }
        EnableWindow(GetDlgItem(dialog, IDC_OFFLINE_VOICE_PICK), TRUE);
        UpdateOfflineVoiceDialog(dialog, state);
        if (!state->installed) {
            HwndSetDlgItemText(dialog, IDC_OFFLINE_VOICE_STATUS,
                               _TRA("Installation failed. Check the source and package version."));
        }
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL)) {
        if (state->thread) {
            state->closing = true;
            SetEvent(state->cancel);
        } else {
            EndDialog(dialog, IDCANCEL);
        }
        return TRUE;
    }
    if (msg == WM_COMMAND && !state->thread) {
        int id = LOWORD(wp);
        if (id == IDC_OFFLINE_VOICE_PICK && HIWORD(wp) == CBN_SELCHANGE) {
            UpdateOfflineVoiceDialog(dialog, state);
            return TRUE;
        }
        if (id == IDC_OFFLINE_VOICE_DOWNLOAD || id == IDC_OFFLINE_VOICE_IMPORT) {
            StartOfflineVoiceInstall(dialog, state, id == IDC_OFFLINE_VOICE_DOWNLOAD);
            return TRUE;
        }
        if (id == IDC_OFFLINE_VOICE_REMOVE && HIWORD(wp) == BN_CLICKED) {
            RemoveOfflineVoiceFromDialog(dialog, state);
            return TRUE;
        }
    }
    return FALSE;
}

static void ShowOfflineVoiceDialog(HWND owner) {
    ReadAloudPageStopPreview();
    OfflineVoiceDialog state;
    const char* selected = ReadAloudPageComboId(GetDlgItem(owner, IDC_RA_VOICE_PICK));
    state.preferredVoice = FindOfflineVoice(selected);
    CreateAppDialogBox(IDD_DIALOG_OFFLINE_VOICES, owner, OfflineVoiceDialogProc, (LPARAM)&state);
    auto* page = gReadAloudPage;
    char*& offlineChoice = page->choices[(int)ReadAloudVoiceSource::Offline];
    if (const auto* choice = FindOfflineVoice(offlineChoice); choice && !OfflineSpeechInstalled(*choice)) {
        str::FreePtr(&offlineChoice);
    }
    if (state.activeVoiceRemoved && page->source == ReadAloudVoiceSource::Offline && !page->voiceChanged) {
        page->source = ReadAloudVoiceSource::System;
        str::ReplaceWithCopy(&page->choices[(int)page->source], ReadAloudVoiceChoice(gGlobalPrefs->readAloudVoiceId));
        SendDlgItemMessageW(owner, IDC_RA_VOICE_MODE, CB_SETCURSEL, (int)page->source, 0);
        ReadAloudPagePopulateVoices(owner);
    } else if (page->source == ReadAloudVoiceSource::Offline) {
        ReadAloudPagePopulateVoices(owner);
    }
}

static INT_PTR CALLBACK OnlineSpeechSetupProc(HWND dlg, UINT msg, WPARAM wp, LPARAM) {
    static constexpr int controls[] = {IDC_RA_AZURE_REGION,   IDC_RA_AZURE_KEY,  IDC_RA_AZURE_VOICE,
                                       IDC_RA_JOY_ACCESS_KEY, IDC_RA_JOY_SECRET, IDC_RA_JOY_BOT_ID,
                                       IDC_RA_JOY_VENDOR_ID};
    WCHAR region[64] = {}, key[256] = {}, voice[128] = {};
    WCHAR accessKey[128] = {}, secret[256] = {}, botId[128] = {}, vendorId[128] = {};
    WCHAR* values[] = {region, key, voice, accessKey, secret, botId, vendorId};
    const DWORD capacities[] = {dimof(region), dimof(key),   dimof(voice),   dimof(accessKey),
                                dimof(secret), dimof(botId), dimof(vendorId)};
    defer {
        SecureZeroMemory(key, sizeof(key));
        SecureZeroMemory(secret, sizeof(secret));
    };
    if (msg == WM_INITDIALOG) {
        HwndSetText(dlg, _TRA("Online speech setup"));
        HwndSetDlgItemText(dlg, IDC_RA_AZURE_REGION_LABEL, _TRA("Azure &region:"));
        HwndSetDlgItemText(dlg, IDC_RA_AZURE_KEY_LABEL, _TRA("Azure resource &key:"));
        HwndSetDlgItemText(dlg, IDC_RA_AZURE_VOICE_LABEL, _TRA("Azure &voice:"));
        HwndSetDlgItemText(dlg, IDC_RA_JOY_ACCESS_LABEL, _TRA("JoyInside AccessKey:"));
        HwndSetDlgItemText(dlg, IDC_RA_JOY_SECRET_LABEL, _TRA("JoyInside SecretKey:"));
        HwndSetDlgItemText(dlg, IDC_RA_JOY_BOT_LABEL, _TRA("Registered device (botId):"));
        HwndSetDlgItemText(dlg, IDC_RA_JOY_VENDOR_LABEL, _TRA("Vendor ID (voice list):"));
        HwndSetDlgItemText(dlg, IDC_RA_ONLINE_HINT,
                           _TRA("Azure and JoyInside connect directly. Configure only the services you use."));
        HwndSetDlgItemText(dlg, IDOK, _TRA("OK"));
        HwndSetDlgItemText(dlg, IDCANCEL, _TRA("Cancel"));
        for (int i = 0; i < (int)dimof(controls); i++) {
            SendDlgItemMessageW(dlg, controls[i], EM_SETLIMITTEXT, capacities[i] - 1, 0);
            if (ReadCloudSpeechSetting(i, values[i], capacities[i])) SetDlgItemTextW(dlg, controls[i], values[i]);
        }
        return TRUE;
    }
    if (msg != WM_COMMAND) return FALSE;
    if (LOWORD(wp) == IDCANCEL) {
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    }
    if (LOWORD(wp) != IDOK) return FALSE;
    for (int i = 0; i < (int)dimof(controls); i++) {
        GetDlgItemTextW(dlg, controls[i], values[i], capacities[i]);
    }
    if ((region[0] || key[0] || voice[0]) && !(region[0] && key[0] && voice[0])) {
        AppMessageBoxW(dlg, ToWStrTemp(_TRA("Enter all three Azure fields or leave them blank.")),
                       ToWStrTemp(_TRA("Online speech setup")), MB_OK | MB_ICONWARNING);
        return TRUE;
    }
    if ((accessKey[0] || secret[0] || botId[0]) && !(accessKey[0] && secret[0] && botId[0])) {
        AppMessageBoxW(dlg, ToWStrTemp(_TRA("Enter all three JoyInside fields or leave them blank.")),
                       ToWStrTemp(_TRA("Online speech setup")), MB_OK | MB_ICONWARNING);
        return TRUE;
    }
    if (botId[0] && !IsJoySpeechBotIdValid(botId)) {
        AppMessageBoxW(dlg, ToWStrTemp(_TRA("JoyInside botId must be 32 hexadecimal characters with no spaces.")),
                       ToWStrTemp(_TRA("Online speech setup")), MB_OK | MB_ICONWARNING);
        SetFocus(GetDlgItem(dlg, IDC_RA_JOY_BOT_ID));
        return TRUE;
    }
    AutoFreeStr protectedSettings(ProtectCloudSpeechSettings(values));
    bool saved = false;
    if (protectedSettings.Get()) {
        AutoFreeStr previous(gGlobalPrefs->readAloudOnlineSpeechConfig);
        gGlobalPrefs->readAloudOnlineSpeechConfig = protectedSettings.Release();
        saved = SaveSettings();
        if (saved) {
            LoadCloudSpeechSettings(gGlobalPrefs->readAloudOnlineSpeechConfig);
        } else {
            str::Free(gGlobalPrefs->readAloudOnlineSpeechConfig);
            gGlobalPrefs->readAloudOnlineSpeechConfig = previous.Release();
        }
    }
    if (!saved) {
        AppMessageBoxW(dlg, ToWStrTemp(_TRA("Could not save the online speech settings.")),
                       ToWStrTemp(_TRA("Online speech setup")), MB_OK | MB_ICONERROR);
        return TRUE;
    }
    EndDialog(dlg, IDOK);
    return TRUE;
}

void ReadAloudSettingsPageOnCommand(HWND hDlg, int id, int code) {
    if (!gReadAloudPage) {
        return;
    }
    switch (id) {
        case IDC_RA_VOICE_MODE:
            if (code == CBN_SELCHANGE) {
                LRESULT selection = SendDlgItemMessageW(hDlg, id, CB_GETCURSEL, 0, 0);
                if (selection == CB_ERR) {
                    break;
                }
                ReadAloudPageStopPreview();
                if (gReadAloudPage->voiceChanged) {
                    ReadAloudPageRememberSelection(hDlg);
                }
                gReadAloudPage->source = (ReadAloudVoiceSource)selection;
                gReadAloudPage->voiceChanged = true;
                ReadAloudPagePopulateVoices(hDlg);
            }
            break;
        case IDC_RA_VOICE_PICK:
            if (code == CBN_SELCHANGE) {
                ReadAloudPageStopPreview();
                gReadAloudPage->voiceChanged = true;
                ReadAloudPageRememberSelection(hDlg);
            }
            break;
        case IDC_RA_PREVIEW:
            if (code == BN_CLICKED) {
                ReadAloudPagePreview(hDlg);
            }
            break;
        case IDC_RA_OFFLINE_VOICES:
            if (code == BN_CLICKED) {
                ShowOfflineVoiceDialog(hDlg);
            }
            break;
        case IDC_RA_ONLINE_CONFIG:
            if (code == BN_CLICKED && HasPermission(Perm::InternetAccess)) {
                ReadAloudPageStopPreview();
                if (CreateAppDialogBox(IDD_RA_ONLINE_CONFIG, hDlg, OnlineSpeechSetupProc, 0) == IDOK) {
                    ReadAloudPagePopulateVoices(hDlg);
                }
            }
            break;
        case IDC_RA_HIGHLIGHT_COLOR:
            if (code == BN_CLICKED) {
                ReadAloudPageChooseColor(hDlg);
            }
            break;
        case IDC_RA_HIGHLIGHT_RESET:
            if (code == BN_CLICKED) {
                gReadAloudPage->highlightColor = kReadAloudDefaultHighlight;
                InvalidateRect(GetDlgItem(hDlg, IDC_RA_HIGHLIGHT_COLOR), nullptr, TRUE);
            }
            break;
    }
}

bool ReadAloudSettingsPageDrawItem(DRAWITEMSTRUCT* dis) {
    if (!dis || dis->CtlID != IDC_RA_HIGHLIGHT_COLOR || !gReadAloudPage) {
        return false;
    }
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    HBRUSH bg = CreateSolidBrush(ThemeWindowControlBackgroundColor());
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    bool focused = (dis->itemState & ODS_FOCUS) != 0;
    COLORREF frameCol = focused ? ThemeWindowLinkColor() : ThemeWindowTextDisabledColor();
    HPEN pen = CreatePen(PS_SOLID, DpiScale(dis->hwndItem, focused ? 2 : 1), frameCol);
    HBRUSH swatch = CreateSolidBrush(gReadAloudPage->highlightColor);
    HPEN oldPen = (HPEN)SelectObject(hdc, pen);
    HBRUSH oldBr = (HBRUSH)SelectObject(hdc, swatch);
    int inset = DpiScale(dis->hwndItem, 2);
    int pressed = (dis->itemState & ODS_SELECTED) ? DpiScale(dis->hwndItem, 1) : 0;
    Rectangle(hdc, rc.left + inset + pressed, rc.top + inset + pressed, rc.right - inset + pressed,
              rc.bottom - inset + pressed);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(swatch);
    DeleteObject(pen);
    return true;
}

bool ReadAloudSettingsPageNeedsOfflineVoice(HWND hDlg) {
    return gReadAloudPage && gReadAloudPage->voiceChanged && gReadAloudPage->source == ReadAloudVoiceSource::Offline &&
           !ReadAloudPageComboId(GetDlgItem(hDlg, IDC_RA_VOICE_PICK));
}

void ReadAloudSettingsPageApply(HWND hDlg) {
    ReadAloudSettingsPage* p = gReadAloudPage;
    if (!p || !gGlobalPrefs) {
        return;
    }
    ReadAloudPageStopPreview();

    if (p->voiceChanged) {
        const char* selected = ReadAloudPageComboId(GetDlgItem(hDlg, IDC_RA_VOICE_PICK));
        if (selected) {
            ReadAloudPageRememberSelection(hDlg);
            ReadAloudSaveVoicePref(ReadAloudEngineVoice(selected));
        }
        for (int i = 0; i < (int)dimof(p->choices); i++) {
            auto source = (ReadAloudVoiceSource)i;
            const char* choice = p->choices[i];
            if (source == p->source || !choice || str::Eq(choice, ReadAloudRememberedVoice(source))) {
                continue;
            }
            if (source != ReadAloudVoiceSource::Edge ||
                (FindEdgeReadAloudVoice(choice) && HasPermission(Perm::InternetAccess))) {
                str::ReplaceWithCopy(&ReadAloudRememberedVoice(source), choice);
            }
        }
    }

    TempStr col = SerializeColorTemp(p->highlightColor);
    if (!str::EqI(gGlobalPrefs->readAloudHighlightColor, col)) {
        str::ReplaceWithCopy(&gGlobalPrefs->readAloudHighlightColor, col);
        gGlobalPrefs->readAloudHighlightColorParsed = ParsedColor{};
    }
    gGlobalPrefs->readAloudAutoFollow = IsDlgButtonChecked(hDlg, IDC_RA_AUTO_FOLLOW) == BST_CHECKED;
    bool useAudio = IsDlgButtonChecked(hDlg, IDC_RA_NARRATION_USE_AUDIO) == BST_CHECKED;
    if (!useAudio && gGlobalPrefs->narrationUseBookAudio) {
        MediaOverlayStop();
    }
    gGlobalPrefs->narrationUseBookAudio = useAudio;
    gGlobalPrefs->narrationUseBookHighlightColor = IsDlgButtonChecked(hDlg, IDC_RA_NARRATION_USE_COLOR) == BST_CHECKED;

    for (MainWindow* win : gWindows) {
        ReadAloudBarUpdate(win);
        ToolbarUpdateStateForWindow(win, true);
    }
}

void ReadAloudSettingsPageDestroy() {
    ReadAloudSettingsPage* p = gReadAloudPage;
    if (!p) {
        return;
    }
    ReadAloudPageStopPreview();
    ReadAloudPageClearVoiceIds(p);
    for (char* choice : p->choices) {
        str::Free(choice);
    }
    delete p;
    gReadAloudPage = nullptr;
}

static void ShowReadAloudSettings(MainWindow* win, int requestedSource = -1) {
    if (!win || !HasPermission(Perm::SavePreferences)) {
        return;
    }
    gRequestedReadAloudSource = requestedSource;
    if (gCaptionMenuTrackDepth > 0) {
        gPendingReadAloudSettings = true;
        return;
    }
    ShowOptionsDialog(win, kSettingsPageReadAloud);
    gRequestedReadAloudSource = -1;
}

static void FlushPendingReadAloudDialogs(MainWindow* win) {
    if (!win || !gPendingReadAloudSettings) {
        return;
    }
    gPendingReadAloudSettings = false;
    ShowOptionsDialog(win, kSettingsPageReadAloud);
    gRequestedReadAloudSource = -1;
}

// Text cleanup for speech
static bool IsReadAloudLowerAscii(char c) {
    return c >= 'a' && c <= 'z';
}

static bool IsReadAloudLineBreak(char c) {
    return c == '\r' || c == '\n';
}

static bool IsReadAloudHorizontalSpace(char c) {
    return c == ' ' || c == '\t';
}

static bool ReadAloudAppendChar(char** dst, size_t* len, size_t* cap, char c) {
    if (!dst || !len || !cap) {
        return false;
    }

    if (*len + 1 >= *cap) {
        size_t newCap = (*cap == 0) ? 256 : (*cap * 2);
        char* newDst = (char*)realloc(*dst, newCap);
        if (!newDst) {
            free(*dst);
            *dst = nullptr;
            *len = 0;
            *cap = 0;
            return false;
        }

        *dst = newDst;
        *cap = newCap;
    }

    (*dst)[*len] = c;
    (*len)++;
    (*dst)[*len] = 0;
    return true;
}

static TempStr CleanReadAloudTextTemp(const char* text) {
    if (str::IsEmpty(text)) {
        return nullptr;
    }

    char* out = nullptr;
    size_t outLen = 0;
    size_t outCap = 0;

    const char* s = text;
    bool lastWasSpace = false;

    while (*s) {
        char c = *s;

        // Remove likely soft hyphenation caused by PDF line wrapping:
        // "cap-\nturing" -> "capturing"
        //
        // Conservative rule: only join lowercase ASCII on both sides.
        // This avoids damaging many intentional hyphen cases.
        if (c == '-' && IsReadAloudLineBreak(s[1])) {
            const char* after = s + 1;

            while (IsReadAloudLineBreak(*after)) {
                after++;
            }

            bool prevIsLower = s > text && IsReadAloudLowerAscii(s[-1]);
            bool nextIsLower = IsReadAloudLowerAscii(*after);

            if (prevIsLower && nextIsLower) {
                s = after;
                lastWasSpace = false;
                continue;
            }
        }

        // Convert extracted visual line breaks into spaces.
        if (IsReadAloudLineBreak(c)) {
            int lineBreaks = 0;

            while (IsReadAloudLineBreak(*s)) {
                if (*s == '\n') {
                    lineBreaks++;
                }
                s++;
            }

            while (IsReadAloudHorizontalSpace(*s)) {
                s++;
            }

            bool joinLine = false;
            if (lineBreaks == 1 && outLen > 0) {
                joinLine = ReadAloudShouldJoinAtWrappedLine(out, (int)outLen, s);
            }

            if (!joinLine && !lastWasSpace && outLen > 0) {
                if (!ReadAloudAppendChar(&out, &outLen, &outCap, ' ')) {
                    return nullptr;
                }
                lastWasSpace = true;
            } else if (joinLine) {
                lastWasSpace = false;
            }

            // Keep a slightly stronger pause for paragraph breaks.
            if (lineBreaks >= 2) {
                if (!ReadAloudAppendChar(&out, &outLen, &outCap, ' ')) {
                    return nullptr;
                }
            }

            continue;
        }

        // Collapse spaces and tabs.
        if (IsReadAloudHorizontalSpace(c)) {
            if (!lastWasSpace && outLen > 0) {
                if (!ReadAloudAppendChar(&out, &outLen, &outCap, ' ')) {
                    return nullptr;
                }
                lastWasSpace = true;
            }

            s++;
            continue;
        }

        if (!ReadAloudAppendChar(&out, &outLen, &outCap, c)) {
            return nullptr;
        }

        lastWasSpace = false;
        s++;
    }

    TempStr res = str::DupTemp(out);
    free(out);
    return res;
}

// Read-aloud lifetime and commands
static void ReadAloudSetSourceTab(WindowTab* tab) {
    gReadAloudSourceTab = tab;
}

static void ReadAloudClearSourceTab() {
    gReadAloudSourceTab = nullptr;
}

static void StopReadAloudIfSourceTab(WindowTab* tab) {
    if (!tab || gReadAloudSourceTab != tab) {
        return;
    }

    if (TtsIsSpeaking()) {
        TtsStop();
    }

    if (tab->win) {
        ReadAloudHighlightTimerStop(tab->win);
        InvalidateRect(tab->win->hwndCanvas, nullptr, FALSE);
    }
    ReadAloudClearSourceTab();
}

static void StopReadAloudIfSourceWindow(MainWindow* win) {
    if (!win || !gReadAloudSourceTab || gReadAloudSourceTab->win != win) {
        return;
    }

    if (TtsIsSpeaking()) {
        TtsStop();
    }

    ReadAloudClearSourceTab();
}

// reset "Continue reading" state, called when its document goes away
static void ResetReadAloudStateForTab(WindowTab* tab) {
    if (!tab) {
        return;
    }
    StopReadAloudIfSourceTab(tab);
    MediaOverlayOnTabDocumentUnloaded(tab);
    str::FreePtr(&tab->readAloudText);
    tab->readAloudResumePos = -1;
    if (tab->win) {
        ReadAloudHighlightTimerStop(tab->win);
    }
    if (tab->readAloudHighlight) {
        ReadAloudHighlightFree(tab->readAloudHighlight);
        delete tab->readAloudHighlight;
        tab->readAloudHighlight = nullptr;
    }
    tab->readAloudHighlightBase = 0;
    tab->readAloudChunkStart = 0;
    tab->readAloudChunkEnd = 0;
    tab->readAloudBuiltEndPage = 0;
    tab->readAloudStartPage = 0;
    tab->readAloudStartGlyph = 0;
    tab->readAloudAutoScroll = false;
    tab->readAloudAutoScrollHold = false;
    tab->readAloudAutoScrollHoldPageNo = -1;
    tab->readAloudAutoScrollHoldLineY = -1.f;
    tab->readAloudLayoutStale = false;
    tab->readAloudStaleScanPages = -1;
    tab->readAloudScope = 0;
    if (gReadAloudSessionTab == tab) {
        gReadAloudSessionTab = nullptr;
    }
}

// stop reading and remember where we stopped so that "Continue reading"
// can pick up from there
static void ReadAloudStopRememberPos() {
    // drain pending word-boundary events for an accurate position
    TtsProcessEvents();
    WindowTab* tab = gReadAloudSourceTab;
    if (tab && TtsIsSpeaking()) {
        int pos = TtsGetSpokenPosUtf8();
        if (pos >= 0 || ReadAloudUsesEdge() || ReadAloudUsesOfflineVoice()) {
            pos = std::max(pos, 0);
            int absPos = tab->readAloudHighlightBase + tab->readAloudChunkStart + pos;
            int maxPos = tab->readAloudHighlightBase + str::Leni(tab->readAloudText);
            if (absPos > 0 && absPos < maxPos) {
                tab->readAloudResumePos = absPos;
            }
        }
    }
    TtsStop();
    ReadAloudClearSourceTab();
    if (tab && tab->win) {
        ReadAloudHighlightTimerStop(tab->win);
        InvalidateRect(tab->win->hwndCanvas, nullptr, FALSE);
        ReadAloudBarUpdate(tab->win);
    }
}

static void ReadAloudPlaybackStop() {
    WindowTab* tab = gReadAloudSessionTab;
    if (!tab) {
        tab = GetReadAloudSourceTab();
    }
    if (!tab) {
        return;
    }
    if (TtsIsSpeaking()) {
        TtsStop();
    }
    ReadAloudFinishSession(tab, tab->win);
}

// recorded narration only when this location has an overlay; otherwise TTS from here
static void ReadAloudStartFromTop(MainWindow* win, WindowTab* tab) {
    if (!tab) {
        return;
    }
    if (MediaOverlayTabHasNarration(tab)) {
        ReadAloudPlaybackStop();
        if (MediaOverlayStartFromViewport(tab)) {
            ToolbarUpdateStateForWindow(win, true);
            return;
        }
    }
    ReadAloudPrepareRestart(tab, win);
    ReadAloudFromViewportTopInTab(tab);
}

static void ReadAloudStartFromCursor(MainWindow* win, WindowTab* tab) {
    Point readPt;
    if (!tab || !ReadAloudResolveReadFromCursorPoint(win, &readPt)) {
        return;
    }
    if (MediaOverlayTabHasNarration(tab)) {
        ReadAloudPlaybackStop();
        if (MediaOverlayStartAtPoint(tab, readPt)) {
            ToolbarUpdateStateForWindow(win, true);
            return;
        }
    }
    ReadAloudPrepareRestart(tab, win);
    ReadAloudFromCursorInTab(tab, readPt);
}

// narration cannot play an arbitrary selection, so the selection is always spoken with TTS
static void ReadAloudStartSelection(MainWindow* win, WindowTab* tab) {
    if (!tab) {
        return;
    }
    MediaOverlayPause();
    ReadAloudPrepareRestart(tab, win);
    ReadAloudSelectionInTab(tab);
}

static void ReadAloudShowNotif(WindowTab* tab, const char* msg) {
    NotificationCreateArgs args;
    args.hwndParent = tab->win->hwndCanvas;
    args.msg = msg;
    args.timeoutMs = 2000;
    ShowNotification(args);
}

// remembers cleaned text on the tab and starts speaking it in TTS-sized chunks
static void ReadAloudStartText(WindowTab* tab, const char* cleaned, ReadAloudHighlightMap* newMap, int highlightBase,
                               const char* errMsg) {
    if (str::IsEmpty(cleaned)) {
        ReadAloudShowNotif(tab, errMsg);
        return;
    }

    if (newMap) {
        if (!tab->readAloudHighlight) {
            tab->readAloudHighlight = new ReadAloudHighlightMap{};
        }
        ReadAloudHighlightFree(tab->readAloudHighlight);
        if (newMap->len > 0 && newMap->locs) {
            *tab->readAloudHighlight = *newMap;
            newMap->locs = nullptr;
            newMap->len = 0;
            newMap->cap = 0;
        }
    } else if (highlightBase == 0 && tab->readAloudHighlight) {
        ReadAloudHighlightFree(tab->readAloudHighlight);
        delete tab->readAloudHighlight;
        tab->readAloudHighlight = nullptr;
    }

    str::ReplaceWithCopy(&tab->readAloudText, cleaned);
    tab->readAloudHighlightBase = highlightBase;
    tab->readAloudChunkStart = 0;
    tab->readAloudChunkEnd = 0;
    tab->readAloudResumePos = -1;
    tab->readAloudAutoScroll = true;
    tab->readAloudAutoScrollHold = true;
    tab->readAloudAutoScrollHoldPageNo = -1;
    tab->readAloudAutoScrollHoldLineY = -1.f;
    tab->readAloudLayoutStale = false;
    tab->readAloudStaleScanPages = -1;
    gReadAloudSessionTab = tab;
    ReadAloudSetSourceTab(tab);
    ReadAloudHighlightTimerStart(tab->win);

    if (!ReadAloudSpeakChunk(tab, errMsg)) {
        ReadAloudFinishSession(tab, tab->win);
        return;
    }
}

static void ReadAloudStartFromViewportTop(WindowTab* tab, const char* errMsg) {
    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        ReadAloudShowNotif(tab, errMsg);
        return;
    }

    int startPage = 0;
    int startGlyph = 0;
    if (!ReadAloudGetViewportStart(dm, &startPage, &startGlyph)) {
        ReadAloudShowNotif(tab, errMsg);
        return;
    }

    StrBuilder cleaned;
    ReadAloudHighlightMap map{};
    int endPage;
    if (!ReadAloudBuildInitialText(tab, dm, startPage, startGlyph, endPage, map, cleaned)) {
        ReadAloudShowNotif(tab, errMsg);
        return;
    }

    tab->readAloudBuiltEndPage = endPage;
    tab->readAloudStartPage = startPage;
    tab->readAloudStartGlyph = startGlyph;
    ReadAloudStartText(tab, cleaned.Get(), &map, 0, errMsg);
}

static void ReadAloudStartFromSelection(WindowTab* tab, const char* errMsg) {
    DisplayModel* dm = tab->AsFixed();
    if (!dm || dm->textSelection->result.len <= 0) {
        ReadAloudShowNotif(tab, errMsg);
        return;
    }

    StrBuilder cleaned;
    ReadAloudHighlightMap map{};
    if (!ReadAloudHighlightBuildFromTextSelection(dm->textSelection, &map, cleaned)) {
        bool isTextOnlySelection = false;
        TempStr text = GetSelectedTextTemp(tab, "\r\n", isTextOnlySelection);
        TempStr cleanedStr = CleanReadAloudTextTemp(text);
        tab->readAloudBuiltEndPage = 0;
        tab->readAloudStartPage = 0;
        tab->readAloudStartGlyph = 0;
        ReadAloudStartText(tab, cleanedStr, nullptr, 0, errMsg);
        return;
    }

    tab->readAloudBuiltEndPage = 0;
    tab->readAloudStartPage = 0;
    tab->readAloudStartGlyph = 0;
    ReadAloudStartText(tab, cleaned.Get(), &map, 0, errMsg);
}

static void ReadAloudInTab(WindowTab* tab) {
    if (!tab || !tab->win) {
        return;
    }

    if (!HasPermission(Perm::CopySelection)) {
        ReadAloudShowNotif(tab, _TRA("Copying text is not allowed"));
        return;
    }

    ReadAloudPrepareRestart(tab, tab->win);

    bool isTextOnlySelection = false;
    TempStr text = GetSelectedTextTemp(tab, "\r\n", isTextOnlySelection);

    if (!str::IsEmpty(text) && isTextOnlySelection) {
        tab->readAloudScope = WindowTab::ReadAloudScopeSmart;
        ReadAloudStartFromSelection(tab, _TRA("No text available to read aloud"));
    } else {
        tab->readAloudScope = WindowTab::ReadAloudScopeSmart;
        ReadAloudStartFromViewportTop(tab, _TRA("No text available to read aloud"));
    }
}

static void ReadAloudStartFromPageGlyph(WindowTab* tab, int startPage, int startGlyph, const char* errMsg) {
    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        ReadAloudShowNotif(tab, errMsg);
        return;
    }

    StrBuilder cleaned;
    ReadAloudHighlightMap map{};
    int endPage;
    if (!ReadAloudBuildInitialText(tab, dm, startPage, startGlyph, endPage, map, cleaned)) {
        ReadAloudShowNotif(tab, errMsg);
        return;
    }

    tab->readAloudBuiltEndPage = endPage;
    tab->readAloudStartPage = startPage;
    tab->readAloudStartGlyph = startGlyph;
    ReadAloudStartText(tab, cleaned.Get(), &map, 0, errMsg);
}

static void ReadAloudStartFromCursor(WindowTab* tab, Point screenPt, const char* errMsg) {
    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        ReadAloudShowNotif(tab, errMsg);
        return;
    }

    int startPage = 0;
    int startGlyph = 0;
    if (!ReadAloudGetCursorStart(dm, screenPt, &startPage, &startGlyph)) {
        ReadAloudShowNotif(tab, errMsg);
        return;
    }

    ReadAloudStartFromPageGlyph(tab, startPage, startGlyph, errMsg);
}

static void ReadAloudFromCursorInTab(WindowTab* tab, Point screenPt) {
    if (!tab || !tab->win) {
        return;
    }

    if (!HasPermission(Perm::CopySelection)) {
        return;
    }

    tab->readAloudScope = WindowTab::ReadAloudScopeCursor;
    ReadAloudStartFromCursor(tab, screenPt, _TRA("No text available to read aloud"));
}

static void ReadAloudFromViewportTopInTab(WindowTab* tab) {
    if (!tab || !tab->win) {
        return;
    }

    if (!HasPermission(Perm::CopySelection)) {
        return;
    }

    tab->readAloudScope = WindowTab::ReadAloudScopeViewport;
    ReadAloudStartFromViewportTop(tab, _TRA("No text available to read aloud"));
}

static void ReadAloudSelectionInTab(WindowTab* tab) {
    if (!tab || !tab->win) {
        return;
    }

    if (!HasPermission(Perm::CopySelection)) {
        return;
    }

    tab->readAloudScope = WindowTab::ReadAloudScopeSelection;
    ReadAloudStartFromSelection(tab, _TRA("No text available to read aloud"));
}

bool CanContinueReadAloud(WindowTab* tab) {
    if (!tab || str::IsEmpty(tab->readAloudText)) {
        return false;
    }
    int pos = tab->readAloudResumePos;
    int maxPos = tab->readAloudHighlightBase + str::Leni(tab->readAloudText);
    return pos > 0 && pos < maxPos;
}

void ReadAloudPauseRememberPos() {
    if (TtsIsSpeaking()) {
        ReadAloudStopRememberPos();
    }
}

bool ReadAloudHandleCanvasDoubleClick(MainWindow* win) {
    if (!win) {
        return false;
    }
    WindowTab* tab = win->CurrentTab();
    if (TtsIsSpeaking()) {
        ReadAloudStopRememberPos();
        ToolbarUpdateStateForWindow(win, true);
        return true;
    }
    if (tab && CanContinueReadAloud(tab)) {
        ReadAloudContinueInTab(tab);
        ToolbarUpdateStateForWindow(win, true);
        return true;
    }
    return false;
}

void ReadAloudContinueInTab(WindowTab* tab) {
    if (!CanContinueReadAloud(tab) || !tab->win) {
        return;
    }

    int resumeInText = tab->readAloudResumePos - tab->readAloudHighlightBase;
    tab->readAloudChunkEnd = resumeInText;
    tab->readAloudChunkStart = resumeInText;
    tab->readAloudResumePos = -1;
    tab->readAloudAutoScroll = true;
    tab->readAloudAutoScrollHold = true;
    tab->readAloudAutoScrollHoldPageNo = -1;
    tab->readAloudAutoScrollHoldLineY = -1.f;
    tab->readAloudLayoutStale = false;
    tab->readAloudStaleScanPages = -1;
    ReadAloudSetSourceTab(tab);
    ReadAloudHighlightTimerStart(tab->win);

    if (!ReadAloudSpeakChunk(tab, _TRA("No text available to read aloud"))) {
        ReadAloudFinishSession(tab, tab->win);
        return;
    }
}

// byte offsets in text where a sentence starts: 0 and after each run of sentence-ending punctuation
static void ReadAloudCollectSentenceStarts(const char* text, int len, Vec<int>& starts) {
    starts.Append(0);
    const char* s = text;
    const char* end = text + len;
    bool afterEnd = false;
    while (s < end) {
        const char* cpStart = s;
        char32_t cp = 0;
        if (!ReadAloudDecodeUtf8One(s, &cp)) {
            break;
        }
        bool space = cp == ' ' || cp == '\t' || cp == '\r' || cp == '\n' || cp == 0x3000;
        if (ReadAloudIsSentenceEndCp(cp)) {
            afterEnd = true;
        } else if (afterEnd && !space) {
            starts.Append((int)(cpStart - text));
            afterEnd = false;
        }
    }
}

// the current spoken position (relative to readAloudText)
static int ReadAloudCurrentTextPos(WindowTab* tab) {
    if (TtsIsSpeaking() && GetReadAloudSourceTab() == tab) {
        TtsProcessEvents();
        int pos = TtsGetSpokenPosUtf8();
        return tab->readAloudChunkStart + std::max(pos, 0);
    }
    if (tab->readAloudResumePos > 0) {
        return tab->readAloudResumePos - tab->readAloudHighlightBase;
    }
    return tab->readAloudChunkStart;
}

// restarts speaking at the previous (dir < 0) or next sentence. Like media players, "previous"
// first goes back to the start of the current sentence unless it has only just begun.
static void ReadAloudStepSentence(WindowTab* tab, int dir) {
    if (!tab || !tab->win || str::IsEmpty(tab->readAloudText)) {
        return;
    }
    int textLen = str::Leni(tab->readAloudText);
    int cur = std::clamp(ReadAloudCurrentTextPos(tab), 0, textLen);
    Vec<int> starts;
    ReadAloudCollectSentenceStarts(tab->readAloudText, textLen, starts);
    int target = -1;
    if (dir > 0) {
        for (int s : starts) {
            if (s > cur) {
                target = s;
                break;
            }
        }
        if (target < 0) {
            if (!ReadAloudHasMoreDocumentPages(tab)) {
                return;
            }
            target = textLen;
        }
    } else {
        constexpr int kJustStartedBytes = 6;
        int curIdx = 0;
        for (int i = 0; i < starts.Size(); i++) {
            if (starts[i] <= cur) {
                curIdx = i;
            }
        }
        bool justStarted = cur - starts[curIdx] < kJustStartedBytes;
        target = justStarted && curIdx > 0 ? starts[curIdx - 1] : starts[curIdx];
    }
    if (TtsIsSpeaking()) {
        TtsStop();
    }
    TtsProcessEvents();
    tab->readAloudChunkStart = target;
    tab->readAloudChunkEnd = target;
    tab->readAloudResumePos = -1;
    tab->readAloudAutoScrollHold = false;
    ReadAloudSetSourceTab(tab);
    ReadAloudHighlightTimerStart(tab->win);
    if (!ReadAloudSpeakChunk(tab, _TRA("No text available to read aloud"))) {
        ReadAloudFinishSession(tab, tab->win);
    }
}

static WindowTab* ReadAloudBarTab(MainWindow* win) {
    WindowTab* tab = gReadAloudSessionTab ? gReadAloudSessionTab : gReadAloudSourceTab;
    if (!tab || !win || tab != win->CurrentTab() || str::IsEmpty(tab->readAloudText)) {
        return nullptr;
    }
    return tab;
}

// the speaking-rate pref that applies to the chunk being read
static bool ReadAloudChunkRateIsEnglish() {
    if (gReadAloudChunkLang == ReadAloudLang::En) {
        return true;
    }
    if (gReadAloudChunkLang == ReadAloudLang::Zh) {
        return false;
    }
    return IsSmartBilingualVoicePref() && ResolveActiveSmartBilingualVoices() && gSmartBilingualEnVoiceId &&
           !gSmartBilingualZhVoiceId;
}

struct TtsBarSource : ReadAloudBarSource {
    const char* Name() override { return "tts"; }
    bool Wanted(MainWindow* win) override {
        WindowTab* tab = ReadAloudBarTab(win);
        return tab && (GetReadAloudSourceTab() == tab || CanContinueReadAloud(tab));
    }
    bool IsPlaying(MainWindow* win) override {
        WindowTab* tab = ReadAloudBarTab(win);
        return tab && TtsIsSpeaking() && GetReadAloudSourceTab() == tab;
    }
    bool CanSeek(MainWindow*) override { return false; }
    bool HasTime(MainWindow*) override { return false; }
    TempStr TimeLabelTemp(MainWindow*) override { return (TempStr) ""; }
    double Rate(MainWindow*) override {
        return ReadAloudRateForLang(ReadAloudChunkRateIsEnglish() ? ReadAloudLang::En : ReadAloudLang::Zh);
    }
    bool IsFollowing(MainWindow* win) override {
        WindowTab* tab = ReadAloudBarTab(win);
        if (!IsPlaying(win)) {
            return true;
        }
        return ReadAloudFollowEnabled() && tab->readAloudAutoScroll;
    }
    bool CanFollow(MainWindow* win) override {
        WindowTab* tab = ReadAloudBarTab(win);
        return tab && !ReadAloudHighlightFullyVisible(tab);
    }
    const char* PrevTooltip() override { return _TRA("Previous sentence"); }
    const char* NextTooltip() override { return _TRA("Next sentence"); }
    const char* PlayTooltip() override { return _TRA("Play / Pause reading"); }
    const char* CloseTooltip() override { return _TRA("Stop Reading"); }
    void Prev(MainWindow* win) override { ReadAloudStepSentence(ReadAloudBarTab(win), -1); }
    void Next(MainWindow* win) override { ReadAloudStepSentence(ReadAloudBarTab(win), 1); }
    void TogglePlay(MainWindow* win) override {
        WindowTab* tab = ReadAloudBarTab(win);
        if (IsPlaying(win)) {
            ReadAloudStopRememberPos();
        } else if (tab) {
            ReadAloudContinueInTab(tab);
        }
        ToolbarUpdateStateForWindow(win, true);
    }
    void Skip(MainWindow*, int) override {}
    void SetRate(MainWindow*, double rate) override {
        bool en = ReadAloudChunkRateIsEnglish();
        ReadAloudSaveSpeakingRatePref(!en, (float)rate);
    }
    void Follow(MainWindow* win) override { ReadAloudFollowNow(win); }
    void Close(MainWindow* win) override {
        ReadAloudPlaybackStop();
        ToolbarUpdateStateForWindow(win, true);
    }
};

ReadAloudBarSource* TextToSpeechBarSource() {
    static TtsBarSource src;
    return &src;
}

WindowTab* GetReadAloudSourceTab() {
    return gReadAloudSourceTab;
}

// Voice selection menu
static TempStr TtsLangIdToLocaleNameTemp(const char* lang) {
    if (str::IsEmpty(lang)) {
        return str::DupTemp("unknown");
    }

    // Windows.Media.SpeechSynthesis voices report a locale name like "en-US",
    // SAPI voices a hex language id like "409"
    if (str::FindChar(lang, '-')) {
        return str::DupTemp(lang);
    }

    char* end = nullptr;
    unsigned long langId = strtoul(lang, &end, 16);
    if (end == lang || langId == 0) {
        return str::DupTemp(lang);
    }

    WCHAR localeName[LOCALE_NAME_MAX_LENGTH] = {};
    int len = LCIDToLocaleName((LCID)langId, localeName, dimof(localeName), 0);
    if (len <= 0) {
        return str::DupTemp(lang);
    }

    return ToUtf8Temp(localeName);
}

static bool ReadAloudIsPointOnCanvas(MainWindow* win, Point pt) {
    if (!win || !win->hwndCanvas) {
        return false;
    }
    if (pt.x < 0 || pt.y < 0) {
        return false;
    }
    return ClientRect(win->hwndCanvas).Contains(pt);
}

static void ReadAloudUpdateMenuCursorPoint(MainWindow* win, bool useContextMenuCursorPoint) {
    if (!win) {
        return;
    }

    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        win->contextMenuPtValid = false;
        return;
    }

    if (useContextMenuCursorPoint) {
        win->readAloudMenuFromContext = true;
        win->contextMenuPtValid = ReadAloudCanReadFromCursor(dm, win->contextMenuPt);
        return;
    }

    win->readAloudMenuFromContext = false;

    if (!win->hwndCanvas) {
        win->contextMenuPtValid = false;
        return;
    }

    // Opening the menu bar or toolbar dropdown usually leaves the mouse outside
    // the canvas, so prefer the last left-click on text, then last hover position.
    if (win->readAloudLastClickTextPtValid && ReadAloudCanReadFromCursor(dm, win->readAloudLastClickTextPt)) {
        win->contextMenuPt = win->readAloudLastClickTextPt;
        win->contextMenuPtValid = true;
        return;
    }

    if (win->readAloudLastTextPtValid && ReadAloudCanReadFromCursor(dm, win->readAloudLastTextPt)) {
        win->contextMenuPt = win->readAloudLastTextPt;
        win->contextMenuPtValid = true;
        return;
    }

    Point candidates[2] = {win->dragPrevPos, HwndGetCursorPos(win->hwndCanvas)};
    for (Point pt : candidates) {
        if (!ReadAloudIsPointOnCanvas(win, pt)) {
            continue;
        }
        if (ReadAloudCanReadFromCursor(dm, pt)) {
            win->contextMenuPt = pt;
            win->contextMenuPtValid = true;
            return;
        }
    }

    win->contextMenuPt =
        ReadAloudIsPointOnCanvas(win, win->dragPrevPos) ? win->dragPrevPos : HwndGetCursorPos(win->hwndCanvas);
    win->contextMenuPtValid = false;
}

static bool ReadAloudResolveReadFromCursorPoint(MainWindow* win, Point* ptOut) {
    if (!win || !ptOut) {
        return false;
    }

    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return false;
    }

    if (win->readAloudMenuFromContext && win->contextMenuPtValid &&
        ReadAloudCanReadFromCursor(dm, win->contextMenuPt)) {
        *ptOut = win->contextMenuPt;
        return true;
    }

    if (win->readAloudLastClickTextPtValid && ReadAloudCanReadFromCursor(dm, win->readAloudLastClickTextPt)) {
        *ptOut = win->readAloudLastClickTextPt;
        return true;
    }

    ReadAloudUpdateMenuCursorPoint(win, false);
    if (!win->contextMenuPtValid) {
        return false;
    }

    *ptOut = win->contextMenuPt;
    return true;
}

static constexpr int kReadAloudSourceCommands[] = {CmdReadAloudSystemVoice, CmdReadAloudOfflineVoice,
                                                   CmdReadAloudEdgeVoice};

static bool ReadAloudCanSelectSource(ReadAloudVoiceSource source) {
    return HasPermission(Perm::SavePreferences) &&
           (source != ReadAloudVoiceSource::Edge || HasPermission(Perm::InternetAccess));
}

static bool ReadAloudSourceVoiceAvailable(ReadAloudVoiceSource source, const char* choice) {
    if (str::IsEmpty(choice)) {
        return false;
    }
    if (source == ReadAloudVoiceSource::Offline) {
        const auto* voice = FindOfflineVoice(choice);
        return voice && OfflineSpeechAvailable(*voice);
    }
    if (source == ReadAloudVoiceSource::Edge) {
        return FindEdgeReadAloudVoice(choice) != nullptr;
    }
    if (str::Eq(choice, kReadAloudSystemDefault)) {
        return true;
    }
    Vec<TtsVoiceInfo> voices = TtsGetVoices();
    bool available = false;
    for (const auto& voice : voices) {
        if (str::Eq(voice.id, choice) && IsLocalTtsVoice(voice)) {
            available = true;
            break;
        }
    }
    TtsFreeVoices(voices);
    return available;
}

static void ReadAloudSelectSource(MainWindow* win, ReadAloudVoiceSource source) {
    if (!gGlobalPrefs || !ReadAloudCanSelectSource(source)) {
        return;
    }
    const char* active = gGlobalPrefs->readAloudVoiceId;
    bool current = ReadAloudSourceForVoice(active) == source;
    const char* choice = current ? ReadAloudVoiceChoice(active) : ReadAloudRememberedVoice(source);
    if (!ReadAloudSourceVoiceAvailable(source, choice)) {
        ShowReadAloudSettings(win, (int)source);
    } else if (!current) {
        ReadAloudSaveVoicePref(ReadAloudEngineVoice(choice));
    }
}

static void BuildReadAloudMenuItems(HMENU menu, MainWindow* win, bool useContextMenuCursorPoint) {
    if (win) {
        ReadAloudUpdateMenuCursorPoint(win, useContextMenuCursorPoint);
    }

    WindowTab* currTab = win ? win->CurrentTab() : nullptr;
    bool isSpeaking = TtsIsSpeaking() || MediaOverlayIsPlayingInTab(currTab) || PdfPageAudioIsPlayingInTab(currTab);
    bool canContinue = PdfPageAudioCanContinueInTab(currTab) ||
                       (!PdfPageAudioVisiblePageHas(currTab) &&
                        (CanContinueReadAloud(currTab) || MediaOverlayHasSessionInTab(currTab)));
    bool hasSelection =
        currTab && win->showSelection && currTab->selectionOnPage && currTab->selectionOnPage->size() > 0;
    bool canReadFromCursor = win && win->contextMenuPtValid;

    if (isSpeaking) {
        AppendMenuW(menu, MF_STRING, CmdTtsMenuPauseReading, ToWStrTemp(_TRA("Pause Reading")));
        AppendMenuW(menu, MF_STRING, CmdTtsMenuStopReading, ToWStrTemp(_TRA("Stop Reading")));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    } else if (canContinue) {
        AppendMenuW(menu, MF_STRING, CmdTtsMenuContinueReading, ToWStrTemp(_TRA("Continue Reading")));
        AppendMenuW(menu, MF_STRING, CmdTtsMenuStopReading, ToWStrTemp(_TRA("Stop Reading")));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(menu, MF_STRING, CmdTtsMenuReadCurrentPage, ToWStrTemp(_TRA("Start Reading From Top")));
    AppendMenuW(menu, canReadFromCursor ? MF_STRING : MF_STRING | MF_GRAYED, CmdTtsMenuReadFromCursor,
                ToWStrTemp(_TRA("Start Reading From Cursor Position")));
    AppendMenuW(menu, hasSelection ? MF_STRING : MF_STRING | MF_GRAYED, CmdTtsMenuReadSelection,
                ToWStrTemp(_TRA("Start Reading Selection")));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (gGlobalPrefs) {
        auto active = ReadAloudSourceForVoice(gGlobalPrefs->readAloudVoiceId);
        for (int i = 0; i < (int)dimof(kReadAloudSourceCommands); i++) {
            auto source = (ReadAloudVoiceSource)i;
            UINT flags = MF_STRING;
            if (source == active) {
                flags |= MF_CHECKED;
            }
            if (!ReadAloudCanSelectSource(source)) {
                flags |= MF_GRAYED;
            }
            AppendMenuW(menu, flags, kReadAloudSourceCommands[i], ToWStrTemp(ReadAloudSourceName(source)));
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(menu, MF_STRING, CmdReadAloudSettings, ToWStrTemp(_TRA("Read Aloud Settings...")));
}

void RebuildReadAloudMenu(MainWindow* win, HMENU menu, bool useContextMenuCursorPoint) {
    if (!menu || !win) {
        return;
    }
    MenuEmpty(menu);
    BuildReadAloudMenuItems(menu, win, useContextMenuCursorPoint);
    RemoveBadMenuSeparators(menu);
    // Do not MarkMenuOwnerDraw here: this runs from WM_INITMENUPOPUP while the
    // parent menu is live. Re-marking (especially with recurse) has hung the UI
    // before. Single-level marking, when enabled, is done by the frame's
    // WM_INITMENUPOPUP handler after rebuild.
}

static bool HandleReadAloudMenuSelection(MainWindow* win, UINT selected) {
    if (!win || selected == 0) {
        return false;
    }

    for (int i = 0; i < (int)dimof(kReadAloudSourceCommands); i++) {
        if (selected == (UINT)kReadAloudSourceCommands[i]) {
            ReadAloudSelectSource(win, (ReadAloudVoiceSource)i);
            return true;
        }
    }

    WindowTab* currTab = win->CurrentTab();

    if (selected == CmdTtsMenuPauseReading) {
        if (!(PdfPageAudioIsPlayingInTab(currTab) && PdfPageAudioHandleReadAloud(currTab)) && !MediaOverlayPause()) {
            ReadAloudStopRememberPos();
        }
        ToolbarUpdateStateForWindow(win, true);
    } else if (selected == CmdTtsMenuStopReading) {
        if (MediaOverlayHasSessionInTab(currTab)) {
            MediaOverlayStop();
        }
        PdfPageAudioStop();
        ReadAloudPlaybackStop();
        ToolbarUpdateStateForWindow(win, true);
    } else if (selected == CmdTtsMenuReadCurrentPage) {
        ReadAloudStartFromTop(win, currTab);
    } else if (selected == CmdTtsMenuReadFromCursor) {
        ReadAloudStartFromCursor(win, currTab);
    } else if (selected == CmdTtsMenuContinueReading) {
        if (TtsIsSpeaking()) {
            TtsStop();
        }
        if (PdfPageAudioCanContinueInTab(currTab) && PdfPageAudioHandleReadAloud(currTab)) {
            ToolbarUpdateStateForWindow(win, true);
        } else if (MediaOverlayHasSessionInTab(currTab) && !MediaOverlayIsPlayingInTab(currTab)) {
            MediaOverlayHandleReadAloud(currTab);
            ToolbarUpdateStateForWindow(win, true);
        } else {
            ReadAloudContinueInTab(currTab);
        }
    } else if (selected == CmdTtsMenuReadSelection) {
        ReadAloudStartSelection(win, currTab);
    } else if (selected == CmdTtsVoiceDefault) {
        ReadAloudSaveVoicePref("");
    } else if (selected == CmdTtsVoiceSmartBilingual) {
        ReadAloudSaveVoicePref(kTtsSmartBilingualVoiceId);
    } else if (selected == CmdTtsVoiceSmartOnlineBilingual) {
        ReadAloudSaveVoicePref(kTtsSmartOnlineBilingualVoiceId);
    } else if (selected == CmdTtsVoiceMultilingual) {
        ReadAloudSaveVoicePref(kTtsMultilingualVoiceId);
    } else if (selected == CmdReadAloudSettings || selected == CmdTtsSmartBilingualSettings ||
               selected == CmdTtsSmartOnlineBilingualSettings || selected == CmdTtsMultilingualSettings ||
               selected == CmdTtsSpeedZhCustom || selected == CmdTtsSpeedEnCustom) {
        ShowReadAloudSettings(win);
    } else if (selected >= CmdTtsVoiceFirst && selected <= CmdTtsVoiceLast) {
        Vec<TtsVoiceInfo> voices = TtsGetVoices();
        int voiceIndex = (int)(selected - CmdTtsVoiceFirst);
        if (voiceIndex >= 0 && voiceIndex < voices.Size()) {
            ReadAloudSaveVoicePref(voices[voiceIndex].id);
        }
        TtsFreeVoices(voices);
    } else if (selected >= CmdTtsSpeedZhFirst && selected <= CmdTtsSpeedZhLast) {
        int speedIndex = (int)(selected - CmdTtsSpeedZhFirst);
        if (speedIndex >= 0 && speedIndex < (int)dimof(kReadAloudSpeedPresets)) {
            ReadAloudSaveSpeakingRatePref(true, kReadAloudSpeedPresets[speedIndex]);
        }
    } else if (selected >= CmdTtsSpeedEnFirst && selected <= CmdTtsSpeedEnLast) {
        int speedIndex = (int)(selected - CmdTtsSpeedEnFirst);
        if (speedIndex >= 0 && speedIndex < (int)dimof(kReadAloudSpeedPresets)) {
            ReadAloudSaveSpeakingRatePref(false, kReadAloudSpeedPresets[speedIndex]);
        }
    }
    return false;
}

static void ShowReadAloudPopupMenuAt(MainWindow* win, int x, int y) {
    if (!win) {
        return;
    }

    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }

    BuildReadAloudMenuItems(menu, win, false);
    MarkMenuOwnerDraw(menu, false);

    SetForegroundWindow(win->hwndFrame);
    UINT selected =
        (UINT)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, x, y, 0, win->hwndFrame, nullptr);

    FreeMenuOwnerDrawInfoData(menu);
    DestroyMenu(menu);

    if (selected == 0) {
        return;
    }
    HandleReadAloudMenuSelection(win, selected);
}

bool HandleReadAloudMenuCommand(MainWindow* win, int cmdId) {
    for (int sourceCmd : kReadAloudSourceCommands) {
        if (cmdId == sourceCmd) {
            return HandleReadAloudMenuSelection(win, cmdId);
        }
    }
    if (cmdId == CmdTtsVoiceDefault || cmdId == CmdTtsVoiceSmartBilingual || cmdId == CmdTtsSmartBilingualSettings ||
        cmdId == CmdTtsVoiceSmartOnlineBilingual || cmdId == CmdTtsSmartOnlineBilingualSettings ||
        cmdId == CmdTtsVoiceMultilingual || cmdId == CmdTtsMultilingualSettings ||
        (cmdId >= CmdTtsMenuReadCurrentPage && cmdId <= CmdTtsMenuStopReading) ||
        (cmdId >= CmdTtsVoiceFirst && cmdId <= CmdTtsVoiceLast) ||
        (cmdId >= CmdTtsSpeedZhFirst && cmdId <= CmdTtsSpeedZhLast) ||
        (cmdId >= CmdTtsSpeedEnFirst && cmdId <= CmdTtsSpeedEnLast) || cmdId == CmdTtsSpeedZhCustom ||
        cmdId == CmdTtsSpeedEnCustom || cmdId == CmdReadAloudSettings) {
        HandleReadAloudMenuSelection(win, (UINT)cmdId);
        return true;
    }
    return false;
}

static void ShowTtsVoiceMenu(MainWindow* win, NMTOOLBARW* nmtb) {
    if (!win || !nmtb || nmtb->iItem != CmdReadAloud) {
        return;
    }

    RECT rc{};
    SendMessageW(nmtb->hdr.hwndFrom, TB_GETRECT, CmdReadAloud, (LPARAM)&rc);
    MapWindowPoints(nmtb->hdr.hwndFrom, HWND_DESKTOP, (POINT*)&rc, 2);

    ShowReadAloudPopupMenuAt(win, rc.left, rc.bottom);
}

static PdfImageDarkStrategy SavedImageDarkStrategy() {
    const char* v = gGlobalPrefs ? gGlobalPrefs->documentImageDarkStrategy : nullptr;
    if (str::EqI(v, "original") || str::EqI(v, "paper")) {
        return PdfImageDarkStrategy::Original;
    }
    if (str::EqI(v, "simple") || str::EqI(v, "tone")) {
        return PdfImageDarkStrategy::Tone;
    }
    return PdfImageDarkStrategy::Auto;
}

static void AppendImageDarkItem(HMENU menu, UINT cmd, const char* label, PdfImageDarkStrategy item,
                                PdfImageDarkStrategy current, bool enabled) {
    UINT flags = MF_STRING;
    if (item == current) {
        flags |= MF_CHECKED;
    }
    if (!enabled) {
        flags |= MF_GRAYED;
    }
    AppendMenuW(menu, flags, cmd, ToWStrTemp(_TRA(label)));
}

static void ShowThemeToolbarMenu(MainWindow* win) {
    RECT rc{};
    if (!SendMessageW(win->hwndToolbar, TB_GETRECT, CmdToggleLightDarkTheme, (LPARAM)&rc)) {
        return;
    }
    MapWindowPoints(win->hwndToolbar, HWND_DESKTOP, (POINT*)&rc, 2);
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }
    bool dark = ThemeUsesDarkChrome();
    for (int i = 0; i < GetThemeCount(); i++) {
        if (IsDarkThemeIndex(i) != dark) {
            continue;
        }
        const char* name = GetThemeName(i);
        int cmd = gFirstSetThemeCmdId + i;
        AppendMenuW(menu, MF_STRING | (cmd == gCurrSetThemeCmdId ? MF_CHECKED : 0), cmd, ToWStrTemp(name));
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, CmdOptions, ToWStrTemp(_TRA("Options...")));
    MarkMenuOwnerDraw(menu);
    bool rtl = IsUIRtl();
    UINT flags = TPM_RETURNCMD | (rtl ? TPM_RIGHTALIGN | TPM_LAYOUTRTL : TPM_LEFTALIGN);
    int selected = TrackPopupMenu(menu, flags, rtl ? rc.right : rc.left, rc.bottom, 0, win->hwndFrame, nullptr);
    FreeMenuOwnerDrawInfoData(menu);
    DestroyMenu(menu);
    if (!selected || !IsMainWindowValid(win)) {
        return;
    }
    if (selected == CmdOptions) {
        ShowOptionsDialog(win, kSettingsPageInterface);
    } else {
        HwndSendCommand(win->hwndFrame, selected);
    }
}

static void ShowDocumentImageDarkMenu(MainWindow* win, NMTOOLBARW* nmtb) {
    if (!win || !nmtb || nmtb->iItem != CmdSetPdfDocumentColorModeBlack) {
        return;
    }
    RECT rc{};
    SendMessageW(nmtb->hdr.hwndFrom, TB_GETRECT, CmdSetPdfDocumentColorModeBlack, (LPARAM)&rc);
    MapWindowPoints(nmtb->hdr.hwndFrom, HWND_DESKTOP, (POINT*)&rc, 2);
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }
    // Image strategy applies in a dark theme while document colors follow it.
    bool followTheme = GetPdfDocumentColorMode() != PdfDocumentColorMode::Light;
    bool enabled = ThemePageUsesDarkPaper() && NeedsDocumentColorModeUI(win) && followTheme;
    PdfImageDarkStrategy current = SavedImageDarkStrategy();
    AppendImageDarkItem(menu, CmdSetDocumentImageDarkAuto, "Images: Automatic", PdfImageDarkStrategy::Auto, current,
                        enabled);
    AppendImageDarkItem(menu, CmdSetDocumentImageDarkTone, "Images: Smart Invert", PdfImageDarkStrategy::Tone, current,
                        enabled);
    AppendImageDarkItem(menu, CmdSetDocumentImageDarkOriginal, "Images: Keep Original Colors",
                        PdfImageDarkStrategy::Original, current, enabled);
    SetForegroundWindow(win->hwndFrame);
    UINT selected = (UINT)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, rc.left, rc.bottom, 0,
                                         win->hwndFrame, nullptr);
    DestroyMenu(menu);
    if (selected == 0) {
        return;
    }
    SendMessageW(win->hwndFrame, WM_COMMAND, selected, 0);
}

HMENU BuildOcrToolbarMenu(MainWindow* win) {
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return nullptr;
    }
    DisplayModel* dm = win->AsFixed();
    EngineBase* engine = dm ? dm->GetEngine() : nullptr;
    bool canOcr = engine && OcrEngineKindSupported(engine);
    AppendMenuW(menu, canOcr ? MF_STRING : MF_STRING | MF_GRAYED, CmdOcrRegion, ToWStrTemp(_TRA("OCR region")));
    AppendMenuW(menu, canOcr ? MF_STRING : MF_STRING | MF_GRAYED, CmdOcrCurrentPage,
                ToWStrTemp(_TRA("Recognize Current Page")));
    AppendMenuW(menu, canOcr ? MF_STRING : MF_STRING | MF_GRAYED, CmdOcrDocument,
                ToWStrTemp(_TRA("Recognize All Scanned Pages (Fast)")));
    AppendMenuW(menu, canOcr ? MF_STRING : MF_STRING | MF_GRAYED, CmdOcrReRecognizeAllPages,
                ToWStrTemp(_TRA("Recognize All Scanned Pages (Accurate)")));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    bool canDeskew = EngineMupdfCanAdjustPageView(engine);
    AppendMenuW(menu, canDeskew ? MF_STRING : MF_STRING | MF_GRAYED, CmdDeskewPage, ToWStrTemp(_TRA("Deskew Page")));
    AppendMenuW(menu, canDeskew ? MF_STRING : MF_STRING | MF_GRAYED, CmdDeskewAllScannedPages,
                ToWStrTemp(_TRA("Deskew All Scanned Pages")));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    UINT autoSaveFlags = MF_STRING;
    if (gGlobalPrefs && gGlobalPrefs->ocrAutoSave) {
        autoSaveFlags |= MF_CHECKED;
    }
    if (!canOcr || !CanAccessDisk() || gPluginMode) {
        autoSaveFlags |= MF_GRAYED;
    }
    AppendMenuW(menu, autoSaveFlags, CmdToggleOcrAutoSave, ToWStrTemp(_TRA("Auto-save")));

    return menu;
}

static void ShowDisplayFilterMenu(MainWindow* win, NMTOOLBARW* nmtb) {
    if (!win || !nmtb || nmtb->iItem != CmdDisplayFilter) {
        return;
    }
    if (!DisplayFilterSupportedForTab(win->CurrentTab())) {
        return;
    }
    RECT rc{};
    SendMessageW(nmtb->hdr.hwndFrom, TB_GETRECT, CmdDisplayFilter, (LPARAM)&rc);
    MapWindowPoints(nmtb->hdr.hwndFrom, HWND_DESKTOP, (POINT*)&rc, 2);
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }
    DisplayFilterParams current = GetDisplayFilterForTab(win->CurrentTab());
    int checked = current.IsActive() ? current.strength : -1;
    auto add = [&](UINT cmd, const char* label, int strength) {
        UINT flags = MF_STRING;
        if (strength == checked) {
            flags |= MF_CHECKED;
        }
        AppendMenuW(menu, flags, cmd, ToWStrTemp(_TRA(label)));
    };
    add(CmdDisplayFilterLight, "Enhance Display: Light", kDisplayFilterStrengthLight);
    add(CmdDisplayFilterStandard, "Enhance Display: Standard", kDisplayFilterStrengthStandard);
    add(CmdDisplayFilterStrong, "Enhance Display: Strong", kDisplayFilterStrengthStrong);
    SetForegroundWindow(win->hwndFrame);
    UINT selected = (UINT)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, rc.left, rc.bottom, 0,
                                         win->hwndFrame, nullptr);
    DestroyMenu(menu);
    if (selected == 0) {
        return;
    }
    SendMessageW(win->hwndFrame, WM_COMMAND, selected, 0);
}

static void ShowOcrToolbarMenu(MainWindow* win, NMTOOLBARW* nmtb) {
    if (!win || !nmtb || nmtb->iItem != CmdToggleAutoOcr) {
        return;
    }

    RECT rc{};
    SendMessageW(nmtb->hdr.hwndFrom, TB_GETRECT, CmdToggleAutoOcr, (LPARAM)&rc);
    MapWindowPoints(nmtb->hdr.hwndFrom, HWND_DESKTOP, (POINT*)&rc, 2);

    HMENU menu = BuildOcrToolbarMenu(win);
    if (!menu) return;
    SetForegroundWindow(win->hwndFrame);
    UINT selected = (UINT)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, rc.left, rc.bottom, 0,
                                         win->hwndFrame, nullptr);
    DestroyMenu(menu);
    if (selected == 0) {
        return;
    }
    SendMessageW(win->hwndFrame, WM_COMMAND, selected, 0);
}

static int DpiForSidebarHwnd(MainWindow* win, HWND hwnd) {
    (void)hwnd;
    if (win && win->frameDpi > 0) {
        return RoundUp(win->frameDpi, 4);
    }
    if (win && win->hwndFrame) {
        return DpiGet(win->hwndFrame);
    }
    return 96;
}

static HWND SidebarDpiHwnd(HWND hwndBox, TreeView* treeView) {
    if (hwndBox) {
        return hwndBox;
    }
    return treeView ? treeView->hwnd : nullptr;
}

static void RelayoutSidebarContainers(MainWindow* win) {
    if (win->tocVisible && win->hwndTocBox) {
        SendMessageW(win->hwndTocBox, WM_SIZE, 0, 0);
    }
    if (win->hwndFavBox && IsWindowVisible(win->hwndFavBox)) {
        SendMessageW(win->hwndFavBox, WM_SIZE, 0, 0);
    }
}

static void ApplyTreeFontForDpi(HWND hwndTree, HFONT treeFont, int dpi) {
    if (!hwndTree) {
        return;
    }
    // Do not force the light "Explorer" theme here: that resets TOC/favorites
    // scrollbars to white under dark chrome. RefreshSidebarDpiFonts re-applies
    // the correct theme via UpdateControlsColors afterwards.
    HwndSetTreeFontForDpi(hwndTree, treeFont, dpi);
}

static bool ApplyDpiFontsToSidebar(MainWindow* win) {
    int tocDpi = DpiForSidebarHwnd(win, SidebarDpiHwnd(win->hwndTocBox, win->tocTreeView));
    int favDpi = DpiForSidebarHwnd(win, SidebarDpiHwnd(win->hwndFavBox, win->favTreeView));
    bool tocDpiNeedsApply = win->tocDpiRecreatePending || win->tocSidebarDpi <= 0 || win->tocSidebarDpi != tocDpi;
    bool favDpiNeedsApply = win->favDpiRecreatePending || win->favSidebarDpi <= 0 || win->favSidebarDpi != favDpi;
    bool homeSearchNeedsApply = HomePageApplySearchFont(win);
    if (!tocDpiNeedsApply && !favDpiNeedsApply && !homeSearchNeedsApply) {
        return false;
    }

    HFONT tocTreeFont = GetAppTreeFontForDpi(tocDpi);
    HFONT tocLabelFont = GetAppSidebarLabelFontForDpi(tocDpi);
    HFONT favTreeFont = GetAppTreeFontForDpi(favDpi);
    HFONT favLabelFont = GetAppSidebarLabelFontForDpi(favDpi);

    bool tocDpiChanged = win->tocDpiRecreatePending || (win->tocSidebarDpi > 0 && win->tocSidebarDpi != tocDpi);
    bool favDpiChanged = win->favDpiRecreatePending || (win->favSidebarDpi > 0 && win->favSidebarDpi != favDpi);
    bool didApply = false;

    if (tocDpiChanged && win->tocFilterEdit) {
        ReCreateTocFilterEdit(win, tocTreeFont);
        didApply = true;
    }
    if (win->tocTreeView && win->tocTreeView->hwnd) {
        if (tocDpiChanged) {
            ReCreateTocTreeView(win, tocTreeFont, tocDpi);
            didApply = true;
        } else if (tocDpiNeedsApply) {
            ApplyTreeFontForDpi(win->tocTreeView->hwnd, tocTreeFont, tocDpi);
            didApply = true;
        }
        win->tocSidebarDpi = tocDpi;
        win->tocDpiRecreatePending = false;
    }
    if (win->favTreeView && win->favTreeView->hwnd) {
        if (favDpiChanged) {
            ReCreateFavTreeView(win, favTreeFont, favDpi);
            didApply = true;
        } else if (favDpiNeedsApply) {
            ApplyTreeFontForDpi(win->favTreeView->hwnd, favTreeFont, favDpi);
            didApply = true;
        }
        win->favSidebarDpi = favDpi;
        win->favDpiRecreatePending = false;
    }
    if (tocDpiNeedsApply && win->tocLabelWithClose) {
        win->tocLabelWithClose->SetFont(tocLabelFont);
        win->tocLabelWithClose->Layout();
        didApply = true;
    }
    if (favDpiNeedsApply && win->favLabelWithClose) {
        win->favLabelWithClose->SetFont(favLabelFont);
        win->favLabelWithClose->Layout();
        didApply = true;
    }
    if (tocDpiNeedsApply && win->tocFilterEdit && !tocDpiChanged) {
        win->tocFilterEdit->SetFont(tocTreeFont);
        HwndSetFont(win->tocFilterEdit->hwnd, tocTreeFont);
        didApply = true;
    }
    if (homeSearchNeedsApply) {
        didApply = true;
    }
    return didApply;
}

static bool RefreshSidebarDpiFonts(MainWindow* win) {
    if (!ApplyDpiFontsToSidebar(win)) {
        return false;
    }
    // ApplyDpiFontsToSidebar may recreate or restyle the tree; restore TOC/fav
    // dark-mode scrollbar theme (same path as LoadTocTree / theme toggle).
    UpdateControlsColors(win);
    RelayoutSidebarContainers(win);
    if (win->hwndTocBox && IsWindowVisible(win->hwndTocBox)) {
        RedrawWindow(win->hwndTocBox, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    if (win->hwndFavBox && IsWindowVisible(win->hwndFavBox)) {
        RedrawWindow(win->hwndFavBox, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    return true;
}

static void ApplySidebarDpiMovePreview(MainWindow* win) {
    int dpi = win->frameDpi > 0 ? win->frameDpi : DpiGet(win->hwndFrame);
    HFONT treeFont = GetAppTreeFontForDpi(dpi);
    HFONT labelFont = GetAppSidebarLabelFontForDpi(dpi);

    if (win->tocTreeView && win->tocTreeView->hwnd) {
        HwndSetTreeFontForDpi(win->tocTreeView->hwnd, treeFont, dpi);
        win->tocDpiRecreatePending = true;
    }
    if (win->favTreeView && win->favTreeView->hwnd) {
        HwndSetTreeFontForDpi(win->favTreeView->hwnd, treeFont, dpi);
        win->favDpiRecreatePending = true;
    }
    if (win->tocLabelWithClose) {
        win->tocLabelWithClose->SetFont(labelFont);
        win->tocLabelWithClose->Layout();
    }
    if (win->favLabelWithClose) {
        win->favLabelWithClose->SetFont(labelFont);
        win->favLabelWithClose->Layout();
    }
    if (win->tocFilterEdit) {
        win->tocFilterEdit->SetFont(treeFont);
        HwndSetFont(win->tocFilterEdit->hwnd, treeFont);
    }
    if (win->hwndHomeSearch) {
        HomePageApplySearchFont(win);
    }
    RelayoutSidebarContainers(win);
}

static void ApplyMainWindowDpiMovePreview(MainWindow* win, HWND hwnd) {
    HideSelectionToolbar(win);

    bool menuRebarVisible = IsShowingMenuBarRebar(win);
    if (menuRebarVisible) {
        DestroyMenuBarRebar(win);
    }
    RefreshToolbarForDpi(win);
    if (menuRebarVisible && IsMenubarVisible()) {
        CreateMenuBarRebar(win);
        ShowMenuBarRebar(win);
    }

    if (win->tabsCtrl) {
        win->tabsCtrl->SetFont(GetAppTabFontForDpi(win->frameDpi));
        UpdateTabWidth(win);
        win->tabsCtrl->LayoutTabs();
    }
    ApplySidebarDpiMovePreview(win);
    LayoutAskAiSidebar(win);
    ReadAloudBarUpdate(win);

    CloseEditAnnotationsWindowsForDpiMove(win);
    CloseEbookAnnotationsWindowsForDpiMove(win);

    win->lastLayoutState = {};
    RelayoutCaption(win);
    RelayoutFrame(win);
    UpdateOverlayScrollbarPositions(win);

    // Recreated chrome and newly exposed child areas need their themed
    // backgrounds painted during the move, rather than waiting for mouse-up.
    // Respect the outer guard when preparing a detached window's first paint.
    if (!win->suppressFrameRedraw) {
        // Queue a complete themed repaint but let the move loop coalesce it
        // with pending mouse input. Synchronous child paints stall the drag.
        RedrawWindow(hwnd, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    }
}

static void ApplyMainWindowDpiChromeRefresh(MainWindow* win, HWND hwnd) {
    if (!win || !hwnd) {
        return;
    }

    logf("ApplyMainWindowDpiChromeRefresh: dpi=%d\n", win->frameDpi);

    // Fonts are cached per DPI. Other windows still use their existing handles.
    HideSelectionToolbar(win);

    bool menuRebarVisible = IsShowingMenuBarRebar(win);
    if (menuRebarVisible) {
        DestroyMenuBarRebar(win);
    }

    RefreshToolbarForDpi(win);

    if (menuRebarVisible && IsMenubarVisible()) {
        CreateMenuBarRebar(win);
        ShowMenuBarRebar(win);
    }

    if (win->tabsCtrl) {
        win->tabsCtrl->SetFont(GetAppTabFontForHwnd(hwnd));
        UpdateTabWidth(win);
        win->tabsCtrl->LayoutTabs();
    }

    win->lastLayoutState = {};
    RelayoutCaption(win);
    RelayoutFrame(win);
    RefreshSidebarDpiFonts(win);
    UpdateOverlayScrollbarPositions(win);
    FindBarReposition(win);
    FindWindowReposition(win);

    // These children may keep exactly the same pixel bounds on the return
    // trip, so WM_SIZE is not a reliable trigger for refreshing their fonts.
    LayoutAskAiSidebar(win);
    ReadAloudBarUpdate(win);

    if (win->tabsInTitlebar && !win->captionRect.IsEmpty()) {
        RECT r = ToRECT(win->captionRect);
        RedrawWindow(hwnd, &r, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW);
    }

    win->RedrawAll(true);

    CloseEditAnnotationsWindowsForDpiMove(win);
    CloseEbookAnnotationsWindowsForDpiMove(win);
    ReopenEditAnnotationsWindowsAfterDpiMove(win);
    ReopenEbookAnnotationsWindowsAfterDpiMove(win);

    WindowTab* currentTab = win->CurrentTab();
    if (currentTab) {
        ResyncReadAloudAfterLayoutChange(currentTab, win);
    }
    for (WindowTab* tab : win->Tabs()) {
        if (tab != currentTab) {
            ScheduleReadAloudResyncAfterLayoutChange(win, tab);
        }
    }
}

static void OnMainWindowDpiChanged(MainWindow* win, HWND hwnd, const RECT* suggestedRect, int explicitDpi, bool force) {
    int dpi;
    if (explicitDpi > 0) {
        // Trust WM_DPICHANGED wParam; monitor queries can lag during cross-monitor drags.
        dpi = RoundUp(explicitDpi, 4);
    } else {
        dpi = DpiGet(hwnd);
    }
    bool dpiChanged = dpi != win->frameDpi;
    // SetWindowPos synchronously lays out children. Publish the new DPI first
    // so those layouts cannot restore the previous monitor's font sizes.
    win->frameDpi = dpi;
    if (suggestedRect) {
        SetWindowPos(hwnd, nullptr, suggestedRect->left, suggestedRect->top, suggestedRect->right - suggestedRect->left,
                     suggestedRect->bottom - suggestedRect->top, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if (!force && !dpiChanged && !suggestedRect) {
        return;
    }
    logf("OnMainWindowDpiChanged: dpi=%d\n", dpi);
    if (win->deferDpiChromeRefresh && !force) {
        win->dpiChromeRefreshPending = true;
        if (dpiChanged) {
            ApplyMainWindowDpiMovePreview(win, hwnd);
        }
        logf("OnMainWindowDpiChanged: applied move preview; deferred full refresh\n");
        return;
    }
    ApplyMainWindowDpiChromeRefresh(win, hwnd);
}

static void FinishDeferredMainWindowDpiRefresh(MainWindow* win, HWND hwnd) {
    if (!win) {
        return;
    }
    win->deferDpiChromeRefresh = false;
    if (!win->dpiChromeRefreshPending) {
        return;
    }
    win->dpiChromeRefreshPending = false;

    // Keep the DPI chosen by Windows' last WM_DPICHANGED. Re-selecting a
    // monitor here would introduce a second, app-specific crossing threshold.
    int dpi = win->frameDpi > 0 ? win->frameDpi : DpiGet(hwnd);
    OnMainWindowDpiChanged(win, hwnd, nullptr, dpi, true);
}

static UINT gTaskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

// 1px strip under the menu/toolbar. Same stroke as the idle search field.
static COLORREF ToolbarContentHairlineColor() {
    return AccentColor(ThemeChromeBackgroundColor(), 36);
}

static Rect GetToolbarContentHairlineRect(MainWindow* win) {
    if (!win || !win->isToolbarVisible || !win->hwndReBar || !IsWindowVisible(win->hwndReBar)) {
        return {};
    }
    RECT bar{};
    if (!GetWindowRect(win->hwndReBar, &bar)) {
        return {};
    }
    POINT origin{0, 0};
    ClientToScreen(win->hwndFrame, &origin);
    RECT client{};
    GetClientRect(win->hwndFrame, &client);
    // Only across the page. The sidebar and the vertical scrollbar stay clear.
    int lineLeft = client.left;
    int lineRight = client.right;
    if (win->hwndCanvas && IsWindowVisible(win->hwndCanvas)) {
        RECT page{};
        if (GetClientRect(win->hwndCanvas, &page) && page.right > page.left) {
            MapWindowPoints(win->hwndCanvas, win->hwndFrame, (LPPOINT)&page, 2);
            lineLeft = page.left;
            lineRight = page.right;
        }
    }
    int y = bar.bottom - origin.y;
    if (lineRight <= lineLeft || y < client.top || y >= client.bottom) {
        return {};
    }
    return {lineLeft, y, lineRight - lineLeft, 1};
}

static void PaintToolbarContentHairline(MainWindow* win, HDC hdc) {
    Rect hairline = GetToolbarContentHairlineRect(win);
    if (!hdc || hairline.IsEmpty()) {
        return;
    }
    RECT line = ToRECT(hairline);
    HBRUSH br = CreateSolidBrush(ToolbarContentHairlineColor());
    FillRect(hdc, &line, br);
    DeleteObject(br);
}

LRESULT CALLBACK WndProcSumatraFrame(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* win = FindMainWindowByHwnd(hwnd);

    // Explorer restart drops fullscreen marking and z-order.
    if (msg == gTaskbarCreatedMsg && win && (win->isFullScreen || win->presentation)) {
        ApplyFullscreenZOrder(hwnd);
    }

    // This timer belongs to the frame in both caption modes.
    if (msg == WM_TIMER && wp == kFullscreenToolbarTimerId) {
        FullscreenToolbarOnTimer(win);
        return 0;
    }

    if (msg == WM_TIMER && wp == kFullscreenTaskbarBehindTimerId) {
        KillTimer(hwnd, kFullscreenTaskbarBehindTimerId);
        bool requireActive = gFullscreenShellMarkRequiresActive;
        gFullscreenShellMarkRequiresActive = false;
        bool stillHere = !requireActive || FullscreenFrameIsActive(hwnd);
        if (stillHere && win && (win->isFullScreen || win->presentation) && IsWindowVisible(hwnd) && !IsIconic(hwnd)) {
            MarkShellFullscreenWindow(hwnd, true);
            SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return 0;
    }

    if (msg == WM_TIMER && wp == kEbookFontSizeDebounceTimerId) {
        KillTimer(hwnd, kEbookFontSizeDebounceTimerId);
        if (gEbookFontSizeTask.timerHwnd == hwnd) {
            gEbookFontSizeTask.timerHwnd = nullptr;
            gEbookFontSizeTaskPosted = false;
            ApplyPendingEbookFontSizeChange();
        }
        return 0;
    }

    // DbgLogMsg("frame:", hwnd, msg, wp, lp);
    // detect when an external host (e.g. Total Commander's lister) embeds us
    // by reparenting our window as WS_CHILD
    bool isChildWindow = IsWindowStyleSet(hwnd, WS_CHILD);
    if (win && !gMyWindowWasEmbedded && isChildWindow) {
        logf("Detected window embedded in another window\n");
        gMyWindowWasEmbedded = true;
        str::ReplaceWithCopy(&gGlobalPrefs->scrollbars, "windows");
        SetTabsInTitlebar(win, false);
        DestroyMenuBarRebar(win);
        SetMenu(hwnd, nullptr);
        UpdateTabWidth(win);
        RelayoutWindow(win);
    }
    if (win && win->tabsInTitlebar) {
        bool callDefault = true;
        LRESULT res = CustomCaptionFrameProc(hwnd, msg, wp, lp, &callDefault, win);
        if (!callDefault) {
            return res;
        }
    }

    LRESULT res = TryReflectMessages(hwnd, msg, wp, lp);
    if (res) {
        return res;
    }

    switch (msg) {
        case WM_CREATE:
            TtsSetNotifyWindow(hwnd, WM_TTS_EVENT, 0, 0);
            goto InitMouseWheelInfo;

        case WM_ENTERSIZEMOVE:
            if (win) {
                win->inSizeMove = true;
                win->deferDpiChromeRefresh = true;
                win->dpiChromeRefreshPending = false;
                // Keep the annotations panel up. Closing it here made it vanish
                // for the whole time the main window was being moved or resized.
            }
            return 0;

        case WM_EXITSIZEMOVE:
            if (win) {
                win->inSizeMove = false;
                win->tabDragActive = false;
                RememberDefaultWindowPosition(win);
                if (!IsZoomed(hwnd) && !win->isFullScreen && !win->presentation) {
                    SaveSettings();
                }
                ApplyReadestEbookPage(win);
                if (win->dpiChromeRefreshPending) {
                    if (!PostMessageW(hwnd, WM_MAIN_WINDOW_DPI_SETTLED, 0, 0)) {
                        FinishDeferredMainWindowDpiRefresh(win, hwnd);
                    }
                } else {
                    win->deferDpiChromeRefresh = false;
                    ReopenEditAnnotationsWindowsAfterDpiMove(win);
                    ReopenEbookAnnotationsWindowsAfterDpiMove(win);
                }
                DockOpenEditAnnotationsWindows(win);
                DockOpenEbookAnnotationsWindows(win);
            }
            return 0;

        case WM_MOVING:
            if (TabsAdjustDragWindowRect(win, (RECT*)lp)) return TRUE;
            break;

        case WM_MAIN_WINDOW_DPI_SETTLED:
            FinishDeferredMainWindowDpiRefresh(win, hwnd);
            return 0;

        case WM_SIDEBAR_RELAYOUT:
            if (win) {
                RunScheduledSidebarRelayout(win);
            }
            return 0;

        case WM_COPY_BENCH_RUN:
            if (win) {
                RunCopyBench(win);
            }
            return 0;

        case WM_DPICHANGED:
            if (win) {
                int dpi = LOWORD(wp);
                OnMainWindowDpiChanged(win, hwnd, (RECT*)lp, dpi);
                TabsUpdateDragPosition(win);
            }
            return 0;

        case WM_DISPLAYCHANGE:
            if (win) {
                OnMainWindowDpiChanged(win, hwnd, nullptr);
            }
            break;

        case WM_SIZE:
            if (win && SIZE_MINIMIZED != wp) {
                RememberDefaultWindowPosition(win);
                int dx = LOWORD(lp);
                int dy = HIWORD(lp);
                // dbglog::LogF("dx: %d, dy: %d", dx, dy);
                FrameOnSize(win, dx, dy);
                DockOpenEditAnnotationsWindows(win);
                DockOpenEbookAnnotationsWindows(win);
            }
            break;

        case WM_GETMINMAXINFO:
            return OnFrameGetMinMaxInfo(hwnd, (MINMAXINFO*)lp);

        case WM_MOVE:
            if (win) {
                // Persist geometry once when the move ends; no setting
                // consumer needs every intermediate mouse position.
                if (!win->inSizeMove) RememberDefaultWindowPosition(win);
                UpdateOverlayScrollbarPositions(win);
                DockOpenEditAnnotationsWindows(win);
                DockOpenEbookAnnotationsWindows(win);
                // keep the floating find bar anchored over the search icon
                FindWindowReposition(win);
            }
            break;

        case WM_INITMENUPOPUP:
            // apply dark mode to popup menu window
            if (UseDarkModeLib() && DarkMode::isEnabled()) {
                HWND hMenuWnd = FindWindow(UNDOCUMENTED_MENU_CLASS_NAME, nullptr);
                if (hMenuWnd) {
                    DarkMode::setDarkTitleBarEx(hMenuWnd, false);
                }
            }
            ApplyEyeCarePopupMenuTheme();
            // TODO: should I just build the menu from scratch every time?
            if (win) {
                UpdateAppMenu(win, (HMENU)wp);
            }
            if (ShouldOwnerDrawMenus()) {
                HMENU hPopup = (HMENU)wp;
                MENUITEMINFOW mii{};
                mii.cbSize = sizeof(mii);
                mii.fMask = MIIM_FTYPE | MIIM_DATA;
                int n = GetMenuItemCount(hPopup);
                // Skip if already owner-drawn; only mark this popup level (no recurse)
                // so Settings → fonts does not re-free itemData while a menu is open.
                if (n <= 0 || !GetMenuItemInfoW(hPopup, 0, TRUE, &mii) || !(mii.fType & MFT_OWNERDRAW) ||
                    mii.dwItemData == 0) {
                    MarkMenuOwnerDraw(hPopup, false, false);
                }
            }
            break;

        case WM_HOTKEY:
            if (wp == kScreenshotHotkeyId) {
                TakeScreenshots();
                return 0;
            }
            break;

        case WM_NOTIFY: {
            NMHDR* hdr = (NMHDR*)lp;
            if (win && hdr && hdr->hwndFrom == win->hwndToolbar && hdr->code == TBN_DROPDOWN) {
                NMTOOLBARW* nmtb = (NMTOOLBARW*)lp;
                if (nmtb->iItem == CmdToggleAutoOcr) {
                    ShowOcrToolbarMenu(win, nmtb);
                } else if (nmtb->iItem == CmdToggleLightDarkTheme) {
                    ShowThemeToolbarMenu(win);
                } else if (nmtb->iItem == CmdDisplayFilter) {
                    ShowDisplayFilterMenu(win, nmtb);
                } else if (nmtb->iItem == CmdSetPdfDocumentColorModeBlack) {
                    ShowDocumentImageDarkMenu(win, nmtb);
                } else if (nmtb->iItem == CmdEpubParagraphLayout) {
                    ShowEpubParagraphLayoutMenu(win);
                } else {
                    ShowTtsVoiceMenu(win, nmtb);
                }
                return TBDDRET_DEFAULT;
            }
            break;
        }

        case WM_COMMAND:
            return FrameOnCommand(win, hwnd, msg, wp, lp);

        case WM_MEASUREITEM:
            if (ShouldOwnerDrawMenus()) {
                MenuCustomDrawMesureItem(hwnd, (MEASUREITEMSTRUCT*)lp);
                return TRUE;
            }
            break;

        case WM_DRAWITEM:
            if (ShouldOwnerDrawMenus()) {
                MenuCustomDrawItem(hwnd, (DRAWITEMSTRUCT*)lp);
                return TRUE;
            }
            break;

        case WM_WINDOWPOSCHANGING:
            // A maximized window's proposed rect is the work area. Fullscreen
            // has to keep covering the taskbar, including after a sidebar click.
            if (win && (win->isFullScreen || win->presentation) && lp) {
                LRESULT changed = DefWindowProc(hwnd, msg, wp, lp);
                auto* pos = (WINDOWPOS*)lp;
                if (!(pos->flags & SWP_HIDEWINDOW)) {
                    // SC_MINIMIZE parks the window off-screen. Forcing the
                    // monitor rect here would cancel that and keep the taskbar
                    // button from restoring a fullscreen window.
                    int minDx = GetSystemMetrics(SM_CXMINIMIZED);
                    int minDy = GetSystemMetrics(SM_CYMINIMIZED);
                    bool toIcon = pos->x <= -32000 || pos->y <= -32000 ||
                                  (pos->cx > 0 && pos->cx <= minDx + 16 && pos->cy > 0 && pos->cy <= minDy + 16);
                    if (!toIcon) {
                        Rect fs = GetFullscreenRect(hwnd);
                        if (!(pos->flags & SWP_NOMOVE)) {
                            pos->x = fs.x;
                            pos->y = fs.y;
                        }
                        if (!(pos->flags & SWP_NOSIZE)) {
                            pos->cx = fs.dx;
                            pos->cy = fs.dy;
                        }
                    }
                }
                return changed;
            }
            return DefWindowProc(hwnd, msg, wp, lp);

        case WM_ACTIVATE:
            if (LOWORD(wp) != WA_INACTIVE) {
                gLastActiveFrameHwnd = hwnd;
                SetTimer(hwnd, kOnlineSpeechPreparationTimerId, 4000, nullptr);
                if (const auto* edge = ReadAloudUsesEdge();
                    edge && HasPermission(Perm::InternetAccess) && !TtsIsSpeaking()) {
                    EdgeSpeechRefreshPreparation(edge->shortName);
                    TtsPrepareGeneratedPlayback();
                }
                if (win && (win->isFullScreen || win->presentation)) {
                    ApplyFullscreenZOrder(hwnd);
                }
            } else {
                KillTimer(hwnd, kOnlineSpeechPreparationTimerId);
            }
            break;

        case WM_APPCOMMAND:
            // both keyboard and mouse drivers should produce WM_APPCOMMAND
            // messages for their special keys, so handle these here and return
            // TRUE so as to not make them bubble up further
            switch (GET_APPCOMMAND_LPARAM(lp)) {
                case APPCOMMAND_BROWSER_BACKWARD:
                    HwndSendCommand(hwnd, CmdNavigateBack);
                    return TRUE;
                case APPCOMMAND_BROWSER_FORWARD:
                    HwndSendCommand(hwnd, CmdNavigateForward);
                    return TRUE;
                case APPCOMMAND_BROWSER_REFRESH:
                    HwndSendCommand(hwnd, CmdReloadDocument);
                    return TRUE;
                case APPCOMMAND_BROWSER_SEARCH:
                    HwndSendCommand(hwnd, CmdFindFirst);
                    return TRUE;
                case APPCOMMAND_BROWSER_FAVORITES:
                    HwndSendCommand(hwnd, CmdToggleBookmarks);
                    return TRUE;
            }
            return DefWindowProc(hwnd, msg, wp, lp);

        case WM_CHAR:
            if (win && !win->isBeingClosed) {
                FrameOnChar(win, wp, lp);
            }
            break;

        case WM_KEYDOWN:
            if (win && !win->isBeingClosed) {
                FrameOnKeydown(win, wp, lp);
            }
            break;

        case WM_KEYUP:
            if (win && !win->isBeingClosed && VK_CONTROL == wp && win->hwndCanvas &&
                win->mouseAction == MouseAction::None) {
                SendMessageW(win->hwndCanvas, WM_SETCURSOR, (WPARAM)win->hwndCanvas, MAKELPARAM(HTCLIENT, 0));
            }
            break;

        case WM_SYSKEYUP:
            // pressing and releasing the Alt key focuses the menu even if
            // the wheel has been used for scrolling horizontally, so we
            // have to suppress that effect explicitly in this situation
            if (VK_MENU == wp && gSupressNextAltMenuTrigger) {
                gSupressNextAltMenuTrigger = false;
                return 0;
            }
            return DefWindowProc(hwnd, msg, wp, lp);

        case WM_SYSCHAR:
            if (win && FrameOnSysChar(win, wp)) {
                return 0;
            }
            return DefWindowProc(hwnd, msg, wp, lp);

        case WM_MENUSELECT:
            if (win) {
                UpdateCustomMenuBarMenuSelect(win, wp, lp);
            }
            return DefWindowProc(hwnd, msg, wp, lp);

        case WM_SYSCOMMAND: {
            // temporarily show the menu bar if it has been hidden
            if (wp == SC_KEYMENU && win && !IsMenubarVisible()) {
                ToggleMenuBar(win, true);
            }
            WPARAM cmd = wp & 0xFFF0;
            // The maximize and restore animation draws the maximized overflow
            // onto the neighboring monitor. Skip that animation, and clip the
            // overflow if the window is still the maximized rect.
            bool sizing = win && !win->isFullScreen && !win->presentation && (cmd == SC_RESTORE || cmd == SC_MAXIMIZE);
            BOOL disableTransitions = TRUE;
            if (sizing) {
                dwm::SetWindowAttribute(hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &disableTransitions,
                                        sizeof(disableTransitions));
                RECT rc = ToRECT(WindowRect(hwnd));
                if (RectIsMaximizedMonitorOverflow(rc)) {
                    ClipFullscreenOverflowToMonitor(hwnd);
                }
            }
            LRESULT sysRes = DefWindowProc(hwnd, msg, wp, lp);
            if (sizing) {
                UpdateRestoredWindowRoundRgn(win);
                disableTransitions = FALSE;
                dwm::SetWindowAttribute(hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &disableTransitions,
                                        sizeof(disableTransitions));
            }
            return sysRes;
        }

        case WM_ENTERMENULOOP:
            gOverlayScrollbarSuppressThick = true;
            MenuWheelScrollHookInstall();
            return DefWindowProc(hwnd, msg, wp, lp);

        case WM_EXITMENULOOP:
            gOverlayScrollbarSuppressThick = false;
            MenuWheelScrollHookUninstall();
            // hide the menu bar again if it was shown only temporarily
            if (!wp && win && !IsMenubarVisible()) {
                SetMenu(hwnd, nullptr);
            }
            return DefWindowProc(hwnd, msg, wp, lp);

        case WM_CONTEXTMENU: {
            // opening the context menu with a keyboard doesn't call the canvas'
            // WM_CONTEXTMENU, as it never has the focus (mouse right-clicks are
            // handled as expected)
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            if (win && (x == -1) && (y == -1) && !HwndIsFocused(win->tocTreeView->hwnd)) {
                return SendMessageW(win->hwndCanvas, WM_CONTEXTMENU, wp, lp);
            }
            return DefWindowProc(hwnd, msg, wp, lp);
        }

        case WM_SETTINGCHANGE:
            if (UseDarkModeLib() && DarkMode::handleSettingChange(lp)) {
                SetCurrentThemeFromSettings();
                return 0;
            }
        InitMouseWheelInfo:
            UpdateDeltaPerLine();

            if (win) {
                // in tablets it's possible to rotate the screen. if we're
                // in full screen, resize our window to match new screen size
                if (win->presentation) {
                    EnterFullScreen(win, true);
                } else if (win->isFullScreen) {
                    EnterFullScreen(win, false);
                }
            }

            return 0;

        case WM_SYSCOLORCHANGE:
            if (gGlobalPrefs->useSysColors) {
                UpdateDocumentColors();
            }
            break;

        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
            if (msg == WM_MOUSEWHEEL && MenuWheelScrollHandleWheel(wp)) {
                return 0;
            }
            if (gOverlayScrollbarSuppressThick || (win && win->isMenuOpen)) {
                return 0;
            }
            if (!win || !win->IsDocLoaded()) {
                break;
            }
            if (win->hwndPdfSplit && IsWindowVisible(win->hwndPdfSplit) &&
                WindowRect(win->hwndPdfSplit).Contains(Point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)})) {
                return SendMessageW(win->hwndPdfSplit, msg, wp, lp);
            }
            ActivatePrimaryPdfPane(win);
            if (win->AsChm()) {
                return win->AsChm()->PassUIMsg(msg, wp, lp);
            }
            ReportIf(!win->AsFixed());
            // Pass the message to the canvas' window procedure
            // (required since the canvas itself never has the focus and thus
            // never receives WM_MOUSEWHEEL messages)
            return SendMessageW(win->hwndCanvas, msg, wp, lp);

        case WM_CLOSE: {
            if (!win) {
                logf("WM_CLOSE to 0x%p, but didn't find MainWindow for it\n", hwnd);
                ExitProcessAfterShutdown();
                return 0;
            }
            if (CanCloseWindow(win)) {
                CloseWindow(win, true, false);
            }
            return 0;
        }

        case WM_DESTROY: {
            // WM_DESTROY is generated by windows when close button is pressed
            // or if we explicitly call DestroyWindow().
            // It might be sent as a result of File\Close, in which
            // case CloseWindow() has already been called.
            // It's also sent when a parent window (e.g. Total Commander's lister)
            // destroys our embedded window.
            UnregisterScreenshotHotkey(hwnd);
            FreeMenuOwnerDrawInfoData(GetMenu(hwnd));
            if (win) {
                CloseWindow(win, true, true);
            }
        } break;

        case WM_QUERYENDSESSION:
            if (win && !win->preserveSavedWindowState) {
                RememberDefaultWindowPosition(win);
            }
            SaveSettings();
            return TRUE;

        case WM_ENDSESSION:
            // TODO: check for unfinished print jobs in WM_QUERYENDSESSION?
            if (win && !win->preserveSavedWindowState) {
                RememberDefaultWindowPosition(win);
            }
            SaveSettings();
            gDontSaveSettings = true;
            if (wp == TRUE) {
                CloseWindow(win, true, true);
            }
            return 0;

        case WM_DDE_INITIATE:
            if (gPluginMode) {
                break;
            }
            return OnDDEInitiate(hwnd, wp, lp);
        case WM_DDE_EXECUTE:
            return OnDDExecute(hwnd, wp, lp);
        case WM_DDE_REQUEST:
            return OnDDERequest(hwnd, wp, lp);
        case WM_DDE_TERMINATE:
            return OnDDETerminate(hwnd, wp, lp);

        case WM_COPYDATA:
            return OnCopyData(hwnd, wp, lp);

        case WM_TIMER:
            if (wp == kOnlineSpeechPreparationTimerId) {
                if (const auto* edge = ReadAloudUsesEdge(); GetForegroundWindow() == hwnd && win &&
                                                            win->IsDocLoaded() && edge &&
                                                            HasPermission(Perm::InternetAccess) && !TtsIsSpeaking()) {
                    EdgeSpeechRefreshPreparation(edge->shortName);
                    TtsPrepareGeneratedPlayback();
                }
                return 0;
            }
            if (win && win->stressTest) {
                OnStressTestTimer(win, (int)wp);
            }
            break;

        case WM_TTS_EVENT:
            TtsProcessEvents();

            if (gReadAloudSourceTab && TtsConsumeOfflineFallbackNotice()) {
                ReadAloudShowNotif(gReadAloudSourceTab,
                                   _TRA("Offline speech is unavailable. Reading with the default Windows SAPI voice."));
            }
            if (TtsConsumeSynthesisFailure()) {
                if (WindowTab* raTab = gReadAloudSourceTab) {
                    raTab->readAloudResumePos = raTab->readAloudHighlightBase + raTab->readAloudChunkStart;
                    ReadAloudStopRememberPos();
                    const auto* online = ReadAloudUsesEdge();
                    const char* message = _TRA("Edge online speech failed. Try continuing to retry.");
                    if (ReadAloudUsesOfflineVoice()) {
                        message = _TRA("Offline speech failed. Try continuing to retry.");
                    } else if (online && str::StartsWith(online->id, "joyinside:")) {
                        message = _TRA("JoyInside speech failed. Check your online speech settings and try again.");
                    } else if (online && str::StartsWith(online->id, "azure:")) {
                        message = _TRA("Azure speech failed. Check your online speech settings and try again.");
                    }
                    ReadAloudShowNotif(raTab, message);
                }
                return 0;
            }

            if (TtsIsSpeaking() && gReadAloudSourceTab && gReadAloudSourceTab->win) {
                InvalidateRect(gReadAloudSourceTab->win->hwndCanvas, nullptr, FALSE);
            }

            if (TtsConsumeChunkFinished() && gReadAloudSourceTab) {
                WindowTab* raTab = gReadAloudSourceTab;
                if (raTab->readAloudLayoutStale) {
                    // Speak only text already extracted. Pulling new pages, or
                    // ending the session, belongs to the rebuilt pagination.
                    if (!str::IsEmpty(raTab->readAloudText) &&
                        raTab->readAloudChunkEnd < str::Leni(raTab->readAloudText)) {
                        ReadAloudSpeakChunk(raTab, _TRA("No text available to read aloud"));
                    }
                    return 0;
                }
                if (ReadAloudHasMoreChunks(raTab)) {
                    if (!ReadAloudSpeakChunk(raTab, _TRA("No text available to read aloud"))) {
                        if (gReadAloudWaitingForOcrTab != raTab && !ReadAloudHasMoreDocumentPages(raTab)) {
                            ReadAloudFinishSession(raTab, win);
                        }
                    }
                } else if (ReadAloudEnsureDocumentTextExtended(raTab) && ReadAloudHasMoreChunks(raTab)) {
                    if (!ReadAloudSpeakChunk(raTab, _TRA("No text available to read aloud"))) {
                        if (gReadAloudWaitingForOcrTab != raTab && !ReadAloudHasMoreDocumentPages(raTab)) {
                            ReadAloudFinishSession(raTab, win);
                        }
                    }
                } else if (gReadAloudWaitingForOcrTab != raTab && !ReadAloudHasMoreDocumentPages(raTab)) {
                    ReadAloudFinishSession(raTab, win);
                }
            }

            return 0;

        case WM_MOUSEACTIVATE:
            if (win && win->presentation && hwnd != GetForegroundWindow()) {
                return MA_ACTIVATEANDEAT;
            }
            return MA_ACTIVATE;

        case WM_ERASEBKGND: {
            // Fill gaps between menu rebar and toolbar. Warm/Light themes previously
            // returned TRUE without painting, so resize left white strips or a 1px
            // system edge. Use chrome color so strips match the bars (not page bg).
            if (win) {
                HDC hdc = (HDC)wp;
                RECT rc;
                GetClientRect(hwnd, &rc);
                HBRUSH br = CreateSolidBrush(ThemeChromeBackgroundColor());
                FillRect(hdc, &rc, br);
                DeleteObject(br);
                PaintToolbarContentHairline(win, hdc);
            }
            return TRUE;
        }

        default:
            return DefWindowProc(hwnd, msg, wp, lp);
    }
    return 0;
}

static TempStr GetFileSizeAsStrTemp(const char* path) {
    i64 fileSize = file::GetSize(path);
    return str::FormatFileSizeTemp(fileSize);
}

void GetProgramInfo(StrBuilder& s) {
    s.AppendFmt("Crash file: %s\r\n", gCrashFilePath);

    TempStr exePath = GetSelfExePathTemp();
    auto fileSizeExe = GetFileSizeAsStrTemp(exePath);
    s.AppendFmt("Exe: %s %s\r\n", exePath, fileSizeExe);
    if (IsDllBuild()) {
        // show the size of the dll so that we can verify it's the
        // correct size for the given version
        char* dir = path::GetDirTemp(exePath);
        char* dllPath = path::JoinTemp(dir, "libmupdf.dll");
        auto fileSizeDll = GetFileSizeAsStrTemp(dllPath);
        s.AppendFmt("Dll: %s %s\r\n", dllPath, fileSizeDll);
    }
    TempStr signer = GetExecutableSignerTemp(exePath);
    s.AppendFmt("Signer: %s\r\n", signer ? signer : "(not signed)");
    if (builtOn != nullptr) {
        s.AppendFmt("BuiltOn: %s\n", builtOn);
    }
    const char* exeType = IsDllBuild() ? "dll" : "static";
    const char* instType = IsRunningInPortableMode() ? "portable" : "installed";
    s.AppendFmt("ExeType: %s, %s\r\n", exeType, instType);
    s.AppendFmt("Ver: %s", currentVersion);
    if (gIsPreReleaseBuild) {
        s.AppendFmt(" pre-release");
    }
    if (IsProcess64()) {
        s.Append(" 64-bit");
    } else {
        s.Append(" 32-bit");
        if (IsRunningInWow64()) {
            s.Append(" Wow64");
        }
    }
    if (gIsDebugBuild) {
        if (!str::Find(s.Get(), " (dbg)")) {
            s.Append(" (dbg)");
        }
    }
    if (gPluginMode) {
        s.Append(" [plugin]");
    }
    s.Append("\r\n");

    if (gitCommidId != nullptr) {
        s.AppendFmt("Git: %s (https://github.com/sumatrapdfreader/sumatrapdf/commit/%s)\r\n", gitCommidId, gitCommidId);
    }
}

bool CrashHandlerCanUseNet() {
    return HasPermission(Perm::InternetAccess);
}

void ShowCrashHandlerMessage() {
    log("ShowCrashHandlerMessage\n");
    // don't show a message box in restricted use, as the user most likely won't be
    // able to do anything about it anyway and it's up to the application provider
    // to fix the unexpected behavior (of which for a restricted set of documents
    // there should be much less, anyway)
    if (!CanAccessDisk()) {
        log("ShowCrashHandlerMessage: skipping beacuse !CanAccessDisk()\n");
        return;
    }

#if 0
    int res = MsgBox(nullptr, _TRA("Sorry, that shouldn't have happened!\n\nPlease press 'Cancel', if you want to help us fix the cause of this crash."), _TRA("SumatraPDF crashed"), MB_ICONERROR | MB_OKCANCEL | MbRtlReadingMaybe());
    if (IDCANCEL == res) {
        LaunchBrowser(CRASH_REPORT_URL);
    }
#endif

    const char* msg = "We're sorry, SumatraPDF crashed.\n\nPress 'Cancel' to see crash report.";
    uint flags = MB_ICONERROR | MB_OK | MB_OKCANCEL | MbRtlReadingMaybe();
    flags |= MB_SETFOREGROUND | MB_TOPMOST;

    int res = MsgBox(nullptr, msg, "SumatraPDF crashed", flags);
    if (IDCANCEL != res) {
        log("ShowCrashHandlerMessage: res != IDCANCEL\n");
        return;
    }
    if (!gCrashFilePath) {
        log("ShowCrashHandlerMessage: !gCrashFilePath\n");
        return;
    }
    LaunchFileIfExists(gCrashFilePath);
    auto url = "https://www.sumatrapdfreader.org/docs/Submit-crash-report.html";
    LaunchFileShell(url, nullptr, "open");
}

void ShutdownCleanup() {
    gAllowedFileTypes.Reset();
    gAllowedLinkProtocols.Reset();
}
