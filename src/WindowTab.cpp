/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/FileUtil.h"
#include "utils/FileWatcher.h"
#include "utils/WinUtil.h"

#include "wingui/UIModels.h"

#include "Settings.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "GlobalPrefs.h"
#include "ChmModel.h"
#include "DisplayModel.h"
#include "SumatraPDF.h"
#include "Notifications.h"
#include "MainWindow.h"
#include "WindowTab.h"
#include "Selection.h"
#include "ReadAloudHighlight.h"
#include "Translations.h"
#include "EditAnnotations.h"
#include "EbookAnnotations.h"
#include "EditEbookAnnotations.h"
#include "TocCalib.h"
#include "InlineTranslate.h"
#include "AppDialogTheme.h"

#include "utils/Log.h"

WindowTab::WindowTab(MainWindow* win) {
    this->win = win;
}

void WindowTab::SetFilePath(const char* path) {
    type = Type::Document;
    if (!str::EqI(filePath, path)) {
        str::FreePtr(&lastFontReloadAnchor);
        fontReloadProgressPending = false;
        RemoveNotification(fontReloadProgressNotif);
        fontReloadProgressNotif = nullptr;
    }
    str::ReplaceWithCopy(&filePath, path);
}

bool WindowTab::IsAboutTab() const {
    ReportIf(type == WindowTab::Type::None);
    return type == WindowTab::Type::About;
}

WindowTab::~WindowTab() {
    RemoveNotification(fontReloadProgressNotif);
    logf("~WindowTab: 0x%p, dm: 0x%p\n", this, AsFixed());
    if (hwndPDFInfo) {
        DestroyWindow(hwndPDFInfo);
        hwndPDFInfo = nullptr;
    }
    if (hwndPDFOutline) {
        DestroyWindow(hwndPDFOutline);
        hwndPDFOutline = nullptr;
    }
    if (win && win->CurrentTab() == this) {
        HideTocCalib(win);
    }
    CloseTocCalibForTab(this);
    CloseAndDeleteEditAnnotationsWindow(this);
    CloseAndDeleteEditEbookAnnotationsWindow(this);
    EbookAnnotationsFree(ebookAnnotations);
    FileWatcherUnsubscribe(watcher);
    if (AsChm()) {
        AsChm()->RemoveParentHwnd();
    }
    delete selectionOnPage;
    // Only clear gMostRecentlyOpenedDoc if it actually points to THIS tab's
    // controller. Otherwise we'd null out a reference owned by another tab
    // (or set by an async load that completed after this tab was closed),
    // leaving a dangling pointer in gMostRecentlyOpenedDoc that crashes
    // FindMainWindowByFile -> GetFilePath on the next OpenFile.
    if (gMostRecentlyOpenedDoc == ctrl) {
        gMostRecentlyOpenedDoc = nullptr;
    }
    ClearPdfMarkupOverlays(this);
    delete ctrl;
    str::FreePtr(&filePath);
    str::FreePtr(&frameTitle);
    str::FreePtr(&readAloudText);
    str::FreePtr(&fontReloadAnchor);
    str::FreePtr(&lastFontReloadAnchor);
    if (readAloudHighlight) {
        ReadAloudHighlightFree(readAloudHighlight);
        delete readAloudHighlight;
    }
    FreeTabAskAiState(this);
    FreeTabState(tabState);
    ClearPdfDeletedAnnotCovers(this);
}

bool WindowTab::IsDocLoaded() const {
    return ctrl != nullptr;
}

DisplayModel* WindowTab::AsFixed() const {
    return ctrl ? ctrl->AsFixed() : nullptr;
}

ChmModel* WindowTab::AsChm() const {
    return ctrl ? ctrl->AsChm() : nullptr;
}

Kind WindowTab::GetEngineType() const {
    if (ctrl && ctrl->AsFixed()) {
        return ctrl->AsFixed()->GetEngine()->kind;
    }
    return nullptr;
}

