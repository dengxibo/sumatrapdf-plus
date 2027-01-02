/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

extern "C" {
#include <mupdf/fitz.h>
}

#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include <oleacc.h>
#include "utils/WinDynCalls.h"
#include "utils/Dpi.h"
#include "utils/WinUtil.h"
#include "utils/BitManip.h"

#include "wingui/UIModels.h"

#include "Accelerators.h"
#include "Settings.h"
#include "AppSettings.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "DisplayModel.h"
#include "DisplayMode.h"
#include "FzImgReader.h"
#include "GlobalPrefs.h"
#include "ProgressUpdateUI.h"
#include "TextSelection.h"
#include "TextSearch.h"
#include "SumatraPDF.h"
#include "MainWindow.h"
#include "WindowTab.h"
#include "ChmModel.h"
#include "resource.h"
#include "Commands.h"
#include "AppTools.h"
#include "Menu.h"
#include "SearchAndDDE.h"
#include "Toolbar.h"
#include "ToolbarPageText.h"
#include "Notifications.h"
#include "FloatingPopupStyle.h"
#include "HandwrittenSignature.h"
#include "FindBar.h"
#include "FindWindow.h"
#include "TextToSpeech.h"
#include "EbookFontConfig.h"
#include "EbookFontMenu.h"
#include "EbookAnnotations.h"

#include "Translations.h"
#include "SvgIcons.h"
#include "SumatraConfig.h"
#include "Theme.h"
#include "OcrService.h"
#include "PdfDarkMode.h"
#include "DarkModeSubclass.h"
#include "DisplayFilter.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"
#include "MediaOverlayPlayer.h"
#include "PdfPageAudio.h"

#include "utils/Log.h"

// https://docs.microsoft.com/en-us/windows/win32/controls/toolbar-control-reference

static int kButtonSpacingX = 4;

// padding after the find separator line to "Find:"
constexpr int kFindLabelPadAfterSep = 8;
// Current-page box always holds at least this many digits.
constexpr int kPageEditMinDigits = 3;
static const WCHAR* kPageEditTipProp = L"SumatraPageTip";

struct ToolbarButtonInfo {
    /* index in the toolbar bitmap (-1 for separators) */
    TbIcon bmpIndex;
    int cmdId;
    const char* toolTip;
};

// thos are not real commands but we have to refer to toolbar buttons
// is by a command. those are just background for area to be
// covered by other HWNDs. They need the right size
constexpr int PageInfoId = (int)CmdLast + 16;
constexpr int WarningMsgId = (int)CmdLast + 17;
constexpr int ToolbarMoreId = (int)CmdLast + 18;

static void ShowToolbarOverflow(MainWindow* win);

static bool MoveToolbarChildIfChanged(HWND child, int x, int y, int dx, int dy, bool repaint) {
    RECT rc{};
    if (!child || !GetWindowRect(child, &rc)) {
        return false;
    }
    MapWindowPoints(HWND_DESKTOP, GetParent(child), (POINT*)&rc, 2);
    if (rc.left == x && rc.top == y && RectDx(rc) == dx && RectDy(rc) == dy) {
        return false;
    }
    MoveWindow(child, x, y, dx, dy, repaint);
    return true;
}

static ToolbarButtonInfo gToolbarButtons[] = {
    {TbIcon::Open, CmdOpenFile, _TRN("Open")},
    {TbIcon::Print, CmdPrint, _TRN("Print")},
    {TbIcon::None, 0, nullptr},
    {TbIcon::None, PageInfoId, nullptr}, // current page box and " / total"
    {TbIcon::None, 0, nullptr},
    {TbIcon::PagePrev, CmdGoToPrevPage, _TRN("Previous Page")},
    {TbIcon::PageNext, CmdGoToNextPage, _TRN("Next Page")},
    {TbIcon::NavigateBack, CmdNavigateBack, _TRN("Navigate Back")},
    {TbIcon::NavigateForward, CmdNavigateForward, _TRN("Navigate Forward")},
    {TbIcon::None, 0, nullptr},
    {TbIcon::Bookmark, CmdToggleBookmarks, _TRN("Show Sidebar")},
    {TbIcon::LayoutContinuous, CmdZoomFitWidthAndContinuous, _TRN("Fit Width and Show Pages Continuously")},
    {TbIcon::LayoutSinglePage, CmdZoomFitPageAndSinglePage, _TRN("Fit a Single Page")},
    {TbIcon::LayoutFacing, CmdToggleSingleFacing, _TRN("Toggle Single/Double Page View")},
    {TbIcon::PdfSplitView, CmdTogglePdfSplit, _TRN("Split Left and Right")},
    {TbIcon::StackedSplitView, CmdToggleStackedSplit, _TRN("Split Top and Bottom")},
    {TbIcon::None, 0, nullptr},
    {TbIcon::ZoomIn, CmdZoomIn, _TRN("Zoom In")},
    {TbIcon::ZoomOut, CmdZoomOut, _TRN("Zoom Out")},
    {TbIcon::RotateLeft, CmdRotateLeft, _TRN("Rotate &Left")},
    {TbIcon::RotateRight, CmdRotateRight, _TRN("Rotate &Right")},
    {TbIcon::None, 0, nullptr},
    {TbIcon::EbookFontSizeIncrease, CmdEbookFontSizeIncrease, _TRN("Increase Font Size")},
    {TbIcon::EbookFontSizeDecrease, CmdEbookFontSizeDecrease, _TRN("Decrease Font Size")},
    {TbIcon::EpubParagraphLayout, CmdEpubParagraphLayout, _TRN("Paragraph Layout")},
    {TbIcon::None, 0, nullptr},
    {TbIcon::AnnotLine, CmdCreateAnnotLine, _TRN("Line Annotation (Ctrl+click or double-click to lock)")},
    {TbIcon::AnnotInk, CmdCreateAnnotInk, _TRN("Ink Annotation (Ctrl+click or double-click to lock)")},
    {TbIcon::AnnotPolyLine, CmdCreateAnnotPolyLine, _TRN("Poly Line Annotation (Ctrl+click or double-click to lock)")},
    {TbIcon::AnnotCircle, CmdCreateAnnotCircle, _TRN("Circle Annotation (Ctrl+click or double-click to lock)")},
    {TbIcon::AnnotSquare, CmdCreateAnnotSquareOutline, _TRN("Rectangle Outline (Ctrl+click or double-click to lock)")},
    {TbIcon::AnnotSquareArea, CmdCreateAnnotSquare, _TRN("Rectangle Area (Ctrl+click or double-click to lock)")},
    {TbIcon::AnnotFreeText, CmdCreateAnnotFreeText, _TRN("Free Text (Ctrl+click or double-click to lock)")},
    {TbIcon::AnnotText, CmdCreateAnnotText, _TRN("Text Annotation (Ctrl+click or double-click to lock)")},
    {TbIcon::AnnotStamp, CmdCreateAnnotStamp, _TRN("Stamp (Ctrl+click or double-click to lock)")},
    {TbIcon::AnnotSignature, CmdAddHandwrittenSignature, _TRN("Handwritten Signature")},
    {TbIcon::CapturePageRegion, CmdCapturePageRegion, _TRN("Capture Page Region")},
    {TbIcon::None, 0, nullptr},
    {TbIcon::DisplayFilter, CmdDisplayFilter, _TRN("Enhance Display")},
    {TbIcon::DocColorOriginal, CmdSetPdfDocumentColorModeBlack,
     _TRN("Document Color Mode: Match theme (use current theme colors)")},
    {TbIcon::ThemeSun, CmdToggleLightDarkTheme, _TRN("Toggle &Light/Dark Theme")},
    {TbIcon::None, 0, nullptr},
    {TbIcon::Ocr, CmdToggleAutoOcr, _TRN("Auto OCR")},
    {TbIcon::Speak, CmdReadAloud, _TRN("Read Aloud")},
};
// unicode chars: https://www.compart.com/en/unicode/U+25BC

constexpr int kButtonsCount = dimof(gToolbarButtons);

// 128 should be more than enough
// we use static array so that we don't have to generate
// code for Vec<ToolbarButtonInfo>
constexpr int kMaxCustomButtons = 127;
// +1 to ensure there's always space for WarningsMsgId button
static ToolbarButtonInfo gCustomButtons[kMaxCustomButtons + 1];
int gCustomButtonsCount = 0;

static bool SkipBuiltInButton(const ToolbarButtonInfo& tbi) {
    return tbi.bmpIndex == TbIcon::None;
}

static void UpdateToolbarButtonStateByIdx(HWND hwnd, int idx, bool set, BYTE flag) {
    TBBUTTONINFOW bi{};
    bi.cbSize = sizeof(bi);
    bi.dwMask = TBIF_BYINDEX | TBIF_STATE;
    if (SendMessageW(hwnd, TB_GETBUTTONINFOW, idx, (LPARAM)&bi) < 0) {
        return;
    }
    BYTE state = set ? bi.fsState | flag : bi.fsState & ~flag;
    if (state == bi.fsState) {
        return;
    }
    bi.fsState = state;
    SendMessageW(hwnd, TB_SETBUTTONINFOW, idx, (LPARAM)&bi);
}

static void SetToolbarButtonImageByIdx(HWND hwnd, int idx, TbIcon icon) {
    TBBUTTONINFOW bi{};
    bi.cbSize = sizeof(bi);
    bi.dwMask = TBIF_BYINDEX | TBIF_IMAGE;
    bi.iImage = (int)icon;
    SendMessageW(hwnd, TB_SETBUTTONINFOW, idx, (LPARAM)&bi);
}

static int TotalButtonsCount() {
    return kButtonsCount + gCustomButtonsCount;
}

static ToolbarButtonInfo& GetToolbarButtonInfoByIdx(int idx) {
    if (idx < kButtonsCount) return gToolbarButtons[idx];
    return gCustomButtons[idx - kButtonsCount];
}

static bool IsToolbarAnnotationCreationCommand(int cmd) {
    return (cmd >= CmdCreateAnnotFirst && cmd <= CmdCreateAnnotLast) || cmd == CmdCreateAnnotSquareOutline;
}

static bool IsToolbarEbookCommand(int cmd) {
    return cmd == CmdEbookFontSizeIncrease || cmd == CmdEbookFontSizeDecrease || cmd == CmdEpubParagraphLayout;
}

static bool IsToolbarDisplayCommand(int cmd) {
    return cmd == CmdDisplayFilter || cmd == CmdSetPdfDocumentColorModeAuto || cmd == CmdSetPdfDocumentColorModeBlack ||
           cmd == CmdSetPdfDocumentColorModeLight || cmd == CmdToggleLightDarkTheme;
}

static bool IsToolbarReadingCommand(int cmd) {
    return cmd == CmdToggleAutoOcr || cmd == CmdReadAloud || cmd == CmdPauseReadAloud;
}

static bool ToolbarButtonHiddenByPreference(int idx) {
    int cmd = GetToolbarButtonInfoByIdx(idx).cmdId;
    if (!gGlobalPrefs->showAnnotToolbarButtons &&
        (IsToolbarAnnotationCreationCommand(cmd) || cmd == CmdAddHandwrittenSignature || cmd == CmdCapturePageRegion)) {
        return true;
    }
    if (!gGlobalPrefs->showEbookToolbarButtons && IsToolbarEbookCommand(cmd)) {
        return true;
    }
    if (!gGlobalPrefs->showDisplayToolbarButtons && IsToolbarDisplayCommand(cmd)) {
        return true;
    }
    if (!gGlobalPrefs->showReadingToolbarButtons && IsToolbarReadingCommand(cmd)) {
        return true;
    }
    return false;
}

static int ToolbarOverflowPriority(int idx, bool ebookToolsSupported) {
    int cmd = GetToolbarButtonInfoByIdx(idx).cmdId;
    if (IsToolbarAnnotationCreationCommand(cmd) || cmd == CmdAddHandwrittenSignature || cmd == CmdCapturePageRegion)
        return 0;
    if (cmd == CmdRotateLeft || cmd == CmdRotateRight) return 1;
    if (cmd == CmdEbookFontSizeIncrease || cmd == CmdEbookFontSizeDecrease || cmd == CmdEpubParagraphLayout)
        return ebookToolsSupported ? 2 : -1;
    if (idx >= kButtonsCount) return 4;
    if (cmd == CmdOpenFile || cmd == CmdPrint) return 5;
    if (cmd == CmdNavigateBack || cmd == CmdNavigateForward) return 6;
    if (cmd == CmdZoomIn || cmd == CmdZoomOut || cmd == CmdZoomFitWidthAndContinuous ||
        cmd == CmdZoomFitPageAndSinglePage || cmd == CmdToggleSingleFacing || cmd == CmdTogglePdfSplit ||
        cmd == CmdToggleStackedSplit)
        return 7;
    if (cmd == CmdToggleBookmarks) return 8;
    if (cmd == CmdGoToPrevPage || cmd == CmdGoToNextPage) return 9;
    if (cmd == PageInfoId) return 10;
    // Document color, theme, read aloud and the other tools leave with the
    // ebook controls. Hiding them one step later left the broken-chain button
    // in the slot where a narrow window shows the More chevron.
    return 2;
}

static int ToolbarVisibleRight(HWND toolbar) {
    int right = 0;
    int count = (int)SendMessageW(toolbar, TB_BUTTONCOUNT, 0, 0);
    for (int i = 0; i < count; i++) {
        TBBUTTON b{};
        RECT r{};
        if (SendMessageW(toolbar, TB_GETBUTTON, i, (LPARAM)&b) && !(b.fsState & TBSTATE_HIDDEN) &&
            SendMessageW(toolbar, TB_GETITEMRECT, i, (LPARAM)&r))
            right = std::max(right, (int)r.right);
    }
    return right;
}

static void NormalizeToolbarSeparators(HWND toolbar) {
    bool hasButton = false;
    int separator = -1;
    for (int i = 0; i < TotalButtonsCount(); i++) {
        auto& info = GetToolbarButtonInfoByIdx(i);
        if (info.cmdId == 0 && SkipBuiltInButton(info)) {
            UpdateToolbarButtonStateByIdx(toolbar, i, true, TBSTATE_HIDDEN);
            if (hasButton && separator < 0) separator = i;
            continue;
        }
        TBBUTTON b{};
        if (!SendMessageW(toolbar, TB_GETBUTTON, i, (LPARAM)&b) || (b.fsState & TBSTATE_HIDDEN)) continue;
        if (separator >= 0) UpdateToolbarButtonStateByIdx(toolbar, separator, false, TBSTATE_HIDDEN);
        separator = -1;
        hasButton = true;
    }
    SendMessageW(toolbar, TB_AUTOSIZE, 0, 0);
}

int LayoutToolbarOverflow(MainWindow* win, int buttonsRightLimit, int compactRightLimit) {
    HWND toolbar = win->hwndToolbar;
    if (win->toolbarLayoutBusy) return ToolbarVisibleRight(toolbar);
    win->toolbarLayoutBusy = true;
    defer {
        win->toolbarLayoutBusy = false;
    };
    for (int idx : win->toolbarOverflow) {
        UpdateToolbarButtonStateByIdx(toolbar, idx, ToolbarButtonHiddenByPreference(idx), TBSTATE_HIDDEN);
    }
    win->toolbarOverflow.Reset();
    int more = TotalButtonsCount();
    UpdateToolbarButtonStateByIdx(toolbar, more, true, TBSTATE_HIDDEN);
    NormalizeToolbarSeparators(toolbar);
    WindowTab* tab = win->CurrentTab();
    bool ebookToolsSupported = SupportsEbookFontSizeChange(tab) || SupportsEpubParagraphLayout(tab);
    for (int priority = -1; priority <= 10 && ToolbarVisibleRight(toolbar) > buttonsRightLimit; priority++) {
        // Shrink the search field before the reading controls leave the bar:
        // back/forward, zoom, fit, single/facing, splits, sidebar, page buttons.
        if (priority == 6) {
            buttonsRightLimit = compactRightLimit;
            if (ToolbarVisibleRight(toolbar) <= buttonsRightLimit) break;
        }
        for (int i = 0; i < TotalButtonsCount(); i++) {
            auto& info = GetToolbarButtonInfoByIdx(i);
            if (info.cmdId == 0 || ToolbarButtonHiddenByPreference(i) ||
                ToolbarOverflowPriority(i, ebookToolsSupported) != priority)
                continue;
            TBBUTTON b{};
            if (!SendMessageW(toolbar, TB_GETBUTTON, i, (LPARAM)&b) || (b.fsState & TBSTATE_HIDDEN)) continue;
            win->toolbarOverflow.Append(i);
            UpdateToolbarButtonStateByIdx(toolbar, i, true, TBSTATE_HIDDEN);
        }
        UpdateToolbarButtonStateByIdx(toolbar, more, win->toolbarOverflow.IsEmpty(), TBSTATE_HIDDEN);
        NormalizeToolbarSeparators(toolbar);
    }
    RECT page{};
    bool showPage = SendMessageW(toolbar, TB_GETRECT, PageInfoId, (LPARAM)&page) != 0;
    for (int idx : win->toolbarOverflow)
        if (GetToolbarButtonInfoByIdx(idx).cmdId == PageInfoId) showPage = false;
    // The page edit is a child of the rounded box, so it moves with that box.
    // Shifting it by the toolbar slot delta would place it outside the box.
    HWND fields[] = {win->hwndPageBg, win->hwndPageTotal};
    for (HWND field : fields) {
        if (!field) continue;
        if (showPage && win->toolbarPageSlotX >= 0) {
            RECT r{};
            GetWindowRect(field, &r);
            MapWindowPoints(HWND_DESKTOP, toolbar, (POINT*)&r, 2);
            MoveToolbarChildIfChanged(field, r.left + page.left - win->toolbarPageSlotX, r.top, r.right - r.left,
                                      r.bottom - r.top, true);
        }
        if (IsWindowStyleSet(field, WS_VISIBLE) != showPage) {
            ShowWindow(field, showPage ? SW_SHOWNA : SW_HIDE);
        }
    }
    if (win->hwndPageEdit && IsWindowStyleSet(win->hwndPageEdit, WS_VISIBLE) != showPage) {
        ShowWindow(win->hwndPageEdit, showPage ? SW_SHOWNA : SW_HIDE);
    }
    if (showPage) win->toolbarPageSlotX = page.left;
    InvalidateRect(toolbar, nullptr, FALSE);
    return ToolbarVisibleRight(toolbar);
}

static int ToolbarOverflowGroup(int cmd) {
    if (cmd == CmdOpenFile || cmd == CmdPrint) return 0;
    if (cmd == PageInfoId || cmd == CmdGoToPrevPage || cmd == CmdGoToNextPage || cmd == CmdNavigateBack ||
        cmd == CmdNavigateForward)
        return 1;
    if (IsToolbarAnnotationCreationCommand(cmd) || cmd == CmdAddHandwrittenSignature) return 3;
    if (cmd == CmdCapturePageRegion) return 3;
    if (cmd == CmdReadAloud || cmd == CmdPauseReadAloud) return 4;
    if (cmd == CmdToggleAutoOcr) return 5;
    if (cmd >= CmdLast) return 6;
    return 2;
}

static HMENU BuildToolbarOverflowMenu(MainWindow* win) {
    if (!win || win->toolbarOverflow.IsEmpty()) return nullptr;
    HMENU menu = CreatePopupMenu();
    HMENU groups[7]{};
    const char* titles[] = {_TRA("&File"),   _TRA("Navigation"), _TRA("&View"),      _TRA("Annotations"),
                            _TRA("Reading"), _TRA("OCR"),        _TRA("Other tools")};
    for (int idx : win->toolbarOverflow) {
        auto& info = GetToolbarButtonInfoByIdx(idx);
        // Region capture disappears with the annotation tools; its existing
        // mouse shortcut remains available without a separate overflow entry.
        if (info.cmdId == CmdCapturePageRegion) continue;
        int group = idx >= kButtonsCount ? 6 : ToolbarOverflowGroup(info.cmdId);
        if (!groups[group]) groups[group] = CreatePopupMenu();
        int cmd = info.cmdId == PageInfoId ? CmdGoToPage : info.cmdId;
        TBBUTTON b{};
        SendMessageW(win->hwndToolbar, TB_GETBUTTON, idx, (LPARAM)&b);
        UINT state =
            MF_STRING |
            ((b.fsState & TBSTATE_ENABLED) || (info.cmdId == PageInfoId && win->IsDocLoaded()) ? 0 : MF_GRAYED);
        if (b.fsState & TBSTATE_CHECKED) state |= MF_CHECKED;
        WCHAR caption[512]{};
        TBBUTTONINFOW text{};
        text.cbSize = sizeof(text);
        text.dwMask = TBIF_BYINDEX | TBIF_TEXT;
        text.pszText = caption;
        text.cchText = dimof(caption);
        SendMessageW(win->hwndToolbar, TB_GETBUTTONINFOW, idx, (LPARAM)&text);
        const char* label = info.cmdId == PageInfoId
                                ? _TRA("Go to Page...")
                                : (idx >= kButtonsCount ? info.toolTip : trans::GetTranslation(info.toolTip));
        if ((cmd == CmdReadAloud || cmd == CmdPauseReadAloud || cmd == CmdToggleSingleFacing) && caption[0])
            label = ToUtf8Temp(caption);
        label = AppendAccelKeyToMenuStringTemp(str::DupTemp(label), cmd);
        AppendMenuW(groups[group], state, cmd, ToWStrTemp(label));
        if (cmd == CmdReadAloud || cmd == CmdPauseReadAloud) {
            HMENU reading = CreatePopupMenu();
            RebuildReadAloudMenu(win, reading);
            AppendMenuW(groups[group], MF_POPUP, (UINT_PTR)reading, ToWStrTemp(_TRA("Reading options")));
        }
        if (cmd == CmdToggleAutoOcr) {
            HMENU ocr = BuildOcrToolbarMenu(win);
            if (ocr) AppendMenuW(groups[group], MF_POPUP, (UINT_PTR)ocr, ToWStrTemp(_TRA("OCR options")));
        }
        if (cmd == CmdEpubParagraphLayout) {
            auto* options = str::FormatTemp("%s…", _TRA("Paragraph Layout"));
            AppendMenuW(groups[group], state & ~MF_CHECKED, ToolbarMoreId + 2, ToWStrTemp(options));
        }
    }
    for (int i = 0; i < dimof(groups); i++)
        if (groups[i]) AppendMenuW(menu, MF_POPUP, (UINT_PTR)groups[i], ToWStrTemp(titles[i]));
    HMENU search = CreatePopupMenu();
    bool canFind = NeedsFindUI(win);
    UINT findState = MF_STRING | (canFind ? 0 : MF_GRAYED);
    UINT navigateState =
        MF_STRING | (canFind && win->hwndFindEdit && HwndGetTextLen(win->hwndFindEdit) ? 0 : MF_GRAYED);
    AppendMenuW(search, navigateState, CmdFindNext, ToWStrTemp(_TRA("Find Next")));
    AppendMenuW(search, navigateState, CmdFindPrev, ToWStrTemp(_TRA("Find Previous")));
    AppendMenuW(search, findState | (win->findMatchCase ? MF_CHECKED : 0), CmdFindToggleMatchCase,
                ToWStrTemp(_TRA("Match Case")));
    AppendMenuW(search, findState | (win->findMatchWholeWord ? MF_CHECKED : 0), CmdFindToggleMatchWholeWord,
                ToWStrTemp(_TRA("Match Whole Word")));
    AppendMenuW(search, findState, ToolbarMoreId + 1, ToWStrTemp(_TRA("Detailed Search")));
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)search, ToWStrTemp(_TRA("Find")));
    return menu;
}

static void ShowToolbarOverflow(MainWindow* win) {
    HMENU menu = BuildToolbarOverflowMenu(win);
    if (!menu) return;
    MarkMenuOwnerDraw(menu);
    RECT r{};
    SendMessageW(win->hwndToolbar, TB_GETRECT, ToolbarMoreId, (LPARAM)&r);
    MapWindowPoints(win->hwndToolbar, HWND_DESKTOP, (POINT*)&r, 2);
    UINT flags = TPM_RETURNCMD | TPM_RIGHTBUTTON | (IsUIRtl() ? TPM_RIGHTALIGN | TPM_LAYOUTRTL : TPM_LEFTALIGN);
    int selected = TrackPopupMenu(menu, flags, IsUIRtl() ? r.right : r.left, r.bottom, 0, win->hwndFrame, nullptr);
    FreeMenuOwnerDrawInfoData(menu);
    DestroyMenu(menu);
    if (selected == ToolbarMoreId + 1)
        ShowDetailedSearchWindow(win);
    else if (selected == ToolbarMoreId + 2)
        ShowEpubParagraphLayoutMenu(win);
    else if (selected)
        HwndSendCommand(win->hwndFrame, selected);
}

static bool FindOverflowMenuItem(HMENU menu, UINT command, MENUITEMINFOW* out) {
    for (int i = 0; i < GetMenuItemCount(menu); i++) {
        MENUITEMINFOW item{};
        item.cbSize = sizeof(item);
        item.fMask = MIIM_ID | MIIM_STATE | MIIM_SUBMENU;
        GetMenuItemInfoW(menu, i, TRUE, &item);
        if (item.hSubMenu) {
            if (FindOverflowMenuItem(item.hSubMenu, command, out)) return true;
        } else if (item.wID == command) {
            *out = item;
            return true;
        }
    }
    return false;
}

bool TestToolbarOverflowMenu(MainWindow* win) {
    HMENU menu = BuildToolbarOverflowMenu(win);
    if (!menu) return win->toolbarOverflow.IsEmpty();
    defer {
        DestroyMenu(menu);
    };
    for (int idx : win->toolbarOverflow) {
        TBBUTTON b{};
        SendMessageW(win->hwndToolbar, TB_GETBUTTON, idx, (LPARAM)&b);
        int command = GetToolbarButtonInfoByIdx(idx).cmdId;
        MENUITEMINFOW item{};
        // Region capture is intentionally shortcut-only when its button overflows.
        if (command == CmdCapturePageRegion) {
            if (FindOverflowMenuItem(menu, command, &item)) return false;
            continue;
        }
        if (!FindOverflowMenuItem(menu, command == PageInfoId ? CmdGoToPage : command, &item)) return false;
        if (command == PageInfoId) continue;
        bool enabled = (b.fsState & TBSTATE_ENABLED) != 0;
        bool checked = (b.fsState & TBSTATE_CHECKED) != 0;
        if (enabled != ((item.fState & MFS_DISABLED) == 0) || checked != ((item.fState & MFS_CHECKED) != 0))
            return false;
    }
    return true;
}

// more than one because users can add custom buttons with overlapping ids
static int GetToolbarButtonsByID(int cmdId, int (&buttons)[4]) {
    int nFound = 0;
    int n = TotalButtonsCount();
    for (int idx = 0; idx < n; idx++) {
        ToolbarButtonInfo& tb = GetToolbarButtonInfoByIdx(idx);
        int tbCmdId = tb.cmdId;
        auto cmd = FindCustomCommand(tbCmdId);
        if (cmd) tbCmdId = cmd->origId;
        cmd = FindCustomCommand(cmdId);
        if (cmd) cmdId = cmd->origId;
        if (cmdId != tbCmdId) continue;
        buttons[nFound++] = idx;
        if (nFound >= 4) {
            return nFound;
        }
    }
    return nFound;
}

