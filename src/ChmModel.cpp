/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/Dict.h"
#include "utils/UITask.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"

#include "wingui/HtmlWindow.h"
#include "wingui/ChmWebView.h"
#include "wingui/UIModels.h"

#include "Settings.h"
#include "DisplayMode.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EbookBase.h"
#include "ChmFile.h"
#include "GlobalPrefs.h"
#include "ChmModel.h"
#include "Theme.h"
#include "PdfDarkMode.h"
#include "utils/GuessFileType.h"

#include "utils/Log.h"

static const char* gChmDarkCss = R"(<style type="text/css" id="sumatrapdf-chm-dark">
html {
  color-scheme: dark;
  background-color: #282A36 !important;
}
body {
  background-color: #282A36 !important;
  color: #F8F8F2 !important;
}
table, td, th, tr, div, p, li, span, font, pre, dt, dd {
  color: #F8F8F2 !important;
}
td, th, tr, table {
  background-color: #282A36 !important;
  border-color: #8b949e !important;
  border-top-color: #8b949e !important;
  border-right-color: #8b949e !important;
  border-bottom-color: #8b949e !important;
  border-left-color: #8b949e !important;
}
a, a:link, a:visited, a:hover, a:active {
  color: #BD93F9 !important;
}
h1, h2, h3, h4, h5, h6 {
  color: #F8F8F2 !important;
}
hr {
  border-color: #44475A !important;
}
#left, #left .toc, #left .index, #left .search, #left .quick, #left .quick .main, #main, #right, #frame,
#head .h-tabs, #head .h-tabs li, #head .h-tabs button {
  background-color: #282A36 !important;
  color: #F8F8F2 !important;
}
#head .h-tabs .selected, #head .h-tabs li:hover {
  background-color: #44475A !important;
  color: #F8F8F2 !important;
}
#left .tab, #left .list, #left input, #left select, #left option, #left textarea,
.lyt_left, .lyt_left [class^="lyt_tab_page_"], .lyt_left .lyt_list, .lyt_left .lyt_quick,
.lyt_left .lyt_quick_main, .lyt_left input, .lyt_left select, .lyt_left option, .lyt_left textarea,
.lyt_main, .lyt_right, .lyt_frame, .lyt_head .lyt_tab_row, .lyt_head .lyt_tab_row li,
.lyt_head .lyt_tab_row button {
  background-color: #282A36 !important;
  color: #F8F8F2 !important;
}
#left input, #left select, .lyt_left input, .lyt_left select, #left .list, .lyt_left .lyt_list {
  border-color: #6b6b6b !important;
}
#left .list > a:hover, #left .list > a.selected,
.lyt_left .lyt_list > a:hover, .lyt_left .lyt_list > a.selected,
.lyt_head .lyt_tab_row .selected, .lyt_head .lyt_tab_row li:hover {
  background-color: #44475A !important;
  color: #F8F8F2 !important;
}
#left ul, #left button, #left label, .lyt_left ul, .lyt_left button, .lyt_left label {
  color: #F8F8F2 !important;
}
/* Page links and expand-only categories share the sidebar text color. */
#left a, #left a:link, #left a:visited, #left a:hover, #left a:active,
.lyt_left a, .lyt_left a:link, .lyt_left a:visited, .lyt_left a:hover, .lyt_left a:active {
  color: #F8F8F2 !important;
}
pre, code {
  background-color: #1E1F29 !important;
  color: #F8F8F2 !important;
}
/* The page-wide li/a colors above cancel the help toolbar hover.
   Keep idle icons muted and brighten them on hover, including a short fade. */
#head, #head div, #head li, #head span, #head button,
#head a, #head a:link, #head a:visited,
.lyt_head, .lyt_head div, .lyt_head li, .lyt_head span, .lyt_head button,
.lyt_head a, .lyt_head a:link, .lyt_head a:visited {
  color: #A3A3A3 !important;
}
#head, .lyt_head {
  background-color: #171717 !important;
}
#head li, #head li button, #head li a,
.lyt_head li, .lyt_head li button, .lyt_head li a {
  transition: color .15s ease, background-color .15s ease;
}
#head li:hover, #head li:hover button, #head li:hover span,
#head li:hover a, #head li:hover a:link, #head li:hover a:visited,
.lyt_head li:hover, .lyt_head li:hover button, .lyt_head li:hover span,
.lyt_head li:hover a, .lyt_head li:hover a:link, .lyt_head li:hover a:visited {
  color: #FFFFFF !important;
  background-color: #2A2A2A !important;
}
#head .selected, #head .selected button, #head li.selected:hover,
.lyt_head .selected, .lyt_head .selected button, .lyt_head li.selected:hover {
  background-color: #6A6E72 !important;
  color: #FFFFFF !important;
}
</style>
)";

