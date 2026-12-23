#include "utils/BaseUtil.h"
#include "utils/WinUtil.h"
#include "gdi_mac.h"

#include <stdlib.h>

MacDib* MacDibFromHandle(HBITMAP hbmp) {
    if (!hbmp) {
        return nullptr;
    }
    auto* dib = (MacDib*)hbmp;
    if (dib->magic != kMacDibMagic) {
        return nullptr;
    }
    return dib;
}

u8* MacDibPixelAt(MacDib* dib, int x, int y) {
    if (!dib || !dib->bits || x < 0 || y < 0 || x >= dib->width || y >= dib->height) {
        return nullptr;
    }
    int row = dib->topDown ? y : dib->height - 1 - y;
    return dib->bits + (size_t)row * dib->stride + (size_t)x * (dib->bpp / 8);
}

static int Align4(int v) {
    return (v + 3) & ~3;
}

HBITMAP CreateDIBSection(HDC, const void* bmiPtr, UINT, void** bitsOut, HANDLE section, DWORD) {
    (void)section;
    if (!bmiPtr) {
        return nullptr;
    }
    const auto* bmi = (const BITMAPINFO*)bmiPtr;
    const BITMAPINFOHEADER& h = bmi->bmiHeader;
    if (h.biWidth <= 0 || h.biHeight == 0 || h.biBitCount == 0) {
        return nullptr;
    }
    auto* dib = (MacDib*)calloc(1, sizeof(MacDib));
    if (!dib) {
        return nullptr;
    }
    dib->magic = kMacDibMagic;
    dib->width = h.biWidth;
    dib->height = abs(h.biHeight);
    dib->bpp = h.biBitCount;
    dib->topDown = h.biHeight < 0;
    dib->stride = Align4(dib->width * dib->bpp / 8);
    size_t bytes = (size_t)dib->stride * (size_t)dib->height;
    dib->bits = (u8*)calloc(1, bytes ? bytes : 1);
    if (!dib->bits) {
        free(dib);
        return nullptr;
    }
    if (dib->bpp == 8) {
        int count = h.biClrUsed > 0 && h.biClrUsed <= 256 ? (int)h.biClrUsed : 256;
        dib->paletteCount = count;
        for (int i = 0; i < 256; i++) {
            dib->palette[i].rgbRed = (u8)i;
            dib->palette[i].rgbGreen = (u8)i;
            dib->palette[i].rgbBlue = (u8)i;
            dib->palette[i].rgbReserved = 0;
        }
        if (h.biClrUsed > 0) {
            const auto* src = (const RGBQUAD*)((const u8*)bmiPtr + sizeof(BITMAPINFOHEADER));
            memcpy(dib->palette, src, (size_t)count * sizeof(RGBQUAD));
        }
    }
    if (bitsOut) {
        *bitsOut = dib->bits;
    }
    return (HBITMAP)dib;
}

HDC CreateCompatibleDC(HDC) {
    auto* dc = (MacDC*)calloc(1, sizeof(MacDC));
    if (!dc) {
        return nullptr;
    }
    dc->magic = kMacDcMagic;
    return (HDC)dc;
}

BOOL DeleteDC(HDC hdc) {
    auto* dc = (MacDC*)hdc;
    if (!dc) {
        return FALSE;
    }
    if (dc->magic == kMacDcMagic) {
        free(dc);
    }
    return TRUE;
}

HDC GetDC(HWND) {
    return CreateCompatibleDC(nullptr);
}

int ReleaseDC(HWND, HDC hdc) {
    DeleteDC(hdc);
    return 1;
}

HGDIOBJ SelectObject(HDC hdc, HGDIOBJ obj) {
    auto* dc = (MacDC*)hdc;
    if (!dc || dc->magic != kMacDcMagic) {
        return nullptr;
    }
    if (!obj) {
        return nullptr;
    }
    auto* dib = MacDibFromHandle((HBITMAP)obj);
    if (dib) {
        HGDIOBJ old = (HGDIOBJ)dc->bitmap;
        dc->bitmap = (HBITMAP)obj;
        return old;
    }
    auto* f = (MacFont*)obj;
    if (f->magic == kMacFontMagic) {
        HGDIOBJ old = (HGDIOBJ)dc->font;
        dc->font = (HFONT)obj;
        return old;
    }
    auto* p = (MacPen*)obj;
    if (p->magic == kMacPenMagic) {
        HGDIOBJ old = (HGDIOBJ)dc->pen;
        dc->pen = (HPEN)obj;
        return old;
    }
    return nullptr;
}

HGDIOBJ SelectFont(HDC hdc, HFONT font) {
    return SelectObject(hdc, font);
}

