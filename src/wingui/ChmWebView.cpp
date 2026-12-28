/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"
#include "utils/GuessFileType.h"

#include "webview2.h"
#include "wingui/HtmlWindow.h"
#include "wingui/ChmWebView.h"
#include "AppTools.h"
#include "ImageSaveCropResize.h"
#include "Toolbar.h"
#include "Theme.h"
#include "PdfDarkMode.h"
#include "utils/Log.h"

// The bundled WebView2 SDK (1.0.992) predates these interfaces. The installed
// runtime still returns them for files posted from the page. IIDs are the
// shipped ones, not the earlier API-review draft values.
#ifndef __ICoreWebView2File_FWD_DEFINED__
#define __ICoreWebView2File_FWD_DEFINED__
MIDL_INTERFACE("f2c19559-6bc1-4583-a757-90021be9afec")
ICoreWebView2File : public IUnknown {
  public:
    virtual HRESULT STDMETHODCALLTYPE get_Path(LPWSTR * value) = 0;
};
#endif

#ifndef __ICoreWebView2ObjectCollectionView_FWD_DEFINED__
#define __ICoreWebView2ObjectCollectionView_FWD_DEFINED__
MIDL_INTERFACE("0f36fd87-4f69-4415-98da-888f89fb9a33")
ICoreWebView2ObjectCollectionView : public IUnknown {
  public:
    virtual HRESULT STDMETHODCALLTYPE get_Count(UINT32 * value) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetValueAtIndex(UINT32 index, IUnknown * *value) = 0;
};
#endif

#ifndef __ICoreWebView2WebMessageReceivedEventArgs2_FWD_DEFINED__
#define __ICoreWebView2WebMessageReceivedEventArgs2_FWD_DEFINED__
MIDL_INTERFACE("06fc7ab7-c90c-4297-9389-33ca01cf6d5e")
ICoreWebView2WebMessageReceivedEventArgs2 : public ICoreWebView2WebMessageReceivedEventArgs {
  public:
    virtual HRESULT STDMETHODCALLTYPE get_AdditionalObjects(ICoreWebView2ObjectCollectionView * *value) = 0;
};
#endif

class ChmWebView;

struct ChmWvLife {
    LONG refs = 1;
    ChmWebView* view = nullptr;

    void AddRef() { InterlockedIncrement(&refs); }
    void Release() {
        if (InterlockedDecrement(&refs) == 0) {
            delete this;
        }
    }
};

template <class Interface, class A, class B>
class ChmWvCallback final : public Interface {
    LONG refs = 1;
    ChmWvLife* life;
    IID iid;
    void (ChmWebView::*method)(A, B);

  public:
    ChmWvCallback(ChmWvLife* life, REFIID iid, void (ChmWebView::*method)(A, B))
        : life(life), iid(iid), method(method) {
        life->AddRef();
    }
    ~ChmWvCallback() { life->Release(); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) {
            return E_POINTER;
        }
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, iid)) {
            *ppv = static_cast<Interface*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG n = InterlockedDecrement(&refs);
        if (n == 0) {
            delete this;
        }
        return (ULONG)n;
    }
    void (*onOrphan)(A, B) = nullptr;
    HRESULT STDMETHODCALLTYPE Invoke(A a, B b) override;
};

struct ChmWvString {
    LPWSTR p = nullptr;
    ~ChmWvString() { CoTaskMemFree(p); }
};

enum class ChmWvActionKind {
    Fallback,
    Drop,
    Download,
    External,
    Key,
    Scheme,
};

struct ChmWvAction {
    ChmWvActionKind kind;
    AutoFreeStr value;
    UINT message = 0;
    WPARAM key = 0;
    LPARAM lParam = 0;
    bool editable = false;
};

static LONG gChmWebViewIds = 0;

static UINT ChmWvActionMessage() {
    static UINT msg = RegisterWindowMessageW(L"SumatraPDF_ChmWebViewAction");
    return msg;
}

static const UINT_PTR kChmWvActivateTimer = 0xC4A1;

static const char* ChmWvMime(const char* path, const ByteSlice& data) {
    const char* name = path;
    const char* slash = strrchr(path, '/');
    if (slash) {
        name = slash + 1;
    }
    const char* ext = strrchr(name, '.');
    if (ext) {
        static const struct {
            const char* ext;
            const char* mime;
        } types[] = {
            {".html", "text/html"},
            {".htm", "text/html"},
            {".xhtml", "application/xhtml+xml"},
            {".css", "text/css"},
            {".js", "text/javascript"},
            {".mjs", "text/javascript"},
            {".json", "application/json"},
            {".gif", "image/gif"},
            {".png", "image/png"},
            {".jpg", "image/jpeg"},
            {".jpeg", "image/jpeg"},
            {".bmp", "image/bmp"},
            {".svg", "image/svg+xml"},
            {".ico", "image/x-icon"},
            {".webp", "image/webp"},
            {".txt", "text/plain"},
            {".xml", "application/xml"},
            {".woff", "font/woff"},
            {".woff2", "font/woff2"},
            {".ttf", "font/ttf"},
            {".otf", "font/otf"},
            {".eot", "application/vnd.ms-fontobject"},
            {".mp3", "audio/mpeg"},
            {".wav", "audio/wav"},
            {".mp4", "video/mp4"},
            {".webm", "video/webm"},
            {".pdf", "application/pdf"},
        };
        for (int i = 0; i < dimofi(types); i++) {
            if (str::EqI(ext, types[i].ext)) {
                return types[i].mime;
            }
        }
        const char* registered = ReadRegStrTemp(HKEY_CLASSES_ROOT, ext, "Content Type");
        if (registered && !strchr(registered, '\r') && !strchr(registered, '\n')) {
            return registered;
        }
    }
    const char* s = (const char*)data.data();
    size_t n = data.size();
    while (n > 0 && str::IsWs(*s)) {
        s++;
        n--;
    }
    if (n > 0 && *s == '<') {
        return "text/html";
    }
    return "application/octet-stream";
}

static bool ChmWvIsExternal(const char* url) {
    return str::StartsWithI(url, "http://") || str::StartsWithI(url, "https://") || str::StartsWithI(url, "mailto:");
}

static bool ChmWvIsFileUrl(const char* url) {
    return url && str::StartsWithI(url, "file:");
}