void SetToolbarButtonCheckedState(MainWindow* win, int cmdId, bool isChecked) {
    int buttons[4];
    int n = GetToolbarButtonsByID(cmdId, buttons);
    if (n == 0) {
        return;
    }
    for (int i = 0; i < n; i++) {
        int idx = buttons[i];
        UpdateToolbarButtonStateByIdx(win->hwndToolbar, idx, isChecked, TBSTATE_CHECKED);
        RECT rc{};
        if (SendMessageW(win->hwndToolbar, TB_GETITEMRECT, idx, (LPARAM)&rc)) {
            // BTNS_CHECK auto-toggles before WM_COMMAND, so state may already match isChecked;
            // always redraw so custom-draw styling updates while the mouse is still over the button.
            RedrawWindow(win->hwndToolbar, &rc, nullptr, RDW_INVALIDATE);
        }
    }
}

static void UpdateThemeToolbarButton(MainWindow* win) {
    int buttons[4];
    int n = GetToolbarButtonsByID(CmdToggleLightDarkTheme, buttons);
    if (n == 0) {
        return;
    }
    bool isDark = ThemeUsesDarkChrome();
    SetToolbarButtonCheckedState(win, CmdToggleLightDarkTheme, isDark);
    const char* tip = isDark ? _TRN("&Dark Theme") : _TRN("&Light Theme");
    TempStr tipTranslated = (TempStr)trans::GetTranslation(tip);

    TBBUTTONINFOW bi{};
    bi.cbSize = sizeof(bi);
    bi.dwMask = TBIF_TEXT | TBIF_IMAGE | TBIF_BYINDEX;
    bi.iImage = (int)(isDark ? TbIcon::ThemeMoon : TbIcon::ThemeSun);
    bi.pszText = ToWStrTemp(tipTranslated);
    for (int i = 0; i < n; i++) {
        SendMessageW(win->hwndToolbar, TB_SETBUTTONINFOW, buttons[i], (LPARAM)&bi);
    }
    InvalidateRect(win->hwndToolbar, nullptr, FALSE);
}

bool NeedsDocumentColorModeUI(MainWindow* win) {
    if (!win || !win->IsDocLoaded()) {
        return false;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || tab->IsAboutTab()) {
        return false;
    }
    return true;
}

bool NeedsPdfDocumentColorModeUI(MainWindow* win) {
    return NeedsDocumentColorModeUI(win);
}

// Keep toolbar button positions fixed on the home tab (tabs enabled).
static bool KeepToolbarLayoutOnHomeTab(MainWindow* win) {
    return win && SettingsUseTabs() && win->IsCurrentTabAbout();
}

void UpdatePdfDocumentColorModeToolbarButton(MainWindow* win) {
    static const int kPdfDocumentColorModeCmds[] = {
        CmdSetPdfDocumentColorModeBlack,
    };
    bool showForDoc = gGlobalPrefs->showDisplayToolbarButtons && NeedsDocumentColorModeUI(win);
    bool show = gGlobalPrefs->showDisplayToolbarButtons && (showForDoc || KeepToolbarLayoutOnHomeTab(win));
    for (int cmdId : kPdfDocumentColorModeCmds) {
        int buttons[4];
        int n = GetToolbarButtonsByID(cmdId, buttons);
        for (int i = 0; i < n; i++) {
            // A narrow bar already put this button in More. Showing it again
            // paints the broken chain where the chevron belongs.
            bool overflowed = win->toolbarOverflow.Contains(buttons[i]);
            UpdateToolbarButtonStateByIdx(win->hwndToolbar, buttons[i], !show || overflowed, TBSTATE_HIDDEN);
            if (showForDoc) {
                // ToolbarUpdateStateForWindow disables these while in light mode; unhide alone
                // leaves TBSTATE_ENABLED cleared so clicks are ignored until something else
                // re-enables them (e.g. a delayed ToolbarUpdateStateForWindow).
                UpdateToolbarButtonStateByIdx(win->hwndToolbar, buttons[i], true, TBSTATE_ENABLED);
            }
        }
    }
    if (showForDoc) {
        PdfDocumentColorMode mode = GetPdfDocumentColorMode();
        bool original = mode == PdfDocumentColorMode::Light;
        // Pressed (shadow) keeps the page's own colors. Released follows the theme.
        SetToolbarButtonCheckedState(win, CmdSetPdfDocumentColorModeBlack, original);

        int buttons[4];
        int n = GetToolbarButtonsByID(CmdSetPdfDocumentColorModeBlack, buttons);
        if (n > 0) {
            const char* tip = original ? _TRN("Document Color Mode: Original (document colors unchanged)")
                                       : _TRN("Document Color Mode: Match theme (use current theme colors)");
            TempStr tipTranslated = (TempStr)trans::GetTranslation(tip);
            TBBUTTONINFOW bi{};
            bi.cbSize = sizeof(bi);
            bi.dwMask = TBIF_TEXT | TBIF_BYINDEX;
            bi.pszText = ToWStrTemp(tipTranslated);
            for (int i = 0; i < n; i++) {
                SendMessageW(win->hwndToolbar, TB_SETBUTTONINFOW, buttons[i], (LPARAM)&bi);
            }
        }
    }
    // Visibility may have changed. Lay the bar out again so the chevron and
    // the search field take the final width instead of overlapping the chain.
    ToolbarFindLayout(win);
    InvalidateRect(win->hwndToolbar, nullptr, FALSE);
}

void UpdateFullscreenToolbarButton(MainWindow* win) {
    if (!win || !win->hwndToolbar) {
        return;
    }
    // Fullscreen lives on the window-button cluster. A custom toolbar entry for
    // the same command stays hidden so it cannot come back beside the search box.
    int buttons[4];
    int n = GetToolbarButtonsByID(CmdToggleFullscreen, buttons);
    for (int i = 0; i < n; i++) {
        UpdateToolbarButtonStateByIdx(win->hwndToolbar, buttons[i], true, TBSTATE_HIDDEN);
    }
    if (n > 0 && !win->toolbarLayoutBusy) {
        ToolbarFindLayout(win);
    }
}

void UpdateAutoOcrToolbarButton(MainWindow* win) {
    if (!win || !win->hwndToolbar) {
        return;
    }
    int buttons[4];
    int n = GetToolbarButtonsByID(CmdToggleAutoOcr, buttons);
    if (n == 0) {
        return;
    }
    // checked mirrors the Auto OCR switch of the current tab (not feature
    // availability); the toggle handler is the only writer of that state.
    bool checked = OcrAutoEnabled(win);
    SetToolbarButtonCheckedState(win, CmdToggleAutoOcr, checked);
    const char* tip = checked ? _TRN("Auto OCR is enabled") : _TRN("Enable Auto OCR");
    TempStr tipTranslated = (TempStr)trans::GetTranslation(tip);
    TBBUTTONINFOW bi{};
    bi.cbSize = sizeof(bi);
    bi.dwMask = TBIF_TEXT | TBIF_BYINDEX;
    bi.pszText = ToWStrTemp(tipTranslated);
    for (int i = 0; i < n; i++) {
        SendMessageW(win->hwndToolbar, TB_SETBUTTONINFOW, buttons[i], (LPARAM)&bi);
    }
    InvalidateRect(win->hwndToolbar, nullptr, FALSE);
}

void UpdateDisplayFilterToolbarTip(MainWindow* win) {
    if (!win || !win->hwndToolbar) {
        return;
    }
    int buttons[4];
    int n = GetToolbarButtonsByID(CmdDisplayFilter, buttons);
    if (n == 0) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    const char* tip = _TRN("Enable Enhance Display");
    if (!DisplayFilterSupportedForTab(tab)) {
        tip = _TRN("Enhance Display is not available for this document");
    } else if (GetDisplayFilterForTab(tab).IsActive()) {
        int strength = GetDisplayFilterForTab(tab).strength;
        if (strength == kDisplayFilterStrengthLight) {
            tip = _TRN("Enhance Display: Light");
        } else if (strength == kDisplayFilterStrengthStrong) {
            tip = _TRN("Enhance Display: Strong");
        } else {
            tip = _TRN("Enhance Display: Standard");
        }
    }
    TempStr tipTranslated = (TempStr)trans::GetTranslation(tip);
    TBBUTTONINFOW bi{};
    bi.cbSize = sizeof(bi);
    bi.dwMask = TBIF_TEXT | TBIF_BYINDEX;
    bi.pszText = ToWStrTemp(tipTranslated);
    for (int i = 0; i < n; i++) {
        SendMessageW(win->hwndToolbar, TB_SETBUTTONINFOW, buttons[i], (LPARAM)&bi);
    }
    InvalidateRect(win->hwndToolbar, nullptr, FALSE);
}

void UpdateDoubleClickWordLookupToolbarButton(MainWindow* win) {
    int buttons[4];
    int n = GetToolbarButtonsByID(CmdToggleDoubleClickWordLookup, buttons);
    if (n == 0) {
        return;
    }
    bool enabled = gGlobalPrefs->enableDoubleClickWordLookup;
    SetToolbarButtonCheckedState(win, CmdToggleDoubleClickWordLookup, enabled);
    const char* tip =
        enabled ? _TRN("Double-Click Word Lookup (enabled)") : _TRN("Double-Click Word Lookup (disabled)");
    TempStr tipTranslated = (TempStr)trans::GetTranslation(tip);

    TBBUTTONINFOW bi{};
    bi.cbSize = sizeof(bi);
    bi.dwMask = TBIF_TEXT | TBIF_BYINDEX;
    bi.pszText = ToWStrTemp(tipTranslated);
    for (int i = 0; i < n; i++) {
        SendMessageW(win->hwndToolbar, TB_SETBUTTONINFOW, buttons[i], (LPARAM)&bi);
    }
    InvalidateRect(win->hwndToolbar, nullptr, FALSE);
}

static void TbSetButtonDx(HWND hwndToolbar, int cmd, int dx) {
    TBBUTTONINFOW bi{};
    bi.cbSize = sizeof(bi);
    bi.dwMask = TBIF_SIZE;
    bi.cx = (WORD)dx;
    TbSetButtonInfoById(hwndToolbar, cmd, &bi);
}

// PageInfoId is BTNS_SEP (TbIcon::None). Separator width lives in iBitmap on
// add and in both cx and iImage on set — set both so the slot actually shrinks.
static void TbSetPageSlotDx(HWND hwndToolbar, int dx) {
    TbSetButtonDx(hwndToolbar, PageInfoId, dx);
    TBBUTTONINFOW bi{};
    bi.cbSize = sizeof(bi);
    bi.dwMask = TBIF_IMAGE;
    bi.iImage = dx;
    TbSetButtonInfoById(hwndToolbar, PageInfoId, &bi);
}

// which documents support rotation
static bool NeedsRotateUI(MainWindow* win) {
    if (win->AsChm()) {
        return false;
    }
    return true;
}

// some commands are only avialble in certain contexts
// we remove toolbar buttons for un-availalbe commands
static bool IsCmdAvailable(MainWindow* win, int cmdId) {
    if (KeepToolbarLayoutOnHomeTab(win)) {
        return cmdId != WarningMsgId;
    }
    switch (cmdId) {
        case CmdZoomFitWidthAndContinuous:
        case CmdZoomFitPageAndSinglePage:
        case CmdToggleSingleFacing:
            return !win->AsChm();
        case CmdRotateLeft:
        case CmdRotateRight:
            return NeedsRotateUI(win);
        case CmdToggleBookmarks:
            return true;
        case CmdEbookFontSizeDecrease:
        case CmdEbookFontSizeIncrease:
        case CmdEpubParagraphLayout:
            // Keep these buttons in a stable toolbar position. They are disabled
            // (gray) rather than hidden for PDF and other fixed-layout documents.
            return gGlobalPrefs->showEbookToolbarButtons;
        case CmdFindFirst:
        case CmdFindNext:
        case CmdFindPrev:
        case CmdFindToggleMatchCase:
        case CmdFindToggleMatchWholeWord:
            return NeedsFindUI(win);
        case PageInfoId:
            return true;
        case CmdToggleLightDarkTheme:
            return gGlobalPrefs->showDisplayToolbarButtons;
        case CmdToggleAutoOcr:
            return gGlobalPrefs->showReadingToolbarButtons;
        case CmdSetPdfDocumentColorModeAuto:
        case CmdSetPdfDocumentColorModeBlack:
        case CmdSetPdfDocumentColorModeLight:
            return gGlobalPrefs->showDisplayToolbarButtons && NeedsDocumentColorModeUI(win);
        case CmdDisplayFilter:
            // Keep visible; gray out for pictures and comics via IsCmdEnabled.
            return gGlobalPrefs->showDisplayToolbarButtons;
        case CmdCreateAnnotFreeText:
            if (!gGlobalPrefs->showAnnotToolbarButtons || !win->AsFixed() ||
                (!EngineSupportsAnnotations(win->AsFixed()->GetEngine()) &&
                 !EbookAnnotationsSupported(win->CurrentTab()))) {
                return false;
            }
            break;
        case CmdCreateAnnotText:
        case CmdCreateAnnotSquareOutline:
        case CmdCreateAnnotSquare:
        case CmdCreateAnnotCircle:
        case CmdCreateAnnotLine:
        case CmdCreateAnnotPolyLine:
        case CmdCreateAnnotInk:
        case CmdCreateAnnotStamp:
        case CmdAddHandwrittenSignature:
        case CmdCapturePageRegion:
            if (!gGlobalPrefs->showAnnotToolbarButtons) {
                return false;
            }
            break;
    }
    auto ctx = NewBuildMenuCtx(win->CurrentTab(), Point{0, 0});
    AutoRun delCtx(DeleteBuildMenuCtx, ctx);
    auto [remove, disable] = GetCommandIdState(ctx, cmdId);
    return !remove;
}

static bool IsCmdEnabled(MainWindow* win, int cmdId) {
    auto ctx = NewBuildMenuCtx(win->CurrentTab(), Point{0, 0});
    AutoRun delCtx(DeleteBuildMenuCtx, ctx);

    switch (cmdId) {
        case CmdNextTab:
        case CmdPrevTab:
        case CmdNextTabSmart:
        case CmdPrevTabSmart:
            return SettingsUseTabs();
        case PageInfoId:
            return true;
        case CmdToggleBookmarks:
            return win->IsDocLoaded() && win->ctrl &&
                   (win->ctrl->HasToc() || (win->AsChm() && win->AsChm()->HasHtmlSidebar()));
        case CmdToggleLightDarkTheme:
            return true;
        case CmdEbookFontSizeDecrease:
            return SupportsEbookFontSizeChange(win->CurrentTab()) &&
                   CanDecreaseEbookFontSize(win->CurrentTab()->filePath);
        case CmdEbookFontSizeIncrease:
            return SupportsEbookFontSizeChange(win->CurrentTab()) &&
                   CanIncreaseEbookFontSize(win->CurrentTab()->filePath);
        case CmdEpubParagraphLayout:
            return SupportsEpubParagraphLayout(win->CurrentTab());
        case CmdSetPdfDocumentColorModeAuto:
        case CmdSetPdfDocumentColorModeBlack:
        case CmdSetPdfDocumentColorModeLight:
            return NeedsDocumentColorModeUI(win);
        case CmdDisplayFilter:
            return DisplayFilterSupportedForTab(win->CurrentTab());
    }

    auto [remove, disable] = GetCommandIdState(ctx, cmdId);
    if (remove || disable) {
        return false;
    }
    bool isAllowed = true;
    switch (cmdId) {
        case CmdOpenFile:
            isAllowed = CanAccessDisk();
            break;
        case CmdPrint:
            isAllowed = HasPermission(Perm::PrinterAccess);
            break;
    }
    if (!isAllowed) {
        return false;
    }

    // If no file open, only enable open button
    if (!win->IsDocLoaded()) {
        return CmdOpenFile == cmdId || CmdToggleLightDarkTheme == cmdId;
    }

    switch (cmdId) {
        case CmdOpenFile:
            // opening different files isn't allowed in plugin mode
            return !gPluginMode;

#ifndef DISABLE_DOCUMENT_RESTRICTIONS
        case CmdPrint:
            return !win->AsFixed() || win->AsFixed()->GetEngine()->AllowsPrinting();
#endif

        case CmdFindNext:
        case CmdFindPrev:
            // TODO: Update on whether there's more to find, not just on whether there is text.
            return HwndGetTextLen(win->hwndFindEdit) > 0;

        case CmdGoToNextPage:
            return win->ctrl->CurrentPageNo() < win->ctrl->PageCount();
        case CmdGoToPrevPage:
            return win->ctrl->CurrentPageNo() > 1;

        case CmdNavigateBack:
            return win->ctrl->CanNavigate(-1);
        case CmdNavigateForward:
            return win->ctrl->CanNavigate(1);

        default:
            return true;
    }
}

static TBBUTTON TbButtonFromButtonInfo(const ToolbarButtonInfo& bi, bool noTranslate = false, int sepDx = 8) {
    TBBUTTON b{};
    b.idCommand = bi.cmdId;
    if (SkipBuiltInButton(bi)) {
        b.fsStyle = BTNS_SEP;
        // Page-number slot is also TbIcon::None; only real group gaps get a width.
        if (bi.cmdId == 0 && sepDx > 0) {
            b.iBitmap = sepDx;
        }
        return b;
    }
    b.iBitmap = (int)bi.bmpIndex;
    b.fsState = TBSTATE_ENABLED;
    b.fsStyle = BTNS_BUTTON;
    if (bi.cmdId == CmdReadAloud || bi.cmdId == CmdToggleAutoOcr) {
        b.fsStyle |= BTNS_DROPDOWN;
    }
    if (bi.cmdId == CmdFindToggleMatchCase || bi.cmdId == CmdFindToggleMatchWholeWord ||
        bi.cmdId == CmdToggleDoubleClickWordLookup || bi.cmdId == CmdToggleLightDarkTheme ||
        bi.cmdId == CmdToggleBookmarks || bi.cmdId == CmdZoomFitWidthAndContinuous ||
        bi.cmdId == CmdZoomFitPageAndSinglePage || bi.cmdId == CmdSetPdfDocumentColorModeAuto ||
        bi.cmdId == CmdSetPdfDocumentColorModeBlack || bi.cmdId == CmdSetPdfDocumentColorModeLight ||
        bi.cmdId == CmdToggleFullscreen || bi.cmdId == CmdToggleSingleFacing) {
        b.fsStyle = BTNS_CHECK;
    }
    if (bi.cmdId == CmdToggleLightDarkTheme || bi.cmdId == CmdToggleAutoOcr ||
        bi.cmdId == CmdSetPdfDocumentColorModeBlack || bi.cmdId == CmdEpubParagraphLayout ||
        bi.cmdId == CmdDisplayFilter) {
        b.fsStyle = BTNS_CHECK | BTNS_DROPDOWN;
    }
    if (bi.bmpIndex == TbIcon::Text) {
        // b.fsStyle = BTNS_DROPDOWN;
        b.fsStyle |= BTNS_SHOWTEXT;
        b.fsStyle |= BTNS_AUTOSIZE;
    }
    auto s = noTranslate ? bi.toolTip : trans::GetTranslation(bi.toolTip);
    b.iString = (INT_PTR)ToWStrTemp(s);
    return b;
}

static void RefreshPageEditAffordance(MainWindow* win);

// Set toolbar button tooltips taking current language into account.
void UpdateToolbarButtonsToolTipsForWindow(MainWindow* win) {
    TBBUTTONINFO binfo{};
    HWND hwnd = win->hwndToolbar;
    TBBUTTONINFOW moreText{};
    moreText.cbSize = sizeof(moreText);
    moreText.dwMask = TBIF_TEXT;
    moreText.pszText = (WCHAR*)_TRW("More tools");
    SendMessageW(hwnd, TB_SETBUTTONINFOW, ToolbarMoreId, (LPARAM)&moreText);
    for (int i = 0; i < kButtonsCount; i++) {
        const ToolbarButtonInfo& bi = gToolbarButtons[i];
        if (!bi.toolTip) {
            continue;
        }
        if (bi.bmpIndex == TbIcon::Text) {
            continue;
        }
        const char* accelStr = AppendAccelKeyToMenuStringTemp(nullptr, bi.cmdId);
        TempStr s = (TempStr)trans::GetTranslation(bi.toolTip);
        if (accelStr) {
            TempStr s2 = str::FormatTemp(" (%s)", accelStr + 1); // +1 to skip \t
            s = str::JoinTemp(s, s2);
        }

        binfo.cbSize = sizeof(TBBUTTONINFO);
        binfo.dwMask = TBIF_TEXT | TBIF_BYINDEX;
        binfo.pszText = ToWStrTemp(s);
        WPARAM buttonId = (WPARAM)i;
        TbSetButtonInfoById(hwnd, buttonId, &binfo);
    }
    UpdateThemeToolbarButton(win);
    UpdatePdfDocumentColorModeToolbarButton(win);
    UpdateDisplayFilterToolbarButton(win);
    UpdateDoubleClickWordLookupToolbarButton(win);
    UpdateAutoOcrToolbarButton(win);
    UpdateFullscreenToolbarButton(win);
    UpdateWindowCaptionButtonTooltips(win);
    RefreshPageEditAffordance(win);
#if 0
    if (gCustomToolbarButtons) {
        int n = gCustomToolbarButtons->Size();
        for (int i = 0; i < n; i++) {
            const ToolbarButtonInfo& bi = gCustomToolbarButtons->At(i);
            const char* accelStr = AppendAccelKeyToMenuStringTemp(nullptr, bi.cmdId);
            TempStr s = (TempStr)bi.toolTip;
            if (accelStr) {
                TempStr s2 = str::FormatTemp(" (%s)", accelStr + 1); // +1 to skip \t
                s = str::JoinTemp(s, s2);
            }

            binfo.cbSize = sizeof(TBBUTTONINFO);
            binfo.dwMask = TBIF_TEXT | TBIF_BYINDEX;
            binfo.pszText = ToWStrTemp(s);
            WPARAM buttonId = (WPARAM)(kButtonsCount + i);
            TbSetButtonInfoById(hwnd, buttonId, &binfo);
        }
    }
#endif
}

// TODO: this is called too often
// TODO: also set checked state instead of calling SetToolbarButtonCheckedState() all over
void ToolbarUpdateStateForWindow(MainWindow* win, bool setButtonsVisibility, bool pageChangeOnly) {
    HWND hwnd = win->hwndToolbar;
    int n = TotalButtonsCount();
    for (int i = 0; i < n; i++) {
        auto& tb = GetToolbarButtonInfoByIdx(i);
        int cmdId = tb.cmdId;
        if (pageChangeOnly && cmdId != CmdGoToPrevPage && cmdId != CmdGoToNextPage && cmdId != CmdNavigateBack &&
            cmdId != CmdNavigateForward && cmdId != CmdReadAloud && cmdId != CmdPauseReadAloud) {
            continue;
        }
        if (setButtonsVisibility && cmdId != WarningMsgId && cmdId != 0) {
            // Document capabilities affect enabled state, not toolbar geometry.
            // Still honor the explicit preference to hide annotation tools.
            bool hide = cmdId == CmdToggleFullscreen || ToolbarButtonHiddenByPreference(i);
            UpdateToolbarButtonStateByIdx(hwnd, i, hide, TBSTATE_HIDDEN);
        }
        if (SkipBuiltInButton(tb)) {
            continue;
        }
        bool isEnabled;
        if (pageChangeOnly) {
            DocController* pageCtrl = GetActivePdfPageController(win);
            // These controls depend only on navigation/session state. Building
            // a menu context here hit-tests links/images and annotations, which
            // can block the animation thread behind PDF page loading/rendering.
            isEnabled = win->IsDocLoaded();
            if (isEnabled) {
                switch (cmdId) {
                    case CmdGoToPrevPage:
                        isEnabled = pageCtrl->CurrentPageNo() > 1;
                        break;
                    case CmdGoToNextPage:
                        isEnabled = pageCtrl->CurrentPageNo() < pageCtrl->PageCount();
                        break;
                    case CmdNavigateBack:
                        isEnabled = pageCtrl->CanNavigate(-1);
                        break;
                    case CmdNavigateForward:
                        isEnabled = pageCtrl->CanNavigate(1);
                        break;
                    case CmdPauseReadAloud:
                        isEnabled = TtsIsSpeaking() || MediaOverlayIsPlayingInTab(win->CurrentTab()) ||
                                    PdfPageAudioIsPlayingInTab(win->CurrentTab());
                        break;
                }
            }
        } else {
            isEnabled = IsCmdAvailable(win, cmdId) && IsCmdEnabled(win, cmdId);
        }
        UpdateToolbarButtonStateByIdx(hwnd, i, isEnabled, TBSTATE_ENABLED);
        if (cmdId == CmdEpubParagraphLayout) {
            WindowTab* tab = win->CurrentTab();
            bool checked = isEnabled && tab && GetEffectiveEbookParagraphLayout(tab->filePath).HasAdjustments();
            UpdateToolbarButtonStateByIdx(hwnd, i, checked, TBSTATE_CHECKED);
        }

        if (cmdId == CmdReadAloud || cmdId == CmdPauseReadAloud) {
            WindowTab* tab = win->CurrentTab();
            bool speaking = TtsIsSpeaking() || MediaOverlayIsPlayingInTab(tab) || PdfPageAudioIsPlayingInTab(tab);
            SetToolbarButtonImageByIdx(hwnd, i, speaking ? TbIcon::PauseSpeaking : TbIcon::Speak);
            const char* tip = _TRA("Read Aloud");
            if (speaking) {
                tip = _TRA("Pause Reading");
            } else if (PdfPageAudioCanContinueInTab(tab) ||
                       (!PdfPageAudioVisiblePageHas(tab) &&
                        (CanContinueReadAloud(tab) || MediaOverlayHasSessionInTab(tab)))) {
                tip = _TRA("Continue Reading");
            }
            TBBUTTONINFOW tbi{};
            tbi.cbSize = sizeof(tbi);
            tbi.dwMask = TBIF_BYINDEX | TBIF_TEXT;
            tbi.pszText = (WCHAR*)ToWStrTemp(tip);
            SendMessageW(hwnd, TB_SETBUTTONINFO, i, (LPARAM)&tbi);
        }
    }

    if (setButtonsVisibility) {
        // Hidden groups must not leave multiple separator slots between the
        // remaining buttons. Recompute from button visibility on every tab switch.
        int separator = -1;
        bool hasButton = false;
        for (int i = 0; i < n; i++) {
            auto& tb = GetToolbarButtonInfoByIdx(i);
            if (tb.cmdId == 0 && SkipBuiltInButton(tb)) {
                UpdateToolbarButtonStateByIdx(hwnd, i, true, TBSTATE_HIDDEN);
                if (hasButton && separator < 0) {
                    separator = i;
                }
                continue;
            }
            TBBUTTON button{};
            if (!SendMessageW(hwnd, TB_GETBUTTON, i, (LPARAM)&button) || (button.fsState & TBSTATE_HIDDEN)) {
                continue;
            }
            if (separator >= 0) {
                UpdateToolbarButtonStateByIdx(hwnd, separator, false, TBSTATE_HIDDEN);
                separator = -1;
            }
            hasButton = true;
        }
        SendMessageW(hwnd, TB_AUTOSIZE, 0, 0);
    }

    // reposition the floating find bar over the search icon (and hide it if the
    // current document doesn't support find) when toolbar buttons change
    if (setButtonsVisibility) {
        UpdateToolbarFindText(win);
    }

    // update dirty (unsaved annotations) flag and tooltip on each tab
    if (!pageChangeOnly && win->tabsCtrl) {
        int nTabs = win->TabCount();
        for (int i = 0; i < nTabs; i++) {
            WindowTab* tab = win->GetTab(i);
            bool dirty = TabHasUnsavedAnnotations(tab);
            // update tooltip before SetTabDirty (which rebuilds tooltips via LayoutTabs)
            TabInfo* ti = win->tabsCtrl->GetTab(i);
            if (ti && tab && tab->filePath) {
                const char* path = tab->filePath;
                if (dirty) {
                    TempStr tooltip = str::JoinTemp(path, " ", _TRA("(unsaved annotations)"));
                    str::ReplaceWithCopy(&ti->tooltip, tooltip);
                } else {
                    str::ReplaceWithCopy(&ti->tooltip, path);
                }
            }
            win->tabsCtrl->SetTabDirty(i, dirty);
        }
    }
}