BOOL DeleteObject(HGDIOBJ obj) {
    if (!obj) {
        return TRUE;
    }
    uint32_t magic = *(uint32_t*)obj;
    if (magic == kMacDibMagic) {
        auto* dib = (MacDib*)obj;
        free(dib->bits);
        dib->magic = 0;
        free(dib);
        return TRUE;
    }
    if (magic == kMacFontMagic || magic == kMacPenMagic) {
        *(uint32_t*)obj = 0;
        free(obj);
        return TRUE;
    }
    return TRUE;
}

int GetObject(HGDIOBJ obj, int size, void* out) {
    if (!obj || !out) {
        return 0;
    }
    uint32_t magic = *(uint32_t*)obj;
    if (magic == kMacDibMagic) {
        auto* dib = (MacDib*)obj;
        if (size == 0) {
            return sizeof(BITMAP);
        }
        if (size < (int)sizeof(BITMAP)) {
            return 0;
        }
        BITMAP bm{};
        bm.bmType = 0;
        bm.bmWidth = dib->width;
        bm.bmHeight = dib->topDown ? -dib->height : dib->height;
        bm.bmWidthBytes = dib->stride;
        bm.bmPlanes = 1;
        bm.bmBitsPixel = (WORD)dib->bpp;
        bm.bmBits = dib->bits;
        ((DIBSECTION*)out)->dsBm = bm;
        if (size >= (int)sizeof(DIBSECTION)) {
            DIBSECTION* ds = (DIBSECTION*)out;
            ds->dsBmih = {};
            ds->dsBmih.biSize = sizeof(BITMAPINFOHEADER);
            ds->dsBmih.biWidth = dib->width;
            ds->dsBmih.biHeight = dib->topDown ? -dib->height : dib->height;
            ds->dsBmih.biPlanes = 1;
            ds->dsBmih.biBitCount = (WORD)dib->bpp;
            ds->dsBmih.biCompression = BI_RGB;
            ds->dsBmih.biSizeImage = (uint32_t)((i64)dib->stride * dib->height);
            ds->dsBitfields[0] = ds->dsBitfields[1] = ds->dsBitfields[2] = 0;
            ds->dshSection = nullptr;
            ds->dsOffset = 0;
            return sizeof(DIBSECTION);
        }
        return sizeof(BITMAP);
    }
    if (magic == kMacFontMagic) {
        auto* f = (MacFont*)obj;
        if (size < (int)sizeof(LOGFONTW)) {
            return 0;
        }
        memcpy(out, &f->lf, sizeof(LOGFONTW));
        return sizeof(LOGFONTW);
    }
    if (magic == kMacPenMagic) {
        auto* p = (MacPen*)obj;
        if (size < (int)sizeof(LOGPEN)) {
            return 0;
        }
        LOGPEN lp{};
        lp.lopnStyle = (UINT)p->style;
        lp.lopnWidth.x = p->width;
        lp.lopnColor = p->color;
        memcpy(out, &lp, sizeof(lp));
        return sizeof(LOGPEN);
    }
    return 0;
}

int SetDIBColorTable(HDC hdc, UINT start, UINT count, const void* colorData) {
    const RGBQUAD* colors = (const RGBQUAD*)colorData;
    auto* dc = (MacDC*)hdc;
    if (!dc || dc->magic != kMacDcMagic) {
        return 0;
    }
    MacDib* dib = MacDibFromHandle(dc->bitmap);
    if (!dib || !colors || start >= 256 || start + count > 256) {
        return 0;
    }
    memcpy(dib->palette + start, colors, (size_t)count * sizeof(RGBQUAD));
    if ((int)(start + count) > dib->paletteCount) {
        dib->paletteCount = (int)(start + count);
    }
    return (int)count;
}