static const char* gChmBlackCss = R"(<style type="text/css" id="sumatrapdf-chm-black">
html {
  color-scheme: dark;
  background-color: #000000 !important;
}
body {
  background-color: #000000 !important;
  color: #e8eaed !important;
}
table, td, th, tr, div, p, li, span, font, pre, dt, dd {
  color: #e8eaed !important;
}
td, th, tr, table {
  background-color: #000000 !important;
  border-color: #8b949e !important;
  border-top-color: #8b949e !important;
  border-right-color: #8b949e !important;
  border-bottom-color: #8b949e !important;
  border-left-color: #8b949e !important;
}
a, a:link, a:visited, a:hover, a:active {
  color: #93c5fd !important;
}
h1, h2, h3, h4, h5, h6 {
  color: #f9fafb !important;
}
hr {
  border-color: #374151 !important;
}
#left, #left .toc, #left .index, #left .search, #left .quick, #left .quick .main, #main, #right, #frame,
#head .h-tabs, #head .h-tabs li, #head .h-tabs button {
  background-color: #000000 !important;
  color: #e8eaed !important;
}
#head .h-tabs .selected, #head .h-tabs li:hover {
  background-color: #1f2937 !important;
  color: #f9fafb !important;
}
#left .tab, #left .list, #left input, #left select, #left option, #left textarea,
.lyt_left, .lyt_left [class^="lyt_tab_page_"], .lyt_left .lyt_list, .lyt_left .lyt_quick,
.lyt_left .lyt_quick_main, .lyt_left input, .lyt_left select, .lyt_left option, .lyt_left textarea,
.lyt_main, .lyt_right, .lyt_frame, .lyt_head .lyt_tab_row, .lyt_head .lyt_tab_row li,
.lyt_head .lyt_tab_row button {
  background-color: #000000 !important;
  color: #e8eaed !important;
}
#left input, #left select, .lyt_left input, .lyt_left select, #left .list, .lyt_left .lyt_list {
  border-color: #6b6b6b !important;
}
#left .list > a:hover, #left .list > a.selected,
.lyt_left .lyt_list > a:hover, .lyt_left .lyt_list > a.selected,
.lyt_head .lyt_tab_row .selected, .lyt_head .lyt_tab_row li:hover {
  background-color: #1f2937 !important;
  color: #e8eaed !important;
}
#left ul, #left button, #left label, .lyt_left ul, .lyt_left button, .lyt_left label {
  color: #e8eaed !important;
}
/* Page links and expand-only categories share the sidebar text color. */
#left a, #left a:link, #left a:visited, #left a:hover, #left a:active,
.lyt_left a, .lyt_left a:link, .lyt_left a:visited, .lyt_left a:hover, .lyt_left a:active {
  color: #e8eaed !important;
}
pre, code {
  background-color: #111111 !important;
  color: #e8eaed !important;
}
/* The page-wide li/a colors above cancel the help toolbar hover.
   Keep idle icons muted and brighten them on hover, including a short fade. */
#head, #head div, #head li, #head span, #head button,
#head a, #head a:link, #head a:visited,
.lyt_head, .lyt_head div, .lyt_head li, .lyt_head span, .lyt_head button,
.lyt_head a, .lyt_head a:link, .lyt_head a:visited {
  color: #A3A3A3 !important;
}
#head, .lyt_head {
  background-color: #000000 !important;
}
#head li, #head li button, #head li a,
.lyt_head li, .lyt_head li button, .lyt_head li a {
  transition: color .15s ease, background-color .15s ease;
}
#head li:hover, #head li:hover button, #head li:hover span,
#head li:hover a, #head li:hover a:link, #head li:hover a:visited,
.lyt_head li:hover, .lyt_head li:hover button, .lyt_head li:hover span,
.lyt_head li:hover a, .lyt_head li:hover a:link, .lyt_head li:hover a:visited {
  color: #FFFFFF !important;
  background-color: #1F1F1F !important;
}
#head .selected, #head .selected button, #head li.selected:hover,
.lyt_head .selected, .lyt_head .selected button, .lyt_head li.selected:hover {
  background-color: #6A6E72 !important;
  color: #FFFFFF !important;
}
</style>
)";
static const char* gChmLightEyeCareCss = R"(<style type="text/css" id="sumatrapdf-chm-light">
html, body {
  background-color: %s !important;
  color: %s !important;
}
#left, #left .tab, #left .toc, #left .index, #left .search, #left .list, #left .quick, #left .quick .main,
#main, #right, #frame {
  background-color: %s !important;
  color: %s !important;
}
#left a, #left a:link, #left a:visited {
  color: %s !important;
}
</style>
)";

static bool ChmUrlLooksLikeHtml(const char* url) {
    if (!url) {
        return false;
    }
    Kind kind = GuessFileTypeFromName(url);
    return kind == kindFileHTML;
}

static bool ChmDataLooksLikeHtml(const ByteSlice& data) {
    if (data.empty()) {
        return false;
    }
    const char* s = (const char*)data.data();
    size_t n = data.size();
    while (n > 0 && str::IsWs(*s)) {
        s++;
        n--;
    }
    if (n < 5) {
        return false;
    }
    return str::StartsWithI(s, "<html") || str::StartsWithI(s, "<!doc") || str::StartsWith(s, "<HTML") ||
           str::StartsWith(s, "<!DOC");
}

static TempStr ChmInjectCssTemp(const ByteSlice& html, const char* css) {
    const char* s = (const char*)html.data();
    size_t n = html.size();
    const char* headPos = str::FindI(s, "<head");
    if (headPos) {
        const char* headEnd = str::Find(headPos, ">");
        if (headEnd && headEnd < s + n) {
            headEnd++;
            size_t prefixLen = (size_t)(headEnd - s);
            return str::FormatTemp("%.*s%s%.*s", (int)prefixLen, s, css, (int)(n - prefixLen), headEnd);
        }
    }
    const char* htmlPos = str::FindI(s, "<html");
    if (htmlPos) {
        const char* htmlEnd = str::Find(htmlPos, ">");
        if (htmlEnd && htmlEnd < s + n) {
            htmlEnd++;
            size_t prefixLen = (size_t)(htmlEnd - s);
            return str::FormatTemp("%.*s%s%.*s", (int)prefixLen, s, css, (int)(n - prefixLen), htmlEnd);
        }
    }
    return str::FormatTemp("%s%.*s", css, (int)n, s);
}

static TempStr ChmDragbarCssTemp() {
    // Help pages paint .dragbar #eee. Keep that handle, but use the same
    // separator color as the main window sidebar splitter.
    TempStr bar = SerializeColorTemp(ThemeSidebarSeparatorColor(SidebarSeparatorState::Normal));
    TempStr drag = SerializeColorTemp(ThemeSidebarSeparatorColor(SidebarSeparatorState::Active));
    return str::FormatTemp(
        "<style type=\"text/css\" id=\"sumatrapdf-chm-dragbar\">"
        ".dragbar,.lyt_dragbar{background-color:%s !important;}"
        ".ghostbar,.lyt_ghostbar{background-color:%s !important;}"
        "</style>",
        bar, drag);
}