void SetToolbarButtonEnableState(MainWindow* win, int cmdId, bool isEnabled) {
    int buttons[4];
    int n = GetToolbarButtonsByID(cmdId, buttons);
    if (n == 0) return;
    for (int i = 0; i < n; i++) {
        int idx = buttons[i];
        UpdateToolbarButtonStateByIdx(win->hwndToolbar, idx, isEnabled, TBSTATE_ENABLED);
    }
}
FullscreenToolbarMode GetFullscreenToolbarMode() {
    const char* mode = gGlobalPrefs ? gGlobalPrefs->fullscreenToolbarMode : nullptr;
    if (str::EqI(mode, "Always")) {
        return FullscreenToolbarMode::Always;
    }
    if (str::EqI(mode, "Never")) {
        return FullscreenToolbarMode::Never;
    }
    return FullscreenToolbarMode::AutoHide;
}

static bool FullscreenToolbarAutoHideActive(MainWindow* win) {
    return win && win->hwndFrame && win->isFullScreen && !win->presentation && gGlobalPrefs &&
           gGlobalPrefs->showToolbar && !win->isToolbarVisible &&
           GetFullscreenToolbarMode() == FullscreenToolbarMode::AutoHide;
}

static int FullscreenMenuStripDy(MainWindow* win) {
    if (!IsShowingMenuBarRebar(win) || !win->hwndMenuReBar || !IsWindowVisible(win->hwndMenuReBar)) {
        return 0;
    }
    return (int)SendMessageW(win->hwndMenuReBar, RB_GETBARHEIGHT, 0, 0) + 1;
}

// Screen top of this window's monitor. DIP so the strip stays usable at high DPI.
static bool CursorInFullscreenToolbarHotZone(MainWindow* win) {
    POINT pt{};
    if (!GetCursorPos(&pt)) {
        return false;
    }
    HMONITOR mon = MonitorFromWindow(win->hwndFrame, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfoW(mon, &mi)) {
        return false;
    }
    int hot = DpiScale(win->hwndFrame, 5);
    if (hot < 1) {
        hot = 1;
    }
    if (pt.y < mi.rcMonitor.top || pt.y >= mi.rcMonitor.top + hot || pt.x < mi.rcMonitor.left ||
        pt.x >= mi.rcMonitor.right) {
        return false;
    }
    // The sidebar header shares the screen top. Its tab buttons are not a toolbar trigger.
    if (win->tocVisible && win->hwndTocBox && IsWindowVisible(win->hwndTocBox)) {
        RECT side{};
        if (GetWindowRect(win->hwndTocBox, &side) && pt.x >= side.left && pt.x < side.right) {
            return false;
        }
    }
    return true;
}

static bool CursorOverFullscreenToolbar(MainWindow* win) {
    if (!win->hwndReBar || !IsWindowVisible(win->hwndReBar)) {
        return false;
    }
    POINT pt{};
    if (!GetCursorPos(&pt)) {
        return false;
    }
    RECT rc{};
    if (GetWindowRect(win->hwndReBar, &rc) && PtInRect(&rc, pt)) {
        return true;
    }
    HWND hit = WindowFromPoint(pt);
    return hit == win->hwndReBar || (hit && IsChild(win->hwndReBar, hit));
}

static void SyncChmSurfaceAfterFullscreenToolbar(MainWindow* win) {
    if (win && win->AsChm()) {
        win->AsChm()->SyncSurface();
    }
}

static bool HwndBelongsToFullscreenToolbar(MainWindow* win, HWND hwnd) {
    for (HWND h = hwnd; h;) {
        if (h == win->hwndReBar || h == win->hwndToolbar || h == win->hwndFindEdit || h == win->hwndPageEdit) {
            return true;
        }
        char cls[32]{};
        if (GetClassNameA(h, cls, dimof(cls)) && str::EqI(cls, "ComboLBox")) {
            return true;
        }
        HWND parent = GetParent(h);
        if (!parent || parent == h) {
            break;
        }
        h = parent;
    }
    return false;
}

// Edits, combo lists, and open menus keep the overlay up after the pointer leaves.
static bool FullscreenToolbarInteractionPinned(MainWindow* win) {
    GUITHREADINFO info{sizeof(info)};
    if (GetGUIThreadInfo(GetCurrentThreadId(), &info)) {
        if (info.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE)) {
            return true;
        }
    }
    HWND focus = GetFocus();
    if (focus && HwndBelongsToFullscreenToolbar(win, focus)) {
        return true;
    }
    HWND captured = GetCapture();
    return captured && HwndBelongsToFullscreenToolbar(win, captured);
}

static void HideFullscreenToolbarPopup(MainWindow* win) {
    if (!win || !win->fullscreenToolbarOverlay) {
        return;
    }
    win->fullscreenToolbarOverlay = false;
    win->fullscreenToolbarOutsideTick = 0;
    // The reserved toolbar is the real one. Only the overlay is hidden this way.
    if (win->hwndReBar && !win->isToolbarVisible) {
        ShowWindow(win->hwndReBar, SW_HIDE);
    }
    // The bar no longer covers the page. Put banners back at the top.
    if (win->hwndCanvas) {
        RelayoutNotifications(win->hwndCanvas);
    }
    if (win->hwndFrame) {
        RelayoutNotifications(win->hwndFrame);
    }
    SyncChmSurfaceAfterFullscreenToolbar(win);
}

void FullscreenToolbarHideOverlay(MainWindow* win) {
    if (!win) {
        return;
    }
    if (win->hwndFrame) {
        KillTimer(win->hwndFrame, kFullscreenToolbarTimerId);
    }
    win->fullscreenToolbarOutsideTick = 0;
    HideFullscreenToolbarPopup(win);
}

int FullscreenToolbarClipBottom(HWND hwndFrame) {
    MainWindow* win = FindMainWindowByHwnd(hwndFrame);
    if (!win || !win->isFullScreen || win->presentation) {
        return 0;
    }
    int bottom = 0;
    auto consider = [&](HWND hwnd) {
        if (!hwnd || !IsWindowVisible(hwnd)) {
            return;
        }
        RECT rc{};
        if (GetWindowRect(hwnd, &rc) && rc.bottom > bottom) {
            bottom = rc.bottom;
        }
    };
    consider(win->hwndMenuReBar);
    if (win->fullscreenToolbarOverlay || win->isToolbarVisible) {
        consider(win->hwndReBar);
    }
    return bottom;
}

void SyncFullscreenToolbarOverlay(MainWindow* win) {
    if (!win || !win->fullscreenToolbarOverlay || !win->hwndReBar || !win->hwndFrame) {
        return;
    }
    if (!win->isFullScreen || win->presentation || win->isToolbarVisible) {
        return;
    }
    Rect rc = ClientRect(win->hwndFrame);
    int y = FullscreenMenuStripDy(win);
    int barDy = (int)SendMessageW(win->hwndReBar, RB_GETBARHEIGHT, 0, 0);
    if (barDy <= 0) {
        barDy = WindowRect(win->hwndReBar).dy;
    }
    if (barDy <= 0) {
        barDy = DpiScale(win->hwndFrame, 28);
    }
    // Child z-order only. Raising the frame flashes the taskbar.
    SetWindowPos(win->hwndReBar, HWND_TOP, rc.x, y, rc.dx, barDy, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    // Banners sit on the canvas, under this overlay. Drop them below the bar.
    if (win->hwndCanvas) {
        RelayoutNotifications(win->hwndCanvas);
    }
    if (win->hwndFrame) {
        RelayoutNotifications(win->hwndFrame);
    }
    SyncChmSurfaceAfterFullscreenToolbar(win);
}

static void ShowFullscreenToolbarOverlay(MainWindow* win) {
    bool wasShown = win->fullscreenToolbarOverlay && IsWindowVisible(win->hwndReBar);
    win->fullscreenToolbarOverlay = true;
    win->fullscreenToolbarOutsideTick = 0;
    if (!wasShown) {
        SyncFullscreenToolbarOverlay(win);
        SetTimer(win->hwndFrame, kFullscreenToolbarTimerId, 100, nullptr);
    }
}

void FullscreenToolbarOnMouse(HWND hwnd) {
    MainWindow* win = FindMainWindowByHwnd(hwnd);
    if (!FullscreenToolbarAutoHideActive(win)) {
        return;
    }
    if (CursorInFullscreenToolbarHotZone(win)) {
        ShowFullscreenToolbarOverlay(win);
        return;
    }
    if (!win->fullscreenToolbarOverlay) {
        return;
    }
    if (CursorOverFullscreenToolbar(win) || FullscreenToolbarInteractionPinned(win)) {
        win->fullscreenToolbarOutsideTick = 0;
        return;
    }
    if (win->fullscreenToolbarOutsideTick == 0) {
        DWORD now = GetTickCount();
        win->fullscreenToolbarOutsideTick = now ? now : 1;
        SetTimer(win->hwndFrame, kFullscreenToolbarTimerId, 100, nullptr);
    }
}

void FullscreenToolbarOnTimer(MainWindow* win) {
    if (!win) {
        return;
    }
    if (!FullscreenToolbarAutoHideActive(win)) {
        FullscreenToolbarHideOverlay(win);
        return;
    }
    // Keep the 100 ms poll alive. Another SetTimer on this id used to replace it
    // with a longer period, and a CHM page never delivers the canvas mouse move
    // that would otherwise show the overlay.
    SetTimer(win->hwndFrame, kFullscreenToolbarTimerId, 100, nullptr);
    // Keep polling after a hide so the top edge still works over the menu bar.
    if (CursorInFullscreenToolbarHotZone(win)) {
        ShowFullscreenToolbarOverlay(win);
        return;
    }
    if (!win->fullscreenToolbarOverlay) {
        return;
    }
    if (CursorOverFullscreenToolbar(win) || FullscreenToolbarInteractionPinned(win)) {
        win->fullscreenToolbarOutsideTick = 0;
        return;
    }
    DWORD now = GetTickCount();
    if (win->fullscreenToolbarOutsideTick == 0) {
        win->fullscreenToolbarOutsideTick = now ? now : 1;
        return;
    }
    if (now - win->fullscreenToolbarOutsideTick >= 500) {
        HideFullscreenToolbarPopup(win);
    }
}

void ApplyFullscreenToolbarMode(MainWindow* win) {
    if (!win || !win->hwndFrame || win->presentation || !win->isFullScreen) {
        return;
    }
    bool reserve = ShouldShowToolbar(win);
    if (win->isToolbarVisible != reserve) {
        FullscreenToolbarHideOverlay(win);
        win->isToolbarVisible = reserve;
        if (!reserve && (HwndIsFocused(win->hwndFindEdit) || HwndIsFocused(win->hwndPageEdit))) {
            HwndSetFocus(win->hwndFrame);
        }
        RelayoutWindow(win);
    } else if (!gGlobalPrefs->showToolbar || GetFullscreenToolbarMode() != FullscreenToolbarMode::AutoHide) {
        FullscreenToolbarHideOverlay(win);
    }
    if (FullscreenToolbarAutoHideActive(win)) {
        SetTimer(win->hwndFrame, kFullscreenToolbarTimerId, 100, nullptr);
    }
}

bool ShouldShowToolbar(MainWindow* win) {
    if (!gGlobalPrefs->showToolbar) {
        return false;
    }
    if (win->presentation) {
        return false;
    }
    if (win->isFullScreen) {
        // Auto-hide and Never do not reserve a band. The overlay is separate.
        return GetFullscreenToolbarMode() == FullscreenToolbarMode::Always;
    }
    // hide toolbar on about/home page when not using tabs
    if (!SettingsUseTabs() && win->IsCurrentTabAbout()) {
        return false;
    }
    return true;
}

void ShowOrHideToolbar(MainWindow* win) {
    if (win->isFullScreen && !win->presentation) {
        ApplyFullscreenToolbarMode(win);
        return;
    }
    if (win->fullscreenToolbarOverlay) {
        FullscreenToolbarHideOverlay(win);
    }
    bool show = ShouldShowToolbar(win);
    if (show == win->isToolbarVisible) {
        return;
    }
    win->isToolbarVisible = show;
    if (!show) {
        // Move the focus out of the toolbar
        if (HwndIsFocused(win->hwndFindEdit) || HwndIsFocused(win->hwndPageEdit)) {
            HwndSetFocus(win->hwndFrame);
        }
    }
    RelayoutWindow(win);
}

void UpdateFindbox(MainWindow* win) {
    // remove SS_WHITERECT so WM_CTLCOLORSTATIC controls the background color
    SetWindowStyle(win->hwndFindBg, SS_WHITERECT, false);
    SetWindowStyle(win->hwndPageBg, SS_WHITERECT, false);

    InvalidateRect(win->hwndToolbar, nullptr, TRUE);
    if (IsWindowVisible(win->hwndFrame)) {
        UpdateWindow(win->hwndToolbar);
    }

    auto cursorId = win->IsDocLoaded() ? IDC_IBEAM : IDC_ARROW;
    SetClassLongPtrW(win->hwndFindEdit, GCLP_HCURSOR, (LONG_PTR)GetCachedCursor(cursorId));
    if (!win->IsDocLoaded()) {
        // avoid focus on Find box
        HideCaret(nullptr);
    } else {
        ShowCaret(nullptr);
    }
}

static void ConfigureToolbarColors(HWND hwndToolbar) {
    if (!hwndToolbar) {
        return;
    }
    // disable themed toolbar rendering so NM_CUSTOMDRAW can override button highlights
    SetWindowTheme(hwndToolbar, L"", L"");
    // hide BTNS_SEP vertical rules by making groove colors match chrome background
    COLORREF bgCol = ThemeChromeBackgroundColor();
    COLORSCHEME cs{};
    cs.dwSize = sizeof(COLORSCHEME);
    cs.clrBtnHighlight = bgCol;
    cs.clrBtnShadow = bgCol;
    SendMessageW(hwndToolbar, TB_SETCOLORSCHEME, 0, (LPARAM)&cs);
    ThemeTooltip((HWND)SendMessageW(hwndToolbar, TB_GETTOOLTIPS, 0, 0));
}

static bool IsToolbarSeparatorAtIndex(HWND hwnd, int idx, TBBUTTON* outTb) {
    if (idx < 0) {
        return false;
    }
    TBBUTTON tb{};
    if (!SendMessageW(hwnd, TB_GETBUTTON, idx, (LPARAM)&tb)) {
        return false;
    }
    if ((tb.fsStyle & BTNS_SEP) == 0) {
        return false;
    }
    if (outTb) {
        *outTb = tb;
    }
    return true;
}

static COLORREF ToolbarButtonFillColor(COLORREF bgCol, bool isChecked, bool isSelected, bool isHot) {
    if (isChecked || (isSelected && ThemeUsesDarkChrome())) {
        if (ThemeUsesBlackChrome()) {
            return AccentColor(bgCol, 20, 42);
        }
        if (ThemeUsesDarkChrome()) {
            return AccentColor(bgCol, 8, 32);
        }
        return AccentColor(bgCol, 24);
    }
    if (isHot) {
        if (ThemeUsesBlackChrome()) {
            return AccentColor(bgCol, 12, 28);
        }
        if (ThemeUsesDarkChrome()) {
            return AccentColor(bgCol, 6, 14);
        }
        return AccentColor(bgCol, -10);
    }
    return bgCol;
}

static void AddToolbarRoundRectPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    if (r * 2.f > w) {
        r = w * 0.5f;
    }
    if (r * 2.f > h) {
        r = h * 0.5f;
    }
    float d = r * 2.f;
    path.AddArc(x, y, d, d, 180.f, 90.f);
    path.AddArc(x + w - d, y, d, d, 270.f, 90.f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.f, 90.f);
    path.AddArc(x, y + h - d, d, d, 90.f, 90.f);
    path.CloseFigure();
}

static Gdiplus::Color ToolbarArgb(COLORREF col, BYTE alpha) {
    return Gdiplus::Color(alpha, GetRValue(col), GetGValue(col), GetBValue(col));
}

// Icon / Active well content box. Dropdown chevrons stay outside this rect.
static RECT ToolbarButtonIconSlot(HWND hwnd, const RECT& itemRc, bool isDropdown) {
    RECT rc = itemRc;
    if (isDropdown) {
        rc.right = std::max(rc.left + 4, rc.right - DpiScale(hwnd, 13));
    }
    return rc;
}

static RECT ToolbarButtonWellRect(HWND hwnd, RECT slotRc) {
    int insetX = DpiScale(hwnd, 2);
    int insetY = DpiScale(hwnd, 2);
    slotRc.left += insetX;
    slotRc.right -= insetX;
    slotRc.top += insetY;
    slotRc.bottom -= insetY;
    return slotRc;
}

// Rounded, inset wells so adjacent Active buttons stay visually separate.
// Persistent Active gets a soft drop shadow; hover/press are flatter.
static void PaintToolbarButtonWell(HDC hdc, HWND hwnd, const RECT& itemRc, const RECT& wellRc, COLORREF bgCol,
                                   COLORREF fillCol, bool withShadow) {
    HBRUSH bgBr = CreateSolidBrush(bgCol);
    FillRect(hdc, &itemRc, bgBr);
    DeleteObject(bgBr);
    if (fillCol == bgCol) {
        return;
    }

    float w = (float)(wellRc.right - wellRc.left);
    float h = (float)(wellRc.bottom - wellRc.top);
    if (w < 4.f || h < 4.f) {
        return;
    }

    float x = (float)wellRc.left;
    float y = (float)wellRc.top;
    float radius = (float)DpiScale(hwnd, 5);

    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

    // Concentric soft halo (not a directional drop).
    if (withShadow) {
        float halo = (float)DpiScale(hwnd, 1);
        Gdiplus::GraphicsPath outer;
        AddToolbarRoundRectPath(outer, x - halo, y - halo, w + halo * 2.f, h + halo * 2.f, radius + halo);
        BYTE shadowA = ThemeUsesDarkChrome() ? (BYTE)40 : (BYTE)20;
        Gdiplus::SolidBrush sh(ToolbarArgb(RGB(0, 0, 0), shadowA));
        g.FillPath(&sh, &outer);
    }

    Gdiplus::GraphicsPath path;
    AddToolbarRoundRectPath(path, x, y, w, h, radius);
    Gdiplus::SolidBrush br(ToolbarArgb(fillCol, 255));
    g.FillPath(&br, &path);

    if (withShadow) {
        BYTE ringA = ThemeUsesDarkChrome() ? (BYTE)40 : (BYTE)22;
        COLORREF ringCol = ThemeUsesDarkChrome() ? RGB(255, 255, 255) : RGB(48, 44, 36);
        Gdiplus::Pen ring(ToolbarArgb(ringCol, ringA), 1.f);
        g.DrawPath(&ring, &path);
    }
}

[[maybe_unused]] static int FindBeforeFindSeparatorIdx() {
    for (int i = 1; i < kButtonsCount; i++) {
        if (gToolbarButtons[i].cmdId != CmdFindFirst) {
            continue;
        }
        const ToolbarButtonInfo& prev = gToolbarButtons[i - 1];
        if (SkipBuiltInButton(prev) && prev.cmdId == 0) {
            return i - 1;
        }
    }
    return -1;
}

static bool IsToolbarButtonHidden(HWND hwnd, int idx) {
    TBBUTTONINFOW bi{};
    bi.cbSize = sizeof(bi);
    bi.dwMask = TBIF_BYINDEX | TBIF_STATE;
    SendMessageW(hwnd, TB_GETBUTTONINFOW, idx, (LPARAM)&bi);
    return (bi.fsState & TBSTATE_HIDDEN) != 0;
}

static bool GetVisibleNeighborItemRect(HWND hwnd, int startIdx, int delta, RECT* rc) {
    int count = (int)SendMessageW(hwnd, TB_BUTTONCOUNT, 0, 0);
    for (int j = startIdx; j >= 0 && j < count; j += delta) {
        if (IsToolbarButtonHidden(hwnd, j)) {
            continue;
        }
        if (SendMessageW(hwnd, TB_GETITEMRECT, j, (LPARAM)rc)) {
            return true;
        }
    }
    return false;
}

[[maybe_unused]] static bool GetToolbarSeparatorLineRect(HWND hwnd, int sepIdx, RECT* outRc) {
    RECT rcSep{};
    if (SendMessageW(hwnd, TB_GETITEMRECT, sepIdx, (LPARAM)&rcSep)) {
        int width = rcSep.right - rcSep.left;
        if (width > 0) {
            *outRc = rcSep;
            return true;
        }
    }
    RECT rcPrev{}, rcNext{};
    if (!GetVisibleNeighborItemRect(hwnd, sepIdx - 1, -1, &rcPrev)) {
        return false;
    }
    if (!GetVisibleNeighborItemRect(hwnd, sepIdx + 1, 1, &rcNext)) {
        return false;
    }
    int x = (rcPrev.right + rcNext.left) / 2;
    outRc->left = x;
    outRc->right = x + 1;
    outRc->top = rcPrev.top;
    outRc->bottom = rcPrev.bottom;
    return true;
}

static bool ToolbarArrowHovered(HWND toolbar, const RECT& item) {
    POINT pt{};
    GetCursorPos(&pt);
    ScreenToClient(toolbar, &pt);
    RECT arrow = item;
    arrow.left = std::max(arrow.left, arrow.right - DpiScale(toolbar, 13));
    return PtInRect(&arrow, pt) != 0;
}

// suppress default white/light-blue pressed and checked fills; use theme colors instead
LRESULT PrepaintFlatToolbarItem(NMTBCUSTOMDRAW* custDraw, COLORREF bgCol) {
    UINT itemState = custDraw->nmcd.uItemState;
    COLORREF txtCol = ThemeWindowTextColor();
    if (itemState & CDIS_DISABLED) {
        txtCol = ThemeWindowTextDisabledColor();
    }
    custDraw->clrText = txtCol;
    custDraw->clrTextHighlight = txtCol;
    custDraw->clrBtnFace = bgCol;
    custDraw->clrBtnHighlight = bgCol;
    custDraw->clrHighlightHotTrack = bgCol;
    custDraw->nStringBkMode = TRANSPARENT;
    custDraw->nHLStringBkMode = TRANSPARENT;

    bool isSelected = (itemState & CDIS_SELECTED) != 0;
    bool isHot = (itemState & CDIS_HOT) != 0;

    custDraw->nmcd.uItemState &= ~(CDIS_CHECKED | CDIS_SELECTED);

    HWND hwndToolbar = custDraw->nmcd.hdr.hwndFrom;
    int idx = (int)custDraw->nmcd.dwItemSpec;
    TBBUTTONINFOW tbi{};
    tbi.cbSize = sizeof(tbi);
    tbi.dwMask = TBIF_STATE | TBIF_STYLE;
    SendMessageW(hwndToolbar, TB_GETBUTTONINFOW, idx, (LPARAM)&tbi);
    bool isChecked = (tbi.fsState & TBSTATE_CHECKED) != 0;
    bool isDropdown = (tbi.fsStyle & BTNS_DROPDOWN) != 0;
    if (isDropdown && ToolbarArrowHovered(hwndToolbar, custDraw->nmcd.rc)) {
        isHot = false;
        isSelected = false;
    }

    // The theme button already switches sun/moon. A resting moon is not a
    // checked well, so it gets neither the fill nor the halo.
    bool themeMoon = (int)custDraw->nmcd.dwItemSpec == CmdToggleLightDarkTheme && isChecked;
    COLORREF fillCol = ToolbarButtonFillColor(bgCol, isChecked && !themeMoon, isSelected, isHot);
    RECT itemRc = custDraw->nmcd.rc;
    // Well / hover wash sits in the icon slot only for split buttons.
    RECT slotRc = ToolbarButtonIconSlot(hwndToolbar, itemRc, isDropdown && fillCol != bgCol);
    RECT wellRc = ToolbarButtonWellRect(hwndToolbar, slotRc);

    bool withShadow = (isChecked || isSelected) && fillCol != bgCol && !themeMoon;
    PaintToolbarButtonWell(custDraw->nmcd.hdc, hwndToolbar, itemRc, wellRc, bgCol, fillCol, withShadow);

    return TBCDRF_USECDCOLORS | TBCDRF_NOBACKGROUND | TBCDRF_NOEDGES | TBCDRF_NOOFFSET;
}

static LRESULT PrepaintToolbarItem(NMTBCUSTOMDRAW* custDraw) {
    // Skip the imagelist blit — we center the SVG in the well in post-paint.
    return PrepaintFlatToolbarItem(custDraw, ThemeChromeBackgroundColor()) | CDRF_NOTIFYPOSTPAINT | CDRF_SKIPDEFAULT;
}

// Draw cached glyphs centered in the same slot/well the Active chrome uses.
static void PostpaintToolbarButtonIcon(NMTBCUSTOMDRAW* draw) {
    HWND toolbar = draw->nmcd.hdr.hwndFrom;
    int cmdId = (int)draw->nmcd.dwItemSpec;
    TBBUTTONINFOW info{};
    info.cbSize = sizeof(info);
    info.dwMask = TBIF_STATE | TBIF_STYLE | TBIF_IMAGE;
    if (SendMessageW(toolbar, TB_GETBUTTONINFOW, cmdId, (LPARAM)&info) < 0) {
        return;
    }
    if (info.iImage < 0 || info.iImage >= (int)TbIcon::kMax) {
        return;
    }

    HIMAGELIST himl = (HIMAGELIST)SendMessageW(toolbar, TB_GETIMAGELIST, 0, 0);
    int iconDx = 0, iconDy = 0;
    if (himl) {
        ImageList_GetIconSize(himl, &iconDx, &iconDy);
    }
    if (iconDx <= 0 || iconDy <= 0) {
        return;
    }

    bool enabled = (info.fsState & TBSTATE_ENABLED) != 0;
    bool checked = (info.fsState & TBSTATE_CHECKED) != 0;
    bool pressed = (info.fsState & TBSTATE_PRESSED) != 0;
    bool hot = (draw->nmcd.uItemState & CDIS_HOT) != 0;
    if (!hot) {
        POINT pt{};
        GetCursorPos(&pt);
        ScreenToClient(toolbar, &pt);
        if (PtInRect(&draw->nmcd.rc, pt)) {
            hot = true;
        }
    }

    COLORREF bgCol = ThemeChromeBackgroundColor();
    bool themeMoon = cmdId == CmdToggleLightDarkTheme && checked;
    COLORREF fillCol = ToolbarButtonFillColor(bgCol, checked && !themeMoon, pressed, hot);
    bool isDropdown = (info.fsStyle & BTNS_DROPDOWN) != 0;
    if (isDropdown && ToolbarArrowHovered(toolbar, draw->nmcd.rc)) {
        hot = false;
        pressed = false;
        fillCol = ToolbarButtonFillColor(bgCol, checked && !themeMoon, pressed, hot);
    }
    // Always keep the glyph in the icon half of a split button.
    RECT slotRc = ToolbarButtonIconSlot(toolbar, draw->nmcd.rc, isDropdown);
    RECT centerRc = (fillCol != bgCol) ? ToolbarButtonWellRect(toolbar, slotRc) : slotRc;

    int x = centerRc.left + (RectDx(centerRc) - iconDx) / 2;
    int y = centerRc.top + (RectDy(centerRc) - iconDy) / 2;
    // SVG parsing and rasterization belong in SetToolbarIconsImageList, not WM_PAINT.
    if (!enabled) {
        himl = (HIMAGELIST)SendMessageW(toolbar, TB_GETDISABLEDIMAGELIST, 0, 0);
    }
    if (himl) {
        ImageList_Draw(himl, info.iImage, draw->nmcd.hdc, x, y, ILD_TRANSPARENT);
    }
}

