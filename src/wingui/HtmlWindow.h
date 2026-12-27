/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

class FrameSite;
class HtmlMoniker;
struct OverlayScrollbar;
struct IHTMLElement;

bool IsBlankUrl(const WCHAR*);
bool IsBlankUrl(const char*);

// HtmlWindowCallback allows HtmlWindow to notify other code about notable
// events or delegate some of the functionality.
struct HtmlWindowCallback {
    // called when we're about to show a given url. Returning false will
    // stop loading this url
    virtual bool OnBeforeNavigate(const char* url, bool newWindow) = 0;

    // called after html document has been completely loaded
    virtual void OnDocumentComplete(const char* url) = 0;

    // allows for providing data for a given url.
    // returning nullptr means data wasn't provided.
    virtual ByteSlice GetDataForUrl(const char* url) = 0;

    // called when left mouse button is clicked in the web control window.
    // we use it to maintain proper focus (since it's stolen by left click)
    virtual void OnLButtonDown() = 0;

    // called when a file can't be displayed and has to be downloaded instead
    virtual void DownloadData(const char* url, const ByteSlice& data) = 0;

    virtual void OnActivatePane() { OnLButtonDown(); }
    virtual void OnTopicChanged(const char* /*url*/) {}
    virtual void OnZoomChanged(int /*zoomPercent*/) {}
    // The help page switched its own light/dark scheme.
    virtual void OnDocumentColorScheme(bool /*dark*/) {}

    virtual ~HtmlWindowCallback() = default;
};

// Operations shared by the WebView2 CHM viewer and the Internet Explorer fallback.
class HtmlView {
  public:
    bool canGoBack = false;
    bool canGoForward = false;
    bool hasDocumentImageViewer = false;

    virtual ~HtmlView() = default;
    virtual void NavigateToDataUrl(const char* url) = 0;
    virtual void GoBack() = 0;
    virtual void GoForward() = 0;
    virtual void PrintCurrentPage(bool showUI) = 0;
    virtual void SetZoomPercent(int zoom) = 0;
    virtual void FindInCurrentPage() = 0;
    virtual void SelectAll() = 0;
    virtual void CopySelection() = 0;
    virtual Point GetScrollPosition() const = 0;
    virtual void SetScrollPosition(Point position) = 0;
    virtual LRESULT SendMsg(UINT msg, WPARAM wp, LPARAM lp) = 0;
    virtual bool HasHtmlSidebar() = 0;
    virtual bool IsHtmlSidebarVisible() = 0;
    virtual bool ToggleHtmlSidebar() = 0;
    virtual void EnableAppScrollbars() = 0;
    virtual void SetColorScheme(bool /*dark*/) {}
    virtual bool TracksCurrentTopic() const { return false; }
    virtual void ReloadForTheme(const char* url) { NavigateToDataUrl(url); }
    virtual void SyncSurface() {}
};

// HtmlWindow embeds a web browser (Internet Explorer) control
// inside provided HWND so that an app can display html content.
class HtmlWindow : public HtmlView {
  public:
    int windowId = 0;
    HWND hwndParent = nullptr;
    IWebBrowser2* webBrowser = nullptr;
    IOleObject* oleObject = nullptr;
    IOleInPlaceObject* oleInPlaceObject = nullptr;
    IViewObject* viewObject = nullptr;
    IConnectionPoint* connectionPoint = nullptr;
    HtmlMoniker* htmlContent = nullptr;
    HWND oleObjectHwnd = nullptr;
    int zoomDPI = 96;
    OverlayScrollbar* appScrollV = nullptr;
    OverlayScrollbar* appScrollH = nullptr;
    static constexpr int kAppInnerScrollMax = 3;
    OverlayScrollbar* appScrollInner[kAppInnerScrollMax]{};
    IHTMLElement* appScrollInnerEl[kAppInnerScrollMax]{};
    int appScrollInnerOx[kAppInnerScrollMax]{};
    int appScrollInnerOy[kAppInnerScrollMax]{};
    bool appScrollInnerDirty = true;
    DWORD appScrollInnerDiscoverTick = 0;
    AutoFreeWStr htmlSidebarWidth;
    HWND appScrollBrowser = nullptr;
    Point appScrollWheelDelta{};
    bool appScrollEnabledForPage = false;
    int appScrollGutterX = 0;
    int appScrollGutterY = 0;
    Size appScrollHostSize{};
    bool imageClickPending = false;
    DWORD imageClickTime = 0;
    Point imageClickPosition{};

    const char* htmlSetInProgress = nullptr;
    const char* htmlSetInProgressUrl = nullptr;

    DWORD adviseCookie = 0;
    bool blankWasShown = false;

    AutoFreeStr currentURL;

    HtmlWindow(HWND hwndParent, HtmlWindowCallback* cb);

    void NavigateToAboutBlank();
    bool CreateBrowser();

    void SubclassHwnd();
    void UnsubclassHwnd();
    void SetScrollbarToAuto();
    void EnableAppScrollbars() override;
    void UpdateAppScrollbars();
    bool HandleAppScroll(UINT msg, WPARAM wp, LPARAM lp = 0);
    void UpdateInnerScrollbars();
    void RefreshKnownInnerScrollbars();
    void ForgetInnerScrollElements();
    bool HasKnownInnerScrollbars() const;
    void ReleaseInnerScrollbars();
    bool HandleInnerScroll(UINT msg, WPARAM wp, LPARAM lp);
    IHTMLElement* InnerScrollerAtCursor(int* originX, int* originY);
    bool HandleImageClick(UINT msg, WPARAM wp, LPARAM lp);
    bool HasHtmlSidebar() override;
    bool IsHtmlSidebarVisible() override;
    bool ToggleHtmlSidebar() override;
    void SetHtmlReal(const ByteSlice&);
    void FreeHtmlSetInProgressData();

    ~HtmlWindow() override;

    void OnSize(Size size);
    void SetVisible(bool visible);
    void NavigateToUrl(const char* url);
    void NavigateToDataUrl(const char* url) override;
    void SetHtml(const ByteSlice&, const char* url = nullptr);
    void GoBack() override;
    void GoForward() override;
    void PrintCurrentPage(bool showUI) override;
    void SetZoomPercent(int zoom) override;
    int GetZoomPercent();
    void FindInCurrentPage() override;
    void SelectAll() override;
    void CopySelection() override;
    Point GetScrollPosition() const override;
    void SetScrollPosition(Point position) override;
    LRESULT SendMsg(UINT msg, WPARAM wp, LPARAM lp) override;
    void OnLButtonDown() const;
    HBITMAP TakeScreenshot(Rect area, Size finalSize);

    HtmlWindowCallback* htmlWinCb = nullptr;

    UINT_PTR subclassId = 0;

    bool OnBeforeNavigate(const WCHAR* url, bool newWindow);
    void OnDocumentComplete(const WCHAR* url);
    HRESULT OnDragEnter(IDataObject* dataObj);
    HRESULT OnDragDrop(IDataObject* dataObj);

    static HtmlWindow* Create(HWND hwndParent, HtmlWindowCallback* cb);
};