int GetDIBits(HDC, HBITMAP hbm, UINT start, UINT lines, void* bits, BITMAPINFO* bmi, UINT) {
    MacDib* src = MacDibFromHandle(hbm);
    if (!src || !bits || !bmi) {
        return 0;
    }
    BITMAPINFOHEADER& dst = bmi->bmiHeader;
    int dstBpp = dst.biBitCount;
    int dstW = dst.biWidth > 0 ? dst.biWidth : src->width;
    int dstStride = dst.biWidth > 0 && dst.biBitCount > 0 ? dst.biSizeImage : 0;
    if (dstStride == 0) {
        dstStride = Align4(dstW * dstBpp / 8);
    }
    int count = (int)lines;
    if (start >= (UINT)src->height) {
        return 0;
    }
    if ((int)(start + lines) > src->height) {
        count = src->height - (int)start;
    }
    bool dstTopDown = dst.biHeight < 0;
    u8* out = (u8*)bits;
    for (int y = 0; y < count; y++) {
        int srcY = (int)start + y;
        u8* srcRow = MacDibPixelAt(src, 0, srcY);
        u8* dstRow = dstTopDown ? out + (size_t)y * dstStride : out + (size_t)(count - 1 - y) * dstStride;
        if (dstBpp == 32 && src->bpp == 8) {
            for (int x = 0; x < dstW && x < src->width; x++) {
                RGBQUAD q = src->palette[srcRow[x]];
                dstRow[x * 4 + 0] = q.rgbBlue;
                dstRow[x * 4 + 1] = q.rgbGreen;
                dstRow[x * 4 + 2] = q.rgbRed;
                dstRow[x * 4 + 3] = 0;
            }
        } else if (dstBpp == 32 && src->bpp == 32) {
            memcpy(dstRow, srcRow, (size_t)dstW * 4);
        } else if (dstBpp == src->bpp) {
            memcpy(dstRow, srcRow, (size_t)((dstW * dstBpp / 8) < src->stride ? (dstW * dstBpp / 8) : src->stride));
        } else {
            return 0;
        }
    }
    return count;
}

BOOL BitBlt(HDC dst, int x, int y, int cx, int cy, HDC src, int sx, int sy, DWORD) {
    auto* dstDc = (MacDC*)dst;
    auto* srcDc = (MacDC*)src;
    if (!dstDc || !srcDc || dstDc->magic != kMacDcMagic || srcDc->magic != kMacDcMagic) {
        return FALSE;
    }
    MacDib* d = MacDibFromHandle(dstDc->bitmap);
    MacDib* s = MacDibFromHandle(srcDc->bitmap);
    if (!d || !s || d->bpp != s->bpp) {
        return FALSE;
    }
    int bpp = d->bpp / 8;
    for (int row = 0; row < cy; row++) {
        int dy = y + row;
        int syr = sy + row;
        if (dy < 0 || syr < 0 || dy >= d->height || syr >= s->height) {
            continue;
        }
        for (int col = 0; col < cx; col++) {
            int dx = x + col;
            int sxr = sx + col;
            if (dx < 0 || sxr < 0 || dx >= d->width || sxr >= s->width) {
                continue;
            }
            u8* dp = MacDibPixelAt(d, dx, dy);
            u8* sp = MacDibPixelAt(s, sxr, syr);
            memcpy(dp, sp, (size_t)bpp);
        }
    }
    return TRUE;
}

HBITMAP CreateCompatibleBitmap(HDC hdc, int width, int height) {
    (void)hdc;
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    return CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, nullptr, nullptr, 0);
}

HFONT CreateFontW(int cHeight, int cWidth, int cEscapement, int cOrientation, int cWeight, DWORD bItalic,
                  DWORD bUnderline, DWORD bStrikeOut, DWORD iCharSet, DWORD iOutPrecision, DWORD iClipPrecision,
                  DWORD iQuality, DWORD iPitchAndFamily, const WCHAR* faceName) {
    auto* f = (MacFont*)calloc(1, sizeof(MacFont));
    if (!f) {
        return nullptr;
    }
    f->magic = kMacFontMagic;
    f->lf.lfHeight = cHeight;
    f->lf.lfWidth = cWidth;
    f->lf.lfEscapement = cEscapement;
    f->lf.lfOrientation = cOrientation;
    f->lf.lfWeight = cWeight;
    f->lf.lfItalic = (BYTE)bItalic;
    f->lf.lfUnderline = (BYTE)bUnderline;
    f->lf.lfStrikeOut = (BYTE)bStrikeOut;
    f->lf.lfCharSet = (BYTE)iCharSet;
    f->lf.lfOutPrecision = (BYTE)iOutPrecision;
    f->lf.lfClipPrecision = (BYTE)iClipPrecision;
    f->lf.lfQuality = (BYTE)iQuality;
    f->lf.lfPitchAndFamily = (BYTE)iPitchAndFamily;
    if (faceName) {
        lstrcpynW(f->lf.lfFaceName, faceName, LF_FACESIZE);
    }
    return (HFONT)f;
}

HFONT CreateFontIndirectW(const LOGFONTW* lf) {
    if (!lf) {
        return nullptr;
    }
    return CreateFontW(lf->lfHeight, lf->lfWidth, lf->lfEscapement, lf->lfOrientation, lf->lfWeight, lf->lfItalic,
                       lf->lfUnderline, lf->lfStrikeOut, lf->lfCharSet, lf->lfOutPrecision, lf->lfClipPrecision,
                       lf->lfQuality, lf->lfPitchAndFamily, lf->lfFaceName);
}