// Runs in the top document and in every frame. Scrollbars remain the browser's own.
static const char* gChmWebViewScript = R"JS(
(function () {
  if (!window.chrome || !window.chrome.webview) return;
  var bridge = window.chrome.webview;
  function send(s) {
    try {
      // The host receives web messages from the top-level document only.
      if (window !== window.top && window.top.location.origin === location.origin) {
        window.top.chrome.webview.postMessage(s);
      } else {
        bridge.postMessage(s);
      }
    } catch (e) {
      try { bridge.postMessage(s); } catch (ignored) {}
    }
  }

  function windows(w, out) {
    out = out || [];
    try { if (!w.document) return out; } catch (e) { return out; }
    out.push(w);
    try {
      for (var i = 0; i < w.frames.length; i++) {
        try { if (w.frames[i].document) windows(w.frames[i], out); } catch (e) {}
      }
    } catch (e) {}
    return out;
  }
  function contentWindow() {
    var w = window;
    for (;;) {
      var next = null;
      try {
        var a = w.document.activeElement;
        if (a && (a.tagName === 'IFRAME' || a.tagName === 'FRAME') && a.contentDocument) next = a.contentWindow;
      } catch (e) {}
      if (!next) {
        var fs = w.document.querySelectorAll('iframe,frame');
        var best = 0;
        for (var i = 0; i < fs.length; i++) {
          try {
            var r = fs[i].getBoundingClientRect();
            var area = r.width * r.height;
            if (area > best && fs[i].contentDocument && fs[i].contentWindow.location.href !== 'about:blank') {
              best = area;
              next = fs[i].contentWindow;
            }
          } catch (e) {}
        }
      }
      if (!next) return w;
      w = next;
    }
  }
  function sidebar() { return document.getElementById('left') || document.querySelector('.lyt_left'); }
  function sidebarVisible(el) {
    return !!el && el.offsetWidth > 8 && getComputedStyle(el).visibility !== 'hidden' &&
           getComputedStyle(el).display !== 'none';
  }
  var lastState = '';
  function reportState() {
    if (window !== window.top) return;
    var el = sidebar();
    var s = 'state:' + (el ? '1' : '0') + (sidebarVisible(el) ? '1' : '0') + ':' +
            Math.round(window.scrollX || 0) + ':' + Math.round(window.scrollY || 0);
    if (s !== lastState) { lastState = s; send(s); }
  }
  function editable(el) {
    if (!el) return false;
    if (el.isContentEditable) return true;
    var t = el.tagName;
    return t === 'INPUT' || t === 'TEXTAREA' || t === 'SELECT';
  }
  function reportFocus() { send('editable:' + (editable(document.activeElement) ? '1' : '0')); }
  document.addEventListener('focusin', reportFocus, true);
  document.addEventListener('focusout', function () { setTimeout(reportFocus, 0); }, true);
  document.addEventListener('mousedown', function () { send('activate:'); }, true);

  function hasOsFiles(dt) {
    if (!dt || !dt.types) return false;
    for (var i = 0; i < dt.types.length; i++) {
      if (dt.types[i] === 'Files') return true;
    }
    return false;
  }
  function postDroppedFiles(files) {
    if (!files || !files.length) return;
    var wv = bridge;
    try {
      if (window.top && window.top.chrome && window.top.chrome.webview) {
        wv = window.top.chrome.webview;
      }
    } catch (e) {}
    try {
      if (wv.postMessageWithAdditionalObjects) {
        wv.postMessageWithAdditionalObjects('dropfiles:', files);
      }
    } catch (e2) {}
  }
  // WebView2 only navigates dropped files it can display, such as PDF or text.
  // A CHM or other app document never becomes a file: navigation, so the host
  // would never see it. Take the OS drop here and send the File objects out.
  document.addEventListener('dragover', function (e) {
    if (!e.dataTransfer) return;
    e.preventDefault();
    try { e.dataTransfer.dropEffect = 'copy'; } catch (err) {}
  }, true);
  document.addEventListener('drop', function (e) {
    if (!e.dataTransfer) return;
    e.preventDefault();
    e.stopPropagation();
    postDroppedFiles(e.dataTransfer.files);
  }, true);

  document.addEventListener('dblclick', function (e) {
    var img = e.target;
    if (!img || img.tagName !== 'IMG' || e.shiftKey || e.ctrlKey) return;
    var r = img.getBoundingClientRect();
    if (r.width < 24 || r.height < 24) return;
    send('image:' + (img.currentSrc || img.src));
  });

  function reportTopic() {
    try {
      var w = window.top;
      for (;;) {
        var fs = w.document.querySelectorAll('iframe,frame');
        var best = null, area = 0;
        for (var i = 0; i < fs.length; i++) {
          try {
            var r = fs[i].getBoundingClientRect();
            var a = r.width * r.height;
            if (a > area && fs[i].contentDocument && fs[i].contentWindow.location.href !== 'about:blank') {
              area = a;
              best = fs[i].contentWindow;
            }
          } catch (e) {}
        }
        if (!best) break;
        w = best;
      }
      send('topic:' + w.location.href);
    } catch (e) {}
  }
  window.addEventListener('load', function () {
    if (window !== window.top) send('frame:' + location.href);
    reportTopic();
    lastState = '';
    reportState();
  });
  window.addEventListener('hashchange', function () {
    if (window !== window.top) send('frame:' + location.href);
    reportTopic();
  });
  window.addEventListener('scroll', reportState, true);

  if (window !== window.top) return;

  var sidebarWidth = '';
  var findBar = null, findInput = null, findIndex = 0;

  function toggleSidebar() {
    var el = sidebar();
    if (!el) return;
    var show = !sidebarVisible(el);
    if (!show) sidebarWidth = el.offsetWidth + 'px';
    var toggle = document.querySelector('.lyt_sidebar_toggle button, #head .sidebar button, button.sidebar');
    if (toggle) {
      toggle.click();
      setTimeout(reportState, 0);
      return;
    }
    var tabs = document.querySelectorAll('.h-tabs, .lyt_tab_row');
    var bars = document.querySelectorAll('.dragbar, .lyt_dragbar');
    var width = show ? (sidebarWidth || '18em') : '0';
    el.style.visibility = show ? 'visible' : 'hidden';
    el.style.width = width;
    for (var i = 0; i < tabs.length; i++) {
      tabs[i].style.visibility = show ? 'visible' : 'hidden';
      tabs[i].style.width = width;
    }
    for (var j = 0; j < bars.length; j++) {
      bars[j].style.display = show ? '' : 'none';
      if (show) bars[j].style.left = width;
    }
    reportState();
  }

  function findText(backwards, savedSelection) {
    var text = findInput ? findInput.value : '';
    if (!text) return;
    var start = savedSelection ? savedSelection[0] : findInput.selectionStart;
    var end = savedSelection ? savedSelection[1] : findInput.selectionEnd;
    try {
      findMatch(text, backwards);
    } finally {
      // Searching a child frame moves keyboard input away from the find field.
      window.focus();
      findInput.focus({ preventScroll: true });
      if (start !== null && end !== null) findInput.setSelectionRange(start, end);
    }
  }

  function findMatch(text, backwards) {
    var all = windows(window);
    var main = contentWindow();
    var ordered = [main];
    for (var i = 0; i < all.length; i++) if (all[i] !== main) ordered.push(all[i]);
    if (findIndex >= ordered.length) findIndex = 0;
    for (var n = 0; n <= ordered.length; n++) {
      var idx = (findIndex + n) % ordered.length;
      var w = ordered[idx];
      try {
        if (w.find && w.find(text, false, backwards, false, false, false, false)) {
          findIndex = idx;
          findInput.style.outline = '';
          return;
        }
      } catch (e) {}
    }
    findIndex = 0;
    try {
      main.getSelection().removeAllRanges();
      var found = main.find(text, false, backwards, true, false, false, false);
      findInput.style.outline = found ? '' : '1px solid #d33';
    } catch (e) {}
  }

  function showFind() {
    if (!findBar) {
      var zh = (navigator.language || '').toLowerCase().indexOf('zh') === 0;
      findBar = document.createElement('div');
      findBar.id = 'sumatrapdf-chm-find';
      findBar.style.cssText = 'position:fixed;top:8px;right:16px;z-index:2147483647;display:flex;gap:4px;' +
        'padding:6px;background:Canvas;color:CanvasText;border:1px solid GrayText;border-radius:6px;' +
        'box-shadow:0 2px 8px rgba(0,0,0,.25);font:14px Segoe UI,sans-serif;';
      findInput = document.createElement('input');
      findInput.type = 'search';
      findInput.placeholder = zh ? '查找' : 'Find';
      findInput.style.cssText = 'width:200px;font:inherit;';
      findBar.appendChild(findInput);
      function button(label, title, fn) {
        var b = document.createElement('button');
        b.type = 'button';
        b.textContent = label;
        b.title = title;
        b.addEventListener('click', fn);
        findBar.appendChild(b);
      }
      button('↑', zh ? '上一个' : 'Previous', function () { findText(true); });
      button('↓', zh ? '下一个' : 'Next', function () { findText(false); });
      button('×', zh ? '关闭' : 'Close', closeFind);
      findInput.addEventListener('input', function () {
        var savedSelection = [findInput.selectionStart, findInput.selectionEnd];
        findIndex = 0;
        windows(window).forEach(function (w) { try { w.getSelection().removeAllRanges(); } catch (e) {} });
        findText(false, savedSelection);
      });
      findInput.addEventListener('keydown', function (e) {
        if (e.key === 'Enter') { e.preventDefault(); findText(e.shiftKey); }
        else if (e.key === 'Escape') { e.preventDefault(); e.stopPropagation(); closeFind(); }
      });
      (document.body || document.documentElement).appendChild(findBar);
    }
    findBar.style.display = 'flex';
    findInput.focus();
    findInput.select();
  }
  function closeFind() {
    if (findBar) findBar.style.display = 'none';
    try { contentWindow().focus(); } catch (e) {}
  }

  var api = {
    toggleSidebar: toggleSidebar,
    find: showFind,
    print: function () {
      var w = contentWindow();
      w.focus();
      w.print();
    },
    selectAll: function () {
      var w = contentWindow();
      var a = w.document.activeElement;
      if (a && (a.tagName === 'INPUT' || a.tagName === 'TEXTAREA')) { a.select(); return; }
      var range = w.document.createRange();
      range.selectNodeContents(w.document.body || w.document.documentElement);
      var sel = w.getSelection();
      sel.removeAllRanges();
      sel.addRange(range);
    },
    copy: function () {
      var all = windows(window);
      for (var i = 0; i < all.length; i++) {
        try {
          var a = all[i].document.activeElement;
          var text = '';
          if (a && (a.tagName === 'INPUT' || a.tagName === 'TEXTAREA') && typeof a.selectionStart === 'number') {
            text = a.value.substring(a.selectionStart, a.selectionEnd);
          }
          if (!text) text = String(all[i].getSelection() || '');
          if (text) { send('copy:' + text); return; }
        } catch (e) {}
      }
    },
    scroll: function (x, y) { window.scrollTo(x, y); },
    by: function (x, y) {
      var w = contentWindow();
      w.scrollBy(x, y);
    },
    key: function (k) {
      var w = contentWindow();
      var h = w.innerHeight || 400;
      if (k === 37) w.scrollBy(-40, 0);
      else if (k === 39) w.scrollBy(40, 0);
      else if (k === 38) w.scrollBy(0, -40);
      else if (k === 40) w.scrollBy(0, 40);
      else if (k === 33) w.scrollBy(0, -h * 0.9);
      else if (k === 34) w.scrollBy(0, h * 0.9);
      else if (k === 36) w.scrollTo(w.scrollX, 0);
      else if (k === 35) {
        var d = w.document.scrollingElement || w.document.documentElement;
        w.scrollTo(w.scrollX, d.scrollHeight);
      }
    },
    applyScheme: function (scheme) {
      var host = schemeHost();
      host.__sumatraChmScheme = scheme;
      var tries = 0;
      function applyTo(w) {
        try {
          if (w.cache && w.structure && w.structure.setScheme) {
            hookCache(w);
            if (w.cache.colorScheme !== scheme) {
              w.cache.set('colorScheme', scheme);
              w.structure.setScheme(scheme);
              try {
                if (typeof w.isFrameCapable !== 'undefined' && w.isFrameCapable && typeof w.postMessageToFrame === 'function')
                  w.postMessageToFrame('setScheme', [scheme]);
              } catch (e) {}
            }
            return true;
          }
        } catch (e) {}
        return false;
      }
      function apply() {
        var applied = applyTo(window);
        try {
          for (var i = 0; i < window.frames.length; i++) {
            try { if (applyTo(window.frames[i])) applied = true; } catch (e) {}
          }
        } catch (e) {}
        if (applied) {
          host.__sumatraChmLastScheme = scheme;
          host.__sumatraChmSchemeReady = true;
          return;
        }
        if (tries++ < 25) setTimeout(apply, 100);
        else host.__sumatraChmSchemeReady = true;
      }
      apply();
    }
  };
  Object.defineProperty(window, '__sumatraChm', { value: api });

  function schemeHost() {
    try { return window.top || window; } catch (e) { return window; }
  }
  function currentScheme() {
    try {
      var w = window;
      try {
        if (window.top && window.top.cache) w = window.top;
      } catch (e) {}
      if (w.cache && (w.cache.colorScheme === 'dark' || w.cache.colorScheme === 'light'))
        return w.cache.colorScheme;
      var link = (w.document || document).getElementById('dark_css');
      if (link && (!link.media || link.media === 'all' || window.matchMedia(link.media).matches))
        return 'dark';
    } catch (e) {}
    return 'light';
  }
  function reportUserScheme() {
    var host = schemeHost();
    if (!host.__sumatraChmSchemeReady) return;
    var scheme = currentScheme();
    if (scheme === host.__sumatraChmLastScheme) return;
    host.__sumatraChmLastScheme = scheme;
    send('scheme:' + (scheme === 'dark' ? '1' : '0'));
  }
  function hookCache(w) {
    try {
      if (!w || !w.cache || !w.cache.set || w.cache.__sumatraSchemeHooked) return;
      var orig = w.cache.set;
      w.cache.set = function (prop, value) {
        var result = orig.apply(this, arguments);
        if (prop === 'colorScheme') setTimeout(reportUserScheme, 0);
        return result;
      };
      w.cache.__sumatraSchemeHooked = true;
    } catch (e) {}
  }
  hookCache(window);
  document.addEventListener('click', function () { setTimeout(reportUserScheme, 0); }, true);
  document.addEventListener('change', function () { setTimeout(reportUserScheme, 50); }, true);

  function startObserver() {
    hookCache(window);
    if (window.MutationObserver && document.documentElement) {
      var pending = false;
      new MutationObserver(function () {
        if (pending) return;
        pending = true;
        setTimeout(function () { pending = false; reportState(); }, 50);
      }).observe(document.documentElement, { childList: true, subtree: true, attributes: true,
                                             attributeFilter: ['style', 'class', 'hidden'] });
    }
    reportState();
  }
  document.addEventListener('DOMContentLoaded', startObserver);
  window.addEventListener('resize', reportState);
})();
)JS";

