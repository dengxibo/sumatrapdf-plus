/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

#ifndef Mui_h
#define Mui_h

#include "utils/BaseUtil.h"

struct TxtNode;

using Gdiplus::FontStyle;
using Gdiplus::Graphics;

namespace mui {

struct DocumentFont;
struct CachedFont {
    DocumentFont* source = nullptr;
    const WCHAR* name;
    float sizePt;
    Gdiplus::FontStyle style;

    Gdiplus::Font* font;
    // hFont is created out of font
    HFONT hFont;

    CachedFont* ForCurrentThread();
    HFONT GetHFont();
    Gdiplus::FontStyle GetStyle() const { return style; }
    float GetSize() const { return sizePt; }
    const WCHAR* GetName() const { return name; }
    bool SameAs(const WCHAR* name, float sizePt, FontStyle style) const;
};

// Private fonts belong to a single book. Keep the backing bytes until its last page is released.
struct DocumentFont {
    size_t resource = 0;
    ByteSlice bytes;
    Gdiplus::PrivateFontCollection* collection = nullptr;
    class FontListItem* cache = nullptr;
    WCHAR family[LF_FACESIZE]{};
    ~DocumentFont();
    bool Load(ByteSlice data);
    CachedFont* Get(float size, FontStyle style);
};

#include "TextRender.h"

void Initialize();
void Destroy();
void ClearCachedFonts();

void InitGraphicsMode(Graphics* g);
CachedFont* GetCachedFont(const WCHAR* name, float sizePt, FontStyle style);

Graphics* AllocGraphicsForMeasureText();
void FreeGraphicsForMeasureText(Graphics* gfx);
void FreeGraphicsForMeasureTextAnyThread(Graphics* gfx);

} // namespace mui

class ScopedMui {
  public:
    ScopedMui() { mui::Initialize(); }
    ~ScopedMui() { mui::Destroy(); }
};

#endif // Mui_h