static TempStr ChmInjectDarkCssTemp(const ByteSlice& html) {
    TempStr css = str::FormatTemp("%s%s", ThemeUsesBlackChrome() ? gChmBlackCss : gChmDarkCss, ChmDragbarCssTemp());
    return ChmInjectCssTemp(html, css);
}

static TempStr ChmInjectLightEyeCareCssTemp(const ByteSlice& html) {
    COLORREF pageCol = ThemeWarmPageBackgroundColor();
    TempStr background = SerializeColorTemp(pageCol);
    TempStr text = SerializeColorTemp(ThemeReadingTextColor());
    // Help pages paint table headers, code blocks and the footer with their own
    // light gray. Keep those bands, but step them off the current paper color.
    TempStr header = SerializeColorTemp(AccentColor(pageCol, 18));
    TempStr bar = SerializeColorTemp(AccentColor(pageCol, 12));
    TempStr line = SerializeColorTemp(ThemeSidebarSeparatorColor(SidebarSeparatorState::Normal));
    TempStr thumb = SerializeColorTemp(AccentColor(pageCol, 44));
    TempStr css = str::FormatTemp(gChmLightEyeCareCss, background, text, background, text, text);
    TempStr newer = str::FormatTemp(
        "<style type=\"text/css\">"
        ".lyt_left,.lyt_left [class^=\"lyt_tab_page_\"],.lyt_left .lyt_list,.lyt_left .lyt_quick,"
        ".lyt_left .lyt_quick_main,.lyt_left input,.lyt_left select,.lyt_left option,"
        ".lyt_main,.lyt_right,.lyt_frame,.lyt_head .lyt_tab_row,.lyt_head .lyt_tab_row li,"
        ".lyt_head .lyt_tab_row button{background-color:%s !important;color:%s !important;}"
        ".lyt_left a,.lyt_left a:link,.lyt_left a:visited{color:%s !important;}"
        "</style>",
        background, text, text);
    TempStr surfaces = str::FormatTemp(
        "<style type=\"text/css\" id=\"sumatrapdf-chm-light-surfaces\">"
        "html{color-scheme:light;scrollbar-color:%s %s;}"
        "::-webkit-scrollbar{width:12px;height:12px;background:%s;}"
        "::-webkit-scrollbar-track{background:%s;}"
        "::-webkit-scrollbar-thumb{background:%s;border-radius:6px;}"
        "th,.tableBorder table th,.tableNoBorder table th,.sectionTitleTab,.sectionTitleTab li.active,"
        "pre.screen,pre.codeblock,.base,.grayBtn,.filterBtn,.filterListBox,.colHidden .colHiddenBody,"
        ".zoomPreload,.zoomPup,.zoomOverlay,.zoomWindow{"
        "background-color:%s !important;background-image:none !important;color:%s !important;}"
        "td,table{background-color:%s !important;}"
        "table,.tableBorder table,.tableBorder table th,.tableBorder table td,.tableNoBorder table,"
        ".tableNoBorder table th,.tableNoBorder table td,.ullinks,.sectionTitleTab,.sectionTitleTab li,"
        ".sectionTitleTab li a{border-color:%s !important;}"
        ".ullinks{border-left-color:%s !important;}"
        ".footerNavBar,.footerNavBar .bottomNavBtn{background-color:%s !important;background-image:none !important;"
        "color:%s !important;}"
        ".footerNavBar .parentlink,.footerNavBar .copyrightBottomBar,.footerNavBar a,"
        ".footerNavBar a:link,.footerNavBar a:visited{color:%s !important;}"
        "</style>",
        thumb, background, background, background, thumb, header, text, background, line, line, bar, text, text);
    css = str::FormatTemp("%s%s%s%s", css, newer, surfaces, ChmDragbarCssTemp());
    return ChmInjectCssTemp(html, css);
}

static IPageDestination* NewChmNamedDest(const char* url, int pageNo) {
    if (!url) {
        return nullptr;
    }
    IPageDestination* dest = nullptr;
    if (IsExternalUrl(url)) {
        dest = new PageDestinationURL(url);
    } else {
        auto pdest = new PageDestination();
        pdest->kind = kindDestinationScrollTo;
        pdest->name = str::Dup(url);
        dest = pdest;
    }
    dest->pageNo = pageNo;
    ReportIf(!dest->kind);
    dest->rect = RectF(DEST_USE_DEFAULT, DEST_USE_DEFAULT, DEST_USE_DEFAULT, DEST_USE_DEFAULT);
    return dest;
}

static TocItem* NewChmTocItem(TocItem* parent, const char* title, int pageNo, const char* url) {
    auto res = new TocItem(parent, title, pageNo);
    res->dest = NewChmNamedDest(url, pageNo);
    return res;
}

class HtmlWindowHandler : public HtmlWindowCallback {
    ChmModel* cm;

  public:
    explicit HtmlWindowHandler(ChmModel* cm) : cm(cm) {}
    ~HtmlWindowHandler() override = default;

    bool OnBeforeNavigate(const char* url, bool newWindow) override { return cm->OnBeforeNavigate(url, newWindow); }
    void OnDocumentComplete(const char* url) override { cm->OnDocumentComplete(url); }
    void OnTopicChanged(const char* url) override { cm->currentTopic.SetCopy(url); }
    void OnLButtonDown() override { cm->OnLButtonDown(); }
    ByteSlice GetDataForUrl(const char* url) override { return cm->GetDataForUrl(url); }
    void DownloadData(const char* url, const ByteSlice& data) override { cm->DownloadData(url, data); }
    void OnActivatePane() override {
        if (cm->cb) {
            cm->cb->ActivateChmPane();
            cm->cb->FocusFrame(true);
        }
    }
    void OnZoomChanged(int zoomPercent) override {
        cm->zoomVirtual = (float)zoomPercent;
        if (cm->cb) {
            cm->cb->ZoomChanged(cm, cm->zoomVirtual);
        }
    }
    void OnDocumentColorScheme(bool dark) override {
        if (cm->cb) {
            cm->cb->ChmDocumentColorScheme(dark);
        }
    }
};