class ChmWebView : public HtmlView {
  public:
    HWND parent = nullptr;
    HWND root = nullptr;
    // Owned popup that hosts WebView2. A canvas child is clipped to the canvas,
    // and a maximized custom frame paints that child 8px above the canvas.
    HWND host = nullptr;
    HtmlWindowCallback* cb = nullptr;
    ChmWvLife* life = nullptr;
    ICoreWebView2Environment* env = nullptr;
    ICoreWebView2Controller* controller = nullptr;
    ICoreWebView2* webview = nullptr;
    UINT_PTR subclassId = 0;
    UINT_PTR rootSubclassId = 0;
    UINT_PTR childSubclassId = 0;
    bool activatingOwner = false;

    AutoFreeStr prefix;
    AutoFreeStr currentPath;
    AutoFreeStr lastPath;
    int zoom = 100;
    bool dark = false;
    bool ready = false;
    bool failed = false;
    bool hasSidebar = false;
    bool sidebarVisible = false;
    bool editable = false;
    Point scroll{};
    bool pendingScroll = false;
    bool reloadPending = false;
    Vec<ChmWvAction*> actions;

    HtmlWindow* fallback = nullptr;

    struct FallbackCallback : HtmlWindowCallback {
        ChmWebView* owner;
        explicit FallbackCallback(ChmWebView* owner) : owner(owner) {}

        void Sync() {
            if (owner->fallback) {
                owner->canGoBack = owner->fallback->canGoBack;
                owner->canGoForward = owner->fallback->canGoForward;
                owner->hasDocumentImageViewer =
                    owner->hasDocumentImageViewer || owner->fallback->hasDocumentImageViewer;
                owner->fallback->hasDocumentImageViewer = owner->hasDocumentImageViewer;
            }
        }
        bool OnBeforeNavigate(const char* url, bool newWindow) override {
            Sync();
            return owner->cb->OnBeforeNavigate(url, newWindow);
        }
        void OnDocumentComplete(const char* url) override {
            Sync();
            owner->cb->OnDocumentComplete(url);
        }
        void OnLButtonDown() override { owner->cb->OnLButtonDown(); }
        ByteSlice GetDataForUrl(const char* url) override {
            ByteSlice data = owner->cb->GetDataForUrl(url);
            Sync();
            return data;
        }
        void DownloadData(const char* url, const ByteSlice& data) override { owner->cb->DownloadData(url, data); }
    };
    FallbackCallback fallbackCb;

