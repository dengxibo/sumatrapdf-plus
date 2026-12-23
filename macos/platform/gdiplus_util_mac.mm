#include "utils/BaseUtil.h"
#include "utils/GdiPlusUtil.h"
#include "utils/WinUtil.h"
#include "utils/FileUtil.h"
#include "gdiplus_mac.h"
#include "coretext_shim.h"

Gdiplus::RectF RectToRectF(Gdiplus::Rect r) {
    return Gdiplus::RectF((float)r.X, (float)r.Y, (float)r.Width, (float)r.Height);
}

RectF MeasureTextAccurate(Gdiplus::Graphics* g, Gdiplus::Font* f, const WCHAR* s, int len) {
    if (len <= 0) {
        return RectF(0, 0, 0, 0);
    }
    float w = 0;
    float h = 0;
    MacMeasureTextRun(g, f, s, len, &w, &h);
    if (w != 0) {
        w += 1.f + 0.2f * (float)len;
    }
    return RectF(0, 0, w, h);
}

RectF MeasureTextStandard(Gdiplus::Graphics* g, Gdiplus::Font* f, const WCHAR* s, int len) {
    if (len <= 0) {
        return RectF(0, 0, 0, 0);
    }
    float w = 0;
    float h = 0;
    MacMeasureTextRun(g, f, s, len, &w, &h);
    return RectF(0, 0, w, h);
}

RectF MeasureTextQuick(Gdiplus::Graphics* g, Gdiplus::Font* f, const WCHAR* s, int len) {
    if (len <= 0) {
        return RectF(0, 0, 0, 0);
    }
    float w = 0;
    float h = 0;
    MacMeasureTextRun(g, f, s, len, &w, &h);
    return RectF(0, 0, w, h);
}

RectF MeasureText(Gdiplus::Graphics* g, Gdiplus::Font* f, const WCHAR* s, size_t len, TextMeasureAlgorithm algo) {
    if (len == (size_t)-1) {
        len = (size_t)str::Len(s);
    }
    if (len == 0) {
        return RectF(0, 0, 0, 0);
    }
    if (algo) {
        return algo(g, f, s, (int)len);
    }
    return MeasureTextAccurate(g, f, s, (int)len);
}

void GetBaseTransform(Gdiplus::Matrix& m, Gdiplus::RectF pageRect, float zoom, int rotation) {
    rotation = rotation % 360;
    if (rotation < 0) {
        rotation += 360;
    }
    if (rotation == 90) {
        m.Translate(0, -pageRect.Height, Gdiplus::MatrixOrderAppend);
    } else if (rotation == 180) {
        m.Translate(-pageRect.Width, -pageRect.Height, Gdiplus::MatrixOrderAppend);
    } else if (rotation == 270) {
        m.Translate(-pageRect.Width, 0, Gdiplus::MatrixOrderAppend);
    } else {
        m.Translate(0, 0, Gdiplus::MatrixOrderAppend);
    }
    m.Scale(zoom, zoom, Gdiplus::MatrixOrderAppend);
    m.Rotate((float)rotation, Gdiplus::MatrixOrderAppend);
}

Size ImageSizeFromData(const ByteSlice& data) {
    if (data.empty()) {
        return {};
    }
    int w = 0;
    int h = 0;
    if (MacShimImageSize(data.data(), data.size(), &w, &h)) {
        return Size(w, h);
    }
    const u8* p = data.data();
    if (data.size() >= 26 && p[0] == 'B' && p[1] == 'M') {
        int bw = (int)(p[18] | (p[19] << 8) | (p[20] << 16) | (p[21] << 24));
        int bh = (int)(p[22] | (p[23] << 8) | (p[24] << 16) | (p[25] << 24));
        return Size(bw, bh < 0 ? -bh : bh);
    }
    return {};
}

Size ImageSizeFromHeader(const ByteSlice& data) {
    return ImageSizeFromData(data);
}

Gdiplus::Bitmap* BitmapFromDataWin(const ByteSlice& bmpData) {
    if (bmpData.empty()) {
        return nullptr;
    }
    Size sz = ImageSizeFromData(bmpData);
    if (sz.dx <= 0 || sz.dy <= 0) {
        return nullptr;
    }
    auto* bmp = new Gdiplus::Bitmap(sz.dx, sz.dy, Gdiplus::PixelFormat32bppARGB);
    if (!bmp->macBits) {
        delete bmp;
        return nullptr;
    }
    if (!MacShimDecodeImage(bmpData.data(), bmpData.size(), (uint8_t*)bmp->macBits, sz.dx, sz.dy, bmp->macStride)) {
        delete bmp;
        return nullptr;
    }
    return bmp;
}

void ClearMeasureTextQuickFontCache() {
}

Gdiplus::Font* TryCreateBundledFont(const WCHAR* familyName, float sizePt, Gdiplus::FontStyle style) {
    return new Gdiplus::Font(familyName, sizePt, style);
}

Gdiplus::Font* TryCreateReaderLatinFromSystemFiles(float sizePt, Gdiplus::FontStyle style) {
    return new Gdiplus::Font(L"Times", sizePt, style);
}

void CollectBundledFontFamilyNames(Vec<char*>* families) {
    (void)families;
}

RenderedBitmap* LoadRenderedBitmapWin(const char* path) {
    if (!path) {
        return nullptr;
    }
    ByteSlice data = file::ReadFile(path);
    if (data.empty()) {
        return nullptr;
    }
    Gdiplus::Bitmap* bmp = BitmapFromDataWin(data);
    data.Free();
    if (!bmp) {
        return nullptr;
    }
    HBITMAP hbmp = nullptr;
    if (bmp->GetHBITMAP(Gdiplus::Color::White, (void**)&hbmp) != Gdiplus::Ok || !hbmp) {
        delete bmp;
        return nullptr;
    }
    Size size(bmp->GetWidth(), bmp->GetHeight());
    delete bmp;
    return new RenderedBitmap(hbmp, size);
}