EngineBase* WindowTab::GetEngine() const {
    if (ctrl && ctrl->AsFixed()) {
        return ctrl->AsFixed()->GetEngine();
    }
    return nullptr;
}

const char* WindowTab::GetTabTitle() const {
    if (gGlobalPrefs->fullPathInTitle) {
        return filePath;
    }
    return path::GetBaseNameTemp(filePath);
}

void WindowTab::MoveDocBy(int dx, int dy, bool turnPageAtEdge) const {
    if (!ctrl) {
        return;
    }
    DisplayModel* dm = ctrl->AsFixed();
    ReportIf(!dm);
    if (!dm) {
        return;
    }
    ReportIf(win->linkOnLastButtonDown);
    if (win->linkOnLastButtonDown) {
        return;
    }
    if (0 != dx) {
        dm->ScrollXBy(dx);
    }
    if (0 != dy) {
        int yBefore = dm->GetViewPort().y;
        dm->ScrollYBy(dy, false);
        // Middle-button trackpoint scroll repeats while the stick is held.
        // When the page already fits, the view does not move; turn the page.
        if (turnPageAtEdge && dm->GetViewPort().y == yBefore && abs(dy) >= abs(dx)) {
            bool goPrev = dy < 0;
            DWORD now = GetTickCount();
            if (now - win->edgePageTurnTick >= 350) {
                bool turned = goPrev ? dm->GoToPrevPage(true) : dm->GoToNextPage();
                if (turned) {
                    win->edgePageTurnTick = now;
                }
            }
        }
    }

    if (win && !win->readAloudScrollFromCode) {
        ReadAloudUserTookTheView(win);
    }
}

void WindowTab::ToggleZoom() const {
    ReportIf(!ctrl);
    if (!IsDocLoaded()) {
        return;
    }
    // TODO: maybe move to DocController?
    float newZoom = kZoomFitPage;
    float currZoom = ctrl->GetZoomVirtual();
    if (kZoomFitPage == currZoom) {
        newZoom = kZoomFitWidth;
    } else if (kZoomFitWidth == currZoom) {
        newZoom = kZoomFitContent;
    } else if (kZoomFitContent == currZoom) {
        newZoom = kZoomShrinkToFit;
    }
    ctrl->SetZoomVirtual(newZoom, nullptr);
}

// https://github.com/sumatrapdfreader/sumatrapdf/issues/1336
#if 0
LinkSaver::LinkSaver(WindowTab* tab, HWND parentHwnd, const WCHAR* fileName) {
    this->tab = tab;
    this->parentHwnd = parentHwnd;
    this->fileName = fileName;
}
#endif

bool SaveDataToFile(HWND hwndParent, char* fileNameA, ByteSlice data) {
    if (!CanAccessDisk()) {
        return false;
    }

    // ReportIf(fileName && str::FindChar(fileName, '/'));

    OPENFILENAME ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwndParent;

    WCHAR dstFileName[MAX_PATH] = {};
    if (fileNameA) {
        str::BufSet(dstFileName, dimof(dstFileName), fileNameA);
    }
    ofn.lpstrFile = dstFileName;
    ofn.nMaxFile = dimof(dstFileName);

    // Prepare the file filters (use \1 instead of \0 so that the
    // double-zero terminated string isn't cut by the string handling
    // methods too early on)
    TempStr fileFilterA = str::FormatTemp("%s\1*.*\1", _TRA("All files"));
    TempWStr fileFilter = ToWStrTemp(fileFilterA);
    str::TransCharsInPlace(fileFilter, L"\1", L"\0");
    ofn.lpstrFilter = fileFilter;

    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

    bool ok = AppGetSaveFileNameW(&ofn);
    if (!ok) {
        return false;
    }
    TempStr path = ToUtf8Temp(dstFileName);
    ok = file::WriteFile(path, data);
    // https://github.com/sumatrapdfreader/sumatrapdf/issues/1336
#if 0
    if (ok && tab && IsUntrustedFile(tab->filePath, gPluginURL)) {
        file::SetZoneIdentifier(dstFileName);
    }
#endif
    return ok;
}
