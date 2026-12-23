#include "utils/BaseUtil.h"
#include "utils/WinUtil.h"
#include "gdiplus_mac.h"
#include "gdi_mac.h"
#include "coretext_shim.h"

#include <stdlib.h>

namespace Gdiplus {

struct MacGfxImpl {
    void* hdc = nullptr;
    void* shimCtx = nullptr;
    Matrix world;
    int width = 0;
    int height = 0;
};

} // namespace Gdiplus

using namespace Gdiplus;

static void* ShimFont(Font* font) {
    if (!font || !font->name) {
        return nullptr;
    }
    int len = str::Len(font->name);
    int bold = (font->style & FontStyleBold) ? 1 : 0;
    int italic = (font->style & FontStyleItalic) ? 1 : 0;
    return MacShimGetFont((const uint16_t*)font->name, len, font->size, bold, italic);
}

static void EnsureGraphicsContext(Graphics* g) {
    auto* impl = (MacGfxImpl*)g->macImpl;
    if (!impl || impl->shimCtx) {
        return;
    }
    auto* dc = (MacDC*)impl->hdc;
    if (!dc) {
        return;
    }
    MacDib* dib = MacDibFromHandle(dc->bitmap);
    if (!dib || dib->bpp != 32) {
        return;
    }
    impl->width = dib->width;
    impl->height = dib->height;
    impl->shimCtx = MacShimCreateFontContext(dib->bits, dib->width, dib->height, dib->stride);
}

struct GfxScope {
    Graphics* g;
    MacGfxImpl* impl;
    GfxScope(Graphics* graphics) : g(graphics) {
        EnsureGraphicsContext(g);
        impl = (MacGfxImpl*)g->macImpl;
        if (impl && impl->shimCtx) {
            MacShimSaveState(impl->shimCtx);
            MacShimSetTransform(impl->shimCtx, impl->world.m[0], impl->world.m[1], impl->world.m[2],
                                impl->world.m[3], impl->world.m[4], impl->world.m[5]);
        }
    }
    ~GfxScope() {
        if (impl && impl->shimCtx) {
            MacShimRestoreState(impl->shimCtx);
        }
    }
};

void MacMeasureTextRun(Graphics* g, Font* font, const WCHAR* s, int len, float* widthOut, float* heightOut) {
    (void)g;
    if (widthOut) *widthOut = 0;
    if (heightOut) *heightOut = 0;
    if (!s || len <= 0 || !font) {
        return;
    }
    void* f = ShimFont(font);
    MacShimMeasureText((const uint16_t*)s, len, f, widthOut, heightOut);
}

float MacFontAscent(Graphics* g, Font* font) {
    (void)g;
    if (!font) return 0.f;
    return MacShimFontAscent(ShimFont(font));
}

float MacFontLineHeight(Graphics* g, Font* font) {
    (void)g;
    if (!font) return 0.f;
    return MacShimFontLineHeight(ShimFont(font));
}

void MacDrawTextRun(Graphics* g, Font* font, const WCHAR* s, int len, float x, float y, Color color) {
    if (!g || !s || len <= 0 || !font) {
        return;
    }
    GfxScope scope(g);
    if (!scope.impl || !scope.impl->shimCtx) {
        return;
    }
    MacShimDrawText(scope.impl->shimCtx, (const uint16_t*)s, len, ShimFont(font), x, y, color.GetValue());
}

bool MacMeasureCharRelX(Graphics* g, Font* font, const WCHAR* s, int len, float width, float* rel) {
    (void)g;
    if (!font || !s || len <= 0 || !rel || width <= 0) {
        return false;
    }
    return MacShimMeasureCharRelX((const uint16_t*)s, len, ShimFont(font), width, rel) != 0;
}

static bool IsCjkCharRel(WCHAR c) {
    return (c >= 0x2E80 && c <= 0xA4CF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF);
}

void MacDrawTextWithRel(Graphics* g, Font* font, const WCHAR* s, int len, float x, float y, const float* rel,
                        int relLen, Color color, bool rtl) {
    if (!g || !font || !s || len <= 0 || !rel || relLen != len) {
        MacDrawTextRun(g, font, s, len, x, y, color);
        return;
    }
    if (rtl) {
        for (int k = 0; k < len; k++) {
            MacDrawTextRun(g, font, s + k, 1, x - rel[k + 1], y, color);
        }
        return;
    }
    int k = 0;
    while (k < len) {
        if (IsCjkCharRel(s[k])) {
            MacDrawTextRun(g, font, s + k, 1, x + rel[k], y, color);
            k++;
        } else {
            int start = k;
            while (k < len && !IsCjkCharRel(s[k])) {
                k++;
            }
            MacDrawTextRun(g, font, s + start, k - start, x + rel[start], y, color);
        }
    }
}