struct ChmTocTraceItem {
    const char* title = nullptr; // owned by ChmModel::poolAllocator
    const char* url = nullptr;   // owned by ChmModel::poolAllocator
    int level = 0;
    int pageNo = 0;
};

ChmModel::ChmModel(DocControllerCallback* cb) : DocController(cb) {
    InitializeCriticalSection(&docAccess);
    poolAlloc = ArenaNew();
}

ChmModel::~ChmModel() {
    EnterCriticalSection(&docAccess);
    // TODO: deleting htmlWindow seems to spin a modal loop which
    //       can lead to WM_PAINT being dispatched for the parent
    //       hwnd and then crashing in SumatraPDF.cpp's DrawDocument
    delete htmlWindow;
    delete htmlWindowCb;
    delete doc;
    delete tocTrace;
    delete tocTree;
    DeleteVecMembers(urlDataCache);
    LeaveCriticalSection(&docAccess);
    DeleteCriticalSection(&docAccess);
    ArenaDelete(poolAlloc);
}

const char* ChmModel::GetFilePath() const {
    return fileName;
}

const char* ChmModel::GetDefaultFileExt() const {
    return ".chm";
}

int ChmModel::PageCount() const {
    return pages.Size();
}

TempStr ChmModel::GetPropertyTemp(const char* name) {
    return doc->GetPropertyTemp(name);
}

int ChmModel::CurrentPageNo() const {
    return currentPageNo;
}

void ChmModel::GoToPage(int pageNo, bool) {
    ReportIf(!ValidPageNo(pageNo));
    if (!ValidPageNo(pageNo)) {
        return;
    }
    DisplayPage(pages.At(pageNo - 1));
}

bool ChmModel::SetParentHwnd(HWND hwnd) {
    // can be already set if tab was restored at startup and then switched away
    // without going through the normal CloseDocumentInCurrentTab path
    if (htmlWindow || htmlWindowCb) {
        RemoveParentHwnd();
    }
    htmlWindowCb = new HtmlWindowHandler(this);
    htmlWindow = CreateChmWebView(hwnd, htmlWindowCb, fileName);
    if (htmlWindow) {
        htmlWindow->SetColorScheme(GetPdfDocumentColorMode() != PdfDocumentColorMode::Light && ThemeUsesDarkChrome());
    } else {
        htmlWindow = HtmlWindow::Create(hwnd, htmlWindowCb);
    }
    if (!htmlWindow) {
        delete htmlWindowCb;
        htmlWindowCb = nullptr;
        return false;
    }
    htmlWindow->EnableAppScrollbars();
    return true;
}

void ChmModel::RemoveParentHwnd() {
    if (!htmlWindow && !htmlWindowCb) {
        return;
    }
    delete htmlWindow;
    htmlWindow = nullptr;
    delete htmlWindowCb;
    htmlWindowCb = nullptr;
}

Point ChmModel::GetScrollPosition() const {
    return htmlWindow ? htmlWindow->GetScrollPosition() : Point{};
}

void ChmModel::RestoreSplitPosition(int page, float zoom, Point scroll, bool newPane) {
    SetZoomVirtual(zoom, nullptr);
    if (!htmlWindow || !ValidPageNo(page)) return;
    if (!newPane && page == CurrentPageNo()) {
        htmlWindow->SetScrollPosition(scroll);
        return;
    }
    pendingScrollPage = page;
    pendingScrollPosition = scroll;
    GoToPage(page, false);
}

void ChmModel::PrintCurrentPage(bool showUI) const {
    if (htmlWindow) {
        htmlWindow->PrintCurrentPage(showUI);
    }
}

void ChmModel::FindInCurrentPage() const {
    if (htmlWindow) {
        htmlWindow->FindInCurrentPage();
    }
}

void ChmModel::SelectAll() const {
    if (htmlWindow) {
        htmlWindow->SelectAll();
    }
}

void ChmModel::CopySelection() const {
    if (htmlWindow) {
        htmlWindow->CopySelection();
    }
}

bool ChmModel::UsesNativeHtmlWindow() const {
    return htmlWindow != nullptr;
}

void ChmModel::ReloadCurrentPageForThemeChange() {
    ClearUrlDataCache();
    if (!htmlWindow || !ValidPageNo(currentPageNo)) {
        return;
    }
    htmlWindow->SetColorScheme(GetPdfDocumentColorMode() != PdfDocumentColorMode::Light && ThemeUsesDarkChrome());
    reloadForTheme = true;
    RestoreCurrentTopic();
    reloadForTheme = false;
}

void ChmModel::SyncSurface() {
    if (htmlWindow) {
        htmlWindow->SyncSurface();
    }
}

bool ChmModel::HasHtmlSidebar() const {
    return htmlWindow && htmlWindow->HasHtmlSidebar();
}

bool ChmModel::IsHtmlSidebarVisible() const {
    return htmlWindow && htmlWindow->IsHtmlSidebarVisible();
}

void ChmModel::ToggleHtmlSidebar() {
    if (htmlWindow) {
        htmlWindow->ToggleHtmlSidebar();
    }
}

void ChmModel::ClearUrlDataCache() {
    ScopedCritSec scope(&docAccess);
    DeleteVecMembers(urlDataCache);
    urlDataCache.Reset();
}

static bool gSendingHtmlWindowMsg = false;

LRESULT ChmModel::PassUIMsg(UINT msg, WPARAM wp, LPARAM lp) const {
    if (!htmlWindow || gSendingHtmlWindowMsg) {
        return 0;
    }
    gSendingHtmlWindowMsg = true;
    auto res = htmlWindow->SendMsg(msg, wp, lp);
    gSendingHtmlWindowMsg = false;
    return res;
}

