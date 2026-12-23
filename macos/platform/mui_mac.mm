#include "utils/BaseUtil.h"
#include "utils/GdiPlusUtil.h"
#include "utils/WinUtil.h"
#include "mui/Mui.h"
#include "gdiplus_mac.h"
#include "gdi_mac.h"

#include <stdlib.h>

namespace {

struct CachedFontNode {
    mui::CachedFont* cf;
    CachedFontNode* next;
};

CachedFontNode* gCachedFontList = nullptr;

Gdiplus::Font* EnsureMuiFont(mui::CachedFont* cf) {
    if (!cf) {
        return nullptr;
    }
    if (!cf->font) {
        cf->font = new Gdiplus::Font(cf->name, cf->sizePt, cf->style);
    }
    return cf->font;
}

} // namespace

namespace mui {

CachedFont* CachedFont::ForCurrentThread() {
    return this;
}

HFONT CachedFont::GetHFont() {
    if (hFont) {
        return hFont;
    }
    if (!font) {
        EnsureMuiFont(this);
    }
    int weight = (font && (font->style & Gdiplus::FontStyleBold)) ? FW_BOLD : FW_NORMAL;
    BYTE italic = (font && (font->style & Gdiplus::FontStyleItalic)) ? 1 : 0;
    int height = -(int)(sizePt * 96.0f / 72.0f + 0.5f);
    hFont = CreateFontW(height, 0, 0, 0, weight, italic, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, name);
    return hFont;
}

bool CachedFont::SameAs(const WCHAR* n, float sz, FontStyle st) const {
    if (sizePt != sz || style != st || !n || !name) {
        return false;
    }
    return wcscmp(name, n) == 0;
}

DocumentFont::~DocumentFont() {
    bytes.Free();
    bytes = {};
}

bool DocumentFont::Load(ByteSlice data) {
    if (data.empty()) {
        return false;
    }
    bytes.Free();
    bytes = data;
    if (!MacRegisterPrivateFont(bytes, family, LF_FACESIZE)) {
        return false;
    }
    return true;
}

CachedFont* DocumentFont::Get(float size, FontStyle style) {
    if (!family[0]) {
        return nullptr;
    }
    CachedFont* cf = GetCachedFont(family, size, style);
    if (cf) {
        cf->source = this;
    }
    return cf;
}

void Initialize() {
}

void Destroy() {
    ClearCachedFonts();
}

void ClearCachedFonts() {
    CachedFontNode* node = gCachedFontList;
    gCachedFontList = nullptr;
    while (node) {
        CachedFontNode* next = node->next;
        CachedFont* cf = node->cf;
        delete cf->font;
        free((void*)cf->name);
        free(cf);
        free(node);
        node = next;
    }
}

void InitGraphicsMode(Graphics* g) {
    if (g) {
        g->SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        g->SetSmoothingMode(4);
    }
}

CachedFont* GetCachedFont(const WCHAR* name, float sizePt, FontStyle style) {
    if (!name) {
        name = L"Helvetica";
    }
    for (CachedFontNode* node = gCachedFontList; node; node = node->next) {
        if (node->cf->SameAs(name, sizePt, style)) {
            return node->cf;
        }
    }
    auto* cf = (CachedFont*)calloc(1, sizeof(CachedFont));
    cf->name = str::Dup(name);
    cf->sizePt = sizePt;
    cf->style = style;
    cf->font = new Gdiplus::Font(cf->name, sizePt, style);
    auto* node = (CachedFontNode*)calloc(1, sizeof(CachedFontNode));
    node->cf = cf;
    node->next = gCachedFontList;
    gCachedFontList = node;
    return cf;
}

Graphics* AllocGraphicsForMeasureText() {
    return new Graphics();
}

void FreeGraphicsForMeasureText(Graphics* gfx) {
    delete gfx;
}

void FreeGraphicsForMeasureTextAnyThread(Graphics* gfx) {
    delete gfx;
}

TextRenderGdi* TextRenderGdi::Create(Gdiplus::Graphics* gfx) {
    auto* tr = new TextRenderGdi();
    tr->gfx = gfx;
    tr->method = TextRenderMethod::Gdi;
    return tr;
}

TextRenderGdiplus* TextRenderGdiplus::Create(Gdiplus::Graphics* gfx, TextMeasureAlgorithm measureAlgo) {
    auto* tr = new TextRenderGdiplus();
    tr->gfx = gfx;
    tr->measureAlgo = measureAlgo;
    tr->method = TextRenderMethod::Gdiplus;
    return tr;
}

TextRenderGdiplus::~TextRenderGdiplus() {
    delete textColorBrush;
}

void TextRenderGdiplus::SetFont(CachedFont* font) {
    currFont = font;
}

void TextRenderGdiplus::SetTextColor(Gdiplus::Color col) {
    textColor = col;
    delete textColorBrush;
    textColorBrush = new Gdiplus::SolidBrush(col);
}

float TextRenderGdiplus::GetCurrFontLineSpacing() {
    if (!currFont) {
        return 0.f;
    }
    return MacFontLineHeight(gfx, EnsureMuiFont(currFont));
}

RectF TextRenderGdiplus::Measure(const WCHAR* s, size_t sLen) {
    if (!currFont || !s || sLen == 0) {
        return RectF(0, 0, 0, 0);
    }
    if (method == TextRenderMethod::GdiplusTypographic) {
        float w = 0;
        float h = 0;
        MacMeasureTextRun(gfx, EnsureMuiFont(currFont), s, (int)sLen, &w, &h);
        return RectF(0, 0, w, h);
    }
    return MeasureText(gfx, EnsureMuiFont(currFont), s, sLen, measureAlgo);
}

RectF TextRenderGdiplus::Measure(const char* s, size_t sLen) {
    WCHAR* buf = ToWStrTemp(s, sLen);
    return Measure(buf, str::Len(buf));
}

void TextRenderGdiplus::Draw(const WCHAR* s, size_t sLen, const RectF bb, bool isRtl) {
    if (!currFont || !gfx || !s || sLen == 0) {
        return;
    }
    Gdiplus::Font* f = EnsureMuiFont(currFont);
    float ascent = MacFontAscent(gfx, f);
    float baselineY = bb.y + ascent;
    if (isRtl) {
        float width = 0;
        float height = 0;
        MacMeasureTextRun(gfx, f, s, (int)sLen, &width, &height);
        MacDrawTextRun(gfx, f, s, (int)sLen, bb.x + bb.dx - width, baselineY, textColor);
    } else {
        MacDrawTextRun(gfx, f, s, (int)sLen, bb.x, baselineY, textColor);
    }
}

void TextRenderGdiplus::Draw(const char* s, size_t sLen, const RectF bb, bool isRtl) {
    WCHAR* buf = ToWStrTemp(s, sLen);
    Draw(buf, str::Len(buf), bb, isRtl);
}

bool TextRenderGdiplus::MeasureTypographicCharRelX(const WCHAR* s, int len, float width, float* rel) {
    return MacMeasureCharRelX(gfx, currFont ? EnsureMuiFont(currFont) : nullptr, s, len, width, rel);
}

void TextRenderGdiplus::DrawWithCharRelX(const WCHAR* s, int sLen, RectF bb, const float* rel, int relLen, bool isRtl) {
    if (!currFont || !gfx || !s || sLen <= 0) {
        return;
    }
    Gdiplus::Font* f = EnsureMuiFont(currFont);
    float ascent = MacFontAscent(gfx, f);
    if (!rel || relLen != sLen) {
        Draw(s, sLen, bb, isRtl);
        return;
    }
    MacDrawTextWithRel(gfx, f, s, sLen, bb.x, bb.y + ascent, rel, relLen, textColor, isRtl);
}

void TextRenderGdi::FreeMemBmp() {
}

void TextRenderGdi::CreateClearBmpOfSize(int, int) {
}

void TextRenderGdi::RestoreMemHdcPrevFont() {
}

void TextRenderGdi::RestoreHdcForTextMeasurePrevFont() {
}

void TextRenderGdi::RestoreMemHdcPrevBitmap() {
}

void TextRenderGdi::CreateHdcForTextMeasure() {
}

TextRenderGdi::~TextRenderGdi() {
}

void TextRenderGdi::SetFont(CachedFont* font) {
    currFont = font;
}

void TextRenderGdi::SetTextColor(Gdiplus::Color col) {
    textColor = col;
}

void TextRenderGdi::SetTextBgColor(Gdiplus::Color col) {
    textBgColor = col;
}

float TextRenderGdi::GetCurrFontLineSpacing() {
    if (!currFont) return 0.f;
    return MacFontLineHeight(gfx, EnsureMuiFont(currFont));
}

RectF TextRenderGdi::Measure(const WCHAR* s, size_t sLen) {
    if (!currFont || !s || sLen == 0) {
        return RectF(0, 0, 0, 0);
    }
    float w = 0;
    float h = 0;
    MacMeasureTextRun(gfx, EnsureMuiFont(currFont), s, (int)sLen, &w, &h);
    return RectF(0, 0, w, h);
}

RectF TextRenderGdi::Measure(const char* s, size_t sLen) {
    WCHAR* buf = ToWStrTemp(s, sLen);
    return Measure(buf, str::Len(buf));
}

void TextRenderGdi::Lock() {
}

void TextRenderGdi::Unlock() {
}

void TextRenderGdi::Draw(const WCHAR* s, size_t sLen, RectF bb, bool isRtl) {
    if (!currFont || !gfx || !s || sLen == 0) {
        return;
    }
    Gdiplus::Font* f = EnsureMuiFont(currFont);
    float ascent = MacFontAscent(gfx, f);
    MacDrawTextRun(gfx, f, s, (int)sLen, bb.x, bb.y + ascent, textColor);
}

void TextRenderGdi::Draw(const char* s, size_t sLen, RectF bb, bool isRtl) {
    WCHAR* buf = ToWStrTemp(s, sLen);
    Draw(buf, str::Len(buf), bb, isRtl);
}

void TextRenderGdi::DrawTransparent(const WCHAR* s, size_t sLen, RectF bb, bool isRtl) {
    Draw(s, sLen, bb, isRtl);
}

void TextRenderGdi::DrawTransparent(const char* s, size_t sLen, RectF bb, bool isRtl) {
    Draw(s, sLen, bb, isRtl);
}

bool TextRenderGdi::MeasureCharRelX(const WCHAR* s, int wlen, float* rel) {
    if (!currFont || !s || wlen <= 0 || !rel) {
        return false;
    }
    float w = 0;
    float h = 0;
    MacMeasureTextRun(gfx, EnsureMuiFont(currFont), s, wlen, &w, &h);
    return MacMeasureCharRelX(gfx, EnsureMuiFont(currFont), s, wlen, w, rel);
}

void TextRenderGdi::DrawWithCharRelX(const WCHAR* s, int sLen, RectF bb, const float* rel, bool isRtl) {
    if (!currFont || !gfx || !s || sLen <= 0) {
        return;
    }
    Gdiplus::Font* f = EnsureMuiFont(currFont);
    if (!rel) {
        Draw(s, sLen, bb, isRtl);
        return;
    }
    float ascent = MacFontAscent(gfx, f);
    MacDrawTextWithRel(gfx, f, s, sLen, bb.x, bb.y + ascent, rel, sLen, textColor, isRtl);
}

ITextRender* CreateTextRender(TextRenderMethod method, Graphics* gfx, int dx, int dy) {
    (void)dx;
    (void)dy;
    if (method == TextRenderMethod::Gdi) {
        TextRenderGdi* tr = TextRenderGdi::Create(gfx);
        return tr;
    }
    TextMeasureAlgorithm algo = nullptr;
    if (method == TextRenderMethod::GdiplusQuick) {
        algo = MeasureTextQuick;
    } else if (method == TextRenderMethod::Gdiplus) {
        algo = MeasureTextAccurate;
    } else if (method == TextRenderMethod::GdiplusTypographic) {
        algo = MeasureTextStandard;
    }
    TextRenderGdiplus* tr = TextRenderGdiplus::Create(gfx, algo);
    tr->method = method;
    return tr;
}

size_t StringLenForWidth(ITextRender* textMeasure, const WCHAR* s, size_t len, float dx) {
    if (!textMeasure || !s || len == 0) {
        return 0;
    }
    for (size_t i = 1; i <= len; i++) {
        RectF r = textMeasure->Measure(s, i);
        if (r.dx > dx) {
            return i - 1;
        }
    }
    return len;
}

float GetSpaceDx(ITextRender* textMeasure) {
    if (!textMeasure) {
        return 0.f;
    }
    RectF r = textMeasure->Measure(L" ", 1);
    return r.dx;
}

} // namespace mui