bool MacRegisterPrivateFont(const ByteSlice& data, WCHAR* familyOut, int familyCap) {
    if (data.empty() || !familyOut || familyCap <= 0) {
        return false;
    }
    return MacShimRegisterFontData(data.data(), data.size(), (uint16_t*)familyOut, familyCap) != 0;
}

namespace Gdiplus {

Status Matrix::Translate(float dx, float dy) {
    return Translate(dx, dy, MatrixOrderPrepend);
}

Status Matrix::Translate(float dx, float dy, MatrixOrder order) {
    Matrix t(1, 0, 0, 1, dx, dy);
    return Multiply(&t, order);
}

Status Matrix::Scale(float sx, float sy) {
    return Scale(sx, sy, MatrixOrderPrepend);
}

Status Matrix::Scale(float sx, float sy, MatrixOrder order) {
    Matrix s(sx, 0, 0, sy, 0, 0);
    return Multiply(&s, order);
}

Status Matrix::Rotate(float degrees) {
    return Rotate(degrees, MatrixOrderPrepend);
}

Status Matrix::Rotate(float degrees, MatrixOrder order) {
    const double rad = degrees * 3.14159265358979323846 / 180.0;
    float cs = (float)cos(rad);
    float sn = (float)sin(rad);
    Matrix r(cs, sn, -sn, cs, 0, 0);
    return Multiply(&r, order);
}

Status Matrix::Multiply(const Matrix* other, int order) {
    if (!other) {
        return InvalidParameter;
    }
    float a = m[0], b = m[1], c = m[2], d = m[3], tx = m[4], ty = m[5];
    float oa = other->m[0], ob = other->m[1], oc = other->m[2], od = other->m[3], otx = other->m[4],
          oty = other->m[5];
    float ra, rb, rc, rd, rtx, rty;
    if (order == MatrixOrderAppend) {
        ra = a * oa + c * ob;
        rb = b * oa + d * ob;
        rc = a * oc + c * od;
        rd = b * oc + d * od;
        rtx = a * otx + c * oty + tx;
        rty = b * otx + d * oty + ty;
    } else {
        ra = oa * a + oc * b;
        rb = ob * a + od * b;
        rc = oa * c + oc * d;
        rd = ob * c + od * d;
        rtx = oa * tx + oc * ty + otx;
        rty = ob * tx + od * ty + oty;
    }
    m[0] = ra;
    m[1] = rb;
    m[2] = rc;
    m[3] = rd;
    m[4] = rtx;
    m[5] = rty;
    return Ok;
}

Status Matrix::Invert() {
    float a = m[0], b = m[1], c = m[2], d = m[3], tx = m[4], ty = m[5];
    float det = a * d - b * c;
    if (det == 0) {
        return InvalidParameter;
    }
    float ia = d / det;
    float ib = -b / det;
    float ic = -c / det;
    float id = a / det;
    float itx = -(tx * ia + ty * ic);
    float ity = -(tx * ib + ty * id);
    m[0] = ia;
    m[1] = ib;
    m[2] = ic;
    m[3] = id;
    m[4] = itx;
    m[5] = ity;
    return Ok;
}

Status Matrix::TransformPoints(PointF* pts, int count) const {
    if (!pts) {
        return InvalidParameter;
    }
    for (int i = 0; i < count; i++) {
        float x = pts[i].X;
        float y = pts[i].Y;
        pts[i].X = x * m[0] + y * m[2] + m[4];
        pts[i].Y = x * m[1] + y * m[3] + m[5];
    }
    return Ok;
}

Status Matrix::TransformPoints(Point* pts, int count) const {
    if (!pts) {
        return InvalidParameter;
    }
    for (int i = 0; i < count; i++) {
        float x = (float)pts[i].X;
        float y = (float)pts[i].Y;
        pts[i].X = (int)(x * m[0] + y * m[2] + m[4]);
        pts[i].Y = (int)(x * m[1] + y * m[3] + m[5]);
    }
    return Ok;
}

Graphics::Graphics() {
    macImpl = calloc(1, sizeof(MacGfxImpl));
}

Graphics::Graphics(void* hdc) {
    auto* impl = (MacGfxImpl*)calloc(1, sizeof(MacGfxImpl));
    impl->hdc = hdc;
    macImpl = impl;
}

Graphics::~Graphics() {
    auto* impl = (MacGfxImpl*)macImpl;
    if (impl) {
        if (impl->shimCtx) {
            MacShimDestroyFontContext(impl->shimCtx);
        }
        free(impl);
    }
    macImpl = nullptr;
}

void Graphics::SetTransform(const Matrix* m) {
    auto* impl = (MacGfxImpl*)macImpl;
    if (impl && m) {
        impl->world = *m;
    }
}

void Graphics::GetTransform(Matrix* m) const {
    auto* impl = (MacGfxImpl*)macImpl;
    if (impl && m) {
        *m = impl->world;
    }
}

void Graphics::TranslateTransform(float dx, float dy, int order) {
    auto* impl = (MacGfxImpl*)macImpl;
    if (impl) {
        impl->world.Translate(dx, dy, (MatrixOrder)order);
    }
}

void Graphics::ScaleTransform(float sx, float sy, int order) {
    auto* impl = (MacGfxImpl*)macImpl;
    if (impl) {
        impl->world.Scale(sx, sy, (MatrixOrder)order);
    }
}

void Graphics::RotateTransform(float degrees, int order) {
    auto* impl = (MacGfxImpl*)macImpl;
    if (impl) {
        impl->world.Rotate(degrees, (MatrixOrder)order);
    }
}

void Graphics::ResetTransform() {
    auto* impl = (MacGfxImpl*)macImpl;
    if (impl) {
        impl->world.Reset();
    }
}

Status Graphics::MeasureString(const WCHAR* s, int len, const Font* font, const RectF&, RectF* out) const {
    if (!out) return InvalidParameter;
    float w = 0, h = 0;
    MacMeasureTextRun(const_cast<Graphics*>(this), const_cast<Font*>(font), s, len, &w, &h);
    *out = RectF(0, 0, w, h);
    return Ok;
}

Status Graphics::MeasureString(const WCHAR* s, int len, const Font* font, const PointF&, RectF* out) const {
    if (!out) return InvalidParameter;
    float w = 0, h = 0;
    MacMeasureTextRun(const_cast<Graphics*>(this), const_cast<Font*>(font), s, len, &w, &h);
    *out = RectF(0, 0, w, h);
    return Ok;
}

Status Graphics::DrawString(const WCHAR* s, int len, const Font* font, const PointF& origin, const Brush* brush) const {
    if (!brush || !font) return InvalidParameter;
    int n = len < 0 ? str::Len(s) : len;
    auto* g = const_cast<Graphics*>(this);
    float baseline = origin.Y + MacFontAscent(g, const_cast<Font*>(font));
    MacDrawTextRun(g, const_cast<Font*>(font), s, n, origin.X, baseline, brush->color);
    return Ok;
}

Status Graphics::DrawString(const WCHAR* s, int len, const Font* font, const RectF& layout, const StringFormat*,
                            const Brush* brush) const {
    if (!brush || !font) return InvalidParameter;
    int n = len < 0 ? str::Len(s) : len;
    auto* g = const_cast<Graphics*>(this);
    float baseline = layout.Y + MacFontAscent(g, const_cast<Font*>(font));
    MacDrawTextRun(g, const_cast<Font*>(font), s, n, layout.X, baseline, brush->color);
    return Ok;
}

Status Graphics::DrawImage(Bitmap* image, const RectF& dest, float srcX, float srcY, float srcW, float srcH, Unit) const {
    auto* g = const_cast<Graphics*>(this);
    GfxScope scope(g);
    if (!scope.impl || !scope.impl->shimCtx || !image || !image->macBits) {
        return GenericError;
    }
    int bpp = (image->macFormat == PixelFormat24bppRGB) ? 3 : 4;
    MacShimDrawImage(scope.impl->shimCtx, (const uint8_t*)image->macBits, image->width, image->height,
                     image->macStride, bpp, dest.X, dest.Y, dest.Width, dest.Height, srcX, srcY, srcW, srcH);
    return Ok;
}

Status Graphics::DrawImage(Image* image, const Rect& dest) const {
    return DrawImage((Bitmap*)image, RectF((float)dest.X, (float)dest.Y, (float)dest.Width, (float)dest.Height), 0,
                     0, 0, 0, UnitPixel);
}

Status Graphics::DrawImage(Image* image, const RectF& dest) const {
    return DrawImage((Bitmap*)image, dest, 0, 0, 0, 0, UnitPixel);
}

Status Graphics::DrawLine(const Pen* pen, float x1, float y1, float x2, float y2) const {
    if (!pen) return InvalidParameter;
    auto* g = const_cast<Graphics*>(this);
    GfxScope scope(g);
    if (!scope.impl || !scope.impl->shimCtx) return GenericError;
    MacShimStrokeLine(scope.impl->shimCtx, x1, y1, x2, y2, pen->width > 0 ? pen->width : 1.f, pen->color.GetValue());
    return Ok;
}

Status Graphics::DrawRectangle(const Pen* pen, const Rect& rect) const {
    return DrawRectangle(pen, RectF((float)rect.X, (float)rect.Y, (float)rect.Width, (float)rect.Height));
}

Status Graphics::DrawRectangle(const Pen* pen, const RectF& rect) const {
    if (!pen) return InvalidParameter;
    auto* g = const_cast<Graphics*>(this);
    GfxScope scope(g);
    if (!scope.impl || !scope.impl->shimCtx) return GenericError;
    MacShimStrokeRect(scope.impl->shimCtx, rect.X, rect.Y, rect.Width, rect.Height,
                      pen->width > 0 ? pen->width : 1.f, pen->color.GetValue());
    return Ok;
}

Status Graphics::FillRectangle(const Brush* brush, const Rect& rect) const {
    return FillRectangle(brush, RectF((float)rect.X, (float)rect.Y, (float)rect.Width, (float)rect.Height));
}

Status Graphics::FillRectangle(const Brush* brush, const RectF& rect) const {
    if (!brush) return InvalidParameter;
    auto* g = const_cast<Graphics*>(this);
    GfxScope scope(g);
    if (!scope.impl || !scope.impl->shimCtx) return GenericError;
    MacShimFillRect(scope.impl->shimCtx, rect.X, rect.Y, rect.Width, rect.Height, brush->color.GetValue());
    return Ok;
}

Status Graphics::FillPolygon(const Brush* brush, const PointF* points, int count) const {
    if (!brush || !points || count < 3) return InvalidParameter;
    auto* g = const_cast<Graphics*>(this);
    GfxScope scope(g);
    if (!scope.impl || !scope.impl->shimCtx) return GenericError;
    float xs[256];
    float ys[256];
    int n = count > 256 ? 256 : count;
    for (int i = 0; i < n; i++) {
        xs[i] = points[i].X;
        ys[i] = points[i].Y;
    }
    MacShimFillPolygon(scope.impl->shimCtx, xs, ys, n, brush->color.GetValue());
    return Ok;
}

Status Graphics::DrawPolygon(const Pen* pen, const PointF* points, int count) const {
    if (!pen || !points || count < 2) return InvalidParameter;
    auto* g = const_cast<Graphics*>(this);
    GfxScope scope(g);
    if (!scope.impl || !scope.impl->shimCtx) return GenericError;
    float xs[256];
    float ys[256];
    int n = count > 256 ? 256 : count;
    for (int i = 0; i < n; i++) {
        xs[i] = points[i].X;
        ys[i] = points[i].Y;
    }
    MacShimStrokePolygon(scope.impl->shimCtx, xs, ys, n, pen->width > 0 ? pen->width : 1.f,
                         pen->color.GetValue());
    return Ok;
}

Bitmap::Bitmap() : Image() {
}

Bitmap::Bitmap(int w, int h, int format) : Image(w, h) {
    macFormat = format;
    int bpp = format == PixelFormat24bppRGB ? 3 : 4;
    macStride = (w * bpp + 3) & ~3;
    macBits = calloc(1, (size_t)macStride * (h > 0 ? h : 1));
    macOwnsBits = true;
    if (!macBits) lastStatus = OutOfMemory;
}

Bitmap::Bitmap(void* hbitmap, void* palette) : Image() {
    (void)palette;
    MacDib* dib = MacDibFromHandle((HBITMAP)hbitmap);
    if (!dib) {
        return;
    }
    width = dib->width;
    height = dib->height;
    macFormat = dib->bpp == 32 ? PixelFormat32bppARGB : PixelFormat24bppRGB;
    int bpp = dib->bpp == 32 ? 4 : 3;
    macStride = (width * bpp + 3) & ~3;
    macBits = calloc(1, (size_t)macStride * height);
    macOwnsBits = true;
    for (int y = 0; y < height; y++) {
        u8* sp = MacDibPixelAt(dib, 0, y);
        memcpy((u8*)macBits + (size_t)y * macStride, sp, (size_t)width * bpp);
    }
}

Bitmap::~Bitmap() {
    if (macOwnsBits) {
        free(macBits);
    }
    macBits = nullptr;
}

Status Bitmap::LockBits(const Rect* rect, uint32_t flags, int format, BitmapData* data) {
    (void)flags;
    if (!rect || !data) return InvalidParameter;
    if (!macBits) return GenericError;
    data->Width = rect->Width;
    data->Height = rect->Height;
    data->Stride = macStride;
    data->PixelFormat = format ? format : macFormat;
    int bpp = (macFormat == PixelFormat24bppRGB) ? 3 : 4;
    data->Scan0 = (u8*)macBits + (size_t)rect->Y * macStride + (size_t)rect->X * bpp;
    return Ok;
}

Status Bitmap::UnlockBits(const BitmapData*) {
    return Ok;
}

Bitmap* Bitmap::Clone(int x, int y, int w, int h, int format) const {
    auto* copy = new Bitmap(w, h, format);
    if (!copy->macBits || !macBits) {
        return copy;
    }
    int bpp = ((format == PixelFormat24bppRGB) ? 3 : 4);
    int srcBpp = (macFormat == PixelFormat24bppRGB) ? 3 : 4;
    for (int row = 0; row < h; row++) {
        for (int col = 0; col < w; col++) {
            int sx = x + col;
            int sy = y + row;
            if (sx < 0 || sy < 0 || sx >= width || sy >= height) {
                continue;
            }
            const u8* s = (const u8*)macBits + (size_t)sy * macStride + (size_t)sx * srcBpp;
            u8* d = (u8*)copy->macBits + (size_t)row * copy->macStride + (size_t)col * bpp;
            u8 sb = s[0];
            u8 sg = s[1];
            u8 sr = s[2];
            u8 sa = srcBpp == 4 ? s[3] : 0xFF;
            if (bpp == 4) {
                d[0] = sb;
                d[1] = sg;
                d[2] = sr;
                d[3] = sa;
            } else {
                d[0] = sb;
                d[1] = sg;
                d[2] = sr;
            }
        }
    }
    return copy;
}

Status Bitmap::GetHBITMAP(const Color& background, void** out) const {
    if (!out) return InvalidParameter;
    *out = nullptr;
    HBITMAP hbmp = CreateMemoryBitmap(::Size(width, height), nullptr);
    if (!hbmp) return OutOfMemory;
    MacDib* dib = MacDibFromHandle(hbmp);
    int bpp = (macFormat == PixelFormat24bppRGB) ? 3 : 4;
    for (int y = 0; y < height; y++) {
        const u8* src = (const u8*)macBits + (size_t)y * macStride;
        u8* dst = MacDibPixelAt(dib, 0, y);
        for (int x = 0; x < width; x++) {
            u8 sb = src[x * bpp + 0];
            u8 sg = src[x * bpp + 1];
            u8 sr = src[x * bpp + 2];
            u8 sa = bpp == 4 ? src[x * 4 + 3] : 0xFF;
            if (sa == 0xFF) {
                dst[x * 4 + 0] = sb;
                dst[x * 4 + 1] = sg;
                dst[x * 4 + 2] = sr;
                dst[x * 4 + 3] = 0xFF;
            } else {
                u32 a = sa;
                dst[x * 4 + 0] = (u8)((sb * a + background.GetB() * (255 - a)) / 255);
                dst[x * 4 + 1] = (u8)((sg * a + background.GetG() * (255 - a)) / 255);
                dst[x * 4 + 2] = (u8)((sr * a + background.GetR() * (255 - a)) / 255);
                dst[x * 4 + 3] = 0xFF;
            }
        }
    }
    *out = hbmp;
    return Ok;
}

Status Bitmap::GetHBITMAP(void* out) const {
    return GetHBITMAP(Color::White, (void**)out);
}

Status Image::Save(const WCHAR*, const void*, const void*) const {
    return NotImplemented;
}

Status GdiplusStartup(uintptr_t* token, const GdiplusStartupInput*, GdiplusStartupOutput*) {
    if (token) *token = 1;
    return Ok;
}

void GdiplusShutdown(uintptr_t) {
}

} // namespace Gdiplus