    ChmWebView(HWND parent, HtmlWindowCallback* cb, const char* documentKey)
        : parent(parent), cb(cb), fallbackCb(this) {
        life = new ChmWvLife();
        life->view = this;
        LONG id = InterlockedIncrement(&gChmWebViewIds);
        if (documentKey && *documentKey) {
            // Keep the origin stable for a document so its local settings persist.
            unsigned int hash = 2166136261u;
            for (const unsigned char* p = (const unsigned char*)documentKey; *p; p++) {
                unsigned char c = *p;
                if (c >= 'A' && c <= 'Z') {
                    c = (unsigned char)(c - 'A' + 'a');
                }
                hash = (hash ^ c) * 16777619u;
            }
            prefix.Set(str::Format("https://chm-%08x.sumatrapdf.example/", hash));
        } else {
            prefix.Set(str::Format("https://chm-view-%d.sumatrapdf.example/", (int)id));
        }
        subclassId = NextSubclassId();
        childSubclassId = NextSubclassId();
        SetWindowSubclass(parent, ParentProc, subclassId, (DWORD_PTR)this);
        // Maximize moves the frame to a negative screen origin. The canvas often
        // keeps the same client position, so it never sees WM_MOVE, and WebView2
        // keeps painting from the old frame position.
        root = GetAncestor(parent, GA_ROOT);
        if (root && root != parent) {
            rootSubclassId = NextSubclassId();
            SetWindowSubclass(root, RootProc, rootSubclassId, (DWORD_PTR)this);
        }
    }

    ~ChmWebView() override {
        life->view = nullptr;
        life->Release();
        UnhookWindows();
        if (parent && IsWindow(parent)) {
            ClosePageImagePreview(parent);
        }
        CloseWebView();
        delete fallback;
        fallback = nullptr;
        for (int i = 0; i < actions.Size(); i++) {
            delete actions.At(i);
        }
    }

    template <class Interface, class A, class B>
    Interface* MakeCallback(REFIID iid, void (ChmWebView::*method)(A, B)) {
        return new ChmWvCallback<Interface, A, B>(life, iid, method);
    }

    void CloseWebView() {
        ready = false;
        ICoreWebView2Controller* c = controller;
        ICoreWebView2* w = webview;
        ICoreWebView2Environment* e = env;
        controller = nullptr;
        webview = nullptr;
        env = nullptr;
        if (c) {
            c->Close();
            c->Release();
        }
        if (w) {
            w->Release();
        }
        if (e) {
            e->Release();
        }
        DestroyHost();
    }

    void QueueDroppedPath(LPCWSTR path) {
        if (path && path[0]) {
            Queue(ChmWvActionKind::Drop, ToUtf8Temp(path));
        }
    }

    void QueueDroppedFile(LPCWSTR uri) {
        if (!uri) {
            return;
        }
        WCHAR path[MAX_PATH * 4]{};
        DWORD len = dimofi(path);
        if (SUCCEEDED(PathCreateFromUrlW(uri, path, &len, 0)) && path[0]) {
            QueueDroppedPath(path);
        }
    }

    void QueueDroppedObjects(ICoreWebView2WebMessageReceivedEventArgs* args) {
        if (!args) {
            return;
        }
        ICoreWebView2WebMessageReceivedEventArgs2* args2 = nullptr;
        HRESULT hr = args->QueryInterface(__uuidof(ICoreWebView2WebMessageReceivedEventArgs2), (void**)&args2);
        if (FAILED(hr) || !args2) {
            return;
        }
        ICoreWebView2ObjectCollectionView* objects = nullptr;
        hr = args2->get_AdditionalObjects(&objects);
        args2->Release();
        if (FAILED(hr) || !objects) {
            return;
        }
        UINT32 count = 0;
        objects->get_Count(&count);
        for (UINT32 i = 0; i < count; i++) {
            IUnknown* object = nullptr;
            if (FAILED(objects->GetValueAtIndex(i, &object)) || !object) {
                continue;
            }
            ICoreWebView2File* file = nullptr;
            if (SUCCEEDED(object->QueryInterface(__uuidof(ICoreWebView2File), (void**)&file)) && file) {
                ChmWvString path;
                if (SUCCEEDED(file->get_Path(&path.p))) {
                    QueueDroppedPath(path.p);
                }
                file->Release();
            }
            object->Release();
        }
        objects->Release();
    }

    void Queue(ChmWvActionKind kind, const char* value = nullptr) {
        auto* a = new ChmWvAction();
        a->kind = kind;
        a->value.SetCopy(value);
        actions.Append(a);
        if (parent) {
            PostMessageW(parent, ChmWvActionMessage(), 0, 0);
        }
    }

    void RunActions() {
        while (actions.Size() > 0) {
            ChmWvAction* a = actions.At(0);
            actions.RemoveAt(0);
            ChmWvActionKind kind = a->kind;
            if (kind == ChmWvActionKind::Fallback) {
                delete a;
                StartFallback();
            } else if (kind == ChmWvActionKind::Download) {
                ByteSlice data = cb->GetDataForUrl(a->value);
                if (!data.empty()) {
                    cb->DownloadData(a->value, data);
                }
                delete a;
            } else if (kind == ChmWvActionKind::External) {
                AutoFreeStr value(str::Dup(a->value));
                delete a;
                cb->OnBeforeNavigate(value, true);
            } else if (kind == ChmWvActionKind::Drop) {
                TempWStr path = ToWStrTemp(a->value);
                size_t chars = wcslen(path);
                size_t bytes = sizeof(DROPFILES) + (chars + 2) * sizeof(WCHAR);
                HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
                HWND target = parent;
                delete a;
                if (mem) {
                    auto* df = (DROPFILES*)GlobalLock(mem);
                    if (df) {
                        df->pFiles = sizeof(DROPFILES);
                        df->fWide = TRUE;
                        memcpy((BYTE*)df + sizeof(DROPFILES), path, chars * sizeof(WCHAR));
                        GlobalUnlock(mem);
                        SendMessageW(target, WM_DROPFILES, (WPARAM)mem, 1);
                    }
                    GlobalFree(mem);
                }
                // Opening the dropped file can destroy this view.
                PostMessageW(target, ChmWvActionMessage(), 0, 0);
                return;
            } else if (kind == ChmWvActionKind::Scheme) {
                bool darkScheme = a->value && str::Eq(a->value, "1");
                HWND target = parent;
                delete a;
                cb->OnDocumentColorScheme(darkScheme);
                // Matching Sumatra's theme can reload this page and destroy the view.
                if (target && IsWindow(target)) {
                    PostMessageW(target, ChmWvActionMessage(), 0, 0);
                }
                return;
            } else if (kind == ChmWvActionKind::Key) {
                UINT message = a->message;
                WPARAM key = a->key;
                LPARAM lp = a->lParam;
                bool isEditable = a->editable;
                HWND target = parent;
                delete a;
                HandleChmWebViewAccelerator(target, message, key, lp, isEditable);
                // A shortcut can close the document and destroy this view.
                PostMessageW(target, ChmWvActionMessage(), 0, 0);
                return;
            } else {
                delete a;
            }
        }
    }

    void UnhookWindows() {
        if (parent && IsWindow(parent) && subclassId) {
            RemoveWindowSubclass(parent, ParentProc, subclassId);
        }
        subclassId = 0;
        if (root && IsWindow(root) && rootSubclassId) {
            RemoveWindowSubclass(root, RootProc, rootSubclassId);
        }
        rootSubclassId = 0;
        root = nullptr;
    }

    static UINT ChmWvSyncMessage() {
        static UINT msg = RegisterWindowMessageW(L"SumatraPDF_ChmWebViewSync");
        return msg;
    }

    void QueueSurfaceSync() {
        if (parent && IsWindow(parent)) {
            PostMessageW(parent, ChmWvSyncMessage(), 0, 0);
        }
    }