bool ChmModel::DisplayPage(const char* pageUrl) {
    if (!pageUrl) {
        return false;
    }
    if (IsExternalUrl(pageUrl)) {
        // open external links in an external browser
        // (same as for PDF, XPS, etc. documents)
        if (cb) {
            // TODO: optimize, create just destination
            auto item = NewChmTocItem(nullptr, nullptr, 0, pageUrl);
            cb->GotoLink(item->dest);
            delete item;
        }
        return true;
    }

    TempStr url = url::GetFullPathTemp(pageUrl);
    int pageNo = pages.Find(url) + 1;
    if (pageNo > 0) {
        currentPageNo = pageNo;
    }

    // This is a hack that seems to be needed for some chm files where
    // url starts with "..\" even though it's not accepted by ie as
    // a correct its: url. There's a possibility it breaks some other
    // chm files (I don't know such cases, though).
    // A more robust solution would try to match with the actual
    // names of files inside chm package.
    if (str::StartsWith(pageUrl, "..\\")) {
        pageUrl += 3;
    }

    if (str::StartsWith(pageUrl, "/")) {
        pageUrl++;
    }

    if (htmlWindow && htmlWindow->TracksCurrentTopic()) {
        TempStr topic = str::DupTemp(pageUrl);
        currentTopic.SetCopy(topic);
    }
    if (reloadForTheme) {
        htmlWindow->ReloadForTheme(pageUrl);
    } else {
        htmlWindow->NavigateToDataUrl(pageUrl);
    }
    return pageNo > 0;
}

void ChmModel::RestoreCurrentTopic() {
    if (!htmlWindow) {
        return;
    }
    if (htmlWindow->TracksCurrentTopic() && !currentTopic.empty()) {
        TempStr topic = str::DupTemp(currentTopic);
        DisplayPage(topic);
    } else {
        GoToPage(CurrentPageNo(), false);
    }
}

void ChmModel::ScrollTo(int, RectF, float) {
    ReportIf(true);
}

bool ChmModel::HandleLink(IPageDestination* link, ILinkHandler*) {
    Kind k = link->GetKind();
    if (k != kindDestinationScrollTo) {
        logf("ChmModel::HandleLink: unsupported kind '%s'\n", k);
        ReportIfFast(link->GetKind() != kindDestinationScrollTo);
    }
    char* url = PageDestGetName(link);
    if (DisplayPage(url)) {
        return true;
    }
    int pageNo = PageDestGetPageNo(link);
    GoToPage(pageNo, false);
    return true;
}

bool ChmModel::CanNavigate(int dir) const {
    if (!htmlWindow) {
        return false;
    }
    if (dir < 0) {
        return htmlWindow->canGoBack;
    }
    return htmlWindow->canGoForward;
}

void ChmModel::Navigate(int dir) {
    if (!htmlWindow) {
        return;
    }

    if (dir < 0) {
        for (; dir < 0 && CanNavigate(dir); dir++) {
            htmlWindow->GoBack();
        }
    } else {
        for (; dir > 0 && CanNavigate(dir); dir--) {
            htmlWindow->GoForward();
        }
    }
}

void ChmModel::SetDisplayMode(DisplayMode, bool) {
    // no-op
}

DisplayMode ChmModel::GetDisplayMode() const {
    return DisplayMode::SinglePage;
}

void ChmModel::SetInPresentation(bool) {
    // no-op
}

void ChmModel::SetViewPortSize(Size) {
    // no-op
}

ChmModel* ChmModel::AsChm() {
    return this;
}

void ChmModel::SetZoomVirtual(float zoom, Point*) {
    if (zoom > 0) {
        zoom = limitValue(zoom, kZoomMin, kZoomMax);
    }
    if (zoom <= 0 || !IsValidZoom(zoom)) {
        zoom = 100.0f;
    }
    zoomVirtual = zoom;
    ZoomTo(zoomVirtual);
}

void ChmModel::ZoomTo(float zoomLevel) const {
    if (htmlWindow) {
        htmlWindow->SetZoomPercent((int)zoomLevel);
    }
}

float ChmModel::GetZoomVirtual(bool) const {
    return zoomVirtual;
}

class ChmTocBuilder : public EbookTocVisitor {
    ChmFile* doc = nullptr;

    StrVec* pages = nullptr;
    Vec<ChmTocTraceItem>* tocTrace = nullptr;
    Arena* allocator = nullptr;
    // TODO: could use dict::MapStrToInt instead of StrList in the caller as well
    dict::MapStrToInt urlsSet;

    // We fake page numbers by doing a depth-first traversal of
    // toc tree and considering each unique html page in toc tree
    // as a page
    int CreatePageNoForURL(const char* url) {
        if (!url || IsExternalUrl(url)) {
            return 0;
        }

        TempStr plainUrl = url::GetFullPathTemp(url);
        int pageNo = pages->Size() + 1;
        bool inserted = urlsSet.Insert(plainUrl, pageNo, &pageNo);
        if (inserted) {
            pages->Append(plainUrl);
            ReportIf(pageNo != pages->Size());
        } else {
            ReportIf(pageNo == pages->Size() + 1);
        }
        return pageNo;
    }

  public:
    ChmTocBuilder(ChmFile* doc, StrVec* pages, Vec<ChmTocTraceItem>* tocTrace, Arena* allocator) {
        this->doc = doc;
        this->pages = pages;
        this->tocTrace = tocTrace;
        this->allocator = allocator;
        int n = pages->Size();
        for (int i = 0; i < n; i++) {
            const char* url = pages->At(i);
            bool inserted = urlsSet.Insert(url, i + 1, nullptr);
            ReportIf(!inserted);
        }
    }

    void Visit(const char* name, const char* url, int level) override {
        name = str::Dup(allocator, name, (size_t)-1);
        url = str::Dup(allocator, url, (size_t)-1);
        int pageNo = CreatePageNoForURL(url);
        auto item = ChmTocTraceItem{name, url, level, pageNo};
        tocTrace->Append(item);
    }
};

bool ChmModel::Load(const char* fileName) {
    this->fileName.SetCopy(fileName);
    doc = ChmFile::CreateFromFile(fileName);
    if (!doc) {
        return false;
    }

    // always make the document's homepage page 1
    char* page = strconv::AnsiToUtf8(doc->GetHomePath());
    pages.Append(page);
    str::Free(page);

    // parse the ToC here, since page numbering depends on it
    tocTrace = new Vec<ChmTocTraceItem>();
    ChmTocBuilder tmpTocBuilder(doc, &pages, tocTrace, poolAlloc);
    doc->ParseToc(&tmpTocBuilder);
    ReportIf(pages.Size() == 0);
    return pages.Size() > 0;
}