static void PostpaintToolbarDropdown(NMTBCUSTOMDRAW* draw) {
    HWND toolbar = draw->nmcd.hdr.hwndFrom;
    TBBUTTONINFOW info{};
    info.cbSize = sizeof(info);
    info.dwMask = TBIF_STYLE | TBIF_STATE;
    if (SendMessageW(toolbar, TB_GETBUTTONINFOW, draw->nmcd.dwItemSpec, (LPARAM)&info) < 0 ||
        !(info.fsStyle & BTNS_DROPDOWN))
        return;
    RECT arrow = draw->nmcd.rc;
    arrow.left = std::max(arrow.left, arrow.right - DpiScale(toolbar, 13));
    COLORREF bg = ThemeChromeBackgroundColor();
    HBRUSH brush = CreateSolidBrush(bg);
    // The native split-button bevel can extend just left of the arrow gutter.
    RECT cover = arrow;
    cover.left = std::max(draw->nmcd.rc.left, cover.left - DpiScale(toolbar, 2));
    FillRect(draw->nmcd.hdc, &cover, brush);
    DeleteObject(brush);
    COLORREF ink = (info.fsState & TBSTATE_ENABLED) ? ThemeWindowTextColor() : ThemeWindowTextDisabledColor();
    Gdiplus::Graphics graphics(draw->nmcd.hdc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    bool hot = (info.fsState & TBSTATE_ENABLED) && ToolbarArrowHovered(toolbar, draw->nmcd.rc);
    Gdiplus::Pen pen(Gdiplus::Color(hot ? 255 : 165, GetRValue(ink), GetGValue(ink), GetBValue(ink)),
                     (hot ? 1.2f : 1.f) * DpiGet(toolbar) / 96.f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    float x = (arrow.left + arrow.right) / 2.f;
    float y = (arrow.top + arrow.bottom) / 2.f;
    float half = 3.f * DpiGet(toolbar) / 96.f;
    graphics.DrawLine(&pen, x - half, y - half / 2.f, x, y + half / 2.f);
    graphics.DrawLine(&pen, x, y + half / 2.f, x + half, y - half / 2.f);
}

static LRESULT PrepaintToolbarSeparatorItem(NMTBCUSTOMDRAW* custDraw) {
    COLORREF bgCol = ThemeChromeBackgroundColor();
    HBRUSH br = CreateSolidBrush(bgCol);
    FillRect(custDraw->nmcd.hdc, &custDraw->nmcd.rc, br);
    DeleteObject(br);

    custDraw->hpenLines = (HPEN)GetStockObject(NULL_PEN);
    custDraw->hbrLines = (HBRUSH)GetStockObject(NULL_BRUSH);
    custDraw->clrBtnFace = bgCol;
    custDraw->clrBtnHighlight = bgCol;

    return TBCDRF_USECDCOLORS | TBCDRF_NOBACKGROUND | TBCDRF_NOEDGES | CDRF_SKIPDEFAULT | CDRF_NOTIFYPOSTPAINT;
}

static bool IsToolbarGroupSeparator(HWND hwnd, int idx) {
    TBBUTTON tb{};
    if (!IsToolbarSeparatorAtIndex(hwnd, idx, &tb)) {
        return false;
    }
    return tb.idCommand == 0;
}

// Draw only the first separator between two visible buttons, so a hidden
// group (annotations off, for example) does not leave a double line.
static bool ShouldDrawToolbarGroupSeparator(HWND hwnd, int idx) {
    if (!IsToolbarGroupSeparator(hwnd, idx) || IsToolbarButtonHidden(hwnd, idx)) {
        return false;
    }
    auto nearest = [&](int start, int delta) -> int {
        int count = (int)SendMessageW(hwnd, TB_BUTTONCOUNT, 0, 0);
        for (int j = start; j >= 0 && j < count; j += delta) {
            if (IsToolbarButtonHidden(hwnd, j) || IsToolbarGroupSeparator(hwnd, j)) {
                continue;
            }
            return j;
        }
        return -1;
    };
    int left = nearest(idx - 1, -1);
    int right = nearest(idx + 1, 1);
    if (left < 0 || right < 0) {
        return false;
    }
    for (int j = left + 1; j < idx; j++) {
        if (IsToolbarGroupSeparator(hwnd, j) && !IsToolbarButtonHidden(hwnd, j)) {
            return false;
        }
    }
    return true;
}

static void DrawToolbarGroupSeparatorLine(HWND hwnd, HDC hdc, const RECT& rc) {
    int h = rc.bottom - rc.top;
    int w = rc.right - rc.left;
    if (h < 6 || w < 1) {
        return;
    }
    // A fixed 9 DIP inset was taller than the icon row, so the line was skipped.
    int inset = h / 5;
    if (inset < 2) {
        inset = 2;
    }
    if (inset * 2 > h - 4) {
        inset = 2;
    }
    int y1 = rc.top + inset;
    int y2 = rc.bottom - inset;
    int x = rc.left + w / 2;
    int thick = DpiScale(hwnd, 1);
    if (thick < 1) {
        thick = 1;
    }
    COLORREF bgCol = ThemeChromeBackgroundColor();
    HPEN pen = CreatePen(PS_SOLID, thick, AccentColor(bgCol, 64));
    HGDIOBJ old = SelectObject(hdc, pen);
    MoveToEx(hdc, x, y1, nullptr);
    LineTo(hdc, x, y2);
    SelectObject(hdc, old);
    DeleteObject(pen);
}

static void DrawToolbarGroupSeparator(HWND hwnd, HDC hdc, const RECT& rc) {
    COLORREF bgCol = ThemeChromeBackgroundColor();
    HBRUSH br = CreateSolidBrush(bgCol);
    FillRect(hdc, &rc, br);
    DeleteObject(br);
    DrawToolbarGroupSeparatorLine(hwnd, hdc, rc);
}

// Drawn after the toolbar's own paint. Custom-draw fills the slot with the
// chrome color and the system groove can land on top of an earlier line.
static void PaintToolbarGroupSeparatorLines(HWND hwnd, HDC hdc) {
    int count = (int)SendMessageW(hwnd, TB_BUTTONCOUNT, 0, 0);
    for (int i = 0; i < count; i++) {
        if (!ShouldDrawToolbarGroupSeparator(hwnd, i)) {
            continue;
        }
        RECT rc{};
        if (!SendMessageW(hwnd, TB_GETITEMRECT, i, (LPARAM)&rc)) {
            continue;
        }
        DrawToolbarGroupSeparatorLine(hwnd, hdc, rc);
    }
}

static void PostpaintToolbarSeparatorItem(NMTBCUSTOMDRAW* custDraw) {
    HWND hwnd = custDraw->nmcd.hdr.hwndFrom;
    int idx = (int)custDraw->nmcd.dwItemSpec;
    if (ShouldDrawToolbarGroupSeparator(hwnd, idx)) {
        DrawToolbarGroupSeparator(hwnd, custDraw->nmcd.hdc, custDraw->nmcd.rc);
        return;
    }
    // light mode still draws BTNS_SEP grooves after ITEMPREPAINT; overpaint in POSTPAINT
    COLORREF bgCol = ThemeChromeBackgroundColor();
    HBRUSH br = CreateSolidBrush(bgCol);
    FillRect(custDraw->nmcd.hdc, &custDraw->nmcd.rc, br);
    DeleteObject(br);
}

static void PaintToolbarSeparatorBackgrounds(HWND hwnd, HDC hdc) {
    int count = (int)SendMessageW(hwnd, TB_BUTTONCOUNT, 0, 0);
    if (count <= 0) {
        return;
    }
    COLORREF bgCol = ThemeChromeBackgroundColor();
    HBRUSH br = CreateSolidBrush(bgCol);
    for (int i = 0; i < count; i++) {
        if (!IsToolbarSeparatorAtIndex(hwnd, i, nullptr)) {
            continue;
        }
        RECT rc{};
        if (!SendMessageW(hwnd, TB_GETITEMRECT, i, (LPARAM)&rc)) {
            continue;
        }
        if (ShouldDrawToolbarGroupSeparator(hwnd, i)) {
            DrawToolbarGroupSeparator(hwnd, hdc, rc);
        } else {
            FillRect(hdc, &rc, br);
        }
    }
    DeleteObject(br);
}

static bool IsToolbarSeparatorDrawIndex(MainWindow* win, int idx) {
    if (idx >= 0 && idx < kButtonsCount && SkipBuiltInButton(gToolbarButtons[idx])) {
        return true;
    }
    return IsToolbarSeparatorAtIndex(win->hwndToolbar, idx, nullptr);
}

constexpr UINT_PTR kToolbarNotifySubclassId = 1;

// installed after darkmodelib so toolbar NM_CUSTOMDRAW uses theme colors, not white press chrome
static LRESULT CALLBACK ToolbarNotifyWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass,
                                             DWORD_PTR dwRefData) {
    if (uMsg == WM_COMMAND && LOWORD(wParam) == ToolbarMoreId) {
        ShowToolbarOverflow(FindMainWindowByHwnd(hWnd));
        return 0;
    }
    if (WM_NOTIFY == uMsg) {
        NMHDR* hdr = (NMHDR*)lParam;
        auto win = FindMainWindowByHwnd(hWnd);
        if (!win && hdr->hwndFrom) {
            win = FindMainWindowByHwnd(hdr->hwndFrom);
        }
        if (win && hdr->code == NM_CUSTOMDRAW && hdr->hwndFrom == win->hwndToolbar) {
            NMTBCUSTOMDRAW* custDraw = (NMTBCUSTOMDRAW*)hdr;
            switch (custDraw->nmcd.dwDrawStage) {
                case CDDS_PREPAINT: {
                    HBRUSH brush = CreateSolidBrush(ThemeChromeBackgroundColor());
                    FillRect(custDraw->nmcd.hdc, &custDraw->nmcd.rc, brush);
                    DeleteObject(brush);
                    return CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
                }
                case CDDS_ITEMPREPAINT: {
                    int idx = (int)custDraw->nmcd.dwItemSpec;
                    if (IsToolbarSeparatorDrawIndex(win, idx)) {
                        return PrepaintToolbarSeparatorItem(custDraw);
                    }
                    TBBUTTONINFOW info{};
                    info.cbSize = sizeof(info);
                    info.dwMask = TBIF_IMAGE;
                    SendMessageW(win->hwndToolbar, TB_GETBUTTONINFOW, custDraw->nmcd.dwItemSpec, (LPARAM)&info);
                    if (info.iImage < 0) {
                        // Text-only custom buttons still need the native text renderer.
                        return PrepaintFlatToolbarItem(custDraw, ThemeChromeBackgroundColor()) | CDRF_NOTIFYPOSTPAINT;
                    }
                    LRESULT result = PrepaintToolbarItem(custDraw);
                    // CDRF_SKIPDEFAULT can suppress ITEMPOSTPAINT; finish our content here.
                    PostpaintToolbarButtonIcon(custDraw);
                    PostpaintToolbarDropdown(custDraw);
                    return result;
                }
                case CDDS_ITEMPOSTPAINT: {
                    int idx = (int)custDraw->nmcd.dwItemSpec;
                    if (IsToolbarSeparatorDrawIndex(win, idx)) {
                        PostpaintToolbarSeparatorItem(custDraw);
                        return CDRF_SKIPDEFAULT;
                    }
                    PostpaintToolbarDropdown(custDraw);
                    // Finish here: darkmodelib would otherwise paint its solid triangle over our chevron.
                    return CDRF_SKIPDEFAULT;
                }
                case CDDS_POSTPAINT:
                    PaintToolbarSeparatorBackgrounds(win->hwndToolbar, custDraw->nmcd.hdc);
                    return CDRF_DODEFAULT;
            }
        }
    }
    if (WM_NCDESTROY == uMsg) {
        RemoveWindowSubclass(hWnd, ToolbarNotifyWndProc, uIdSubclass);
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK ReBarWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass,
                              DWORD_PTR dwRefData) {
    if (WM_ERASEBKGND == uMsg) {
        // Always fill with chrome color. Warm/Light themes have ColorizeControls=false;
        // skipping the fill left a white gap / default rebar edge between menu and toolbar.
        HDC hdc = (HDC)wParam;
        RECT rect;
        GetClientRect(hWnd, &rect);
        COLORREF bgCol = ThemeChromeBackgroundColor();
        SetBkColor(hdc, bgCol);
        auto bgBrush = CreateSolidBrush(bgCol);
        FillRect(hdc, &rect, bgBrush);
        DeleteObject(bgBrush);
        return 1;
    }
    // allow window dragging from empty rebar area (main toolbar)
    if (WM_LBUTTONDOWN == uMsg) {
        auto win = FindMainWindowByHwnd(hWnd);
        if (win && win->tabsInTitlebar) {
            HWND hwndFrame = GetAncestor(hWnd, GA_ROOT);
            ReleaseCapture();
            SendMessageW(hwndFrame, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            return 0;
        }
    }
    if (WM_LBUTTONDBLCLK == uMsg) {
        auto win = FindMainWindowByHwnd(hWnd);
        if (win && win->tabsInTitlebar && !win->presentation) {
            HWND hwndFrame = GetAncestor(hWnd, GA_ROOT);
            OnCaptionDoubleClick(win);
            return 0;
        }
        if (win && win->isFullScreen && !win->presentation) {
            ToggleFullScreen(win, false);
            return 0;
        }
    }
    if (WM_MOUSEMOVE == uMsg) {
        FullscreenToolbarOnMouse(hWnd);
    }
    if (WM_NCDESTROY == uMsg) {
        RemoveWindowSubclass(hWnd, ReBarWndProc, uIdSubclass);
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

// Same border as the search field. The page box only differs in height and width.
static Rect PageFieldBorderRect(const RECT& rc, int* arc) {
    Rect box(rc.left + 2, rc.top + 1, rc.right - rc.left - 4, rc.bottom - rc.top - 2);
    if (box.dx < 4) {
        box.dx = 4;
    }
    if (box.dy < 4) {
        box.dy = 4;
    }
    if (arc) {
        if (*arc > box.dy - 2) {
            *arc = box.dy - 2;
        }
        if (*arc > box.dx - 2) {
            *arc = box.dx - 2;
        }
        if (*arc < 2) {
            *arc = 2;
        }
    }
    return box;
}

static COLORREF ToolbarEditFillColor() {
    return ThemeChromeBackgroundColor();
}

static HBRUSH ToolbarEditFillBrush() {
    static HBRUSH brush = nullptr;
    static COLORREF color = CLR_INVALID;
    COLORREF newColor = ToolbarEditFillColor();
    if (color != newColor) {
        if (brush) {
            DeleteObject(brush);
        }
        brush = CreateSolidBrush(newColor);
        color = newColor;
    }
    return brush;
}

// The edit is a child of the rounded field, same as the search box. Clip it to
// that field's round rect so its square fill does not cover the corners.
static void ClipEditToRoundField(HWND field, HWND edit) {
    if (!field || !edit) {
        return;
    }
    RECT fieldClient{};
    RECT editRc{};
    if (!GetClientRect(field, &fieldClient) || !GetWindowRect(edit, &editRc)) {
        return;
    }
    MapWindowPoints(nullptr, field, (LPPOINT)&editRc, 2);
    int editX = editRc.left;
    int editY = editRc.top;
    int ellipse = DpiScale(field, 8);
    int fieldH = fieldClient.bottom - fieldClient.top;
    if (fieldH > 4 && ellipse > fieldH - 2) {
        ellipse = fieldH - 2;
    }
    HRGN rgn = CreateRoundRectRgn(-editX, -editY, fieldClient.right - editX + 1, fieldClient.bottom - editY + 1,
                                  ellipse, ellipse);
    if (!rgn) {
        return;
    }
    HRGN current = CreateRectRgn(0, 0, 0, 0);
    bool unchanged = current && GetWindowRgn(edit, current) != ERROR && EqualRgn(current, rgn);
    if (current) DeleteObject(current);
    if (unchanged) {
        DeleteObject(rgn);
        return;
    }
    if (!SetWindowRgn(edit, rgn, TRUE)) {
        DeleteObject(rgn);
    }
}

static int PageFieldCorner(HWND hwnd, const RECT& rc) {
    int arc = DpiScale(hwnd, 8);
    int fieldH = rc.bottom - rc.top;
    if (fieldH > 4 && arc > fieldH - 2) {
        arc = fieldH - 2;
    }
    return arc;
}

static void PaintToolbarRoundField(HWND hwnd, HDC hdc) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    COLORREF chrome = ThemeChromeBackgroundColor();
    HBRUSH chromeBr = CreateSolidBrush(chrome);
    FillRect(hdc, &rc, chromeBr);
    DeleteObject(chromeBr);

    int arc = PageFieldCorner(hwnd, rc);
    Rect box = PageFieldBorderRect(rc, &arc);
    FillFloatingPopupRoundedRect(hdc, box, arc, chrome);
}

static void StrokePageFieldBorder(HWND hwnd, HDC hdc, bool focused) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        return;
    }
    COLORREF chrome = ThemeChromeBackgroundColor();
    COLORREF border = AccentColor(chrome, focused ? 72 : 36);
    int arc = PageFieldCorner(hwnd, rc);
    Rect box = PageFieldBorderRect(rc, &arc);
    StrokeFloatingPopupRoundedRect(hdc, box, arc, border);
}

static WNDPROC DefWndProcEditBg = nullptr;
static LRESULT CALLBACK WndProcEditBg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_CTLCOLOREDIT) {
        HDC editDc = (HDC)wp;
        SetTextColor(editDc, ThemeWindowTextColor());
        SetBkColor(editDc, ToolbarEditFillColor());
        return (LRESULT)ToolbarEditFillBrush();
    }
    if (msg == WM_PAINT) {
        MainWindow* win = FindMainWindowByHwnd(hwnd);
        bool focused = win && HwndIsFocused(win->hwndPageEdit);
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT editRc{};
        RECT overlap{};
        bool repaintEdit = false;
        if (win && win->hwndPageEdit && IsWindowVisible(win->hwndPageEdit) &&
            GetWindowRect(win->hwndPageEdit, &editRc)) {
            MapWindowPoints(nullptr, hwnd, (LPPOINT)&editRc, 2);
            repaintEdit = IntersectRect(&overlap, &editRc, &ps.rcPaint) != FALSE;
            ExcludeClipRect(hdc, editRc.left, editRc.top, editRc.right, editRc.bottom);
        }
        PaintToolbarRoundField(hwnd, hdc);
        EndPaint(hwnd, &ps);
        // The edit erases into this window and covers the stroke. Draw the
        // border after that, the same way the search field does.
        static bool repairing = false;
        if (repaintEdit && win && win->hwndPageEdit && !repairing) {
            repairing = true;
            RedrawWindow(win->hwndPageEdit, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
            repairing = false;
        }
        HDC borderDc = GetDC(hwnd);
        if (borderDc) {
            StrokePageFieldBorder(hwnd, borderDc, focused);
            ReleaseDC(hwnd, borderDc);
        }
        return 0;
    }
    return CallWindowProc(DefWndProcEditBg, hwnd, msg, wp, lp);
}

static WNDPROC DefWndProcToolbar = nullptr;

constexpr int kToolbarGroupMenuAnnot = 1;
constexpr int kToolbarGroupMenuEbook = 2;
constexpr int kToolbarGroupMenuDisplay = 3;
constexpr int kToolbarGroupMenuReading = 4;

static void ApplyToolbarGroupVisibility() {
    for (MainWindow* win : gWindows) {
        if (!win->hwndToolbar) {
            continue;
        }
        ToolbarUpdateStateForWindow(win, true);
        RelayoutWindow(win);
    }
    SaveSettings();
}

static bool ToolbarPointIsEmpty(HWND hwnd, POINT clientPt) {
    HWND child = ChildWindowFromPoint(hwnd, clientPt);
    if (child && child != hwnd) {
        return false;
    }
    int idx = (int)SendMessageW(hwnd, TB_HITTEST, 0, (LPARAM)&clientPt);
    if (idx < 0) {
        return true;
    }
    TBBUTTON button{};
    if (!SendMessageW(hwnd, TB_GETBUTTON, idx, (LPARAM)&button)) {
        return false;
    }
    return (button.fsStyle & BTNS_SEP) != 0;
}

static bool ShowToolbarGroupMenu(HWND hwnd, LPARAM lp) {
    MainWindow* win = FindMainWindowByHwnd(hwnd);
    if (!win) {
        return false;
    }
    POINT screenPt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    if (screenPt.x == -1 && screenPt.y == -1) {
        return false;
    }
    POINT clientPt = screenPt;
    ScreenToClient(hwnd, &clientPt);
    if (!ToolbarPointIsEmpty(hwnd, clientPt)) {
        return false;
    }

    HMENU menu = CreatePopupMenu();
    auto addItem = [&](int id, bool checked, const WCHAR* label) {
        UINT flags = MF_STRING | (checked ? MF_CHECKED : MF_UNCHECKED);
        AppendMenuW(menu, flags, id, label);
    };
    addItem(kToolbarGroupMenuAnnot, gGlobalPrefs->showAnnotToolbarButtons,
            ToWStrTemp(_TRA("Show quick &annotation buttons")));
    addItem(kToolbarGroupMenuEbook, gGlobalPrefs->showEbookToolbarButtons,
            ToWStrTemp(_TRA("Show &ebook font buttons")));
    addItem(kToolbarGroupMenuDisplay, gGlobalPrefs->showDisplayToolbarButtons,
            ToWStrTemp(_TRA("Show &display tool buttons")));
    addItem(kToolbarGroupMenuReading, gGlobalPrefs->showReadingToolbarButtons,
            ToWStrTemp(_TRA("Show &reading tool buttons")));
    UINT track = TPM_RETURNCMD | TPM_RIGHTBUTTON | (IsUIRtl() ? TPM_RIGHTALIGN | TPM_LAYOUTRTL : TPM_LEFTALIGN);
    int cmd = TrackPopupMenu(menu, track, screenPt.x, screenPt.y, 0, win->hwndFrame, nullptr);
    FreeMenuOwnerDrawInfoData(menu);
    DestroyMenu(menu);
    if (!IsMainWindowValid(win) || cmd == 0) {
        return true;
    }
    if (cmd == kToolbarGroupMenuAnnot) {
        gGlobalPrefs->showAnnotToolbarButtons = !gGlobalPrefs->showAnnotToolbarButtons;
    } else if (cmd == kToolbarGroupMenuEbook) {
        gGlobalPrefs->showEbookToolbarButtons = !gGlobalPrefs->showEbookToolbarButtons;
    } else if (cmd == kToolbarGroupMenuDisplay) {
        gGlobalPrefs->showDisplayToolbarButtons = !gGlobalPrefs->showDisplayToolbarButtons;
    } else if (cmd == kToolbarGroupMenuReading) {
        gGlobalPrefs->showReadingToolbarButtons = !gGlobalPrefs->showReadingToolbarButtons;
    } else {
        return true;
    }
    ApplyToolbarGroupVisibility();
    return true;
}

static bool ShowEbookFontSizeContextMenu(HWND hwnd, LPARAM lp) {
    MainWindow* win = FindMainWindowByHwnd(hwnd);
    if (!win || !SupportsEbookFontSizeChange(win->CurrentTab())) {
        return false;
    }

    POINT screenPt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    if (screenPt.x == -1 && screenPt.y == -1) {
        return false;
    }
    POINT clientPt = screenPt;
    ScreenToClient(hwnd, &clientPt);
    int idx = (int)SendMessageW(hwnd, TB_HITTEST, 0, (LPARAM)&clientPt);
    if (idx < 0) {
        return false;
    }
    TBBUTTON button{};
    if (!SendMessageW(hwnd, TB_GETBUTTON, idx, (LPARAM)&button)) {
        return false;
    }
    if (button.idCommand != CmdEbookFontSizeDecrease && button.idCommand != CmdEbookFontSizeIncrease) {
        return false;
    }

    HMENU menu = CreatePopupMenu();
    UINT flags = MF_STRING;
    if (!UsesNonDefaultEbookFontSize(win->CurrentTab()->filePath)) {
        flags |= MF_DISABLED | MF_GRAYED;
    }
    AppendMenuW(menu, flags, CmdEbookFontSizeReset, ToWStrTemp(_TRA("Reset Font Si&ze to Default")));
    MarkMenuOwnerDraw(menu);
    int cmdId =
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, win->hwndFrame, nullptr);
    FreeMenuOwnerDrawInfoData(menu);
    DestroyMenu(menu);
    if (cmdId != 0 && IsMainWindowValid(win)) {
        SendMessageW(win->hwndFrame, WM_COMMAND, cmdId, 0);
    }
    return true;
}

// The toolbar paints through a memory DC. WS_CLIPCHILDREN is supposed to keep
// that blit off the page box and the search field, but the left column of the
// search field still comes out chrome until something repaints the field.
static void ExcludeToolbarChild(HDC hdc, HWND toolbar, HWND child) {
    if (!hdc || !toolbar || !child || !IsWindowVisible(child)) {
        return;
    }
    RECT rc{};
    if (!GetWindowRect(child, &rc)) {
        return;
    }
    MapWindowPoints(nullptr, toolbar, (LPPOINT)&rc, 2);
    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        return;
    }
    ExcludeClipRect(hdc, rc.left, rc.top, rc.right, rc.bottom);
}

