/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

// Creates a WebView2-based CHM viewer. Returns nullptr if WebView2 is unavailable.
HtmlView* CreateChmWebView(HWND parent, HtmlWindowCallback* cb, const char* documentKey);
bool HandleChmWebViewAccelerator(HWND parent, UINT message, WPARAM key, LPARAM lParam, bool editable);