struct ChmCacheEntry {
    // owned by ChmModel::poolAllocator
    const char* url = nullptr;
    ByteSlice data;
    // Theme CSS is injected into a copy that must outlive GetDataForUrl().
    // The HTML protocol keeps this pointer and reads it after the call returns.
    ByteSlice themedData;

    explicit ChmCacheEntry(const char* url);
    ~ChmCacheEntry() {
        data.Free();
        themedData.Free();
    };
};

ChmCacheEntry::ChmCacheEntry(const char* url) {
    this->url = url;
}

ChmCacheEntry* ChmModel::FindDataForUrl(const char* url) const {
    size_t n = urlDataCache.size();
    for (size_t i = 0; i < n; i++) {
        ChmCacheEntry* e = urlDataCache.at(i);
        if (str::Eq(url, e->url)) {
            return e;
        }
    }
    return nullptr;
}

// Called after html document has been loaded.
// Sync the state of the ui with the page (show
// the right page number, select the right item in toc tree)
void ChmModel::OnDocumentComplete(const char* url) {
    if (!url || IsBlankUrl(url)) {
        return;
    }
    if (*url == '/') {
        ++url;
    }
    TempStr toFind = url::GetFullPathTemp(url);
    int pageNo = pages.Find(toFind) + 1;
    if (!pageNo) {
        return;
    }
    currentPageNo = pageNo;
    // IE's optical zoom can reset on navigation, and ExecWB can ignore requests
    // made while the new document is loading. Reapply the persistent requested
    // zoom after every completed CHM page.
    if (IsValidZoom(zoomVirtual)) {
        ZoomTo(zoomVirtual);
    }
    if (pendingScrollPage == pageNo) {
        pendingScrollPage = 0;
        htmlWindow->SetScrollPosition(pendingScrollPosition);
    }
    if (cb) {
        cb->PageNoChanged(this, pageNo);
    }
}

// Called before we start loading html for a given url. Will block
// loading if returns false.
bool ChmModel::OnBeforeNavigate(const char* url, bool newWindow) {
    // ensure that JavaScript doesn't keep the focus
    // in the HtmlWindow when a new page is loaded
    if (cb) {
        cb->FocusFrame(false);
    }

    if (!newWindow) {
        return true;
    }

    // don't allow new MSIE windows to be opened
    // instead pass the URL to the system's default browser
    if (url && cb) {
        // TODO: optimize, create just destination
        auto item = NewChmTocItem(nullptr, nullptr, 1, url);
        cb->GotoLink(item->dest);
        delete item;
    }
    return false;
}

// AutoHotkey help recognizes the Windows CHM viewer by looking for "::" in the
// URL. Change only the toolbar selection so its other browser-specific behavior
// continues to work with Sumatra's URLs.
static ByteSlice ChmPatchHelpToolbar(const char* path, const ByteSlice& data) {
    if (!str::EqI(path, "content.js") && !str::EndsWithI(path, "/content.js")) {
        return {};
    }
    static const struct {
        const char* from;
        const char* to;
    } patches[] = {
        {"(isInsideCHM) ? $chm.show().addClass('visible') : $online.show().addClass('visible');",
         "(true) ? $chm.show().addClass('visible') : $online.show().addClass('visible');"},
        {"tools.element.querySelector(site.inCHM ? '.online' : '.chm').hide();",
         "tools.element.querySelector('.online').hide();"},
    };
    const char* src = (const char*)data.data();
    for (int i = 0; i < dimofi(patches); i++) {
        const char* found = str::Find(src, patches[i].from);
        if (!found) {
            continue;
        }
        StrBuilder out;
        out.Append(src, (size_t)(found - src));
        out.Append(patches[i].to);
        const char* rest = found + str::Len(patches[i].from);
        out.Append(rest, data.size() - (size_t)(rest - src));
        size_t n = out.size();
        u8* copy = AllocArray<u8>(n + 1);
        if (!copy) {
            return {};
        }
        memcpy(copy, out.Get(), n);
        copy[n] = 0;
        return ByteSlice(copy, n);
    }
    return {};
}

// Load and cache data for a given url inside CHM file.
ByteSlice ChmModel::GetDataForUrl(const char* url) {
    ScopedCritSec scope(&docAccess);
    TempStr plainUrl = url::GetFullPathTemp(url);
    ChmCacheEntry* e = FindDataForUrl(plainUrl);
    if (!e) {
        char* s = str::Dup(poolAlloc, plainUrl);
        e = new ChmCacheEntry(s);
        e->data = doc->GetData(plainUrl);
        if (e->data.empty() && doc->codepage != CP_UTF8 && doc->codepage != 0) {
            bool nonAscii = false;
            for (const unsigned char* c = (const unsigned char*)plainUrl; *c; c++) {
                if (*c >= 0x80) {
                    nonAscii = true;
                    break;
                }
            }
            if (nonAscii) {
                TempStr legacy = strconv::ToMultiByteTemp(plainUrl, CP_UTF8, doc->codepage);
                if (legacy && !str::Eq(legacy, plainUrl)) {
                    e->data = doc->GetData(legacy);
                }
            }
        }
        if (e->data.empty()) {
            delete e;
            return {};
        }
        ByteSlice patched = ChmPatchHelpToolbar(plainUrl, e->data);
        if (!patched.empty()) {
            e->data.Free();
            e->data = patched;
        }
        urlDataCache.Append(e);
    }
    ByteSlice data = e->data;
    if (htmlWindow && !htmlWindow->hasDocumentImageViewer &&
        (str::EqI(plainUrl, "imagePopup.js") || str::EndsWithI(plainUrl, "/imagePopup.js"))) {
        TempStr script = str::DupTemp((const char*)data.data(), data.size());
        // Leave the document's own click handlers in charge of this viewer.
        htmlWindow->hasDocumentImageViewer =
            str::Contains(script, "function initImageViewer(") && str::Contains(script, "image-popup-close");
    }
    if (ChmUrlLooksLikeHtml(plainUrl) || ChmDataLooksLikeHtml(data)) {
        TempStr modified = nullptr;
        PdfDocumentColorMode docMode = GetPdfDocumentColorMode();
        if (docMode != PdfDocumentColorMode::Light) {
            if (ThemeUsesDarkChrome()) {
                modified = ChmInjectDarkCssTemp(data);
            } else if (ThemeUsesEyeCareChrome()) {
                modified = ChmInjectLightEyeCareCssTemp(data);
            }
        }
        if (modified) {
            if (e->themedData.empty()) {
                size_t n = str::Len(modified);
                u8* copy = AllocArray<u8>(n + 1);
                if (!copy) {
                    return data;
                }
                memcpy(copy, modified, n);
                copy[n] = 0;
                e->themedData.Set(copy, n);
            }
            return e->themedData;
        }
    }
    return data;
}