    static LRESULT CALLBACK RootProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
        auto* self = (ChmWebView*)data;
        switch (msg) {
            case WM_MOVE:
            case WM_SIZE:
            case WM_WINDOWPOSCHANGED:
            case WM_DPICHANGED:
            case WM_EXITSIZEMOVE:
            case WM_SHOWWINDOW:
            case WM_ACTIVATE:
                // Sync after the frame finishes this position change. Doing it
                // inside WM_WINDOWPOSCHANGED can still see the previous origin.
                self->QueueSurfaceSync();
                break;
            case WM_NCDESTROY:
                RemoveWindowSubclass(hwnd, RootProc, id);
                self->rootSubclassId = 0;
                self->root = nullptr;
                break;
        }
        return DefSubclassProc(hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK ParentProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
        auto* self = (ChmWebView*)data;
        if (msg == ChmWvActionMessage()) {
            self->RunActions();
            return 0;
        }
        if (msg == ChmWvSyncMessage()) {
            self->Resize();
            return 0;
        }
        switch (msg) {
            case WM_SIZE:
                if (wp != SIZE_MINIMIZED) {
                    self->Resize();
                    self->QueueSurfaceSync();
                    ResizePageImagePreview(hwnd);
                }
                break;
            case WM_MOVE:
            case WM_WINDOWPOSCHANGED:
            case WM_SHOWWINDOW:
                self->QueueSurfaceSync();
                break;
            case WM_NCDESTROY:
                self->DestroyHost();
                self->UnhookWindows();
                self->parent = nullptr;
                break;
        }
        return DefSubclassProc(hwnd, msg, wp, lp);
    }

    void ActivateOwner() {
        if (activatingOwner || !root || !IsWindow(root)) {
            return;
        }
        activatingOwner = true;
        if (GetForegroundWindow() != root) {
            SetForegroundWindow(root);
        }
        if (cb) {
            cb->OnActivatePane();
        }
        activatingOwner = false;
    }

    void QueueActivateOwner() {
        // WM_MOUSEACTIVATE and GotFocus arrive while the click is still being
        // delivered. Restoring the frame immediately moves activation off the
        // WebView and the page never sees the click.
        if (host && IsWindow(host)) {
            SetTimer(host, kChmWvActivateTimer, 30, nullptr);
            return;
        }
        ActivateOwner();
    }

    void FinishQueuedActivate() {
        if (host && IsWindow(host)) {
            KillTimer(host, kChmWvActivateTimer);
        }
        bool buttonDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
        if (buttonDown && host && IsWindow(host)) {
            SetTimer(host, kChmWvActivateTimer, 30, nullptr);
            return;
        }
        ActivateOwner();
    }

    void CloseOwner() {
        if (root && IsWindow(root)) {
            PostMessageW(root, WM_SYSCOMMAND, SC_CLOSE, 0);
        }
    }

    static BOOL CALLBACK SubclassChildProc(HWND hwnd, LPARAM lp) {
        auto* self = (ChmWebView*)lp;
        if (self && self->childSubclassId) {
            SetWindowSubclass(hwnd, WebViewChildProc, self->childSubclassId, (DWORD_PTR)self);
        }
        return TRUE;
    }

    void SubclassWebViewChildren() {
        if (host && IsWindow(host) && childSubclassId) {
            EnumChildWindows(host, SubclassChildProc, (LPARAM)this);
        }
    }