static LRESULT CALLBACK WndProcToolbar(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (WM_ERASEBKGND == msg) {
        // WM_PAINT presents the background and buttons together from a buffer.
        // Erasing the visible DC first exposes an empty toolbar during loading.
        return 1;
    }
    // Position-only notifications during a frame drag do not change layout.
    // WM_SIZE is also generated by DefWindowProc for actual size changes.
    if (msg == WM_SIZE) {
        LRESULT result = CallWindowProc(DefWndProcToolbar, hwnd, msg, wp, lp);
        MainWindow* win = FindMainWindowByHwnd(hwnd);
        if (win && !win->toolbarLayoutBusy) {
            ToolbarFindLayout(win);
        }
        return result;
    }
    if (msg == WM_SETFOCUS) {
        LRESULT result = CallWindowProc(DefWndProcToolbar, hwnd, msg, wp, lp);
        MainWindow* win = FindMainWindowByHwnd(hwnd);
        if (win && !win->toolbarOverflow.IsEmpty()) SendMessageW(hwnd, TB_SETHOTITEM, TotalButtonsCount(), 0);
        return result;
    }
    if (msg == WM_KEYDOWN && wp == VK_TAB) {
        MainWindow* win = FindMainWindowByHwnd(hwnd);
        if (win) AdvanceFocus(win);
        return 0;
    }
    if (msg == WM_CHAR && (wp == VK_TAB || wp == VK_RETURN || wp == VK_SPACE)) return 0;
    if (msg == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_SPACE) &&
        SendMessageW(hwnd, TB_GETHOTITEM, 0, 0) == TotalButtonsCount()) {
        ShowToolbarOverflow(FindMainWindowByHwnd(hwnd));
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        if (RectDx(rc) > 0 && RectDy(rc) > 0) {
            DoubleBuffer buffer(hwnd, ToRect(rc));
            HDC memDC = buffer.GetDC();
            HBRUSH brush = CreateSolidBrush(ThemeChromeBackgroundColor());
            FillRect(memDC, &rc, brush);
            DeleteObject(brush);
            // Print only the toolbar; the page/find children keep their own paint
            // and are clipped out of the final blit by WS_CLIPCHILDREN.
            CallWindowProc(DefWndProcToolbar, hwnd, WM_PRINTCLIENT, (WPARAM)memDC, PRF_CLIENT);
            PaintToolbarGroupSeparatorLines(hwnd, memDC);
            MainWindow* paintWin = FindMainWindowByHwnd(hwnd);
            if (paintWin) {
                PaintFullscreenToolbarWindowButtons(paintWin, memDC);
                ExcludeToolbarChild(hdc, hwnd, paintWin->hwndPageBg);
                ExcludeToolbarChild(hdc, hwnd, paintWin->hwndPageEdit);
                ExcludeToolbarChild(hdc, hwnd, paintWin->hwndPageTotal);
                ExcludeToolbarChild(hdc, hwnd, paintWin->hwndToolbarFind);
            }
            buffer.Flush(hdc, &ps.rcPaint);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_PRINTCLIENT) {
        LRESULT res = CallWindowProc(DefWndProcToolbar, hwnd, msg, wp, lp);
        HDC hdc = (HDC)wp;
        if (hdc) {
            PaintToolbarGroupSeparatorLines(hwnd, hdc);
        }
        return res;
    }
    if (WM_CONTEXTMENU == msg && ShowEbookFontSizeContextMenu(hwnd, lp)) {
        return 0;
    }
    if (WM_CONTEXTMENU == msg && ShowToolbarGroupMenu(hwnd, lp)) {
        return 0;
    }
    if (WM_CTLCOLORSTATIC == msg || WM_CTLCOLOREDIT == msg) {
        HWND hwndCtrl = (HWND)lp;
        HDC hdc = (HDC)wp;
        MainWindow* win = FindMainWindowByHwnd(hwndCtrl);
        if (!win) {
            return CallWindowProc(DefWndProcToolbar, hwnd, msg, wp, lp);
        }
        {
            bool isBgCtrl = (win->hwndFindBg == hwndCtrl || win->hwndPageBg == hwndCtrl);
            bool isEditCtrl = (win->hwndFindEdit == hwndCtrl || win->hwndPageEdit == hwndCtrl);
            SetTextColor(hdc, ThemeWindowTextColor());
            SetBkMode(hdc, TRANSPARENT);
            if (isBgCtrl || isEditCtrl) {
                SetBkColor(hdc, ToolbarEditFillColor());
                return (LRESULT)ToolbarEditFillBrush();
            }
            return (LRESULT)win->brControlBgColor;
        }
    }

    if (WM_COMMAND == msg) {
        HWND hEdit = (HWND)lp;
        MainWindow* win = FindMainWindowByHwnd(hEdit);
        if (win && EN_UPDATE == HIWORD(wp) && hEdit == win->hwndFindEdit && gGlobalPrefs->showToolbar) {
            bool wasModified = Edit_GetModify(win->hwndFindEdit);
            if (wasModified) {
                OnFindBarTextChanged(win);
            }
        }
    }

    if (msg == WM_MOUSEMOVE || msg == WM_MOUSELEAVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
        msg == WM_LBUTTONDBLCLK) {
        MainWindow* buttonWin = FindMainWindowByHwnd(hwnd);
        if (buttonWin && OnFullscreenToolbarWindowButtonMsg(buttonWin, hwnd, msg, wp, lp)) {
            return 0;
        }
    }

    // allow window dragging from empty toolbar areas
    if (WM_LBUTTONDOWN == msg || WM_LBUTTONDBLCLK == msg) {
        MainWindow* win = FindMainWindowByHwnd(hwnd);
        if (win && win->tabsInTitlebar) {
            POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            int idx = (int)SendMessageW(hwnd, TB_HITTEST, 0, (LPARAM)&pt);
            if (idx < 0) {
                // also check we're not over a child control (find box, page box)
                POINT ptScreen = pt;
                ClientToScreen(hwnd, &ptScreen);
                HWND childAtPoint = ChildWindowFromPoint(hwnd, pt);
                if (!childAtPoint || childAtPoint == hwnd) {
                    HWND hwndFrame = GetAncestor(hwnd, GA_ROOT);
                    if (WM_LBUTTONDBLCLK == msg) {
                        if (!win->presentation && (win->isFullScreen || IsZoomed(hwndFrame))) {
                            ToggleFullScreen(win, false);
                        } else if (!win->presentation) {
                            PostMessageW(hwndFrame, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
                        }
                    } else {
                        ReleaseCapture();
                        SendMessageW(hwndFrame, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                    }
                    return 0;
                }
            }
        }
    }

    return CallWindowProc(DefWndProcToolbar, hwnd, msg, wp, lp);
}

#if 0
static WNDPROC DefWndProcEditSearch = nullptr;
static LRESULT CALLBACK WndProcEditSearch(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* win = FindMainWindowByHwnd(hwnd);
    if (!win || !win->IsDocLoaded()) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    if (ExtendedEditWndProc(hwnd, msg, wp, lp)) {
        // select the whole find box on a non-selecting click
    } else if (WM_CHAR == msg) {
        switch (wp) {
            case VK_ESCAPE:
                if (win->findThread) {
                    AbortFinding(win, true);
                } else {
                    HwndSetFocus(win->hwndFrame);
                }
                return 1;

            case VK_RETURN: {
                if (IsShiftPressed()) {
                    FindPrev(win);
                } else if (!FindEnterFromCurrentPageIfNeeded(win)) {
                    FindNext(win);
                }
                return 1;
            }

            case VK_TAB:
                AdvanceFocus(win);
                return 1;
        }
    } else if (WM_ERASEBKGND == msg) {
        RECT r;
        Edit_GetRect(hwnd, &r);
        if (r.left == 0 && r.top == 0) { // virgin box
            r.left += 4;
            r.top += 3;
            r.bottom += 3;
            r.right -= 2;
            Edit_SetRectNoPaint(hwnd, &r);
        }
    } else if (WM_KEYDOWN == msg) {
        // TODO: if user re-binds F3 it'll not be picked up
        // we would have to either run accelerators after
        if (wp == VK_F3) {
            auto searchDir = IsShiftPressed() ? TextSearch::Direction::Backward : TextSearch::Direction::Forward;
            FindTextOnThread(win, searchDir, true);
            // Note: we don't return but let default processing take place
        }
        // TODO: here we used to call FrameOnKeydown() to make keys
        // like pageup etc. work even when focus is in text field
        // that no longer works because we moved most keys handling
        // to accelerators and we don't want to process acceleratos
        // while in edit control.
        // We could try to manually run accelerators but only if they
        // are virtual and don't prevent edit control from working
        // or maybe explicitly forword built-in accelerator for
        // white-listed shortucts but only if they were not modified by the user
    }

    LRESULT ret = CallWindowProc(DefWndProcEditSearch, hwnd, msg, wp, lp);

    // TOOD: why do we do it? re-eneable when we notice what breaks
    // the intent seems to be "after content of edit box changed"
    // but how does that afect state of the toolbar?

#if 0
    switch (msg) {
        case WM_CHAR:
        case WM_PASTE:
        case WM_CUT:
        case WM_CLEAR:
        case WM_UNDO:
        case WM_KEYUP:
            ToolbarUpdateStateForWindow(win, false);
            break;
    }
#endif

    return ret;
}

static int FindLabelXAfterToolbarAnchor(HWND hwndToolbar, HWND hwndFrame, const RECT& anchorR, const RECT& findSlotR) {
    int labelPad = DpiScale(hwndFrame, kFindLabelPadAfterSep);
    int minSepDx = DpiScale(hwndFrame, 6);
    int sepDx = findSlotR.left - anchorR.right;
    if (sepDx < minSepDx) {
        sepDx = minSepDx;
    }
    return anchorR.right + sepDx + labelPad;
}

static bool LayoutToolbarFindControls(MainWindow* win, Size size, int findDy, int minFindBoxDx) {
    int labelPad = DpiScale(win->hwndFrame, kFindLabelPadAfterSep);
    int edgePadding = GetSystemMetrics(SM_CXEDGE);
    int sepIdx = FindBeforeFindSeparatorIdx();

    RECT anchorR{}, findSlotR{}, searchPrevR{};
    TbGetRectById(win->hwndToolbar, CmdZoomIn, &anchorR);
    TbGetRectById(win->hwndToolbar, CmdFindFirst, &findSlotR);
    TbGetRectById(win->hwndToolbar, CmdFindPrev, &searchPrevR);
    if (searchPrevR.left <= anchorR.right || searchPrevR.left <= findSlotR.left) {
        return false;
    }

    RECT sepRc{};
    int sepRight = findSlotR.left;
    if (sepIdx >= 0 && GetToolbarSeparatorLineRect(win->hwndToolbar, sepIdx, &sepRc)) {
        sepRight = sepRc.right;
    }
    int currX = FindLabelXAfterToolbarAnchor(win->hwndToolbar, win->hwndFrame, anchorR, findSlotR);

    int findBoxDx = searchPrevR.left - currX - size.dx - edgePadding * 2;
    if (findBoxDx < minFindBoxDx) {
        findBoxDx = minFindBoxDx;
    }

    int slotOffset = currX - findSlotR.left;
    if (slotOffset < 0) {
        slotOffset = labelPad;
    }
    int findAreaDx = slotOffset + size.dx + findBoxDx + edgePadding;
    TbSetButtonDx(win->hwndToolbar, CmdFindFirst, findAreaDx);
    SendMessageW(win->hwndToolbar, TB_AUTOSIZE, 0, 0);
    UpdateWindow(win->hwndToolbar);

    TbGetRectById(win->hwndToolbar, CmdZoomIn, &anchorR);
    TbGetRectById(win->hwndToolbar, CmdFindFirst, &findSlotR);
    TbGetRectById(win->hwndToolbar, CmdFindPrev, &searchPrevR);
    if (searchPrevR.left <= anchorR.right || searchPrevR.left <= findSlotR.left) {
        return false;
    }
    if (sepIdx >= 0 && GetToolbarSeparatorLineRect(win->hwndToolbar, sepIdx, &sepRc)) {
        sepRight = sepRc.right;
    }
    currX = FindLabelXAfterToolbarAnchor(win->hwndToolbar, win->hwndFrame, anchorR, findSlotR);
    findBoxDx = searchPrevR.left - currX - size.dx - edgePadding * 2;
    if (findBoxDx < minFindBoxDx) {
        findBoxDx = minFindBoxDx;
    }
    if (searchPrevR.left <= currX + (int)size.dx) {
        return false;
    }

    int currY = (findSlotR.bottom + findSlotR.top - findDy) / 2;
    int x = currX;
    int y = (findDy - size.dy + 1) / 2 + currY;
    MoveWindow(win->hwndFindLabel, x, y, size.dx, size.dy, TRUE);
    x = currX + size.dx;
    MoveWindow(win->hwndFindBg, x, currY, findBoxDx, findDy, FALSE);
    x = currX + size.dx + edgePadding;
    y = (findDy - size.dy + 1) / 2 + currY;
    MoveWindow(win->hwndFindEdit, x, y, findBoxDx - 2 * edgePadding, size.dy, FALSE);
    UpdateWindow(win->hwndFindLabel);
    UpdateWindow(win->hwndFindBg);
    UpdateWindow(win->hwndFindEdit);

    return true;
}

#endif

void UpdateToolbarFindText(MainWindow* win) {
    FindBarReposition(win);
    ToolbarFindLayout(win);
}

void UpdateAnnotToolToolbarButtons(MainWindow* win) {
    if (!win || !win->hwndToolbar) {
        return;
    }
    // Clear all first so stale per-button toggles cannot stack checked state.
    SetToolbarButtonCheckedState(win, CmdCreateAnnotFreeText, false);
    SetToolbarButtonCheckedState(win, CmdCreateAnnotText, false);
    SetToolbarButtonCheckedState(win, CmdCreateAnnotSquare, false);
    SetToolbarButtonCheckedState(win, CmdCreateAnnotSquareOutline, false);
    SetToolbarButtonCheckedState(win, CmdCreateAnnotCircle, false);
    SetToolbarButtonCheckedState(win, CmdCreateAnnotLine, false);
    SetToolbarButtonCheckedState(win, CmdCreateAnnotPolyLine, false);
    SetToolbarButtonCheckedState(win, CmdCreateAnnotInk, false);
    SetToolbarButtonCheckedState(win, CmdAddHandwrittenSignature, HandwrittenSignatureIsPlacing(win));
    int active = win->annotCreateToolCmd;
    if (active == CmdCreateAnnotFreeText || active == CmdCreateAnnotText || active == CmdCreateAnnotSquare ||
        active == CmdCreateAnnotSquareOutline || active == CmdCreateAnnotCircle || active == CmdCreateAnnotLine ||
        active == CmdCreateAnnotPolyLine || active == CmdCreateAnnotInk) {
        SetToolbarButtonCheckedState(win, active, true);
    }
}

void UpdateToolbarState(MainWindow* win) {
    UpdateAnnotToolToolbarButtons(win);
    UpdatePdfDocumentColorModeToolbarButton(win);
    UpdateDisplayFilterToolbarButton(win);
    UpdateDoubleClickWordLookupToolbarButton(win);
    UpdateAutoOcrToolbarButton(win);
    UpdateFullscreenToolbarButton(win);
    UpdateToolbarViewState(win);
    bool sidebarOn = win->tocVisible;
    if (ChmModel* chm = win->AsChm(); chm && chm->HasHtmlSidebar()) {
        sidebarOn = chm->IsHtmlSidebarVisible();
    }
    SetToolbarButtonCheckedState(win, CmdToggleBookmarks, sidebarOn);
}

void UpdateToolbarViewState(MainWindow* win) {
    DocController* ctrl = GetActivePdfPageController(win);
    bool loaded = win->IsDocLoaded() && ctrl;
    bool doublePage = loaded && !IsSingle(ctrl->GetDisplayMode());
    SetToolbarButtonCheckedState(win, CmdToggleSingleFacing, doublePage);
    int layoutButtons[4];
    int nLayoutButtons = GetToolbarButtonsByID(CmdToggleSingleFacing, layoutButtons);
    TBBUTTONINFOW layoutInfo{};
    layoutInfo.cbSize = sizeof(layoutInfo);
    layoutInfo.dwMask = TBIF_BYINDEX | TBIF_TEXT;
    layoutInfo.pszText = ToWStrTemp(doublePage ? _TRA("Double page view (click for single page)")
                                               : _TRA("Single page view (click for double page)"));
    for (int i = 0; i < nLayoutButtons; i++) {
        SendMessageW(win->hwndToolbar, TB_SETBUTTONINFOW, layoutButtons[i], (LPARAM)&layoutInfo);
    }
    DisplayMode dm = loaded ? ctrl->GetDisplayMode() : DisplayMode::Automatic;
    float zoomVirtual = loaded ? ctrl->GetZoomVirtual() : kInvalidZoom;
    {
        bool isChecked = dm == DisplayMode::Continuous && zoomVirtual == kZoomFitWidth;
        SetToolbarButtonCheckedState(win, CmdZoomFitWidthAndContinuous, isChecked);
    }
    {
        bool isChecked = dm == DisplayMode::SinglePage && zoomVirtual == kZoomFitPage;
        SetToolbarButtonCheckedState(win, CmdZoomFitPageAndSinglePage, isChecked);
        if (!isChecked && loaded && ctrl == win->ctrl) {
            win->CurrentTab()->prevZoomVirtual = kInvalidZoom;
        }
    }
}

#if 0
static void CreateFindBox(MainWindow* win, HFONT hfont, int iconDy) {
    bool isRtl = IsUIRtl();
    int findBoxDx = HwndMeasureText(win->hwndFrame, "this is a story of my", hfont).dx;
    HMODULE hmod = GetModuleHandleW(nullptr);
    HWND p = win->hwndToolbar;
    DWORD style = WS_VISIBLE | WS_CHILD;
    DWORD exStyle = 0;
    if (isRtl) exStyle |= WS_EX_LAYOUTRTL;
    int dy = iconDy + 2;
    // Size textSize = HwndMeasureText(win->hwndFrame, L"M", hfont);
    HWND findBg =
        CreateWindowEx(exStyle, WC_STATIC, L"", style, 0, 1, findBoxDx, dy, p, (HMENU) nullptr, hmod, nullptr);

    if (!DefWndProcEditBg) {
        DefWndProcEditBg = (WNDPROC)GetWindowLongPtr(findBg, GWLP_WNDPROC);
    }
    SetWindowLongPtr(findBg, GWLP_WNDPROC, (LONG_PTR)WndProcEditBg);

    style = WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL;
    // dy = iconDy + DpiScale(win->hwndFrame, 2);
    dy = iconDy;
    exStyle = 0;
    if (isRtl) exStyle |= WS_EX_LAYOUTRTL;
    HWND find = CreateWindowExW(exStyle, WC_EDIT, L"", style, 0, 1, findBoxDx, dy, p, (HMENU) nullptr, hmod, nullptr);

    style = WS_VISIBLE | WS_CHILD;
    exStyle = 0;
    if (isRtl) exStyle |= WS_EX_LAYOUTRTL;
    HWND label = CreateWindowExW(exStyle, WC_STATIC, L"", style, 0, 1, 0, 0, p, (HMENU) nullptr, hmod, nullptr);

    SetWindowFont(label, hfont, FALSE);
    SetWindowFont(find, hfont, FALSE);

    if (!DefWndProcToolbar) {
        DefWndProcToolbar = (WNDPROC)GetWindowLongPtr(win->hwndToolbar, GWLP_WNDPROC);
    }
    SetWindowLongPtr(win->hwndToolbar, GWLP_WNDPROC, (LONG_PTR)WndProcToolbar);

    if (!DefWndProcEditSearch) {
        DefWndProcEditSearch = (WNDPROC)GetWindowLongPtr(find, GWLP_WNDPROC);
    }
    SetWindowLongPtr(find, GWLP_WNDPROC, (LONG_PTR)WndProcEditSearch);

    win->hwndFindLabel = label;
    win->hwndFindEdit = find;
    win->hwndFindBg = findBg;
}
#endif

constexpr UINT kPageTotalMenuPhysical = 1;
constexpr UINT kPageTotalMenuDocument = 2;

static EngineBase* PageBoxEngine(MainWindow* win) {
    DocController* ctrl = win ? GetActivePdfPageController(win) : nullptr;
    DisplayModel* dm = ctrl ? ctrl->AsFixed() : nullptr;
    return dm ? dm->GetEngine() : nullptr;
}

// True when some page's label is not its physical number. One scan per
// document: per-page prefix noise and ".pdg" names already collapse to the
// physical number inside GetPageLabeTemp, so those books stay on the plain menu.
static bool DocumentHasDistinctPageLabels(MainWindow* win) {
    EngineBase* engine = PageBoxEngine(win);
    if (!engine || !engine->HasPageLabels()) {
        return false;
    }
    int count = engine->PageCount();
    WindowTab* tab = win->CurrentTab();
    if (tab && tab->toolbarDistinctPageLabels >= 0 && tab->toolbarDistinctPageLabelsEngine == engine &&
        tab->toolbarDistinctPageLabelsCount == count) {
        return tab->toolbarDistinctPageLabels == 1;
    }
    bool distinct = false;
    for (int pageNo = 1; pageNo <= count; pageNo++) {
        const char* label = engine->GetPageLabeTemp(pageNo);
        if (label && label[0] && !str::Eq(label, str::FormatTemp("%d", pageNo))) {
            distinct = true;
            break;
        }
    }
    if (tab) {
        tab->toolbarDistinctPageLabels = distinct ? 1 : 0;
        tab->toolbarDistinctPageLabelsEngine = engine;
        tab->toolbarDistinctPageLabelsCount = count;
    }
    return distinct;
}

// Saved preference applies only when this document actually has labels.
// An unlabeled file does not clear the preference.
static bool PageBoxShowsDocumentLabel(MainWindow* win) {
    return gGlobalPrefs && gGlobalPrefs->useDocumentPageLabels && DocumentHasDistinctPageLabels(win);
}

static const char* PageBoxTextForPage(MainWindow* win, int pageNo) {
    if (PageBoxShowsDocumentLabel(win)) {
        EngineBase* engine = PageBoxEngine(win);
        const char* label = engine ? engine->GetPageLabeTemp(pageNo) : nullptr;
        if (label && label[0]) {
            return label;
        }
    }
    return str::FormatTemp("%d", pageNo);
}

static HWND EnsurePageEditTip(HWND edit) {
    HWND tip = (HWND)GetPropW(edit, kPageEditTipProp);
    if (tip) {
        return tip;
    }
    tip =
        CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, CW_USEDEFAULT,
                        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, edit, nullptr, GetModuleHandle(nullptr), nullptr);
    if (!tip) {
        return nullptr;
    }
    ThemeTooltip(tip);
    SetPropW(edit, kPageEditTipProp, tip);
    TOOLINFOW info{};
    info.cbSize = sizeof(info);
    info.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    info.hwnd = edit;
    info.uId = (UINT_PTR)edit;
    info.lpszText = (WCHAR*)L"";
    SendMessageW(tip, TTM_ADDTOOLW, 0, (LPARAM)&info);
    SendMessageW(tip, TTM_ACTIVATE, FALSE, 0);
    return tip;
}

// The other page number, and only when it adds something. No tip at all when
// the label and the physical number are the same, or the document has neither.
static void RefreshPageEditTip(MainWindow* win, int pageNo) {
    if (!win || !win->hwndPageEdit) {
        return;
    }
    HWND edit = win->hwndPageEdit;
    HWND tip = EnsurePageEditTip(edit);
    if (!tip) {
        return;
    }
    const WCHAR* text = nullptr;
    if (pageNo >= 1 && DocumentHasDistinctPageLabels(win)) {
        EngineBase* engine = PageBoxEngine(win);
        const char* label = engine ? engine->GetPageLabeTemp(pageNo) : nullptr;
        const char* physical = str::FormatTemp("%d", pageNo);
        if (label && label[0] && !str::Eq(label, physical)) {
            if (PageBoxShowsDocumentLabel(win)) {
                text = ToWStrTemp(str::FormatTemp(_TRA("Physical page: %d"), pageNo));
            } else {
                char* owned = str::Dup(label);
                text = ToWStrTemp(str::FormatTemp(_TRA("Document page: %s"), owned ? owned : ""));
                str::Free(owned);
            }
        }
    }
    if (!text) {
        // Drop a tip that is already open before the text becomes empty.
        SendMessageW(tip, TTM_POP, 0, 0);
    }
    TOOLINFOW info{};
    info.cbSize = sizeof(info);
    info.hwnd = edit;
    info.uId = (UINT_PTR)edit;
    info.lpszText = (WCHAR*)(text ? text : L"");
    SendMessageW(tip, TTM_UPDATETIPTEXTW, 0, (LPARAM)&info);
    SendMessageW(tip, TTM_ACTIVATE, text ? TRUE : FALSE, 0);
}

void SyncToolbarPageEditStyle(MainWindow* win) {
    if (!win || !win->hwndPageEdit) {
        return;
    }
    bool digitsOnly = !PageBoxShowsDocumentLabel(win);
    if (IsWindowStyleSet(win->hwndPageEdit, ES_NUMBER) != digitsOnly) {
        SetWindowStyle(win->hwndPageEdit, ES_NUMBER, digitsOnly);
    }
}

static void ApplyPageLabelMode(MainWindow* win, bool documentLabels) {
    if (!gGlobalPrefs || !win) {
        return;
    }
    bool changed = gGlobalPrefs->useDocumentPageLabels != documentLabels;
    if (changed) {
        gGlobalPrefs->useDocumentPageLabels = documentLabels;
        SaveSettings();
    }
    SyncToolbarPageEditStyle(win);
    DocController* ctrl = GetActivePdfPageController(win);
    int pageNo = ctrl ? ctrl->CurrentPageNo() : 0;
    if (changed && win->hwndPageEdit && ctrl && ctrl->ValidPageNo(pageNo)) {
        const char* text = PageBoxTextForPage(win, pageNo);
        if (!str::Eq(HwndGetTextTemp(win->hwndPageEdit), text)) {
            HwndSetText(win->hwndPageEdit, text);
        }
    }
    RefreshPageEditTip(win, pageNo);
}

// Right-click the "/ N" total. Every format gets the choice. A book with no
// labels still shows physical numbers; the choice is remembered for the next one.
static bool ShowPageTotalLabelMenu(MainWindow* win, HWND total, LPARAM lp) {
    if (!win || !win->IsDocLoaded()) {
        return false;
    }
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return false;
    }
    bool documentMode = gGlobalPrefs && gGlobalPrefs->useDocumentPageLabels;
    AppendMenuW(menu, MF_STRING | (documentMode ? 0 : MF_CHECKED), kPageTotalMenuPhysical,
                ToWStrTemp(_TRA("Physical Page Number")));
    AppendMenuW(menu, MF_STRING | (documentMode ? MF_CHECKED : 0), kPageTotalMenuDocument,
                ToWStrTemp(_TRA("Document Page Label")));
    MarkMenuOwnerDraw(menu);

    POINT pt{};
    if ((LPARAM)-1 == lp) {
        RECT rc{};
        GetWindowRect(total, &rc);
        pt.x = rc.left;
        pt.y = rc.bottom;
    } else {
        pt.x = GET_X_LPARAM(lp);
        pt.y = GET_Y_LPARAM(lp);
    }
    UINT track = TPM_RETURNCMD | TPM_RIGHTBUTTON | (IsUIRtl() ? TPM_RIGHTALIGN | TPM_LAYOUTRTL : TPM_LEFTALIGN);
    int cmd = TrackPopupMenu(menu, track, pt.x, pt.y, 0, win->hwndFrame, nullptr);
    FreeMenuOwnerDrawInfoData(menu);
    DestroyMenu(menu);
    if (cmd == kPageTotalMenuPhysical) {
        ApplyPageLabelMode(win, false);
    } else if (cmd == kPageTotalMenuDocument) {
        ApplyPageLabelMode(win, true);
    }
    return true;
}

static LRESULT CALLBACK PageTotalMenuSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_RBUTTONUP || msg == WM_CONTEXTMENU) {
        MainWindow* win = FindMainWindowByHwnd(hwnd);
        LPARAM menuLp = lp;
        if (msg == WM_RBUTTONUP) {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ClientToScreen(hwnd, &pt);
            menuLp = MAKELPARAM(pt.x, pt.y);
        }
        if (ShowPageTotalLabelMenu(win, hwnd, menuLp)) {
            return 0;
        }
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, PageTotalMenuSubclassProc, id);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static WNDPROC DefWndProcPageBox = nullptr;
static LRESULT CALLBACK WndProcPageBox(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCDESTROY) {
        HWND tip = (HWND)RemovePropW(hwnd, kPageEditTipProp);
        if (tip) {
            DestroyWindow(tip);
        }
    }
    MainWindow* win = FindMainWindowByHwnd(hwnd);
    if (!win || !win->IsDocLoaded()) {
        // Keep native edit state (especially WM_SETFONT) valid on the Home tab.
        return CallWindowProc(DefWndProcPageBox, hwnd, msg, wp, lp);
    }

    if (ExtendedEditWndProc(hwnd, msg, wp, lp)) {
        // select the whole page box on a non-selecting click
    } else if (WM_CHAR == msg) {
        switch (wp) {
            case VK_RETURN: {
                char* s = HwndGetTextTemp(win->hwndPageEdit);
                str::TrimWSInPlace(s, str::TrimOpt::Both);
                DocController* ctrl = GetActivePdfPageController(win);
                int newPageNo = 0;
                if (PageBoxShowsDocumentLabel(win)) {
                    // Exact label. GetPageByLabel falls back to a physical page, so a
                    // printed "1" would land on the wrong sheet. The first stored copy
                    // wins when the same label is used more than once.
                    EngineBase* engine = PageBoxEngine(win);
                    newPageNo = engine ? EngineMupdfPageForExactLabel(engine, s) : 0;
                } else {
                    newPageNo = atoi(s);
                }
                if (ctrl && ctrl->ValidPageNo(newPageNo)) {
                    ctrl->GoToPage(newPageNo, true);
                    HwndSetFocus(win->hwndFrame);
                }
                return 1;
            }
            case VK_ESCAPE:
                HwndSetFocus(win->hwndFrame);
                return 1;

            case VK_TAB:
                AdvanceFocus(win);
                return 1;
        }
    } else if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
        DocController* ctrl = GetActivePdfPageController(win);
        if (msg == WM_KILLFOCUS && ctrl && ctrl->ValidPageNo(ctrl->CurrentPageNo())) {
            HwndSetText(hwnd, PageBoxTextForPage(win, ctrl->CurrentPageNo()));
        }
        if (win->hwndPageBg) {
            InvalidateRect(win->hwndPageBg, nullptr, FALSE);
        }
    } else if (WM_KEYDOWN == msg) {
        // TODO: see WndProcEditSearch for note on enabling accelerators here as well
    }

    return CallWindowProc(DefWndProcPageBox, hwnd, msg, wp, lp);
}