void ChmModel::DownloadData(const char* url, const ByteSlice& data) {
    if (!cb) {
        return;
    }
    cb->SaveDownload(url, data);
}

void ChmModel::OnLButtonDown() {
    if (cb) {
        cb->FocusFrame(true);
    }
}

// named destinations are either in-document URLs or Alias topic IDs
IPageDestination* ChmModel::GetNamedDest(const char* name) {
    TempStr url = url::GetFullPathTemp(name);
    int pageNo = pages.Find(url) + 1;
    if (pageNo >= 1) {
        return NewChmNamedDest(url, pageNo);
    }
    if (doc->HasData(url)) {
        return NewChmNamedDest(url, 1);
    }
    unsigned int topicID;
    if (!str::Parse(name, "%u%$", &topicID)) {
        return nullptr;
    }
    char* topicURL = doc->ResolveTopicID(topicID);
    if (!topicURL) {
        return nullptr;
    }
    url = str::DupTemp(topicURL);
    str::Free(topicURL);
    if (!doc->HasData(url)) {
        return nullptr;
    }
    pageNo = pages.Find(url) + 1;
    if (pageNo < 1) {
        // some documents use redirection URLs which aren't listed in the ToC
        // return pageNo=1 for these, as HandleLink will ignore that anyway
        // but LinkHandler::ScrollTo doesn't
        pageNo = 1;
    }
    return NewChmNamedDest(url, pageNo);
}

TocTree* ChmModel::GetToc() {
    if (tocTree) {
        return tocTree;
    }
    if (tocTrace->size() == 0) {
        return nullptr;
    }

    TocItem* root = nullptr;
    bool foundRoot = false;
    TocItem** nextChild = &root;
    Vec<TocItem*> levels;
    int idCounter = 0;

    for (ChmTocTraceItem& ti : *tocTrace) {
        // TODO: set parent
        TocItem* item = NewChmTocItem(nullptr, ti.title, ti.pageNo, ti.url);
        item->id = ++idCounter;
        // append the item at the correct level
        ReportIf(ti.level < 1);
        if ((size_t)ti.level <= levels.size()) {
            levels.RemoveAt(ti.level, levels.size() - ti.level);
            levels.Last()->AddSiblingAtEnd(item);
        } else {
            *nextChild = item;
            levels.Append(item);
            foundRoot = true;
        }
        nextChild = &item->child;
    }
    if (!foundRoot) {
        return nullptr;
    }
    auto realRoot = new TocItem();
    realRoot->child = root;
    tocTree = new TocTree(realRoot);
    return tocTree;
}

// adapted from DisplayModel::NextZoomStep
float ChmModel::GetNextZoomStep(float towardsLevel) const {
    float currZoom = GetZoomVirtual(true);
    if (MaybeGetNextZoomByIncrement(&currZoom, towardsLevel)) {
        // chm uses browser control which only supports integer zoom levels
        // this ensures we're not stuck on a given zoom level i.e. advance by at least 1%
        int iCurrZoom2 = (int)GetZoomVirtual(true);
        int iCurrZoom = (int)currZoom;
        if (iCurrZoom == iCurrZoom2) {
            currZoom += 1.f;
        }
        return currZoom;
    }

    int nZoomLevels;
    float* zoomLevels = GetDefaultZoomLevels(&nZoomLevels);

    // chm uses browser control which only supports integer zoom levels
    // this ensures we're not stuck on a given zoom level
    // due to float => int truncation
    int iCurrZoom = (int)currZoom;
    int iTowardsLevel = (int)towardsLevel;
    int iNewZoom = iTowardsLevel;
    if (iCurrZoom < towardsLevel) {
        for (int i = 0; i < nZoomLevels; i++) {
            int iZoom = (int)zoomLevels[i];
            if (iZoom > iCurrZoom) {
                iNewZoom = iZoom;
                break;
            }
        }
    } else if (iCurrZoom > towardsLevel) {
        for (int i = nZoomLevels - 1; i >= 0; i--) {
            int iZoom = (int)zoomLevels[i];
            if (iZoom < iCurrZoom) {
                iNewZoom = iZoom;
                break;
            }
        }
    }

    return (float)iNewZoom;
}

void ChmModel::GetDisplayState(FileState* fs) {
    char* fileNameA = fileName;
    if (!fs->filePath || !str::EqI(fs->filePath, fileNameA)) {
        SetFileStatePath(fs, fileNameA);
    }

    fs->useDefaultState = !gGlobalPrefs->rememberStatePerDocument;

    str::ReplaceWithCopy(&fs->displayMode, DisplayModeToString(GetDisplayMode()));
    ZoomToString(&fs->zoom, GetZoomVirtual(), fs);

    fs->pageNo = CurrentPageNo();
    fs->scrollPos = PointF();
}