int GetTextFaceW(HDC hdc, int count, WCHAR* name) {
    if (!name || count <= 0) {
        return 0;
    }
    name[0] = 0;
    auto* dc = (MacDC*)hdc;
    if (dc && dc->magic == kMacDcMagic && dc->font) {
        auto* f = (MacFont*)dc->font;
        if (f->magic == kMacFontMagic) {
            lstrcpynW(name, f->lf.lfFaceName, count);
            return (int)wcslen(name);
        }
    }
    return 0;
}

HPEN CreatePen(int style, int width, COLORREF color) {
    auto* p = (MacPen*)calloc(1, sizeof(MacPen));
    if (!p) {
        return nullptr;
    }
    p->magic = kMacPenMagic;
    p->style = style;
    p->width = width;
    p->color = color;
    return (HPEN)p;
}

HBRUSH CreateSolidBrush(COLORREF color) {
    return CreatePen(0, 1, color);
}

int SetStretchBltMode(HDC, int) {
    return 1;
}

UINT GetACP(void) {
    return 65001;
}

UINT GetOEMCP(void) {
    return 65001;
}

BOOL GetClientRect(HWND, RECT* rect) {
    if (rect) {
        ZeroMemory(rect, sizeof(*rect));
    }
    return FALSE;
}

BOOL GetWindowRect(HWND, RECT* rect) {
    if (rect) {
        ZeroMemory(rect, sizeof(*rect));
    }
    return FALSE;
}

BOOL IsWindow(HWND) {
    return FALSE;
}

LRESULT SendMessageW(HWND, UINT, WPARAM, LPARAM) {
    return 0;
}

BOOL PostMessageW(HWND, UINT, WPARAM, LPARAM) {
    return FALSE;
}

BitmapPixels* GetBitmapPixels(HBITMAP hbmp) {
    MacDib* dib = MacDibFromHandle(hbmp);
    if (!dib || dib->bpp < 24) {
        return nullptr;
    }
    auto* bp = new BitmapPixels();
    bp->pixels = dib->bits;
    bp->size = Size(dib->width, dib->height);
    bp->nBytes = (int)((i64)dib->stride * dib->height);
    bp->nBytesPerPixel = dib->bpp / 8;
    bp->nBytesPerRow = dib->stride;
    bp->hbmp = hbmp;
    bp->bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bp->bmi.bmiHeader.biWidth = dib->width;
    bp->bmi.bmiHeader.biHeight = dib->topDown ? -dib->height : dib->height;
    bp->bmi.bmiHeader.biPlanes = 1;
    bp->bmi.bmiHeader.biBitCount = (WORD)dib->bpp;
    bp->bmi.bmiHeader.biCompression = BI_RGB;
    return bp;
}

void FinalizeBitmapPixels(BitmapPixels* bp) {
    delete bp;
}

COLORREF GetPixel(BitmapPixels* bp, int x, int y) {
    if (!bp || !bp->pixels || x < 0 || y < 0 || x >= bp->size.dx || y >= bp->size.dy) {
        return 0;
    }
    u8* p = bp->pixels + (size_t)y * bp->nBytesPerRow + (size_t)x * bp->nBytesPerPixel;
    if (bp->nBytesPerPixel >= 3) {
        return RGB(p[2], p[1], p[0]);
    }
    return 0;
}

void UpdateBitmapColors(HBITMAP, COLORREF, COLORREF, COLORREF, Vec<Rect>*, bool) {}

ByteSlice SerializeBitmap(HBITMAP hbmp) {
    MacDib* dib = MacDibFromHandle(hbmp);
    if (!dib || dib->bpp != 32) {
        return {};
    }
    int rowBytes = dib->width * 4;
    size_t imgBytes = (size_t)rowBytes * dib->height;
    size_t total = sizeof(BITMAPINFOHEADER) + imgBytes;
    u8* buf = (u8*)calloc(1, total);
    if (!buf) {
        return {};
    }
    auto* hdr = (BITMAPINFOHEADER*)buf;
    hdr->biSize = sizeof(BITMAPINFOHEADER);
    hdr->biWidth = dib->width;
    hdr->biHeight = -dib->height;
    hdr->biPlanes = 1;
    hdr->biBitCount = 32;
    hdr->biCompression = BI_RGB;
    hdr->biSizeImage = (uint32_t)imgBytes;
    u8* out = buf + sizeof(BITMAPINFOHEADER);
    for (int y = 0; y < dib->height; y++) {
        u8* srcRow = MacDibPixelAt(dib, 0, y);
        memcpy(out + (size_t)y * rowBytes, srcRow, (size_t)rowBytes);
    }
    return ByteSlice(buf, total);
}

void InitAllCommonControls() {}
