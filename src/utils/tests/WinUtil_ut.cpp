/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"

// must be last due to assert() over-write
#include "utils/UtAssert.h"

static LRESULT CALLBACK CaptureTextViewCopy(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR /*id*/,
                                            DWORD_PTR data) {
    if (msg == WM_COPY) {
        (*(int*)data)++;
        return 0; // Exercise copy routing without changing the user's clipboard.
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void TestTextViewShortcuts() {
    HWND tracked = nullptr;
    HWND view = ShowTextInWindow("Text view test", "first\nsecond", &tracked);
    utassert(view);
    tracked = view;
    ShowWindow(view, SW_HIDE);
    HWND edit = FindWindowExW(view, nullptr, WC_EDITW, nullptr);
    utassert(edit && (GetWindowLongW(edit, GWL_STYLE) & ES_READONLY));
    BYTE savedKeys[256]{};
    utassert(GetKeyboardState(savedKeys));
    defer {
        SetKeyboardState(savedKeys);
        DestroyWindow(view);
    };
    BYTE keys[256]{};
    keys[VK_CONTROL] = 0x80;
    utassert(SetKeyboardState(keys));
    MSG msg{};
    msg.hwnd = edit;
    msg.message = WM_KEYDOWN;
    msg.wParam = 'A';
    utassert(TextViewWindowPreTranslate(msg));
    DWORD start = 0, end = 0;
    SendMessageW(edit, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
    utassert(start == 0 && end == 13); // CRLF-normalized text.

    int copies = 0;
    UINT_PTR id = NextSubclassId();
    utassert(SetWindowSubclass(edit, CaptureTextViewCopy, id, (DWORD_PTR)&copies));
    msg.wParam = 'C';
    utassert(TextViewWindowPreTranslate(msg) && copies == 1);
    msg.wParam = VK_INSERT;
    utassert(TextViewWindowPreTranslate(msg) && copies == 2);
    RemoveWindowSubclass(edit, CaptureTextViewCopy, id);

    keys[VK_CONTROL] = 0;
    utassert(SetKeyboardState(keys));
    msg.message = WM_CHAR;
    msg.wParam = 'X';
    utassert(TextViewWindowPreTranslate(msg));
    utassert(str::Eq(HwndGetTextTemp(edit), "first\r\nsecond"));
    msg.hwnd = GetDesktopWindow();
    utassert(!TextViewWindowPreTranslate(msg));
    DestroyWindow(view);
    utassert(tracked == nullptr);
    view = nullptr;
}

void WinUtilTest() {
    ScopedCom comScope;
    TestTextViewShortcuts();

    {
        const char* string = "abcde";
        size_t stringSize = str::Len(string);
        auto strm = CreateStreamFromData({(u8*)string, stringSize});
        ScopedComPtr<IStream> stream(strm);
        utassert(stream);
        ByteSlice data = GetDataFromStream(stream, nullptr);
        utassert(data.Get());
        utassert(stringSize == data.size());
        const char* s = data;
        utassert(str::Eq(s, string));
        data.Free();
    }

    {
        const WCHAR* string = L"abcde";
        size_t stringSize = str::Len(string) * sizeof(WCHAR);
        auto strm = CreateStreamFromData({(u8*)string, stringSize});
        ScopedComPtr<IStream> stream(strm);
        utassert(stream);
        ByteSlice dataTmp = GetDataFromStream(stream, nullptr);
        WCHAR* data = (WCHAR*)dataTmp.Get();
        utassert(data && stringSize == dataTmp.size() && str::Eq(data, string));
        dataTmp.Free();
    }

    {
        Rect oneScreen = GetFullscreenRect(nullptr);
        Rect allScreens = GetVirtualScreenRect();
        utassert(allScreens.Intersect(oneScreen) == oneScreen);
    }

    {
        // White paper remapped to Dracula must stay #282A36, not flatten to gray/black.
        HBITMAP hbmp = CreateMemoryBitmap(Size(2, 1));
        utassert(hbmp);
        BitmapPixels* px = GetBitmapPixels(hbmp);
        utassert(px && px->pixels && px->nBytesPerPixel == 4);
        px->pixels[0] = 255;
        px->pixels[1] = 255;
        px->pixels[2] = 255;
        px->pixels[3] = 255;
        px->pixels[4] = 0;
        px->pixels[5] = 0;
        px->pixels[6] = 0;
        px->pixels[7] = 255;
        FinalizeBitmapPixels(px);

        COLORREF text = RGB(0xF8, 0xF8, 0xF2);
        COLORREF bg = RGB(0x28, 0x2A, 0x36);
        UpdateBitmapColors(hbmp, text, bg, 0, nullptr);

        px = GetBitmapPixels(hbmp);
        utassert(px);
        COLORREF paper = GetPixel(px, 0, 0);
        COLORREF ink = GetPixel(px, 1, 0);
        FinalizeBitmapPixels(px);
        DeleteObject(hbmp);

        utassert(GetRValue(paper) == 0x28 && GetGValue(paper) == 0x2A && GetBValue(paper) == 0x36);
        utassert(GetRValue(ink) == 0xF8 && GetGValue(ink) == 0xF8 && GetBValue(ink) == 0xF2);
    }

    {
        // Light custom paper #98a2a7 substitutes white, but a blue arrow stays blue.
        HBITMAP hbmp = CreateMemoryBitmap(Size(4, 1));
        utassert(hbmp);
        BitmapPixels* px = GetBitmapPixels(hbmp);
        utassert(px && px->pixels && px->nBytesPerPixel == 4);
        u8* p = px->pixels;
        // white, black, blue, gray
        p[0] = 255;
        p[1] = 255;
        p[2] = 255;
        p[3] = 255;
        p[4] = 0;
        p[5] = 0;
        p[6] = 0;
        p[7] = 255;
        p[8] = 220;
        p[9] = 0;
        p[10] = 0;
        p[11] = 255;
        p[12] = 128;
        p[13] = 128;
        p[14] = 128;
        p[15] = 255;
        FinalizeBitmapPixels(px);

        COLORREF text = RGB(0, 0, 0);
        COLORREF bg = RGB(0x98, 0xA2, 0xA7);
        UpdateBitmapColors(hbmp, text, bg, 0, nullptr, true);

        px = GetBitmapPixels(hbmp);
        utassert(px);
        COLORREF paper = GetPixel(px, 0, 0);
        COLORREF ink = GetPixel(px, 1, 0);
        COLORREF blue = GetPixel(px, 2, 0);
        COLORREF gray = GetPixel(px, 3, 0);
        FinalizeBitmapPixels(px);
        DeleteObject(hbmp);

        utassert(GetRValue(paper) == 0x98 && GetGValue(paper) == 0xA2 && GetBValue(paper) == 0xA7);
        utassert(GetRValue(ink) == 0 && GetGValue(ink) == 0 && GetBValue(ink) == 0);
        utassert(GetRValue(blue) == 0 && GetGValue(blue) == 0 && GetBValue(blue) == 220);
        utassert(GetRValue(gray) == 76 && GetGValue(gray) == 81 && GetBValue(gray) == 84);
    }

    {
        // Upstream channel scales saturated green with the paper instead of leaving it.
        HBITMAP hbmp = CreateMemoryBitmap(Size(3, 1));
        utassert(hbmp);
        BitmapPixels* px = GetBitmapPixels(hbmp);
        utassert(px && px->pixels && px->nBytesPerPixel == 4);
        u8* p = px->pixels;
        p[0] = 255;
        p[1] = 255;
        p[2] = 255;
        p[3] = 255;
        p[4] = 0;
        p[5] = 0;
        p[6] = 0;
        p[7] = 255;
        // RGB(0, 128, 64)
        p[8] = 64;
        p[9] = 128;
        p[10] = 0;
        p[11] = 255;
        FinalizeBitmapPixels(px);

        COLORREF text = RGB(0, 0, 0);
        COLORREF bg = RGB(0xA2, 0xAC, 0xB1);
        UpdateBitmapColors(hbmp, text, bg, 0, nullptr, false);

        px = GetBitmapPixels(hbmp);
        utassert(px);
        COLORREF paper = GetPixel(px, 0, 0);
        COLORREF ink = GetPixel(px, 1, 0);
        COLORREF green = GetPixel(px, 2, 0);
        FinalizeBitmapPixels(px);
        DeleteObject(hbmp);

        utassert(GetRValue(paper) == 0xA2 && GetGValue(paper) == 0xAC && GetBValue(paper) == 0xB1);
        utassert(GetRValue(ink) == 0 && GetGValue(ink) == 0 && GetBValue(ink) == 0);
        utassert(GetRValue(green) == 0 && GetGValue(green) == 86 && GetBValue(green) == 44);
    }

    // TODO: moved AdjustLigthness() to Colors.[h|cpp] which is outside of utils directory
#if 0
    {
        COLORREF c = AdjustLightness(RGB(255, 0, 0), 1.0f);
        utassert(c == RGB(255, 0, 0));
        c = AdjustLightness(RGB(255, 0, 0), 2.0f);
        utassert(c == RGB(255, 255, 255));
        c = AdjustLightness(RGB(255, 0, 0), 0.25f);
        utassert(c == RGB(64, 0, 0));
        c = AdjustLightness(RGB(226, 196, 226), 95 / 255.0f);
        utassert(c == RGB(105, 52, 105));
        c = AdjustLightness(RGB(255, 255, 255), 0.5f);
        utassert(c == RGB(128, 128, 128));
    }
#endif
}