static int PageCountDigitCount(int pageCount) {
    if (pageCount <= 0) {
        return 0;
    }
    int digits = 1;
    for (int n = pageCount; n >= 10; n /= 10) {
        digits++;
    }
    return digits;
}

// Digits reserved for the total. Width follows the document total, not the
// current page. A smaller recount does not shrink a width already given to
// this book. An unknown count is not written into the cache.
static int ToolbarPageReserveDigits(MainWindow* win, int pageCount) {
    WindowTab* tab = win->CurrentTab();
    bool cacheable = tab && !tab->IsAboutTab();
    int known = PageCountDigitCount(pageCount);
    if (known > 0 && cacheable) {
        if (known > tab->toolbarPageDigits) {
            tab->toolbarPageDigits = known;
        }
        return tab->toolbarPageDigits;
    }
    if (cacheable && tab->toolbarPageDigits > 0) {
        return tab->toolbarPageDigits;
    }
    return kPageEditMinDigits;
}

// Static " / N" width. HwndMeasureText uses DT_EDITCONTROL and comes in short
// of what a Static actually paints, which clipped the last digit and left the
// slot looking padded on the right. Match the paint path: GetDC + the Static's
// own font + GetTextExtentPoint32W.
static int MeasurePageTotalDx(HWND hwnd, HFONT font, const char* txt) {
    if (!txt || !*txt || !hwnd) {
        return 0;
    }
    if (!font) {
        font = GetWindowFont(hwnd);
    }
    ScopedGetDC dc(hwnd);
    ScopedSelectFont prev(dc, font);
    TempWStr sw = ToWStrTemp(txt);
    int n = str::Leni(sw);
    if (n < 1) {
        return 0;
    }
    SIZE sz{};
    if (!GetTextExtentPoint32W(dc, sw, n, &sz) || sz.cx < 1) {
        // Fallback without DT_EDITCONTROL (that flag under-measures Static text).
        RECT r{};
        DrawTextW(dc, sw, n, &r, DT_CALCRECT | DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
        return RectDx(r);
    }
    return sz.cx;
}

// Width of `digits` copies of the widest 0-9 glyph, measured as one run.
// Summing single digits underestimates a proportional font.
static int DigitRunDx(HWND hwnd, HFONT font, int digits) {
    if (digits < 1) {
        digits = 1;
    }
    if (digits > 24) {
        digits = 24;
    }
    int widest = 0;
    char sample[28];
    for (char digit = '0'; digit <= '9'; digit++) {
        for (int i = 0; i < digits; i++) {
            sample[i] = digit;
        }
        sample[digits] = 0;
        int dx = HwndMeasureText(hwnd, sample, font).dx;
        if (dx > widest) {
            widest = dx;
        }
    }
    if (widest < 1) {
        widest = 8 * digits;
    }
    return widest;
}

// Same inset on both sides. WM_SETFONT can put the font's own margins back.
static void SetPageEditMargins(HWND edit, int margin) {
    if (!edit) {
        return;
    }
    if (margin < 0) {
        margin = 0;
    }
    DWORD cur = (DWORD)SendMessageW(edit, EM_GETMARGINS, 0, 0);
    if (LOWORD(cur) == margin && HIWORD(cur) == margin) {
        return;
    }
    SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(margin, margin));
}

// Bounding box of the page box, the edit and the total, in toolbar coordinates.
static RECT PageFieldsRect(MainWindow* win) {
    RECT all{};
    HWND fields[] = {win->hwndPageBg, win->hwndPageEdit, win->hwndPageTotal};
    for (HWND field : fields) {
        RECT r{};
        if (!field || !GetWindowRect(field, &r)) {
            continue;
        }
        MapWindowPoints(HWND_DESKTOP, win->hwndToolbar, (POINT*)&r, 2);
        RECT merged{};
        UnionRect(&merged, &all, &r);
        all = merged;
    }
    return all;
}

// Single-line edits keep the formatting rectangle from CreateWindow. ES_RIGHT
// then draws past the box after a resize. Rebuild at the final size instead.
static bool PlacePageEdit(MainWindow* win, int x, int y, int dx, int dy, int margin) {
    HWND edit = win->hwndPageEdit;
    if (!edit || dx < 1 || dy < 1) {
        return false;
    }
    RECT wr{};
    if (!GetWindowRect(edit, &wr)) {
        return false;
    }
    MapWindowPoints(HWND_DESKTOP, GetParent(edit), (LPPOINT)&wr, 2);
    if (RectDx(wr) == dx && RectDy(wr) == dy) {
        bool moved = MoveToolbarChildIfChanged(edit, x, y, dx, dy, false);
        SetPageEditMargins(edit, margin);
        return moved;
    }

    bool focused = HwndIsFocused(edit);
    DWORD selStart = 0;
    DWORD selEnd = 0;
    SendMessageW(edit, EM_GETSEL, (WPARAM)&selStart, (LPARAM)&selEnd);
    // Labels can be longer than the digit run the slot is sized for.
    char* text = str::Dup(HwndGetTextTemp(edit));
    HFONT font = GetWindowFont(edit);

    HwndDestroyWindowSafe(&win->hwndPageEdit);

    DWORD exStyle = 0;
    if (IsUIRtl()) {
        exStyle |= WS_EX_LAYOUTRTL;
    }
    DWORD style = WS_CHILD | ES_AUTOHSCROLL | ES_RIGHT;
    if (!PageBoxShowsDocumentLabel(win)) {
        style |= ES_NUMBER;
    }
    HWND parent = win->hwndPageBg ? win->hwndPageBg : win->hwndToolbar;
    HWND page =
        CreateWindowExW(exStyle, WC_EDIT, L"", style, x, y, dx, dy, parent, nullptr, GetModuleHandle(nullptr), nullptr);
    if (!page) {
        str::Free(text);
        return true;
    }
    if (font) {
        SetWindowFont(page, font, FALSE);
    }
    // A themed edit ignores the toolbar color and paints white.
    SetWindowTheme(page, L"", L"");
    if (!DefWndProcPageBox) {
        DefWndProcPageBox = (WNDPROC)GetWindowLongPtr(page, GWLP_WNDPROC);
    }
    SetWindowLongPtr(page, GWLP_WNDPROC, (LONG_PTR)WndProcPageBox);
    win->hwndPageEdit = page;
    SetPageEditMargins(page, margin);
    if (!str::IsEmpty(text)) {
        HwndSetText(page, text);
    }
    str::Free(text);
    SendMessageW(page, EM_SETSEL, selStart, selEnd);
    RefreshPageEditAffordance(win);
    ShowWindow(page, SW_SHOWNA);
    if (focused) {
        HwndSetFocus(page);
    }
    return true;
}

static void SetPageEditAccessibleName(HWND edit) {
    if (!edit) {
        return;
    }
    char name[96];
    str::BufSet(name, dimof(name), _TRA("Page:"));
    int n = str::Leni(name);
    while (n > 0) {
        unsigned char c = (unsigned char)name[n - 1];
        if (c == ':' || c == ' ' || c == '\t') {
            name[--n] = 0;
            continue;
        }
        // Fullwidth colon, U+FF1A, as UTF-8.
        if (n >= 3 && (unsigned char)name[n - 3] == 0xEF && (unsigned char)name[n - 2] == 0xBC &&
            (unsigned char)name[n - 1] == 0x9A) {
            n -= 3;
            name[n] = 0;
            continue;
        }
        break;
    }
    if (n <= 0) {
        str::BufSet(name, dimof(name), "Page");
    }

    // CLSID_AccPropServices. The header only declares it; the GUID lives here
    // so this file does not link oleacc.lib. COM loads oleacc.dll.
    static const GUID kAccPropClsid = {0xb5f8350b, 0x0548, 0x48b1, {0xa6, 0xee, 0x88, 0xbd, 0x00, 0xb4, 0xa5, 0xe7}};
    static const GUID kAccName = {0x608d3df8, 0x8128, 0x4aa7, {0xa4, 0x28, 0xf5, 0x5e, 0x49, 0x26, 0x72, 0x91}};
    IAccPropServices* services = nullptr;
    HRESULT hr =
        CoCreateInstance(kAccPropClsid, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IAccPropServices), (void**)&services);
    if (FAILED(hr) || !services) {
        return;
    }
    services->SetHwndPropStr(edit, (DWORD)OBJID_CLIENT, CHILDID_SELF, kAccName, ToWStrTemp(name));
    services->Release();
}

static void RefreshPageEditAffordance(MainWindow* win) {
    if (!win || !win->hwndPageEdit) {
        return;
    }
    SetPageEditAccessibleName(win->hwndPageEdit);
    EnsurePageEditTip(win->hwndPageEdit);
    DocController* ctrl = GetActivePdfPageController(win);
    RefreshPageEditTip(win, ctrl ? ctrl->CurrentPageNo() : 0);
}

void UpdateToolbarCurrentPageText(MainWindow* win, int pageNo) {
    if (!win || !win->hwndPageEdit) {
        return;
    }
    SyncToolbarPageEditStyle(win);
    RefreshPageEditTip(win, pageNo);
    // Leave an in-progress edit alone. Esc and focus loss put the current page back.
    if (HwndIsFocused(win->hwndPageEdit) || pageNo < 1) {
        return;
    }
    const char* text = PageBoxTextForPage(win, pageNo);
    if (!str::Eq(HwndGetTextTemp(win->hwndPageEdit), text)) {
        HwndSetText(win->hwndPageEdit, text);
    }
}