    static LRESULT CALLBACK WebViewChildProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
        auto* self = (ChmWebView*)data;
        if (self && msg == WM_MOUSEACTIVATE) {
            // WebView2 lives in another process. Activating its child leaves the
            // Sumatra frame inactive, so Alt+F4 closes whatever was behind it.
            // Restore the frame after this click has been delivered.
            LRESULT res = DefSubclassProc(hwnd, msg, wp, lp);
            self->QueueActivateOwner();
            return res;
        }
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(hwnd, WebViewChildProc, id);
        }
        return DefSubclassProc(hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = (ChmWebView*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        if (self && msg == WM_TIMER && wp == kChmWvActivateTimer) {
            self->FinishQueuedActivate();
            return 0;
        }
        if (msg == WM_MOUSEACTIVATE) {
            if (self) {
                self->QueueActivateOwner();
            } else {
                HWND owner = GetWindow(hwnd, GW_OWNER);
                if (owner) {
                    SetForegroundWindow(owner);
                }
            }
            return MA_NOACTIVATE;
        }
        if (self && (msg == WM_CLOSE || (msg == WM_SYSCOMMAND && (wp & 0xFFF0) == SC_CLOSE))) {
            self->CloseOwner();
            return 0;
        }
        if (self && msg == WM_SETFOCUS) {
            self->QueueActivateOwner();
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    static const WCHAR* HostClassName() {
        static bool registered = false;
        static const WCHAR* name = L"SumatraChmWebViewHost";
        if (!registered) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = HostProc;
            wc.hInstance = GetInstance();
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = name;
            wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
            RegisterClassExW(&wc);
            registered = true;
        }
        return name;
    }

    void DestroyHost() {
        HWND hwnd = host;
        host = nullptr;
        if (hwnd && IsWindow(hwnd)) {
            KillTimer(hwnd, kChmWvActivateTimer);
            DestroyWindow(hwnd);
        }
    }

    bool EnsureHost() {
        if (host && IsWindow(host)) {
            return true;
        }
        host = nullptr;
        if (!parent || !root || !IsWindow(parent) || !IsWindow(root)) {
            return false;
        }
        host = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY, HostClassName(), L"",
                               WS_POPUP | WS_CLIPCHILDREN, 0, 0, 0, 0, root, nullptr, GetInstance(), nullptr);
        if (host) {
            SetWindowLongPtrW(host, GWLP_USERDATA, (LONG_PTR)this);
        }
        return host != nullptr;
    }

    void PositionHost() {
        if (!EnsureHost()) {
            return;
        }
        RECT rc{};
        GetWindowRect(parent, &rc);
        // The overlay toolbar is a frame child. This host is an owned popup, so
        // it stays above that child unless the host starts below the overlay.
        int clipBottom = FullscreenToolbarClipBottom(root);
        if (clipBottom > rc.top && clipBottom < rc.bottom) {
            rc.top = clipBottom;
        }
        bool show = IsWindowVisible(parent) && IsWindowVisible(root) && !IsIconic(root) && rc.bottom > rc.top;
        UINT flags = SWP_NOACTIVATE;
        HWND insertAfter = nullptr;
        if (show && (GetForegroundWindow() == root || GetForegroundWindow() == host)) {
            insertAfter = HWND_TOP;
        } else {
            flags |= SWP_NOZORDER;
        }
        flags |= show ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;
        int dy = rc.bottom - rc.top;
        if (dy < 0) {
            dy = 0;
        }
        SetWindowPos(host, insertAfter, rc.left, rc.top, rc.right - rc.left, dy, flags);
        SubclassWebViewChildren();
    }

    void Resize() {
        PositionHost();
        if (!controller) {
            return;
        }
        HWND boundsWnd = host && IsWindow(host) ? host : parent;
        if (!boundsWnd) {
            return;
        }
        RECT r{};
        GetClientRect(boundsWnd, &r);
        controller->put_Bounds(r);
        controller->NotifyParentWindowPositionChanged();
    }

    bool Start() {
        TempStr dir = GetPathInAppDataDirTemp("webViewChmData");
        auto* h = MakeCallback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, &ChmWebView::OnEnvironment);
        HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, ToWStrTemp(dir), nullptr, h);
        h->Release();
        if (FAILED(hr)) {
            logf("ChmWebView: cannot create environment, hr=0x%x\n", (unsigned)hr);
            return false;
        }
        return true;
    }

    void Fail(const char* stage, HRESULT hr) {
        logf("ChmWebView: %s failed, hr=0x%x; using Internet Explorer\n", stage, (unsigned)hr);
        if (!failed) {
            failed = true;
            Queue(ChmWvActionKind::Fallback);
        }
    }

    void StartFallback() {
        CloseWebView();
        if (!parent) {
            return;
        }
        UnhookWindows();
        fallback = HtmlWindow::Create(parent, &fallbackCb);
        if (!fallback) {
            return;
        }
        fallback->hasDocumentImageViewer = hasDocumentImageViewer;
        fallback->EnableAppScrollbars();
        fallback->SetZoomPercent(zoom);
        if (!lastPath.empty()) {
            fallback->NavigateToDataUrl(lastPath);
        }
    }

    void OnEnvironment(HRESULT hr, ICoreWebView2Environment* created) {
        if (failed) {
            return;
        }
        if (FAILED(hr) || !created || !parent) {
            Fail("environment", hr);
            return;
        }
        env = created;
        env->AddRef();
        PositionHost();
        HWND controllerParent = host && IsWindow(host) ? host : parent;
        auto* h = new ChmWvCallback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT,
                                    ICoreWebView2Controller*>(
            life, IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, &ChmWebView::OnController);
        h->onOrphan = [](HRESULT, ICoreWebView2Controller* created) {
            if (created) {
                created->Close();
            }
        };
        hr = env->CreateCoreWebView2Controller(controllerParent, h);
        h->Release();
        if (FAILED(hr)) {
            Fail("controller", hr);
        }
    }

    void OnController(HRESULT hr, ICoreWebView2Controller* created) {
        if (failed || FAILED(hr) || !created || !parent) {
            if (created) {
                created->Close();
            }
            Fail("controller", hr);
            return;
        }
        controller = created;
        controller->AddRef();
        hr = controller->get_CoreWebView2(&webview);
        if (FAILED(hr) || !webview) {
            Fail("webview", hr);
            return;
        }
        Resize();
        controller->put_ZoomFactor(zoom / 100.0);
        ApplyBackground();

        ScopedComPtr<ICoreWebView2Settings> settings;
        if (SUCCEEDED(webview->get_Settings(&settings)) && settings) {
            settings->put_IsScriptEnabled(TRUE);
            settings->put_IsWebMessageEnabled(TRUE);
            settings->put_AreHostObjectsAllowed(FALSE);
            settings->put_AreDevToolsEnabled(FALSE);
            settings->put_IsStatusBarEnabled(TRUE);
        }

        EventRegistrationToken token{};
        TempStr filter = str::FormatTemp("%s*", prefix.Get());
        hr = webview->AddWebResourceRequestedFilter(ToWStrTemp(filter), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        if (FAILED(hr)) {
            Fail("resource filter", hr);
            return;
        }

#define CHM_WV_ON(obj, event, iface, method)                                   \
    do {                                                                       \
        auto* handler = MakeCallback<iface>(IID_##iface, &ChmWebView::method); \
        HRESULT addHr = (obj)->add_##event(handler, &token);                   \
        handler->Release();                                                    \
        if (FAILED(addHr)) {                                                   \
            Fail(#event, addHr);                                               \
            return;                                                            \
        }                                                                      \
    } while (0)

        CHM_WV_ON(webview, WebResourceRequested, ICoreWebView2WebResourceRequestedEventHandler, OnResource);
        CHM_WV_ON(webview, NavigationStarting, ICoreWebView2NavigationStartingEventHandler, OnNavigationStarting);
        CHM_WV_ON(webview, FrameNavigationStarting, ICoreWebView2NavigationStartingEventHandler,
                  OnFrameNavigationStarting);
        CHM_WV_ON(webview, NavigationCompleted, ICoreWebView2NavigationCompletedEventHandler, OnNavigationCompleted);
        CHM_WV_ON(webview, HistoryChanged, ICoreWebView2HistoryChangedEventHandler, OnHistoryChanged);
        CHM_WV_ON(webview, NewWindowRequested, ICoreWebView2NewWindowRequestedEventHandler, OnNewWindow);
        CHM_WV_ON(webview, WebMessageReceived, ICoreWebView2WebMessageReceivedEventHandler, OnMessage);
        CHM_WV_ON(webview, PermissionRequested, ICoreWebView2PermissionRequestedEventHandler, OnPermission);
        CHM_WV_ON(webview, ProcessFailed, ICoreWebView2ProcessFailedEventHandler, OnProcessFailed);
        CHM_WV_ON(controller, AcceleratorKeyPressed, ICoreWebView2AcceleratorKeyPressedEventHandler, OnKey);
        CHM_WV_ON(controller, ZoomFactorChanged, ICoreWebView2ZoomFactorChangedEventHandler, OnZoom);
        CHM_WV_ON(controller, GotFocus, ICoreWebView2FocusChangedEventHandler, OnGotFocus);
        SubclassWebViewChildren();

        ICoreWebView2_4* wv4 = nullptr;
        if (SUCCEEDED(webview->QueryInterface(IID_ICoreWebView2_4, (void**)&wv4)) && wv4) {
            auto* handler = MakeCallback<ICoreWebView2DownloadStartingEventHandler>(
                IID_ICoreWebView2DownloadStartingEventHandler, &ChmWebView::OnDownload);
            wv4->add_DownloadStarting(handler, &token);
            handler->Release();
            wv4->Release();
        }
#undef CHM_WV_ON

        TempStr origin = str::DupTemp(prefix.Get(), str::Len(prefix) - 1);
        TempStr script = str::FormatTemp("if (location.origin === '%s') {\n%s\n}", origin, gChmWebViewScript);
        auto* scriptHandler = MakeCallback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            IID_ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler, &ChmWebView::OnScriptAdded);
        hr = webview->AddScriptToExecuteOnDocumentCreated(ToWStrTemp(script), scriptHandler);
        scriptHandler->Release();
        if (FAILED(hr)) {
            Fail("script", hr);
        }
    }

    void OnScriptAdded(HRESULT hr, LPCWSTR) {
        if (failed) {
            return;
        }
        if (FAILED(hr)) {
            Fail("script", hr);
            return;
        }
        ApplyColorScheme(true);
    }

    void ApplyBackground() {
        if (!controller) {
            return;
        }
        ICoreWebView2Controller2* c2 = nullptr;
        if (SUCCEEDED(controller->QueryInterface(IID_ICoreWebView2Controller2, (void**)&c2)) && c2) {
            COREWEBVIEW2_COLOR color{};
            color.A = 255;
            COLORREF bg = RGB(255, 255, 255);
            if (dark) {
                bg = RGB(0x28, 0x2A, 0x36);
            } else if (GetPdfDocumentColorMode() != PdfDocumentColorMode::Light && ThemeUsesEyeCareChrome()) {
                bg = ThemeWarmPageBackgroundColor();
            }
            color.R = GetRValue(bg);
            color.G = GetGValue(bg);
            color.B = GetBValue(bg);
            c2->put_DefaultBackgroundColor(color);
            c2->Release();
        }
    }

    void ApplyColorScheme(bool initial) {
        if (!webview) {
            return;
        }
        ApplyBackground();
        const WCHAR* params = dark ? L"{\"features\":[{\"name\":\"prefers-color-scheme\",\"value\":\"dark\"}]}"
                                   : L"{\"features\":[{\"name\":\"prefers-color-scheme\",\"value\":\"light\"}]}";
        if (!initial) {
            webview->CallDevToolsProtocolMethod(L"Emulation.setEmulatedMedia", params, nullptr);
            ApplyDocumentScheme();
            return;
        }
        auto* h = MakeCallback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            IID_ICoreWebView2CallDevToolsProtocolMethodCompletedHandler, &ChmWebView::OnColorSchemeApplied);
        HRESULT hr = webview->CallDevToolsProtocolMethod(L"Emulation.setEmulatedMedia", params, h);
        h->Release();
        if (FAILED(hr)) {
            OnColorSchemeApplied(hr, nullptr);
        }
    }

    void OnColorSchemeApplied(HRESULT, LPCWSTR) {
        if (failed || !webview || ready) {
            return;
        }
        ready = true;
        if (!lastPath.empty()) {
            NavigateNow(lastPath);
        }
    }

    const char* LocalPath(const char* url) const {
        if (url && str::StartsWithI(url, prefix.Get())) {
            return url + str::Len(prefix.Get());
        }
        return nullptr;
    }

    TempStr BuildUrl(const char* path) {
        StrBuilder b;
        b.Append(prefix.Get());
        if (!path) {
            return str::DupTemp(b.Get());
        }
        while (*path == '/' || *path == '\\') {
            path++;
        }
        static const char hex[] = "0123456789ABCDEF";
        for (const unsigned char* p = (const unsigned char*)path; *p; p++) {
            unsigned char c = *p;
            if (c == '\\') {
                b.AppendChar('/');
            } else if (c <= 0x20 || c == '"' || c == '<' || c == '>' || c == 0x7f) {
                b.AppendChar('%');
                b.AppendChar(hex[c >> 4]);
                b.AppendChar(hex[c & 15]);
            } else {
                b.AppendChar((char)c);
            }
        }
        return str::DupTemp(b.Get());
    }

    void NavigateNow(const char* path) {
        TempStr full = BuildUrl(path);
        if (reloadPending) {
            reloadPending = false;
            ChmWvString source;
            webview->get_Source(&source.p);
            if (source.p && str::Eq(ToUtf8Temp(source.p), full)) {
                webview->Reload();
                return;
            }
        }
        webview->Navigate(ToWStrTemp(full));
    }

    void Exec(const char* js) {
        if (webview && ready) {
            webview->ExecuteScript(ToWStrTemp(js), nullptr);
        }
    }

    void ApplyDocumentScheme() {
        Exec(dark ? "window.__sumatraChm && window.__sumatraChm.applyScheme('dark')"
                  : "window.__sumatraChm && window.__sumatraChm.applyScheme('light')");
    }

    void Respond(ICoreWebView2WebResourceRequestedEventArgs* args, const ByteSlice& data, const char* mime,
                 bool found) {
        ScopedComPtr<IStream> stream;
        if (found && data.size() > 0) {
            IStream* s = SHCreateMemStream(data.data(), (UINT)data.size());
            stream = s;
        }
        TempStr headers = str::FormatTemp("Content-Type: %s\r\nCache-Control: no-store\r\n", mime);
        ScopedComPtr<ICoreWebView2WebResourceResponse> response;
        HRESULT hr = env->CreateWebResourceResponse(stream.Get(), found ? 200 : 404, found ? L"OK" : L"Not Found",
                                                    ToWStrTemp(headers), &response);
        if (SUCCEEDED(hr) && response) {
            args->put_Response(response);
        }
    }

    void OnResource(ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) {
        if (!env || !args) {
            return;
        }
        ScopedComPtr<ICoreWebView2WebResourceRequest> request;
        if (FAILED(args->get_Request(&request)) || !request) {
            return;
        }
        ChmWvString uri;
        request->get_Uri(&uri.p);
        if (!uri.p) {
            return;
        }
        const char* path = LocalPath(ToUtf8Temp(uri.p));
        if (!path) {
            return;
        }
        ByteSlice data = cb->GetDataForUrl(path);
        TempStr plain = url::GetFullPathTemp(path);
        Respond(args, data, data.empty() ? "text/plain" : ChmWvMime(plain, data), !data.empty());
    }

    void HandleNavigation(ICoreWebView2NavigationStartingEventArgs* args, bool frame) {
        if (!args) {
            return;
        }
        ChmWvString uri;
        args->get_Uri(&uri.p);
        if (!uri.p) {
            args->put_Cancel(TRUE);
            return;
        }
        TempStr url = ToUtf8Temp(uri.p);
        const char* local = LocalPath(url);
        if (local) {
            if (!frame && parent) {
                ClosePageImagePreview(parent);
            }
            if (!cb->OnBeforeNavigate(local, false)) {
                args->put_Cancel(TRUE);
            }
            return;
        }
        if (str::EqI(url, "about:blank") || str::EqI(url, "about:srcdoc")) {
            return;
        }
        args->put_Cancel(TRUE);
        if (ChmWvIsFileUrl(url)) {
            // A file dropped onto the viewer navigates to file:. WebView2 often
            // reports that navigation as not user-initiated, including in frames.
            QueueDroppedFile(uri.p);
            return;
        }
        BOOL userInitiated = FALSE;
        args->get_IsUserInitiated(&userInitiated);
        if (!userInitiated) {
            return;
        }
        if (ChmWvIsExternal(url)) {
            Queue(ChmWvActionKind::External, url);
        }
    }

    void OnNavigationStarting(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) {
        HandleNavigation(args, false);
    }
    void OnFrameNavigationStarting(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) {
        HandleNavigation(args, true);
    }

    void UpdateHistory() {
        if (!webview) {
            return;
        }
        BOOL back = FALSE, forward = FALSE;
        webview->get_CanGoBack(&back);
        webview->get_CanGoForward(&forward);
        canGoBack = back != FALSE;
        canGoForward = forward != FALSE;
    }

    void OnHistoryChanged(ICoreWebView2*, IUnknown*) { UpdateHistory(); }

    void OnNavigationCompleted(ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) {
        if (!webview || !args) {
            return;
        }
        BOOL success = FALSE;
        args->get_IsSuccess(&success);
        UpdateHistory();
        if (!success) {
            return;
        }
        ChmWvString source;
        webview->get_Source(&source.p);
        if (!source.p) {
            return;
        }
        const char* local = LocalPath(ToUtf8Temp(source.p));
        if (!local) {
            return;
        }
        currentPath.SetCopy(local);
        lastPath.SetCopy(local);
        controller->put_ZoomFactor(zoom / 100.0);
        if (pendingScroll) {
            pendingScroll = false;
            SetScrollPosition(scroll);
        }
        ApplyDocumentScheme();
        cb->OnDocumentComplete(currentPath);
    }

    void OnNewWindow(ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) {
        if (!args) {
            return;
        }
        args->put_Handled(TRUE);
        ChmWvString uri;
        args->get_Uri(&uri.p);
        if (!uri.p) {
            return;
        }
        TempStr url = ToUtf8Temp(uri.p);
        const char* local = LocalPath(url);
        if (local) {
            NavigateToDataUrl(local);
            return;
        }
        if (ChmWvIsFileUrl(url)) {
            QueueDroppedFile(uri.p);
            return;
        }
        BOOL userInitiated = FALSE;
        args->get_IsUserInitiated(&userInitiated);
        if (userInitiated && ChmWvIsExternal(url)) {
            Queue(ChmWvActionKind::External, url);
        }
    }

    void OnMessage(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
        if (!args) {
            return;
        }
        ChmWvString source, message;
        args->get_Source(&source.p);
        args->TryGetWebMessageAsString(&message.p);
        if (!source.p || !message.p || !LocalPath(ToUtf8Temp(source.p))) {
            return;
        }
        TempStr msg = ToUtf8Temp(message.p);
        if (str::StartsWith(msg, "state:")) {
            int has = 0, visible = 0, x = 0, y = 0;
            if (sscanf(msg + 6, "%1d%1d:%d:%d", &has, &visible, &x, &y) == 4) {
                hasSidebar = has != 0;
                sidebarVisible = visible != 0;
                if (!pendingScroll) {
                    scroll = Point(x, y);
                }
            }
        } else if (str::StartsWith(msg, "topic:")) {
            const char* local = LocalPath(msg + 6);
            if (local && *local) {
                cb->OnTopicChanged(local);
            }
        } else if (str::StartsWith(msg, "frame:")) {
            const char* local = LocalPath(msg + 6);
            if (local) {
                cb->OnDocumentComplete(local);
            }
        } else if (str::StartsWith(msg, "activate:")) {
            // mousedown posts this while the click is still in progress.
            QueueActivateOwner();
        } else if (str::StartsWith(msg, "editable:")) {
            editable = msg[9] == '1';
        } else if (str::StartsWith(msg, "copy:")) {
            CopyTextToClipboard(msg + 5);
        } else if (str::StartsWith(msg, "scheme:")) {
            Queue(ChmWvActionKind::Scheme, msg + 7);
        } else if (str::Eq(msg, "dropfiles:")) {
            QueueDroppedObjects(args);
        } else if (str::StartsWith(msg, "image:")) {
            if (hasDocumentImageViewer || !parent) {
                return;
            }
            const char* local = LocalPath(msg + 6);
            if (local) {
                ByteSlice data = cb->GetDataForUrl(local);
                if (!data.empty()) {
                    cb->OnActivatePane();
                    ShowEmbeddedImagePreview(parent, data);
                }
            }
        }
    }

    void OnPermission(ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) {
        if (args) {
            args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
        }
    }

    void OnDownload(ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* args) {
        if (!args) {
            return;
        }
        args->put_Cancel(TRUE);
        args->put_Handled(TRUE);
        ScopedComPtr<ICoreWebView2DownloadOperation> op;
        if (FAILED(args->get_DownloadOperation(&op)) || !op) {
            return;
        }
        ChmWvString uri;
        op->get_Uri(&uri.p);
        if (uri.p) {
            TempStr url = ToUtf8Temp(uri.p);
            const char* local = LocalPath(url);
            if (local) {
                Queue(ChmWvActionKind::Download, local);
            } else if (ChmWvIsFileUrl(url)) {
                QueueDroppedFile(uri.p);
            }
        }
    }

    void OnProcessFailed(ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) {
        if (!args) {
            return;
        }
        COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
        args->get_ProcessFailedKind(&kind);
        if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) {
            Fail("browser process", E_FAIL);
        } else if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED && webview) {
            webview->Reload();
        }
    }

    void OnZoom(ICoreWebView2Controller*, IUnknown*) {
        if (!controller) {
            return;
        }
        double factor = 1;
        if (SUCCEEDED(controller->get_ZoomFactor(&factor))) {
            int value = (int)(factor * 100.0 + 0.5);
            if (value > 0 && abs(value - zoom) > 1) {
                zoom = value;
                cb->OnZoomChanged(value);
            }
        }
    }

    void OnGotFocus(ICoreWebView2Controller*, IUnknown*) { QueueActivateOwner(); }

    void OnKey(ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) {
        if (!args || !parent) {
            return;
        }
        COREWEBVIEW2_KEY_EVENT_KIND kind{};
        UINT key = 0;
        INT lp = 0;
        args->get_KeyEventKind(&kind);
        args->get_VirtualKey(&key);
        args->get_KeyEventLParam(&lp);
        if (kind != COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN && kind != COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN) {
            return;
        }
        bool ctrl = IsCtrlPressed();
        bool alt = IsAltPressed();
        if (ctrl && !alt && (key == 'C' || key == 'A' || key == 'X' || key == 'V' || key == 'Z' || key == 'Y')) {
            return;
        }
        bool candidate = ctrl || alt || (key >= VK_F1 && key <= VK_F12) || key == VK_ESCAPE;
        if (!candidate) {
            return;
        }
        if (key == VK_F5 || (ctrl && key == 'R')) {
            args->put_Handled(TRUE);
            return;
        }
        if (alt && key == VK_F4) {
            args->put_Handled(TRUE);
            CloseOwner();
            return;
        }
        UINT message = kind == COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN ? WM_SYSKEYDOWN : WM_KEYDOWN;
        // Translate accelerators now, while the modifier keys are still down.
        // The handler may close this document, so don't access members afterwards.
        if (HandleChmWebViewAccelerator(parent, message, key, lp, editable)) {
            args->put_Handled(TRUE);
        }
    }

    void NavigateToDataUrl(const char* path) override {
        lastPath.SetCopy(path ? path : "");
        if (fallback) {
            fallback->NavigateToDataUrl(path);
            return;
        }
        if (ready && webview) {
            NavigateNow(path);
        }
    }
    void ReloadForTheme(const char* path) override {
        if (fallback) {
            fallback->NavigateToDataUrl(path);
            return;
        }
        reloadPending = true;
        NavigateToDataUrl(path);
    }
    bool TracksCurrentTopic() const override { return !fallback; }
    void SetColorScheme(bool isDark) override {
        bool changed = dark != isDark;
        dark = isDark;
        if (!ready) {
            return;
        }
        if (changed) {
            ApplyColorScheme(false);
        } else {
            ApplyBackground();
        }
    }
    void SyncSurface() override {
        if (fallback) {
            return;
        }
        Resize();
    }
    void GoBack() override {
        if (fallback) {
            fallback->GoBack();
            fallbackCb.Sync();
        } else if (webview) {
            webview->GoBack();
        }
    }
    void GoForward() override {
        if (fallback) {
            fallback->GoForward();
            fallbackCb.Sync();
        } else if (webview) {
            webview->GoForward();
        }
    }
    void PrintCurrentPage(bool showUI) override {
        if (fallback) {
            fallback->PrintCurrentPage(showUI);
            return;
        }
        Exec("window.__sumatraChm && window.__sumatraChm.print()");
    }
    void SetZoomPercent(int value) override {
        if (value <= 0) {
            value = 100;
        }
        zoom = value;
        if (fallback) {
            fallback->SetZoomPercent(value);
        } else if (controller) {
            controller->put_ZoomFactor(value / 100.0);
        }
    }
    void FindInCurrentPage() override {
        if (fallback) {
            fallback->FindInCurrentPage();
            return;
        }
        if (controller) {
            controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        }
        Exec("window.__sumatraChm && window.__sumatraChm.find()");
    }
    void SelectAll() override {
        if (fallback) {
            fallback->SelectAll();
            return;
        }
        Exec("window.__sumatraChm && window.__sumatraChm.selectAll()");
    }
    void CopySelection() override {
        if (fallback) {
            fallback->CopySelection();
            return;
        }
        Exec("window.__sumatraChm && window.__sumatraChm.copy()");
    }
    Point GetScrollPosition() const override { return fallback ? fallback->GetScrollPosition() : scroll; }
    void SetScrollPosition(Point position) override {
        scroll = position;
        if (fallback) {
            fallback->SetScrollPosition(position);
            return;
        }
        if (!ready) {
            pendingScroll = true;
            return;
        }
        Exec(str::FormatTemp("window.__sumatraChm && window.__sumatraChm.scroll(%d,%d)", position.x, position.y));
    }
    LRESULT SendMsg(UINT msg, WPARAM wp, LPARAM lp) override {
        if (fallback) {
            return fallback->SendMsg(msg, wp, lp);
        }
        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
            Exec(str::FormatTemp("window.__sumatraChm && window.__sumatraChm.key(%d)", (int)wp));
        } else if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL) {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            int amount = (delta * 120) / WHEEL_DELTA;
            if (msg == WM_MOUSEWHEEL) {
                Exec(str::FormatTemp("window.__sumatraChm && window.__sumatraChm.by(0,%d)", -amount));
            } else {
                Exec(str::FormatTemp("window.__sumatraChm && window.__sumatraChm.by(%d,0)", amount));
            }
        }
        return 0;
    }
    bool HasHtmlSidebar() override {
        if (fallback) {
            fallbackCb.Sync();
            return fallback->HasHtmlSidebar();
        }
        return hasSidebar;
    }
    bool IsHtmlSidebarVisible() override { return fallback ? fallback->IsHtmlSidebarVisible() : sidebarVisible; }
    bool ToggleHtmlSidebar() override {
        if (fallback) {
            return fallback->ToggleHtmlSidebar();
        }
        if (!hasSidebar || !ready) {
            return false;
        }
        sidebarVisible = !sidebarVisible;
        Exec("window.__sumatraChm && window.__sumatraChm.toggleSidebar()");
        return true;
    }
    void EnableAppScrollbars() override {
        // WebView2 draws its own scrollbars.
        if (fallback) {
            fallback->EnableAppScrollbars();
        }
    }
};

template <class Interface, class A, class B>
HRESULT STDMETHODCALLTYPE ChmWvCallback<Interface, A, B>::Invoke(A a, B b) {
    if (life->view) {
        (life->view->*method)(a, b);
    } else if (onOrphan) {
        onOrphan(a, b);
    }
    return S_OK;
}

HtmlView* CreateChmWebView(HWND parent, HtmlWindowCallback* cb, const char* documentKey) {
    if (!parent || !cb) {
        return nullptr;
    }
    WCHAR* version = nullptr;
    HRESULT hr = GetAvailableCoreWebView2BrowserVersionString(nullptr, &version);
    bool available = SUCCEEDED(hr) && version && *version;
    CoTaskMemFree(version);
    if (!available) {
        return nullptr;
    }
    auto* view = new ChmWebView(parent, cb, documentKey);
    if (!view->Start()) {
        delete view;
        return nullptr;
    }
    return view;
}