struct ChmThumbnailTask : HtmlWindowCallback {
    ChmFile* doc = nullptr;
    HWND hwnd = nullptr;
    HtmlWindow* hw = nullptr;
    bool didSave = false;
    Size size;
    const OnBitmapRendered* saveThumbnail = nullptr;
    AutoFreeStr homeUrl;
    Vec<ByteSlice> data;
    CRITICAL_SECTION docAccess;

    ChmThumbnailTask(ChmFile* doc, HWND hwnd, Size size, const OnBitmapRendered* saveThumbnail);
    ~ChmThumbnailTask() override;
    void StartCreateThumbnail(HtmlWindow* hw);
    bool OnBeforeNavigate(const char*, bool newWindow) override;
    void OnDocumentComplete(const char* url) override;
    ByteSlice GetDataForUrl(const char* url) override;
    void OnLButtonDown() override;
    void DownloadData(const char*, const ByteSlice&) override;
};

static void SafeDeleteChmThumbnailTask(ChmThumbnailTask* d) {
    logf("SafeDeleteChmThumbnailTask: about to delete ChmThumbnailTask: 0x%p\n", (void*)d);
    delete d;
}

ChmThumbnailTask::ChmThumbnailTask(ChmFile* doc, HWND hwnd, Size size, const OnBitmapRendered* saveThumbnail) {
    this->doc = doc;
    this->hwnd = hwnd;
    this->size = size;
    this->saveThumbnail = saveThumbnail;
    this->didSave = false;
    InitializeCriticalSection(&docAccess);
}

ChmThumbnailTask::~ChmThumbnailTask() {
    EnterCriticalSection(&docAccess);
    delete hw;
    DestroyWindow(hwnd);
    delete doc;
    for (auto&& d : data) {
        str::Free(d.data());
    }
    LeaveCriticalSection(&docAccess);
    DeleteCriticalSection(&docAccess);
    delete saveThumbnail;
}

bool ChmThumbnailTask::OnBeforeNavigate(const char*, bool newWindow) {
    return !newWindow;
}

void ChmThumbnailTask::StartCreateThumbnail(HtmlWindow* hw) {
    this->hw = hw;
    homeUrl.Set(strconv::AnsiToUtf8(doc->GetHomePath()));
    if (*homeUrl == '/') {
        homeUrl.SetCopy(homeUrl + 1);
    }
    hw->NavigateToDataUrl(homeUrl);
}

ByteSlice ChmThumbnailTask::GetDataForUrl(const char* url) {
    ScopedCritSec scope(&docAccess);
    char* plainUrl = url::GetFullPathTemp(url);
    auto d = doc->GetData(plainUrl);
    data.Append(d);
    return d;
}

void ChmThumbnailTask::OnDocumentComplete(const char* url) {
    if (url && *url == '/') {
        url++;
    }
    if (!str::Eq(url, homeUrl)) {
        return;
    }
    logf("ChmThumbnailTask::OnDocumentComplete: '%s'\n", url);
    if (didSave) {
        // don't crash creating .chm thumbnail
        // https://github.com/sumatrapdfreader/sumatrapdf/issues/4519
        // https://github.com/sumatrapdfreader/sumatrapdf/issues/4833
        return;
    }
    didSave = true;
    Rect area(0, 0, size.dx * 2, size.dy * 2);
    HBITMAP hbmp = hw->TakeScreenshot(area, size);
    if (hbmp) {
        RenderedBitmap* bmp = new RenderedBitmap(hbmp, size);
        saveThumbnail->Call(bmp);
    }
    // delay deleting because ~ChmThumbnailTask() deletes HtmlWindow
    // and we're currently processing HtmlWindow messages
    // TODO: it's possible we still have timing issue
    auto fn = MkFunc0<ChmThumbnailTask>(SafeDeleteChmThumbnailTask, this);
    uitask::Post(fn, "SafeDeleteChmThumbnailTask");
}

void ChmThumbnailTask::OnLButtonDown() {}

void ChmThumbnailTask::DownloadData(const char*, const ByteSlice&) {}

static void CreateChmThumbnail(const char* path, const Size& size, const OnBitmapRendered* saveThumbnail) {
    // doc and window will be destroyed by the callback once it's invoked
    ChmFile* doc = ChmFile::CreateFromFile(path);
    if (!doc) {
        return;
    }

    // We render twice the size of thumbnail and scale it down
    int dx = size.dx * 2 + GetSystemMetrics(SM_CXVSCROLL);
    int dy = size.dy * 2 + GetSystemMetrics(SM_CYHSCROLL);
    // reusing WC_STATIC. I don't think exact class matters (WndProc
    // will be taken over by HtmlWindow anyway) but it can't be nullptr.
    HWND hwnd =
        CreateWindowExW(0, WC_STATIC, L"BrowserCapture", WS_POPUP, 0, 0, dx, dy, nullptr, nullptr, nullptr, nullptr);
    if (!hwnd) {
        delete doc;
        return;
    }
#if 0 // when debugging set to 1 to see the window
    ShowWindow(hwnd, SW_SHOW);
#endif

    ChmThumbnailTask* thumbnailTask = new ChmThumbnailTask(doc, hwnd, size, saveThumbnail);
    HtmlWindow* hw = HtmlWindow::Create(hwnd, thumbnailTask);
    if (!hw) {
        delete thumbnailTask;
        return;
    }
    // is deleted in ChmThumbnailTask::OnDocumentComplete
    thumbnailTask->StartCreateThumbnail(hw);
}

// Create a thumbnail of chm document by loading it again and rendering
// its first page to a hwnd specially created for it.
void ChmModel::CreateThumbnail(Size size, const OnBitmapRendered* saveThumbnail) {
    CreateChmThumbnail(fileName, size, saveThumbnail);
}

bool ChmModel::IsSupportedFileType(Kind kind) {
    return ChmFile::IsSupportedFileType(kind);
}

ChmModel* ChmModel::Create(const char* fileName, DocControllerCallback* cb) {
    ChmModel* cm = new ChmModel(cb);
    if (!cm->Load(fileName)) {
        delete cm;
        return nullptr;
    }
    return cm;
}