void UpdateToolbarPageText(MainWindow* win, int pageCount, bool) {
    if (!win->hwndToolbar || !win->hwndPageBg || !win->hwndPageEdit || !win->hwndPageTotal) {
        return;
    }
    // Letters have to be allowed before a label is written into the box.
    SyncToolbarPageEditStyle(win);
    if (pageCount < 0 && win->ctrl) {
        pageCount = win->ctrl->PageCount();
    }
    int totalDigits = ToolbarPageReserveDigits(win, pageCount);
    int editDigits = totalDigits > kPageEditMinDigits ? totalDigits : kPageEditMinDigits;

    HWND frame = win->hwndFrame;
    HFONT font = GetWindowFont(win->hwndPageEdit);
    int textDy = HwndMeasureText(win->hwndPageEdit, "8", font).dy;
    if (textDy < 1) {
        textDy = DpiScale(frame, 12);
    }
    // Room between the box edge and the digits, plus a little slack so the
    // edit never scrolls a full-length number.
    int sidePad = DpiScale(frame, 6);
    int editDx = DigitRunDx(win->hwndPageEdit, font, editDigits) + sidePad * 2 + DpiScale(frame, 2);
    // Total is read-only: hug " / N". Group separator lines already sit in the
    // middle of the neighboring BTNS_SEP, so any pad here stacks on that half
    // and reads as a dead strip after 297. One DIP covers ClearType overhang.
    // If this tab once needed more digits (reflow shrank the count), keep only
    // that extra digit width so later icons stay put — never the widest run for
    // digits we already show.
    TempStr totalTxt = pageCount > 0 ? str::FormatTemp(" / %d", pageCount) : (TempStr) " ";
    int paintPad = DpiScale(frame, 1);
    if (paintPad < 1) {
        paintPad = 1;
    }
    HFONT totalFont = GetWindowFont(win->hwndPageTotal);
    if (!totalFont) {
        totalFont = font;
    }
    int totalDx = MeasurePageTotalDx(win->hwndPageTotal, totalFont, totalTxt) + paintPad;
    int shownDigits = PageCountDigitCount(pageCount);
    if (shownDigits > 0 && totalDigits > shownDigits) {
        totalDx += DigitRunDx(win->hwndPageTotal, font, totalDigits - shownDigits);
    } else if (pageCount <= 0) {
        totalDx = MeasurePageTotalDx(win->hwndPageTotal, totalFont, " / ") +
                  DigitRunDx(win->hwndPageTotal, totalFont, totalDigits) + paintPad;
    }

    Rect pageWndRect = WindowRect(win->hwndPageBg);
    int bgDy = pageWndRect.dy;
    int minBgDy = textDy + DpiScale(frame, 4);
    if (bgDy < minBgDy) {
        bgDy = minBgDy;
    }

    // Anchor on the actual page slot: Open/Print can live in the overflow menu.
    RECT r{};
    BOOL gotAnchor = (BOOL)SendMessageW(win->hwndToolbar, TB_GETRECT, PageInfoId, (LPARAM)&r);
    int currX;
    int currY;
    if (gotAnchor) {
        currX = r.left;
        currY = (r.bottom - bgDy) / 2;
        if (currY < r.top) {
            currY = r.top;
        }
    } else {
        // anchor button is hidden (e.g. on the Home tab), so align to the left
        // of the toolbar with a small margin
        currX = DpiScale(frame, 6);
        currY = 0;
    }
    win->toolbarPageSlotX = currX;

    if (!str::Eq(HwndGetTextTemp(win->hwndPageTotal), totalTxt)) {
        HwndSetText(win->hwndPageTotal, totalTxt);
    }

    bool focused = HwndIsFocused(win->hwndPageEdit);
    DWORD selStart = 0;
    DWORD selEnd = 0;
    if (focused) {
        SendMessageW(win->hwndPageEdit, EM_GETSEL, (WPARAM)&selStart, (LPARAM)&selEnd);
    } else {
        DocController* ctrl = GetActivePdfPageController(win);
        if (ctrl && pageCount > 0 && ctrl->ValidPageNo(ctrl->CurrentPageNo())) {
            UpdateToolbarCurrentPageText(win, ctrl->CurrentPageNo());
        } else if (KeepToolbarLayoutOnHomeTab(win)) {
            if (!str::IsEmpty(HwndGetTextTemp(win->hwndPageEdit))) {
                HwndSetText(win->hwndPageEdit, "");
            }
            RefreshPageEditTip(win, 0);
        }
    }

    // Separators already put ~half their width between the groove and this
    // slot. lead/trail stay 0 so line→box and digits→line match; only the
    // gap between the edit and " / N" needs air.
    int lead = 0;
    int gap = DpiScale(frame, 2);
    int trail = 0;
    int textY = currY + (bgDy - textDy + 1) / 2;
    int bgX = currX + lead;
    bool moved = false;
    RECT oldFields = PageFieldsRect(win);
    // In right-to-left layout the total comes before the current page number.
    if (IsUIRtl()) {
        moved |= MoveToolbarChildIfChanged(win->hwndPageTotal, bgX, textY, totalDx, textDy, false);
        bgX += totalDx + gap;
    }
    moved |= MoveToolbarChildIfChanged(win->hwndPageBg, bgX, currY, editDx, bgDy, false);
    // The search field keeps its edit 4px inside the stroke. Same inset here.
    int editInset = 4;
    int editWndDx = editDx - 2 * editInset;
    if (editWndDx < 1) {
        editWndDx = editDx;
    }
    int editDy = textDy;
    if (editDy > bgDy - 2) {
        editDy = bgDy - 2;
    }
    if (editDy < 1) {
        editDy = 1;
    }
    int editY = (bgDy - editDy + 1) / 2;
    bool editMoved = PlacePageEdit(win, editInset, editY, editWndDx, editDy, sidePad - editInset);
    moved |= editMoved;
    // Rebuild may have replaced the HWND. Put the current page into the live one.
    if (!focused) {
        DocController* ctrl = GetActivePdfPageController(win);
        if (ctrl && pageCount > 0 && ctrl->ValidPageNo(ctrl->CurrentPageNo())) {
            UpdateToolbarCurrentPageText(win, ctrl->CurrentPageNo());
        }
    } else {
        // The edit keeps whatever the user typed. The tip still follows the page on screen.
        DocController* shown = GetActivePdfPageController(win);
        int shownPage =
            (shown && pageCount > 0 && shown->ValidPageNo(shown->CurrentPageNo())) ? shown->CurrentPageNo() : 0;
        RefreshPageEditTip(win, shownPage);
    }
    ClipEditToRoundField(win->hwndPageBg, win->hwndPageEdit);
    if (!IsUIRtl()) {
        moved |= MoveToolbarChildIfChanged(win->hwndPageTotal, bgX + editDx + gap, textY, totalDx, textDy, false);
    }
    if (focused && editMoved) {
        SendMessageW(win->hwndPageEdit, EM_SETSEL, selStart, selEnd);
    }

    int slotDx = lead + editDx + gap + totalDx + trail;
    TBBUTTONINFOW bi{};
    bi.cbSize = sizeof(bi);
    bi.dwMask = TBIF_SIZE;
    SendMessageW(win->hwndToolbar, TB_GETBUTTONINFO, PageInfoId, (LPARAM)&bi);
    bool pageSlotResized = bi.cx != (WORD)slotDx;
    if (pageSlotResized) {
        TbSetPageSlotDx(win->hwndToolbar, slotDx);
        SendMessageW(win->hwndToolbar, TB_AUTOSIZE, 0, 0);
        UpdateWindow(win->hwndToolbar);
        if (NeedsFindUI(win)) {
            UpdateToolbarFindText(win);
        }
    }
    if (pageSlotResized || moved) {
        // The children were moved without a repaint, and the toolbar clips
        // them out of its own invalidation. Without RDW_ALLCHILDREN the box
        // keeps its old width on screen while the number is drawn at the new
        // place, outside it.
        RECT newFields = PageFieldsRect(win);
        RECT dirty{};
        UnionRect(&dirty, &oldFields, &newFields);
        RECT slot = {currX, 0, currX + slotDx, 0};
        RECT client{};
        GetClientRect(win->hwndToolbar, &client);
        slot.bottom = client.bottom;
        RECT both{};
        UnionRect(&both, &dirty, &slot);
        const RECT* area = pageSlotResized ? nullptr : &both;
        RedrawWindow(win->hwndToolbar, area, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
}

static void CreatePageBox(MainWindow* win, HFONT font, int iconDy) {
    bool isRtl = IsUIRtl();

    auto hwndFrame = win->hwndFrame;
    auto hwndToolbar = win->hwndToolbar;
    // Tiny placeholder. PlacePageEdit rebuilds the edit at the measured width
    // so ES_RIGHT aligns inside the rounded box.
    int dx = DpiScale(hwndFrame, 24);
    int dy = iconDy + 2;
    DWORD style = WS_VISIBLE | WS_CHILD;
    auto h = GetModuleHandle(nullptr);
    DWORD exStyle = 0;
    if (isRtl) exStyle |= WS_EX_LAYOUTRTL;

    style |= WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    HWND pageBg =
        CreateWindowExW(exStyle, WC_STATICW, L"", style, 0, 1, dx, dy, hwndToolbar, (HMENU) nullptr, h, nullptr);
    if (!DefWndProcEditBg) {
        DefWndProcEditBg = (WNDPROC)GetWindowLongPtr(pageBg, GWLP_WNDPROC);
    }
    SetWindowLongPtr(pageBg, GWLP_WNDPROC, (LONG_PTR)WndProcEditBg);
    HWND total = CreateWindowExW(0, WC_STATICW, L"", WS_VISIBLE | WS_CHILD | SS_NOTIFY, 0, 1, 0, 0, hwndToolbar,
                                 (HMENU) nullptr, h, nullptr);
    SetWindowSubclass(total, ToolbarPageTextSubclassProc, 0, 0);
    SetWindowSubclass(total, PageTotalMenuSubclassProc, 1, 0);

    style = WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL | ES_NUMBER | ES_RIGHT;
    exStyle = 0;
    if (isRtl) exStyle |= WS_EX_LAYOUTRTL;
    HWND page = CreateWindowExW(exStyle, WC_EDIT, L"", style, 0, 1, dx, iconDy, pageBg, (HMENU) nullptr, h, nullptr);

    SetWindowTheme(page, L"", L"");
    SetWindowFont(page, font, FALSE);
    SetWindowFont(total, font, FALSE);

    if (!DefWndProcPageBox) {
        DefWndProcPageBox = (WNDPROC)GetWindowLongPtr(page, GWLP_WNDPROC);
    }
    SetWindowLongPtr(page, GWLP_WNDPROC, (LONG_PTR)WndProcPageBox);

    win->hwndPageEdit = page;
    win->hwndPageBg = pageBg;
    win->hwndPageTotal = total;
    RefreshPageEditAffordance(win);
}

static void BlitPixmap(u8* dstSamples, ptrdiff_t dstStride, fz_pixmap* src, int dstX, int dstY, COLORREF bgCol) {
    int dx = src->w;
    int dy = src->h;
    int srcN = src->n;
    int dstN = 4;
    auto srcStride = src->stride;
    u8 r, g, b;
    UnpackColor(bgCol, r, g, b);
    // MuPDF clears unused SVG pixels to a flat canvas color (usually white).
    // Sample a corner so we key the real clear color, not only exact #FFFFFF.
    u8 clearR = 255, clearG = 255, clearB = 255;
    if (dx > 0 && dy > 0 && src->samples) {
        clearR = src->samples[0];
        clearG = src->samples[1];
        clearB = src->samples[2];
    }
    for (size_t y = 0; y < (size_t)dy; y++) {
        u8* s = src->samples + (srcStride * (size_t)y);
        size_t atY = y + (size_t)dstY;
        u8* d = dstSamples + (dstStride * atY) + ((size_t)dstX * dstN);
        for (int x = 0; x < dx; x++) {
            bool isTransparent = ((s[0] == r) && (s[1] == g) && (s[2] == b)) ||
                                 ((s[0] == clearR) && (s[1] == clearG) && (s[2] == clearB));
            // note: we're swapping red and green channel because src is rgb
            // and we want bgr for Toolbar's IMAGELIST
            d[0] = s[2];
            d[1] = s[1];
            d[2] = s[0];
            if (isTransparent) {
                d[3] = 0;
            } else {
                d[3] = 0xff;
            }
            d += dstN;
            s += srcN;
        }
    }
}

static HBITMAP CreateSvgIconAlphaBitmap(int size, const char* svgData, COLORREF color) {
    if (size < 1) return nullptr;
    auto ctx = fz_new_context_windows();
    fz_buffer* buffer = nullptr;
    fz_display_list* list = nullptr;
    fz_pixmap* pixmap = nullptr;
    HBITMAP bitmap = nullptr;
    fz_var(buffer);
    fz_var(list);
    fz_var(pixmap);
    fz_var(bitmap);
    fz_try(ctx) {
        TempStr svg = str::ReplaceTemp(svgData, "currentColor", SerializeColorTemp(color));
        buffer = fz_new_buffer_from_copied_data(ctx, (u8*)svg, str::Len(svg));
        float w = 0, h = 0;
        list = fz_new_display_list_from_svg(ctx, buffer, nullptr, nullptr, &w, &h);
        pixmap = fz_new_pixmap_from_display_list(ctx, list, fz_scale(size / w, size / h), fz_device_rgb(ctx), 1);
        if (pixmap->n != 4 || pixmap->w < size || pixmap->h < size)
            fz_throw(ctx, FZ_ERROR_FORMAT, "Invalid icon raster size");
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = size;
        info.bmiHeader.biHeight = -size;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* pixels = nullptr;
        bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (bitmap) {
            // MuPDF's RGBA samples are already premultiplied. Preserve alpha
            // exactly; do not infer transparency from a background color key.
            for (int y = 0; y < size; y++) {
                u8* source = pixmap->samples + y * pixmap->stride;
                u8* dest = (u8*)pixels + y * size * 4;
                for (int x = 0; x < size; x++, source += 4, dest += 4) {
                    dest[0] = source[2];
                    dest[1] = source[1];
                    dest[2] = source[0];
                    dest[3] = source[3];
                }
            }
        }
    }
    fz_always(ctx) {
        fz_drop_pixmap(ctx, pixmap);
        fz_drop_display_list(ctx, list);
        fz_drop_buffer(ctx, buffer);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    fz_drop_context_windows(ctx);
    return bitmap;
}

HBITMAP CreateSvgIconAlphaBitmap(int size, TbIcon icon, COLORREF color) {
    return CreateSvgIconAlphaBitmap(size, GetSvgIcon(icon), color);
}

struct SvgDataCacheEntry {
    const char* svg = nullptr;
    int size = 0;
    COLORREF color = 0;
    HBITMAP bmp = nullptr;
};
static SvgDataCacheEntry gSvgDataCache[32];
static int gSvgDataCacheNext = 0;

static HBITMAP CachedSvgIconBitmap(const char* svg, int size, COLORREF color) {
    for (auto& e : gSvgDataCache) {
        if (e.bmp && e.svg == svg && e.size == size && e.color == color) {
            return e.bmp;
        }
    }
    HBITMAP hbmp = CreateSvgIconAlphaBitmap(size, svg, color);
    if (!hbmp) {
        return nullptr;
    }
    auto& slot = gSvgDataCache[gSvgDataCacheNext];
    gSvgDataCacheNext = (gSvgDataCacheNext + 1) % (int)dimof(gSvgDataCache);
    if (slot.bmp) {
        DeleteObject(slot.bmp);
    }
    slot = {svg, size, color, hbmp};
    return hbmp;
}

void DrawSvgIconData(HDC hdc, const Rect& dest, const char* svg, COLORREF color, BYTE alpha) {
    if (!hdc || !svg || dest.dx <= 0 || dest.dy <= 0 || alpha == 0) {
        return;
    }
    int size = dest.dx < dest.dy ? dest.dx : dest.dy;
    HBITMAP hbmp = CachedSvgIconBitmap(svg, size, color);
    if (!hbmp) {
        return;
    }
    int x = dest.x + (dest.dx - size) / 2;
    int y = dest.y + (dest.dy - size) / 2;
    HDC memDC = CreateCompatibleDC(hdc);
    HGDIOBJ prev = SelectObject(memDC, hbmp);
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = alpha;
    bf.AlphaFormat = AC_SRC_ALPHA;
    AlphaBlend(hdc, x, y, size, size, memDC, 0, 0, size, size, bf);
    SelectObject(memDC, prev);
    DeleteDC(memDC);
}

void DrawSvgIconData(Gdiplus::Graphics& g, const Rect& dest, const char* svg, COLORREF color, BYTE alpha) {
    if (!svg || dest.dx <= 0 || dest.dy <= 0 || alpha == 0) {
        return;
    }
    int size = dest.dx < dest.dy ? dest.dx : dest.dy;
    HBITMAP hbmp = CachedSvgIconBitmap(svg, size, color);
    if (!hbmp) {
        return;
    }
    BITMAP bm{};
    if (!GetObject(hbmp, sizeof(bm), &bm) || !bm.bmBits || bm.bmBitsPixel != 32) {
        return;
    }
    // The cache stores premultiplied pixels. DrawImage keeps those edges smooth
    // on a translucent plate. AlphaBlend through a GDI DC turns them into dots.
    Gdiplus::Bitmap image(bm.bmWidth, bm.bmHeight, bm.bmWidthBytes, PixelFormat32bppPARGB, (BYTE*)bm.bmBits);
    int x = dest.x + (dest.dx - size) / 2;
    int y = dest.y + (dest.dy - size) / 2;
    Gdiplus::InterpolationMode was = g.GetInterpolationMode();
    g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
    if (alpha >= 255) {
        g.DrawImage(&image, x, y, size, size);
    } else {
        float a = (float)alpha / 255.f;
        Gdiplus::ColorMatrix matrix = {{
            {a, 0, 0, 0, 0},
            {0, a, 0, 0, 0},
            {0, 0, a, 0, 0},
            {0, 0, 0, a, 0},
            {0, 0, 0, 0, 1},
        }};
        Gdiplus::ImageAttributes attr;
        attr.SetColorMatrix(&matrix);
        g.DrawImage(&image, Gdiplus::Rect(x, y, size, size), 0, 0, size, size, Gdiplus::UnitPixel, &attr);
    }
    g.SetInterpolationMode(was);
}

static HBITMAP RasterizeSvgIcon(TbIcon icon, int dx, int dy, COLORREF fgCol, COLORREF bgCol) {
    // Preserve the translucent edges of these open outlines. Color-keying a
    // flat raster leaves its white antialiasing fringe on the sidebar.
    if (dx == dy && (icon == TbIcon::FavAdd || icon == TbIcon::InsertPage || icon == TbIcon::NewConversation ||
                     icon == TbIcon::ChooseModel)) {
        return CreateSvgIconAlphaBitmap(dx, icon, fgCol);
    }
    fz_context* ctx = fz_new_context_windows();
    defer {
        fz_drop_context_windows(ctx);
    };

    const char* svgData = GetSvgIcon(icon);
    TempStr strokeCol = SerializeColorTemp(fgCol);
    TempStr fillCol = SerializeColorTemp(bgCol);
    TempStr fillColRepl = str::JoinTemp("fill=\"", fillCol, "\"");
    svgData = str::ReplaceTemp(svgData, "currentColor", strokeCol);
    svgData = str::ReplaceTemp(svgData, R"(fill="none")", fillColRepl);
    fz_buffer* buf = fz_new_buffer_from_copied_data(ctx, (u8*)svgData, str::Len(svgData));
    defer {
        fz_drop_buffer(ctx, buf);
    };
    fz_image* image = fz_new_image_from_svg(ctx, buf, nullptr, nullptr);
    defer {
        fz_drop_image(ctx, image);
    };
    image->w = dx;
    image->h = dy;
    fz_pixmap* pixmap = fz_get_pixmap_from_image(ctx, image, nullptr, nullptr, nullptr, nullptr);
    defer {
        fz_drop_pixmap(ctx, pixmap);
    };

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = dx;
    bmi.bmiHeader.biHeight = -dy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hbmp = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hbmp) {
        return nullptr;
    }
    ptrdiff_t dstStride = (ptrdiff_t)dx * 4;
    BlitPixmap((u8*)bits, dstStride, pixmap, 0, 0, bgCol);
    return hbmp;
}

// Parsing and rasterizing an SVG takes milliseconds, and sidebar headers
// repaint all their icons on every step of a width drag.
struct SvgIconCacheEntry {
    TbIcon icon;
    int dx;
    int dy;
    COLORREF fg;
    COLORREF bg;
    bool dark;
    HBITMAP bmp;
};
static SvgIconCacheEntry gSvgIconCache[64];
static int gSvgIconCacheNext = 0;

void DrawSvgIcon(HDC hdc, const Rect& dest, TbIcon icon, COLORREF fgCol, COLORREF bgCol) {
    if (dest.dx <= 0 || dest.dy <= 0) {
        return;
    }
    int dx = dest.dx;
    int dy = dest.dy;
    bool dark = ThemeUsesDarkChrome();
    HBITMAP hbmp = nullptr;
    for (auto& e : gSvgIconCache) {
        if (e.bmp && e.icon == icon && e.dx == dx && e.dy == dy && e.fg == fgCol && e.bg == bgCol && e.dark == dark) {
            hbmp = e.bmp;
            break;
        }
    }
    if (!hbmp) {
        hbmp = RasterizeSvgIcon(icon, dx, dy, fgCol, bgCol);
        if (!hbmp) {
            return;
        }
        auto& slot = gSvgIconCache[gSvgIconCacheNext];
        gSvgIconCacheNext = (gSvgIconCacheNext + 1) % (int)dimof(gSvgIconCache);
        if (slot.bmp) {
            DeleteObject(slot.bmp);
        }
        slot = {icon, dx, dy, fgCol, bgCol, dark, hbmp};
    }

    HDC memDC = CreateCompatibleDC(hdc);
    HGDIOBJ prev = SelectObject(memDC, hbmp);
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    AlphaBlend(hdc, dest.x, dest.y, dx, dy, memDC, 0, 0, dx, dy, bf);
    SelectObject(memDC, prev);
    DeleteDC(memDC);
}

static HBITMAP BuildIconsBitmap(int dx, int dy, COLORREF fgCol, COLORREF bgCol, bool disabled = false) {
    fz_context* ctx = fz_new_context_windows();
    int nIcons = (int)TbIcon::kMax;
    int destDx = dx * nIcons;
    ptrdiff_t dstStride;

    u8* hbmpData = nullptr;
    HBITMAP hbmp;
    {
        int w = destDx;
        int h = dy;
        int n = 4;
        dstStride = destDx * n;
        int imgSize = (int)dstStride * h;
        int bitsCount = n * 8;

        size_t bmiSize = sizeof(BITMAPINFO) + 255 * sizeof(RGBQUAD);
        auto bmi = (BITMAPINFO*)calloc(1, bmiSize);
        defer {
            free(bmi);
        };
        BITMAPINFOHEADER* bmih = &bmi->bmiHeader;
        bmih->biSize = sizeof(*bmih);
        bmih->biWidth = w;
        bmih->biHeight = -h;
        bmih->biPlanes = 1;
        bmih->biCompression = BI_RGB;
        bmih->biBitCount = bitsCount;
        bmih->biSizeImage = imgSize;
        bmih->biClrUsed = 0;
        HANDLE hFile = INVALID_HANDLE_VALUE;
        DWORD fl = PAGE_READWRITE;
        HANDLE hMap = CreateFileMappingW(hFile, nullptr, fl, 0, imgSize, nullptr);
        uint usage = DIB_RGB_COLORS;
        hbmp = CreateDIBSection(nullptr, bmi, usage, (void**)&hbmpData, hMap, 0);
    }

    auto blendInk = [fgCol, bgCol](int weight) {
        auto mix = [weight](int foreground, int background) {
            return (foreground * weight + background * (100 - weight) + 50) / 100;
        };
        return RGB(mix(GetRValue(fgCol), GetRValue(bgCol)), mix(GetGValue(fgCol), GetGValue(bgCol)),
                   mix(GetBValue(fgCol), GetBValue(bgCol)));
    };
    bool darkChrome = ThemeUsesDarkChrome();
    for (int i = 0; i < nIcons; i++) {
        bool paragraphLayout = i == (int)TbIcon::EpubParagraphLayout;
        // Blend the antialiased edges against the button's actual background.
        // Split icons stay on the same raster path as LayoutFacing so the frames align.
        if (paragraphLayout && dx == dy) {
            int weight = darkChrome ? 79 : 61;
            if (disabled && IsCurrentThemeDefault()) {
                weight = 26;
            }
            COLORREF ink = blendInk(weight);
            const char* svg = GetSvgIcon((TbIcon)i);
            if (paragraphLayout && darkChrome) {
                svg = str::ReplaceTemp(svg, R"(stroke-width="1.1")", R"(stroke-width="1.25")");
                svg = str::ReplaceTemp(svg, "<path ", R"(<path stroke-width="1.6" )");
            }
            HBITMAP icon = CreateSvgIconAlphaBitmap(dx, svg, ink);
            if (icon) {
                BITMAP bitmap{};
                bool copied = GetObjectW(icon, sizeof(bitmap), &bitmap) && bitmap.bmBits;
                if (copied) {
                    for (int y = 0; y < dy; y++) {
                        u8* dest = hbmpData + y * dstStride + i * dx * 4;
                        auto* source = (const u8*)bitmap.bmBits + y * bitmap.bmWidthBytes;
                        memcpy(dest, source, dx * 4);
                    }
                }
                DeleteObject(icon);
                if (copied) continue;
            }
        }
        const char* svgData = GetSvgIcon((TbIcon)i);
        // The area tool has two nested outlines. Balance their combined contrast
        // against the single outline on dark backgrounds, including disabled icons.
        bool area = i == (int)TbIcon::AnnotSquareArea;
        TempStr strokeCol = SerializeColorTemp(darkChrome && area ? blendInk(86) : fgCol);
        TempStr fillCol = SerializeColorTemp(bgCol);
        TempStr fillColRepl = str::JoinTemp("fill=\"", fillCol, "\""); // fill="${col}"
        svgData = str::ReplaceTemp(svgData, "currentColor", strokeCol);
        svgData = str::ReplaceTemp(svgData, R"(fill="none")", fillColRepl);
        // The rules are thicker than the frame, so on a dark toolbar their solid
        // cores read brighter. Ease only those strokes toward the chrome color.
        if (darkChrome && (i == (int)TbIcon::PdfSplitView || i == (int)TbIcon::StackedSplitView)) {
            svgData =
                str::ReplaceTemp(svgData, R"(stroke-linecap="butt")", R"(stroke-linecap="butt" stroke-opacity="0.76")");
        }
        fz_buffer* buf = fz_new_buffer_from_copied_data(ctx, (u8*)svgData, str::Len(svgData));
        fz_image* image = fz_new_image_from_svg(ctx, buf, nullptr, nullptr);
        image->w = dx;
        image->h = dy;
        fz_pixmap* pixmap = fz_get_pixmap_from_image(ctx, image, nullptr, nullptr, nullptr, nullptr);
        BlitPixmap(hbmpData, dstStride, pixmap, dx * i, 0, bgCol);
        fz_drop_pixmap(ctx, pixmap);
        fz_drop_image(ctx, image);
        fz_drop_buffer(ctx, buf);
    }

    fz_drop_context_windows(ctx);
    return hbmp;
}

HIMAGELIST BuildStdToolbarImageList(int dx) {
    HIMAGELIST himl = ImageList_Create(dx, dx, ILC_COLOR32, (int)TbIcon::kMax, 0);
    HBITMAP hbmp = BuildIconsBitmap(dx, dx, ThemeWindowTextColor(), ThemeChromeBackgroundColor());
    ImageList_Add(himl, hbmp, nullptr);
    DeleteObject(hbmp);
    return himl;
}

Rect GetToolbarButtonScreenRect(MainWindow* win, int cmdId) {
    RECT r{};
    if (!win->hwndToolbar) {
        return {};
    }
    TbGetRectById(win->hwndToolbar, cmdId, &r);
    MapWindowPoints(win->hwndToolbar, HWND_DESKTOP, (POINT*)&r, 2);
    return Rect{r.left, r.top, r.right - r.left, r.bottom - r.top};
}

constexpr int kDefaultIconSize = 18;

static int SetToolbarIconsImageList(MainWindow* win) {
    HWND hwndToolbar = win->hwndToolbar;
    HWND hwndParent = GetParent(hwndToolbar);

    // we call it ToolbarSize for users, but it's really size of the icon
    // toolbar size is iconSize + padding (seems to be 6)
    int iconSize = gGlobalPrefs->toolbarSize;
    if (iconSize == kDefaultIconSize) {
        // scale if default size
        iconSize = DpiScale(hwndParent, iconSize);
    }
    // icon sizes must be multiple of 4 or else they are sheared
    // TODO: I must be doing something wrong, any size should be ok
    // it might be about size of buttons / bitmaps
    iconSize = RoundUp(iconSize, 4);
    int dx = iconSize;
    // this doesn't seem to be required and doesn't help with weird sizes like 22
    // but the docs say to do it
    SendMessage(hwndToolbar, TB_SETBITMAPSIZE, 0, (LPARAM)MAKELONG(dx, dx));

    // assume square icons
    HIMAGELIST himl = ImageList_Create(dx, dx, ILC_COLOR32, kButtonsCount, 0);
    COLORREF bgCol = ThemeChromeBackgroundColor();
    HBITMAP hbmp = BuildIconsBitmap(dx, dx, ThemeWindowTextColor(), bgCol);
    ImageList_Add(himl, hbmp, nullptr);
    DeleteObject(hbmp);
    HIMAGELIST oldNormal = (HIMAGELIST)SendMessageW(hwndToolbar, TB_SETIMAGELIST, 0, (LPARAM)himl);
    if (oldNormal) {
        ImageList_Destroy(oldNormal);
    }

    // Alpha SVG icons don't get a visibly disabled treatment from the toolbar.
    // Supply an explicit gray image list so disabled buttons are unmistakable.
    HIMAGELIST disabled = ImageList_Create(dx, dx, ILC_COLOR32, kButtonsCount, 0);
    hbmp = BuildIconsBitmap(dx, dx, ThemeWindowTextDisabledColor(), bgCol, true);
    ImageList_Add(disabled, hbmp, nullptr);
    DeleteObject(hbmp);
    HIMAGELIST oldDisabled = (HIMAGELIST)SendMessageW(hwndToolbar, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)disabled);
    if (oldDisabled) {
        ImageList_Destroy(oldDisabled);
    }
    return iconSize;
}

static void SyncToolbarRebarChrome(MainWindow* win) {
    if (!win->hwndReBar) {
        return;
    }
    SendMessageW(win->hwndReBar, RB_SETBKCOLOR, 0, ThemeChromeBackgroundColor());
    // Keep borderless like the menu rebar: WS_BORDER draws a visible 1px line
    // below the toolbar when layout is correct after theme/tab switches.
    LONG style = GetWindowLong(win->hwndReBar, GWL_STYLE);
    LONG newStyle = style & ~(WS_BORDER | RBS_BANDBORDERS);
    if (style != newStyle) {
        SetWindowLong(win->hwndReBar, GWL_STYLE, newStyle);
        SetWindowPos(win->hwndReBar, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        SendMessageW(win->hwndToolbar, TB_AUTOSIZE, 0, 0);
    }
}

void UpdateToolbarAfterThemeChange(MainWindow* win) {
    SyncToolbarRebarChrome(win);
    SetToolbarIconsImageList(win);
    ConfigureToolbarColors(win->hwndToolbar);
    UpdateThemeToolbarButton(win);
    UpdatePdfDocumentColorModeToolbarButton(win);
    UpdateDisplayFilterToolbarButton(win);
    UpdateDoubleClickWordLookupToolbarButton(win);
    UpdateAutoOcrToolbarButton(win);
    UpdateFullscreenToolbarButton(win);
    ToolbarFindUpdateTheme(win);
    if (win->hwndPageEdit) {
        SetWindowTheme(win->hwndPageEdit, L"", L"");
        HWND tip = (HWND)GetPropW(win->hwndPageEdit, kPageEditTipProp);
        if (tip) {
            ThemeTooltip(tip);
        }
    }
    if (win->hwndReBar) {
        InvalidateRect(win->hwndReBar, nullptr, TRUE);
    }
    HwndScheduleRepaint(win->hwndToolbar);
}

// https://docs.microsoft.com/en-us/windows/win32/controls/toolbar-control-reference
void CreateToolbar(MainWindow* win) {
    bool isRtl = IsUIRtl();

    kButtonSpacingX = 0;
    HINSTANCE hinst = GetModuleHandle(nullptr);
    HWND hwndParent = win->hwndFrame;

    DWORD style = WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | RBS_VARHEIGHT;
    // no WS_BORDER (avoids 1px line) and no RBS_BANDBORDERS (avoids gray band separators)
    style |= CCS_NODIVIDER | CCS_NOPARENTALIGN | WS_VISIBLE;
    DWORD exStyle = WS_EX_TOOLWINDOW;
    if (isRtl) exStyle |= WS_EX_LAYOUTRTL;

    win->hwndReBar = CreateWindowExW(exStyle, REBARCLASSNAME, nullptr, style, 0, 0, 0, 0, hwndParent, (HMENU)IDC_REBAR,
                                     hinst, nullptr);
    SetWindowSubclass(win->hwndReBar, ReBarWndProc, 0, 0);

    REBARINFO rbi{};
    rbi.cbSize = sizeof(REBARINFO);
    rbi.fMask = 0;
    rbi.himl = (HIMAGELIST) nullptr;
    SendMessageW(win->hwndReBar, RB_SETBARINFO, 0, (LPARAM)&rbi);
    SendMessageW(win->hwndReBar, RB_SETBKCOLOR, 0, ThemeChromeBackgroundColor());

    // Clip the page box and the find field. Without this, a toolbar fill paints
    // over those children and the query disappears until the edit paints again.
    style = WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | TBSTYLE_TOOLTIPS | TBSTYLE_FLAT;
    style |= TBSTYLE_LIST | CCS_NODIVIDER | CCS_NOPARENTALIGN;
    exStyle = 0;
    if (isRtl) exStyle |= WS_EX_LAYOUTRTL;
    HMENU cmd = (HMENU)IDC_TOOLBAR;
    HWND hwndToolbar =
        CreateWindowExW(exStyle, TOOLBARCLASSNAME, nullptr, style, 0, 0, 0, 0, win->hwndReBar, cmd, hinst, nullptr);
    win->hwndToolbar = hwndToolbar;
    SendMessageW(hwndToolbar, TB_BUTTONSTRUCTSIZE, (WPARAM)sizeof(TBBUTTON), 0);

    // Install erase/paint hook before any child or button work so the first
    // paint cannot use the toolbar's default white background.
    if (!DefWndProcToolbar) {
        DefWndProcToolbar = (WNDPROC)GetWindowLongPtr(win->hwndToolbar, GWLP_WNDPROC);
    }
    SetWindowLongPtr(win->hwndToolbar, GWLP_WNDPROC, (LONG_PTR)WndProcToolbar);

    // always disable themed toolbar rendering; custom draw handles button states
    SetWindowTheme(hwndToolbar, L"", L"");
    ConfigureToolbarColors(hwndToolbar);

    if (UseDarkModeLib()) {
        DarkMode::setWindowNotifyCustomDrawSubclass(win->hwndReBar);
    }
    SetWindowSubclass(win->hwndReBar, ToolbarNotifyWndProc, kToolbarNotifySubclassId, 0);

    int iconSize = SetToolbarIconsImageList(win);

    TBMETRICS tbMetrics{};
    tbMetrics.cbSize = sizeof(tbMetrics);
    // tbMetrics.dwMask = TBMF_PAD;
    tbMetrics.dwMask = TBMF_BUTTONSPACING;
    TbGetMetrics(hwndToolbar, &tbMetrics);
    int yPad = DpiScale(win->hwndFrame, 2);
    tbMetrics.cxPad += DpiScale(win->hwndFrame, 14);
    tbMetrics.cyPad += yPad;
    tbMetrics.cxButtonSpacing += DpiScale(win->hwndFrame, kButtonSpacingX);
    // tbMetrics.cyButtonSpacing += DpiScale(win->hwndFrame, 4);
    TbSetMetrics(hwndToolbar, &tbMetrics);
    tbMetrics.dwMask = TBMF_PAD | TBMF_BUTTONSPACING;
    TbGetMetrics(hwndToolbar, &tbMetrics);
    win->toolbarDpi = DpiGetForHwnd(win->hwndFrame);
    win->toolbarMetricsDpi = win->toolbarDpi;
    win->toolbarBasePadding = {tbMetrics.cxPad, tbMetrics.cyPad};
    win->toolbarBaseSpacing = {tbMetrics.cxButtonSpacing, tbMetrics.cyButtonSpacing};

    LRESULT exstyle = SendMessageW(hwndToolbar, TB_GETEXTENDEDSTYLE, 0, 0);
    exstyle |= TBSTYLE_EX_MIXEDBUTTONS | TBSTYLE_EX_DRAWDDARROWS;
    SendMessageW(hwndToolbar, TB_SETEXTENDEDSTYLE, 0, exstyle);

    TBBUTTON tbButtons[kButtonsCount];
    // 8 DIP keeps the page-total digits close to the framing groove without
    // looking cramped against Open/Print or Prev/Next.
    int sepDx = DpiScale(hwndParent, 8);
    for (int i = 0; i < kButtonsCount; i++) {
        const ToolbarButtonInfo& bi = gToolbarButtons[i];
        tbButtons[i] = TbButtonFromButtonInfo(bi, false, sepDx);
    }
    SendMessageW(hwndToolbar, TB_ADDBUTTONS, kButtonsCount, (LPARAM)tbButtons);

    gCustomButtonsCount = 0;

    char* text;
    for (Shortcut* shortcut : *gGlobalPrefs->shortcuts) {
        if (gCustomButtonsCount >= kMaxCustomButtons) {
            break;
        }
        text = shortcut->toolbarText;
        if (str::IsEmptyOrWhiteSpace(text)) {
            continue;
        }
        ToolbarButtonInfo tbi;
        tbi.bmpIndex = TbIcon::Text;
        tbi.cmdId = shortcut->cmdId;
        tbi.toolTip = text;
        gCustomButtons[gCustomButtonsCount++] = tbi;
    }

    // add toolbar buttons from custom commands with ToolbarText (e.g. ExternalViewers)
    for (auto cc = gFirstCustomCommand; cc; cc = cc->next) {
        if (gCustomButtonsCount >= kMaxCustomButtons) {
            break;
        }
        const char* tbText = GetCommandStringArg(cc, kCmdArgToolbarText, nullptr);
        if (str::IsEmptyOrWhiteSpace(tbText)) {
            continue;
        }
        ToolbarButtonInfo tbi;
        tbi.bmpIndex = TbIcon::Text;
        tbi.cmdId = cc->id;
        tbi.toolTip = tbText;
        gCustomButtons[gCustomButtonsCount++] = tbi;
    }

    TBBUTTON* buttons = AllocArrayTemp<TBBUTTON>(gCustomButtonsCount);
    for (int i = 0; i < gCustomButtonsCount; i++) {
        ToolbarButtonInfo& tbi = gCustomButtons[i];
        buttons[i] = TbButtonFromButtonInfo(tbi, true);
    }
    SendMessageW(hwndToolbar, TB_ADDBUTTONS, gCustomButtonsCount, (LPARAM)buttons);
    ToolbarButtonInfo moreInfo{TbIcon::ChevronDown, ToolbarMoreId, _TRN("More tools")};
    TBBUTTON moreButton = TbButtonFromButtonInfo(moreInfo);
    moreButton.fsState |= TBSTATE_HIDDEN;
    SendMessageW(hwndToolbar, TB_ADDBUTTONS, 1, (LPARAM)&moreButton);
    win->toolbarOverflow.Reset();
    win->toolbarPageSlotX = -1;
    SendMessageW(hwndToolbar, TB_SETBUTTONSIZE, 0, MAKELONG(iconSize, iconSize));
    SendMessageW(hwndToolbar, TB_AUTOSIZE, 0, 0);

    RECT rc;
    LRESULT res = SendMessageW(hwndToolbar, TB_GETITEMRECT, 0, (LPARAM)&rc);
    if (!res) {
        rc.left = rc.right = rc.top = rc.bottom = 0;
    }

    REBARBANDINFOW rbBand{};
    rbBand.cbSize = sizeof(REBARBANDINFOW);
    rbBand.fMask = RBBIM_STYLE | RBBIM_CHILD | RBBIM_CHILDSIZE;
    rbBand.fStyle = RBBS_FIXEDSIZE;
    if (theme::IsAppThemed() && !ThemeUsesDarkChrome()) {
        rbBand.fStyle |= RBBS_CHILDEDGE;
    }
    rbBand.hbmBack = nullptr;
    rbBand.lpText = (WCHAR*)L"Toolbar"; // NOLINT
    rbBand.hwndChild = hwndToolbar;
    rbBand.cxMinChild = 0;
    rbBand.cyMinChild = (rc.bottom - rc.top) + 2 * rc.top;
    rbBand.cx = 0;
    SendMessageW(win->hwndReBar, RB_INSERTBAND, (WPARAM)-1, (LPARAM)&rbBand);

    SetWindowPos(win->hwndReBar, nullptr, 0, 0, 0, 0, SWP_NOZORDER);

    int defFontSize = GetAppFontSize();
    // 18 was the default toolbar size, we want to scale the fonts in proportion
    int newSize = (defFontSize * gGlobalPrefs->toolbarSize) / kDefaultIconSize;
    int maxFontSize = iconSize - yPad * 2 - 2; // -2 determined empirically
    if (newSize > maxFontSize) {
        newSize = maxFontSize;
    }
    auto font = GetDefaultGuiFontOfSize(newSize);
    HwndSetFont(hwndToolbar, font);

    CreatePageBox(win, font, iconSize);
    CreateToolbarFind(win);

    UpdateToolbarPageText(win, -1);
    UpdateToolbarFindText(win);
    UpdateThemeToolbarButton(win);
    UpdatePdfDocumentColorModeToolbarButton(win);
    UpdateDisplayFilterToolbarButton(win);
    UpdateDoubleClickWordLookupToolbarButton(win);
    UpdateAutoOcrToolbarButton(win);
    UpdateFullscreenToolbarButton(win);
    ConfigureToolbarColors(hwndToolbar);
    // Publish the toolbar only after its child controls and button states are ready.
    ShowWindow(hwndToolbar, SW_SHOW);
    InvalidateRect(hwndToolbar, nullptr, TRUE);
}

void RefreshToolbarForDpi(MainWindow* win) {
    if (!win->hwndToolbar || !win->hwndReBar) return;
    HWND toolbar = win->hwndToolbar;
    int dpi = DpiGetForHwnd(win->hwndFrame);
    bool pageFocused = HwndIsFocused(win->hwndPageEdit);
    AutoFreeStr pageInput;
    DWORD pageStart = 0, pageEnd = 0;
    if (pageFocused) {
        pageInput.SetCopy(HwndGetTextTemp(win->hwndPageEdit));
        SendMessageW(win->hwndPageEdit, EM_GETSEL, (WPARAM)&pageStart, (LPARAM)&pageEnd);
    }
    bool busy = win->toolbarLayoutBusy;
    win->toolbarLayoutBusy = true;
    bool visible = IsWindowStyleSet(toolbar, WS_VISIBLE);
    if (visible) SendMessageW(toolbar, WM_SETREDRAW, FALSE, 0);

    int iconSize = 0, iconDy = 0;
    HIMAGELIST images = (HIMAGELIST)SendMessageW(toolbar, TB_GETIMAGELIST, 0, 0);
    ImageList_GetIconSize(images, &iconSize, &iconDy);
    if (dpi != win->toolbarDpi) {
        iconSize = SetToolbarIconsImageList(win);
        TBMETRICS metrics{};
        metrics.cbSize = sizeof(metrics);
        metrics.dwMask = TBMF_PAD | TBMF_BUTTONSPACING;
        metrics.cxPad = MulDiv(win->toolbarBasePadding.dx, dpi, win->toolbarMetricsDpi);
        metrics.cyPad = MulDiv(win->toolbarBasePadding.dy, dpi, win->toolbarMetricsDpi);
        metrics.cxButtonSpacing = MulDiv(win->toolbarBaseSpacing.dx, dpi, win->toolbarMetricsDpi);
        metrics.cyButtonSpacing = MulDiv(win->toolbarBaseSpacing.dy, dpi, win->toolbarMetricsDpi);
        TbSetMetrics(toolbar, &metrics);
        int sepDx = DpiScale(win->hwndFrame, 8);
        for (int i = 0; i < kButtonsCount; i++) {
            if (gToolbarButtons[i].cmdId != 0) continue;
            TBBUTTONINFOW info{};
            info.cbSize = sizeof(info);
            info.dwMask = TBIF_BYINDEX | TBIF_SIZE;
            info.cx = (WORD)sepDx;
            SendMessageW(toolbar, TB_SETBUTTONINFOW, i, (LPARAM)&info);
        }
        SendMessageW(toolbar, TB_SETBUTTONSIZE, 0, MAKELPARAM(iconSize, iconSize));
        win->toolbarDpi = dpi;
    }

    int yPad = DpiScale(win->hwndFrame, 2);
    int fontSize = (GetAppFontSize() * gGlobalPrefs->toolbarSize) / kDefaultIconSize;
    int maxFontSize = iconSize - yPad * 2 - 2;
    if (fontSize > maxFontSize) fontSize = maxFontSize;
    HFONT font = GetDefaultGuiFontOfSize(fontSize);
    // InvalidateUiFonts may have deleted the old handles even at the same DPI.
    HWND textControls[] = {toolbar, win->hwndPageEdit, win->hwndPageTotal, ToolbarFindEdit(win)};
    for (HWND child : textControls) {
        if (child) SetWindowFont(child, font, FALSE);
    }
    RECT page{};
    GetWindowRect(win->hwndPageBg, &page);
    MapWindowPoints(HWND_DESKTOP, toolbar, (POINT*)&page, 2);
    // Keep the current width. UpdateToolbarPageText recomputes it from the new font.
    MoveToolbarChildIfChanged(win->hwndPageBg, page.left, page.top, page.right - page.left, iconSize + 2, false);
    UpdateToolbarPageText(win, -1);
    if (pageFocused) {
        if (!str::Eq(HwndGetTextTemp(win->hwndPageEdit), pageInput.Get())) {
            HwndSetText(win->hwndPageEdit, pageInput.Get());
        }
        SendMessageW(win->hwndPageEdit, EM_SETSEL, pageStart, pageEnd);
    }
    UpdateToolbarFindText(win);
    SendMessageW(toolbar, TB_AUTOSIZE, 0, 0);
    REBARBANDINFOW band{};
    band.cbSize = sizeof(band);
    band.fMask = RBBIM_CHILDSIZE;
    band.cyMinChild = HIWORD(SendMessageW(toolbar, TB_GETBUTTONSIZE, 0, 0));
    SendMessageW(win->hwndReBar, RB_SETBANDINFOW, 0, (LPARAM)&band);

    win->toolbarLayoutBusy = busy;
    ToolbarFindLayout(win);
    if (visible) SendMessageW(toolbar, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(toolbar, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    win->lastLayoutState = {};
}

void ReCreateToolbar(MainWindow* win) {
    HWND oldEdit = ToolbarFindEdit(win);
    AutoFreeStr query;
    query.SetCopy(oldEdit ? HwndGetTextTemp(oldEdit) : "");
    DWORD start = 0, end = 0;
    bool focused = oldEdit && HwndIsFocused(oldEdit);
    if (oldEdit) SendMessageW(oldEdit, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
    if (win->hwndReBar) {
        HwndDestroyWindowSafe(&win->hwndPageEdit);
        HwndDestroyWindowSafe(&win->hwndPageBg);
        HwndDestroyWindowSafe(&win->hwndPageTotal);
        HwndDestroyWindowSafe(&win->hwndToolbar);
        HwndDestroyWindowSafe(&win->hwndReBar);
    }
    win->hwndToolbarFind = nullptr;
    if (win->hwndFindEdit == oldEdit) win->hwndFindEdit = nullptr;
    CreateToolbar(win);
    win->lastLayoutState = {};
    RelayoutWindow(win);
    ToolbarFindSetText(win, query.Get() ? query.Get() : "", true);
    HWND edit = ToolbarFindEdit(win);
    if (edit) {
        SendMessageW(edit, EM_SETSEL, start, end);
        if (focused) HwndSetFocus(edit);
    }
}

// --- Menu bar as rebar control (used when tabs are in titlebar) ---

constexpr int kMenuBarCmdFirst = 50000;
constexpr int kMenuBarCmdLast = 50020;

struct MenuBarPopupNav {
    MainWindow* win = nullptr;
    HMENU rootMenu = nullptr;
    HMENU currentMenu = nullptr;
    UINT currentFlags = 0;
    int nextMenuIdx = -1;
};

static MenuBarPopupNav gMenuBarPopupNav;

static LRESULT CALLBACK MenuBarReBarWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass,
                                            DWORD_PTR dwRefData) {
    if (WM_ERASEBKGND == uMsg) {
        // always paint background with theme color to avoid gray strips in light theme
        HDC hdc = (HDC)wParam;
        RECT rect;
        GetClientRect(hWnd, &rect);
        COLORREF bgCol = ThemeChromeBackgroundColor();
        auto bgBrush = CreateSolidBrush(bgCol);
        FillRect(hdc, &rect, bgBrush);
        DeleteObject(bgBrush);
        return 1;
    }
    if (WM_MOUSEMOVE == uMsg) {
        FullscreenToolbarOnMouse(hWnd);
    }
    if (WM_NOTIFY == uMsg) {
        auto win = FindMainWindowByHwnd(hWnd);
        NMHDR* hdr = (NMHDR*)lParam;
        if (win && hdr->code == NM_CUSTOMDRAW && hdr->hwndFrom == win->hwndMenuToolbar) {
            NMTBCUSTOMDRAW* custDraw = (NMTBCUSTOMDRAW*)hdr;
            switch (custDraw->nmcd.dwDrawStage) {
                case CDDS_PREPAINT: {
                    // Default toolbar chrome paints the pressed top-level item white.
                    HBRUSH brush = CreateSolidBrush(ThemeChromeBackgroundColor());
                    FillRect(custDraw->nmcd.hdc, &custDraw->nmcd.rc, brush);
                    DeleteObject(brush);
                    return CDRF_NOTIFYITEMDRAW;
                }
                case CDDS_ITEMPREPAINT: {
                    UINT itemState = custDraw->nmcd.uItemState;
                    COLORREF textCol = ThemeWindowTextColor();
                    if (itemState & CDIS_DISABLED) {
                        textCol = ThemeWindowTextDisabledColor();
                    }
                    int menuIdx = (int)custDraw->nmcd.dwItemSpec;
                    if (menuIdx >= kMenuBarCmdFirst) {
                        menuIdx -= kMenuBarCmdFirst;
                    }
                    bool open = gMenuBarPopupNav.win == win && gMenuBarPopupNav.nextMenuIdx == menuIdx;
                    bool pressed = (itemState & CDIS_SELECTED) != 0;
                    bool hot = (itemState & CDIS_HOT) != 0;
                    COLORREF bg = ThemeChromeBackgroundColor();
                    COLORREF fill = bg;
                    if (open || pressed) {
                        fill = ThemeUsesDarkChrome() ? ThemeMenuColors().selected : AccentColor(bg, 22);
                    } else if (hot) {
                        fill = ThemeUsesDarkChrome() ? ThemeMenuColors().hover : AccentColor(bg, -10);
                    }
                    // Paint the whole item ourselves. Letting the toolbar draw the
                    // pressed text after we change its state crashed inside comctl32.
                    HBRUSH brush = CreateSolidBrush(fill);
                    FillRect(custDraw->nmcd.hdc, &custDraw->nmcd.rc, brush);
                    DeleteObject(brush);
                    WCHAR label[128]{};
                    if (win->menu && menuIdx >= 0) {
                        MENUITEMINFOW mii{};
                        mii.cbSize = sizeof(mii);
                        mii.fMask = MIIM_STRING;
                        mii.dwTypeData = label;
                        mii.cch = dimof(label);
                        GetMenuItemInfoW(win->menu, (UINT)menuIdx, TRUE, &mii);
                    }
                    int saved = SaveDC(custDraw->nmcd.hdc);
                    SetBkMode(custDraw->nmcd.hdc, TRANSPARENT);
                    SetTextColor(custDraw->nmcd.hdc, textCol);
                    SelectObject(custDraw->nmcd.hdc, GetAppMenuFontForHwnd(win->hwndMenuToolbar));
                    DrawTextW(custDraw->nmcd.hdc, label, -1, &custDraw->nmcd.rc,
                              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    RestoreDC(custDraw->nmcd.hdc, saved);
                    return CDRF_SKIPDEFAULT;
                }
            }
        }
    }
    if (WM_NCDESTROY == uMsg) {
        RemoveWindowSubclass(hWnd, MenuBarReBarWndProc, uIdSubclass);
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

static LRESULT CALLBACK MenuBarToolbarWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass,
                                              DWORD_PTR dwRefData) {
    if ((uMsg == WM_PAINT || uMsg == WM_PRINTCLIENT) && dwRefData != GetUiFontGeneration()) {
        // Settings reloads invalidate shared fonts in every window. A toolbar
        // keeps its WM_SETFONT handle, which may already have been reused for
        // another GDI object by the time an older window paints again.
        SetWindowSubclass(hWnd, MenuBarToolbarWndProc, uIdSubclass, GetUiFontGeneration());
        SendMessageW(hWnd, WM_SETFONT, (WPARAM)GetAppMenuFontForHwnd(hWnd), FALSE);
        SendMessageW(hWnd, TB_AUTOSIZE, 0, 0);
    }
    if (WM_MOUSEMOVE == uMsg) {
        FullscreenToolbarOnMouse(hWnd);
    }
    if (WM_ERASEBKGND == uMsg) {
        // don't erase background here; toolbar paints its own background during WM_PAINT
        // filling here causes visible flicker (erase then paint) during window resize
        return 1;
    }
    if (WM_NCDESTROY == uMsg) {
        RemoveWindowSubclass(hWnd, MenuBarToolbarWndProc, uIdSubclass);
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

bool TestMenuBarFontInvalidation() {
    HWND parent = CreateWindowExW(0, L"STATIC", L"Menu font test", WS_OVERLAPPED, 0, 0, 800, 100, nullptr, nullptr,
                                  GetModuleHandle(nullptr), nullptr);
    if (!parent) {
        return false;
    }
    defer {
        DestroyWindow(parent);
    };
    HWND bars[3]{};
    bool ok = true;
    for (int i = 0; i < dimof(bars); i++) {
        bars[i] = CreateWindowExW(0, TOOLBARCLASSNAME, nullptr, WS_CHILD | TBSTYLE_LIST, 0, 0, 800, 30, parent, nullptr,
                                  GetModuleHandle(nullptr), nullptr);
        if (!bars[i]) {
            return false;
        }
        SendMessageW(bars[i], TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
        SetWindowSubclass(bars[i], MenuBarToolbarWndProc, 0, GetUiFontGeneration());
        HwndSetFont(bars[i], GetAppMenuFontForHwnd(bars[i]));
        TBBUTTON button{};
        button.iBitmap = I_IMAGENONE;
        button.fsState = TBSTATE_ENABLED;
        button.fsStyle = BTNS_AUTOSIZE | BTNS_SHOWTEXT;
        button.iString = (INT_PTR)L"File / View / Settings";
        SendMessageW(bars[i], TB_ADDBUTTONS, 1, (LPARAM)&button);
    }
    // Older windows must recover even when they never receive activation or
    // DPI messages after another process causes the settings to reload.
    for (int pass = 0; pass < 3; pass++) {
        InvalidateUiFonts();
        // Populate another DPI first so GDI can reuse a deleted handle for a
        // different font, as when a second window opens on another monitor.
        GetAppMenuFontForDpi(DpiGet(bars[0]) == 120 ? 96 : 120);
        for (HWND bar : bars) {
            HDC dc = GetDC(bar);
            if (!dc) {
                return false;
            }
            SendMessageW(bar, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT);
            ReleaseDC(bar, dc);
            HFONT actual = (HFONT)SendMessageW(bar, WM_GETFONT, 0, 0);
            LOGFONTW lf{};
            RECT item{};
            ok = actual == GetAppMenuFontForHwnd(bar) && GetObjectW(actual, sizeof(lf), &lf) &&
                 SendMessageW(bar, TB_GETITEMRECT, 0, (LPARAM)&item) && item.right > item.left && ok;
        }
    }
    return ok;
}

// track when a menu popup was last dismissed so a second click on the same
// menu bar button closes the popup instead of immediately reopening it
static int gMenuBarLastDismissedIdx = -1;
static DWORD gMenuBarLastDismissedTick = 0;

static bool ShouldSwitchCustomMenuBarPopup(UINT vk) {
    if (!gMenuBarPopupNav.win || !gMenuBarPopupNav.rootMenu) {
        return false;
    }
    if (!gMenuBarPopupNav.currentMenu || gMenuBarPopupNav.currentMenu != gMenuBarPopupNav.rootMenu) {
        return false;
    }
    if (bit::IsMaskSet(gMenuBarPopupNav.currentFlags, (UINT)MF_POPUP)) {
        return false;
    }

    int menuCount = GetMenuItemCount(gMenuBarPopupNav.win->menu);
    if (menuCount <= 1) {
        return false;
    }

    int step = 0;
    if (vk == VK_LEFT) {
        step = -1;
    } else if (vk == VK_RIGHT) {
        step = 1;
    }
    if (step == 0) {
        return false;
    }

    gMenuBarPopupNav.nextMenuIdx += step;
    if (gMenuBarPopupNav.nextMenuIdx < 0) {
        gMenuBarPopupNav.nextMenuIdx = menuCount - 1;
    } else if (gMenuBarPopupNav.nextMenuIdx >= menuCount) {
        gMenuBarPopupNav.nextMenuIdx = 0;
    }
    return true;
}

// check if mouse is over a different toolbar button and switch to it
static bool ShouldSwitchMenuBarOnMouseMove() {
    if (!gMenuBarPopupNav.win || !gMenuBarPopupNav.win->hwndMenuToolbar) {
        return false;
    }
    HWND hwndTb = gMenuBarPopupNav.win->hwndMenuToolbar;

    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(hwndTb, &pt);

    // hit-test the toolbar
    int btnCount = (int)SendMessageW(hwndTb, TB_BUTTONCOUNT, 0, 0);
    for (int i = 0; i < btnCount; i++) {
        RECT rc;
        SendMessageW(hwndTb, TB_GETITEMRECT, i, (LPARAM)&rc);
        if (PtInRect(&rc, pt)) {
            TBBUTTON tb{};
            SendMessageW(hwndTb, TB_GETBUTTON, i, (LPARAM)&tb);
            int menuIdx = tb.idCommand - kMenuBarCmdFirst;
            if (menuIdx != gMenuBarPopupNav.nextMenuIdx) {
                gMenuBarPopupNav.nextMenuIdx = menuIdx;
                return true;
            }
            return false;
        }
    }
    return false;
}

static LRESULT CALLBACK MenuBarMsgFilterHook(int code, WPARAM wParam, LPARAM lParam) {
    if (code == MSGF_MENU && gMenuBarPopupNav.win) {
        MSG* msg = (MSG*)lParam;
        if ((msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN) &&
            ShouldSwitchCustomMenuBarPopup((UINT)msg->wParam)) {
            EndMenu();
            return 1;
        }
        if (msg->message == WM_MOUSEMOVE && ShouldSwitchMenuBarOnMouseMove()) {
            EndMenu();
            return 1;
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

void UpdateCustomMenuBarMenuSelect(MainWindow* win, WPARAM wp, LPARAM lp) {
    if (gMenuBarPopupNav.win != win) {
        return;
    }

    UINT flags = HIWORD(wp);
    HMENU menu = (HMENU)lp;
    if (flags == 0xFFFF && !menu) {
        gMenuBarPopupNav.currentMenu = nullptr;
        gMenuBarPopupNav.currentFlags = 0;
        return;
    }

    gMenuBarPopupNav.currentMenu = menu;
    gMenuBarPopupNav.currentFlags = flags;
}

void RebuildMenuBarButtons(MainWindow* win) {
    HWND hwndMb = win->hwndMenuToolbar;
    if (!hwndMb) {
        return;
    }

    // remove existing buttons
    while (SendMessageW(hwndMb, TB_DELETEBUTTON, 0, 0)) {
    }

    HMENU menu = win->menu;
    int count = GetMenuItemCount(menu);
    if (count <= 0) {
        return;
    }

    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(MENUITEMINFOW);
    mii.fMask = MIIM_SUBMENU | MIIM_STRING;

    for (int i = 0; i < count && i < (kMenuBarCmdLast - kMenuBarCmdFirst); i++) {
        mii.dwTypeData = nullptr;
        mii.cch = 0;
        GetMenuItemInfoW(menu, i, TRUE, &mii);
        if (!mii.hSubMenu || !mii.cch) {
            continue;
        }
        mii.cch++;
        AutoFreeWStr name(AllocArray<WCHAR>(mii.cch));
        mii.dwTypeData = name;
        GetMenuItemInfoW(menu, i, TRUE, &mii);

        LRESULT strIdx = SendMessageW(hwndMb, TB_ADDSTRING, 0, (LPARAM)name.Get());

        TBBUTTON b{};
        b.iBitmap = I_IMAGENONE;
        b.idCommand = kMenuBarCmdFirst + i;
        b.fsState = TBSTATE_ENABLED;
        b.fsStyle = BTNS_AUTOSIZE | BTNS_SHOWTEXT;
        b.iString = (INT_PTR)strIdx;
        SendMessageW(hwndMb, TB_ADDBUTTONS, 1, (LPARAM)&b);
    }
}

void CreateMenuBarRebar(MainWindow* win) {
    if (win->hwndMenuReBar) {
        return;
    }

    bool isRtl = IsUIRtl();
    HINSTANCE hinst = GetModuleHandle(nullptr);
    HWND hwndParent = win->hwndFrame;

    // create hidden; caller shows after RelayoutWindow positions it
    // no WS_BORDER (avoids 1px gap) and no RBS_BANDBORDERS (avoids gray band separators)
    DWORD style = WS_CHILD | WS_CLIPCHILDREN | RBS_VARHEIGHT;
    style |= CCS_NODIVIDER | CCS_NOPARENTALIGN;
    DWORD exStyle = WS_EX_TOOLWINDOW;
    if (isRtl) {
        exStyle |= WS_EX_LAYOUTRTL;
    }

    win->hwndMenuReBar = CreateWindowExW(exStyle, REBARCLASSNAME, nullptr, style, 0, 0, 0, 0, hwndParent,
                                         (HMENU)IDC_MENUBAR_REBAR, hinst, nullptr);
    SetWindowSubclass(win->hwndMenuReBar, MenuBarReBarWndProc, 0, 0);

    REBARINFO rbi{};
    rbi.cbSize = sizeof(REBARINFO);
    SendMessageW(win->hwndMenuReBar, RB_SETBARINFO, 0, (LPARAM)&rbi);
    SendMessageW(win->hwndMenuReBar, RB_SETBKCOLOR, 0, ThemeChromeBackgroundColor());

    style = WS_CHILD | WS_CLIPSIBLINGS | TBSTYLE_FLAT | TBSTYLE_LIST;
    style |= CCS_NODIVIDER | CCS_NOPARENTALIGN;
    exStyle = 0;
    if (isRtl) {
        exStyle |= WS_EX_LAYOUTRTL;
    }

    win->hwndMenuToolbar = CreateWindowExW(exStyle, TOOLBARCLASSNAME, nullptr, style, 0, 0, 0, 0, win->hwndMenuReBar,
                                           (HMENU)IDC_MENUBAR, hinst, nullptr);
    SetWindowSubclass(win->hwndMenuToolbar, MenuBarToolbarWndProc, 0, GetUiFontGeneration());
    SendMessageW(win->hwndMenuToolbar, TB_BUTTONSTRUCTSIZE, (WPARAM)sizeof(TBBUTTON), 0);

    if (!UseDarkModeLib() || !DarkMode::isEnabled()) {
        if (ThemeUsesDarkChrome()) {
            SetWindowTheme(win->hwndMenuToolbar, L"", L"");
        }
    }

    HFONT font = GetAppMenuFontForHwnd(win->hwndFrame);
    HwndSetFont(win->hwndMenuToolbar, font);

    LRESULT tbExStyle = SendMessageW(win->hwndMenuToolbar, TB_GETEXTENDEDSTYLE, 0, 0);
    tbExStyle |= TBSTYLE_EX_MIXEDBUTTONS;
    SendMessageW(win->hwndMenuToolbar, TB_SETEXTENDEDSTYLE, 0, tbExStyle);

    RebuildMenuBarButtons(win);

    RECT rc;
    LRESULT res = SendMessageW(win->hwndMenuToolbar, TB_GETITEMRECT, 0, (LPARAM)&rc);
    if (!res) {
        rc.left = rc.right = rc.top = rc.bottom = 0;
    }

    ShowWindow(win->hwndMenuToolbar, SW_SHOW);

    REBARBANDINFOW rbBand{};
    rbBand.cbSize = sizeof(REBARBANDINFOW);
    rbBand.fMask = RBBIM_STYLE | RBBIM_CHILD | RBBIM_CHILDSIZE;
    rbBand.fStyle = RBBS_FIXEDSIZE;
    rbBand.hwndChild = win->hwndMenuToolbar;
    rbBand.cxMinChild = 0;
    rbBand.cyMinChild = (rc.bottom - rc.top) + 2 * rc.top;
    rbBand.cx = 0;
    SendMessageW(win->hwndMenuReBar, RB_INSERTBAND, (WPARAM)-1, (LPARAM)&rbBand);

    if (UseDarkModeLib()) {
        DarkMode::setWindowNotifyCustomDrawSubclass(win->hwndMenuReBar);
        DarkMode::setChildCtrlsSubclassAndTheme(win->hwndMenuReBar);
    }
}

void ShowMenuBarRebar(MainWindow* win) {
    if (win->hwndMenuReBar) {
        ShowWindow(win->hwndMenuReBar, SW_SHOW);
    }
}

void DestroyMenuBarRebar(MainWindow* win) {
    HwndDestroyWindowSafe(&win->hwndMenuToolbar);
    HwndDestroyWindowSafe(&win->hwndMenuReBar);
}

bool IsShowingMenuBarRebar(MainWindow* win) {
    if (!win->hwndMenuReBar) {
        return false;
    }
    if (win->presentation) {
        return false;
    }
    return true;
}

bool HandleMenuBarCommand(MainWindow* win, int cmdId) {
    if (cmdId < kMenuBarCmdFirst || cmdId >= kMenuBarCmdLast) {
        return false;
    }
    if (!win->hwndMenuToolbar) {
        return false;
    }

    int menuCount = GetMenuItemCount(win->menu);
    int menuIdx = cmdId - kMenuBarCmdFirst;

    // if same button was clicked shortly after dismissing its popup, treat as toggle-close
    DWORD now = GetTickCount();
    if (menuIdx == gMenuBarLastDismissedIdx && (now - gMenuBarLastDismissedTick) < 500) {
        gMenuBarLastDismissedIdx = -1;
        return true;
    }

    UINT flags = TPM_LEFTALIGN | TPM_TOPALIGN;
    if (IsUIRtl()) {
        flags = TPM_RIGHTALIGN | TPM_TOPALIGN;
    }

    for (;;) {
        HMENU subMenu = GetSubMenu(win->menu, menuIdx);
        if (!subMenu) {
            return true;
        }

        // get button rect in screen coordinates
        RECT btnRect{};
        int btnCmdId = kMenuBarCmdFirst + menuIdx;
        int btnIdx = (int)SendMessageW(win->hwndMenuToolbar, TB_COMMANDTOINDEX, btnCmdId, 0);
        SendMessageW(win->hwndMenuToolbar, TB_GETITEMRECT, btnIdx, (LPARAM)&btnRect);
        MapWindowPoints(win->hwndMenuToolbar, nullptr, (POINT*)&btnRect, 2);
        Rect anchor = ToRect(btnRect);
        Rect exclude = anchor;
        exclude.Inflate(DpiScale(win->hwndFrame, 4), DpiScale(win->hwndFrame, 4));
        TPMPARAMS tpm{};
        tpm.cbSize = sizeof(TPMPARAMS);
        tpm.rcExclude = ToRECT(exclude);

        gMenuBarPopupNav.win = win;
        gMenuBarPopupNav.rootMenu = subMenu;
        gMenuBarPopupNav.currentMenu = subMenu;
        gMenuBarPopupNav.currentFlags = 0;
        gMenuBarPopupNav.nextMenuIdx = menuIdx;
        InvalidateRect(win->hwndMenuToolbar, nullptr, FALSE);
        UpdateWindow(win->hwndMenuToolbar);

        MenuRefreshStateForWindow(win);
        // Current popup only; nested (Theme / fonts / …) marked on their INITMENUPOPUP.
        MarkMenuOwnerDraw(subMenu, false, false);
        SetForegroundWindow(win->hwndFrame);
        HHOOK hook = SetWindowsHookExW(WH_MSGFILTER, MenuBarMsgFilterHook, nullptr, GetCurrentThreadId());
        TrackPopupMenuEx(subMenu, flags, anchor.x, anchor.y + anchor.dy, win->hwndFrame, &tpm);
        PostMessageW(win->hwndFrame, WM_NULL, 0, 0);
        if (hook) {
            UnhookWindowsHookEx(hook);
        }

        int nextMenuIdx = gMenuBarPopupNav.nextMenuIdx;
        gMenuBarPopupNav = {};
        InvalidateRect(win->hwndMenuToolbar, nullptr, FALSE);
        if (nextMenuIdx == menuIdx || menuCount <= 1) {
            gMenuBarLastDismissedIdx = menuIdx;
            gMenuBarLastDismissedTick = GetTickCount();
            break;
        }
        menuIdx = nextMenuIdx;
    }

    return true;
}

// Activate a menu bar button by accelerator key (Alt+letter).
// If accel is 0, activate the first menu item.
// Returns true if handled.
bool ActivateMenuBarByAccel(MainWindow* win, WCHAR accel) {
    if (!win->hwndMenuToolbar || !win->menu) {
        return false;
    }

    int count = GetMenuItemCount(win->menu);
    if (count <= 0) {
        return false;
    }

    // if accel is 0 (bare Alt press), open the first menu
    if (accel == 0) {
        return HandleMenuBarCommand(win, kMenuBarCmdFirst);
    }

    // normalize to uppercase for matching
    if (accel >= 'a' && accel <= 'z') {
        accel -= 'a' - 'A';
    }

    // find the menu item whose text has &<accel>
    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(MENUITEMINFOW);
    mii.fMask = MIIM_STRING;

    for (int i = 0; i < count && i < (kMenuBarCmdLast - kMenuBarCmdFirst); i++) {
        mii.dwTypeData = nullptr;
        mii.cch = 0;
        GetMenuItemInfoW(win->menu, i, TRUE, &mii);
        if (!mii.cch) {
            continue;
        }
        mii.cch++;
        AutoFreeWStr name(AllocArray<WCHAR>(mii.cch));
        mii.dwTypeData = name;
        GetMenuItemInfoW(win->menu, i, TRUE, &mii);

        // look for &X where X matches accel
        for (WCHAR* p = name.Get(); *p; p++) {
            if (*p == '&' && p[1]) {
                WCHAR ch = p[1];
                if (ch >= 'a' && ch <= 'z') {
                    ch -= 'a' - 'A';
                }
                if (ch == accel) {
                    return HandleMenuBarCommand(win, kMenuBarCmdFirst + i);
                }
                break;
            }
        }
    }

    return false;
}
