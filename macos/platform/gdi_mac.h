#pragma once

struct MacDib {
    uint32_t magic;
    int width;
    int height;
    int bpp;
    int stride;
    bool topDown;
    u8* bits;
    RGBQUAD palette[256];
    int paletteCount;
};

struct MacFont {
    uint32_t magic;
    LOGFONTW lf;
};

struct MacPen {
    uint32_t magic;
    int style;
    int width;
    COLORREF color;
};

struct MacDC {
    uint32_t magic;
    HBITMAP bitmap;
    HFONT font;
    HPEN pen;
};

constexpr uint32_t kMacDibMagic = 0x44494258;
constexpr uint32_t kMacFontMagic = 0x464F4E54;
constexpr uint32_t kMacPenMagic = 0x50454E20;
constexpr uint32_t kMacDcMagic = 0x44432020;

MacDib* MacDibFromHandle(HBITMAP hbmp);
u8* MacDibPixelAt(MacDib* dib, int x, int y);
