/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

extern "C" {
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
}

#include "utils/BaseUtil.h"
#include "utils/FreeTextMru.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"

#include "utils/FileUtil.h"

#include "wingui/UIModels.h"

#include "Annotation.h"
#include "Settings.h"
#include "Theme.h"
#include "PdfDarkMode.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "EngineMupdf.h"
#include "GlobalPrefs.h"
#include "Commands.h"
#include "LookupAudio.h"
#include "PdfPageAudio.h"

#include "utils/Log.h"
#include "FzImgReader.h"

#include <string.h>
#include "AnnotTextIcons.inc"

const char* AnnotationTextIconSvg(const char* name) {
    return AnnotTextIconSvgNamed(name);
}

HBITMAP RenderAnnotationTextIconBitmap(const char* name, int sizePx, COLORREF color) {
    const char* svgData = AnnotationTextIconSvg(name);
    if (!svgData || sizePx < 1) {
        return nullptr;
    }
    fz_context* ctx = fz_new_context_windows();
    fz_buffer* buffer = nullptr;
    fz_display_list* list = nullptr;
    fz_pixmap* pixmap = nullptr;
    HBITMAP bitmap = nullptr;
    fz_var(buffer);
    fz_var(list);
    fz_var(pixmap);
    fz_var(bitmap);
    fz_try(ctx) {
        TempStr svg = str::ReplaceTemp(svgData, "currentColor", SerializeColorTemp(color));
        buffer = fz_new_buffer_from_copied_data(ctx, (u8*)svg, str::Len(svg));
        float w = 0, h = 0;
        list = fz_new_display_list_from_svg(ctx, buffer, nullptr, nullptr, &w, &h);
        if (w < 1 || h < 1) {
            fz_throw(ctx, FZ_ERROR_FORMAT, "text icon has no extent");
        }
        pixmap = fz_new_pixmap_from_display_list(ctx, list, fz_scale((float)sizePx / w, (float)sizePx / h),
                                                 fz_device_rgb(ctx), 1);
        if (!pixmap || pixmap->n != 4 || pixmap->w < sizePx || pixmap->h < sizePx) {
            fz_throw(ctx, FZ_ERROR_FORMAT, "text icon raster size");
        }
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = sizePx;
        info.bmiHeader.biHeight = -sizePx;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* pixels = nullptr;
        bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (bitmap && pixels) {
            for (int y = 0; y < sizePx; y++) {
                u8* source = pixmap->samples + y * pixmap->stride;
                u8* dest = (u8*)pixels + y * sizePx * 4;
                for (int x = 0; x < sizePx; x++, source += 4, dest += 4) {
                    dest[0] = source[2];
                    dest[1] = source[1];
                    dest[2] = source[0];
                    dest[3] = source[3];
                }
            }
        }
    }
    fz_always(ctx) {
        fz_drop_pixmap(ctx, pixmap);
        fz_drop_display_list(ctx, list);
        fz_drop_buffer(ctx, buffer);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        if (bitmap) {
            DeleteObject(bitmap);
            bitmap = nullptr;
        }
    }
    fz_drop_context_windows(ctx);
    return bitmap;
}

/*
Vec<RectF> GetQuadPointsAsRect(Annotation*);
time_t CreationDate(Annotation*);

const char* AnnotationName(AnnotationType);
*/

// spot checks the definitions are the same
static_assert((int)AnnotationType::Link == (int)PDF_ANNOT_LINK);
static_assert((int)AnnotationType::ThreeD == (int)PDF_ANNOT_3D);
static_assert((int)AnnotationType::Sound == (int)PDF_ANNOT_SOUND);
static_assert((int)AnnotationType::Unknown == (int)PDF_ANNOT_UNKNOWN);

// clang-format off
const char* gAnnotationTextIcons = "Comment\0Caret\0Help\0Insert\0Key\0NewParagraph\0Note\0Paragraph\0";
const char* gStampIcons =
    "Approved\0AsIs\0Confidential\0Departmental\0Draft\0Experimental\0Expired\0Final\0ForComment\0"
    "ForPublicRelease\0NotApproved\0NotForPublicRelease\0Sold\0TopSecret\0";
// clang-format on

static char gLastStampIcon[32] = "Final";

static bool IsFreeTextFontName(const char* font) {
    if (!font || !font[0]) {
        return false;
    }
    int n = 0;
    for (const char* p = font; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 32 || c == 127) {
            return false;
        }
        if (++n > 120) {
            return false;
        }
    }
    return true;
}

static bool IsBaseFreeTextFont(const char* font) {
    return font && (str::Eq(font, "Helv") || str::Eq(font, "Cour") || str::Eq(font, "TiRo"));
}

const char* FreeTextFontLabel(const char* font) {
    if (!font || !font[0] || str::Eq(font, "Helv")) {
        return "Helvetica";
    }
    if (str::Eq(font, "Cour")) {
        return "Courier";
    }
    if (str::Eq(font, "TiRo")) {
        return "Times Roman";
    }
    return font;
}

const WCHAR* FreeTextWindowsFace(const char* font) {
    if (!font || !font[0] || str::Eq(font, "Helv")) {
        return L"Arial";
    }
    if (str::Eq(font, "Cour")) {
        return L"Courier New";
    }
    if (str::Eq(font, "TiRo")) {
        return L"Times New Roman";
    }
    return ToWStrTemp(font);
}

static bool FreeTextFamilyInstalled(const char* family);

const char* FreeTextPresetFont() {
    const char* font = gGlobalPrefs ? gGlobalPrefs->annotations.freeTextFont : nullptr;
    if (IsFreeTextFontName(font) && FreeTextFamilyInstalled(font)) {
        return font;
    }
    if (FreeTextFamilyInstalled(kFreeTextPresetFont)) {
        return kFreeTextPresetFont;
    }
    if (FreeTextFamilyInstalled(kFreeTextPresetFontFallback)) {
        return kFreeTextPresetFontFallback;
    }
    return "Helv";
}

static bool FreeTextFamilyInstalled(const char* family) {
    const WCHAR* face = FreeTextWindowsFace(family);
    if (!face || !face[0]) {
        return false;
    }
    if (str::Eq(family, "Helv") || str::Eq(family, "Cour") || str::Eq(family, "TiRo") || str::EqI(family, "Arial") ||
        str::EqI(family, "Courier New") || str::EqI(family, "Times New Roman")) {
        return true;
    }
    HFONT font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
    if (!font) {
        return false;
    }
    HDC hdc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(hdc, font);
    WCHAR got[LF_FACESIZE]{};
    int n = GetTextFaceW(hdc, (int)dimof(got), got);
    SelectObject(hdc, old);
    ReleaseDC(nullptr, hdc);
    DeleteObject(font);
    return n > 0 && _wcsicmp(got, face) == 0;
}

void NoteFreeTextFontUsed(const char* family) {
    if (!IsFreeTextFontName(family) || !gGlobalPrefs) {
        return;
    }
    auto& a = gGlobalPrefs->annotations;
    char* next = FreeTextMruPush(a.freeTextRecentFonts, family);
    if (!str::Eq(next ? next : "", a.freeTextRecentFonts ? a.freeTextRecentFonts : "")) {
        str::ReplaceWithCopy(&a.freeTextRecentFonts, next ? next : "");
    }
    str::Free(next);
}

int GetFreeTextRecentFonts(const char** out, int cap) {
    if (!out || cap <= 0 || !gGlobalPrefs) {
        return 0;
    }
    Vec<char*> items;
    FreeTextMruParse(gGlobalPrefs->annotations.freeTextRecentFonts, items);
    int n = 0;
    for (int i = 0; i < items.Size() && n < cap; i++) {
        if (FreeTextFamilyInstalled(items.at(i))) {
            out[n++] = str::DupTemp(items.at(i));
        }
        str::Free(items.at(i));
    }
    return n;
}

void RememberFreeTextPreset(const char* font, int size, float width, float height) {
    auto& a = gGlobalPrefs->annotations;
    if (IsFreeTextFontName(font) && !str::Eq(a.freeTextFont, font)) {
        str::ReplaceWithCopy(&a.freeTextFont, font);
    }
    if (size >= 5 && size <= 128) {
        a.freeTextSize = size;
    }
    if (width >= 8.f && height >= 8.f && width <= 2000.f && height <= 2000.f) {
        a.freeTextWidth = (int)(width + 0.5f);
        a.freeTextHeight = (int)(height + 0.5f);
    }
}

static void ClearFreeTextDrawStyle();

void ResetFreeTextPreset() {
    auto& a = gGlobalPrefs->annotations;
    const char* font = kFreeTextPresetFont;
    if (!FreeTextFamilyInstalled(font)) {
        font = FreeTextFamilyInstalled(kFreeTextPresetFontFallback) ? kFreeTextPresetFontFallback : "Helv";
    }
    str::ReplaceWithCopy(&a.freeTextFont, font);
    a.freeTextSize = kFreeTextPresetSize;
    a.freeTextWidth = 0;
    a.freeTextHeight = 0;
    a.freeTextBorderWidth = kFreeTextPresetBorderWidth;
    a.freeTextOpacity = 100;
    str::ReplaceWithCopy(&a.freeTextColor, "#3f3a36");
    ParseColor(a.freeTextColorParsed, a.freeTextColor);
    str::ReplaceWithCopy(&a.freeTextBackgroundColor, "");
    a.freeTextBackgroundColorParsed = {};
    ClearFreeTextDrawStyle();
}

void RememberStampIconName(const char* name) {
    if (str::IsEmpty(name)) {
        return;
    }
    if (seqstrings::StrToIdxIS(gStampIcons, name) < 0) {
        return;
    }
    str::BufSet(gLastStampIcon, dimof(gLastStampIcon), name);
}

const char* DefaultStampIconName() {
    if (str::IsEmpty(gLastStampIcon)) {
        return "Final";
    }
    return gLastStampIcon;
}

SizeF GetDefaultStampSize() {
    // Display-space size for click-to-place. Wide enough to read on a form;
    // appearance writer keeps it horizontal on /Rotate 90/270 pages.
    return {140, 37};
}

COLORREF FactoryAnnotationColor(AnnotationType type) {
    switch (type) {
        case AnnotationType::Cover:
            return RGB(143, 175, 193);
        case AnnotationType::Underline:
            return RGB(0, 255, 0);
        case AnnotationType::Squiggly:
            return RGB(255, 0, 255);
        case AnnotationType::StrikeOut:
            return RGB(255, 0, 0);
        case AnnotationType::FreeText:
            return RGB(0, 0, 0);
        case AnnotationType::Stamp:
        case AnnotationType::Line:
        case AnnotationType::Square:
        case AnnotationType::Circle:
        case AnnotationType::Ink:
        case AnnotationType::Polygon:
        case AnnotationType::PolyLine:
            return RGB(255, 0, 0);
        default:
            return RGB(255, 255, 0);
    }
}

float NewStrokeWidthPoints(float zoom) {
    if (zoom < 0.05f) {
        zoom = 1.f;
    }
    float pts = 2.f / zoom;
    if (pts < 0.15f) {
        pts = 0.15f;
    }
    if (pts > 24.f) {
        pts = 24.f;
    }
    return pts;
}

static const char* DrawStyleTypeName(AnnotationType type) {
    switch (type) {
        case AnnotationType::Text:
            return "Text";
        case AnnotationType::FreeText:
            return "FreeText";
        case AnnotationType::Line:
            return "Line";
        case AnnotationType::Square:
            return "Square";
        case AnnotationType::SquareOutline:
            return "SquareOutline";
        case AnnotationType::Circle:
            return "Circle";
        case AnnotationType::Highlight:
            return "Highlight";
        case AnnotationType::Underline:
            return "Underline";
        case AnnotationType::Squiggly:
            return "Squiggly";
        case AnnotationType::StrikeOut:
            return "StrikeOut";
        case AnnotationType::Cover:
            return "Cover";
        case AnnotationType::Stamp:
            return "Stamp";
        case AnnotationType::Caret:
            return "Caret";
        case AnnotationType::Ink:
            return "Ink";
        case AnnotationType::PolyLine:
            return "PolyLine";
        case AnnotationType::FileAttachment:
            return "FileAttachment";
        case AnnotationType::Sound:
            return "Sound";
        default:
            return nullptr;
    }
}

static AnnotationType DrawStyleTypeFromName(const char* name) {
    if (!name) {
        return AnnotationType::Unknown;
    }
    AnnotationType types[] = {
        AnnotationType::Text,      AnnotationType::FreeText,       AnnotationType::Line,
        AnnotationType::Square,    AnnotationType::Circle,         AnnotationType::Highlight,
        AnnotationType::Underline, AnnotationType::Squiggly,       AnnotationType::StrikeOut,
        AnnotationType::Stamp,     AnnotationType::Caret,          AnnotationType::Ink,
        AnnotationType::PolyLine,  AnnotationType::FileAttachment, AnnotationType::Sound,
        AnnotationType::Cover,     AnnotationType::SquareOutline,
    };
    for (AnnotationType type : types) {
        if (str::Eq(name, DrawStyleTypeName(type))) {
            return type;
        }
    }
    return AnnotationType::Unknown;
}

static AnnotDrawStyle gDrawStyles[(int)AnnotationType::SquareOutline + 1];
static bool gDrawStylesLoaded = false;

static int HexNibble(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static bool ParseHexColor(const char* s, COLORREF* out) {
    if (!s || !out) {
        return false;
    }
    int n[6];
    for (int i = 0; i < 6; i++) {
        n[i] = HexNibble(s[i]);
        if (n[i] < 0) {
            return false;
        }
    }
    *out = MkColor((u8)(n[0] * 16 + n[1]), (u8)(n[2] * 16 + n[3]), (u8)(n[4] * 16 + n[5]));
    return true;
}

static void AppendHexColor(StrBuilder& s, const char* key, COLORREF c) {
    s.AppendFmt(",%s=%02x%02x%02x", key, (int)GetRed(c), (int)GetGreen(c), (int)GetBlue(c));
}

static COLORREF ColorRefFromDrawPdf(PdfColor c) {
    u8 r, g, b, a;
    UnpackPdfColor(c, r, g, b, a);
    return MkColor(r, g, b);
}

static PdfColor DrawPdfFromColorRef(COLORREF c) {
    u8 r, g, b;
    UnpackColor(c, r, g, b);
    return MkPdfColor(r, g, b, 0xff);
}

static void PersistDrawStyles();

static void LoadDrawStyles() {
    if (gDrawStylesLoaded) {
        return;
    }
    gDrawStylesLoaded = true;
    for (auto& style : gDrawStyles) {
        style = {};
    }
    if (!gGlobalPrefs) {
        return;
    }
    const char* blob = gGlobalPrefs->annotations.lastDrawStyle;
    if (str::IsEmpty(blob)) {
        return;
    }
    StrVec records;
    Split(&records, blob, ";", true);
    for (int i = 0; i < records.Size(); i++) {
        const char* rec = records.At(i);
        if (str::IsEmpty(rec)) {
            continue;
        }
        StrVec fields;
        Split(&fields, rec, ",", true);
        if (fields.Size() < 1) {
            continue;
        }
        AnnotationType type = DrawStyleTypeFromName(fields.At(0));
        int idx = (int)type;
        if (type == AnnotationType::Unknown || idx < 0 || idx >= dimof(gDrawStyles)) {
            continue;
        }
        AnnotDrawStyle style{};
        style.type = type;
        for (int f = 1; f < fields.Size(); f++) {
            const char* field = fields.At(f);
            const char* eq = str::FindChar(field, '=');
            if (!eq || eq == field) {
                continue;
            }
            TempStr key = str::DupTemp(field, eq - field);
            const char* val = eq + 1;
            if (str::Eq(key, "c") && ParseHexColor(val, &style.color)) {
                style.flags |= kDrawStyleColor;
            } else if (str::Eq(key, "ct")) {
                int transparent = 1;
                str::Parse(val, "%d", &transparent);
                style.colorTransparent = transparent != 0;
                style.colorPlateKnown = true;
                style.flags |= kDrawStyleColor;
            } else if (str::Eq(key, "hh") && str::Parse(val, "%d", &style.highlightHeight)) {
                style.highlightHeight = ValidHighlightHeight(style.highlightHeight);
                style.flags |= kDrawStyleHighlightHeight;
            } else if (str::Eq(key, "wave") && str::Parse(val, "%f", &style.waveHeight)) {
                style.waveHeight = ValidWaveHeight(style.waveHeight);
                style.flags |= kDrawStyleWave;
            } else if (str::Eq(key, "ws")) {
                int jagged = 0;
                str::Parse(val, "%d", &jagged);
                style.waveJagged = jagged != 0;
                style.flags |= kDrawStyleWaveShape;
            } else if (str::Eq(key, "b")) {
                float w = 0;
                if (str::Parse(val, "%f", &w)) {
                    style.border = w;
                    style.flags |= kDrawStyleBorder;
                }
            } else if (str::Eq(key, "o")) {
                int pct = 100;
                if (str::Parse(val, "%d", &pct)) {
                    style.opacityPercent = std::clamp(pct, 0, 100);
                    style.flags |= kDrawStyleOpacity;
                }
            } else if (str::Eq(key, "it")) {
                int transparent = 1;
                str::Parse(val, "%d", &transparent);
                style.interiorTransparent = transparent != 0;
                style.flags |= kDrawStyleInterior;
            } else if (str::Eq(key, "in") && ParseHexColor(val, &style.interior)) {
                style.flags |= kDrawStyleInterior;
            } else if (str::Eq(key, "ls")) {
                str::Parse(val, "%d", &style.lineStart);
                style.flags |= kDrawStyleLineEnds;
            } else if (str::Eq(key, "le")) {
                str::Parse(val, "%d", &style.lineEnd);
                style.flags |= kDrawStyleLineEnds;
            } else if (str::Eq(key, "ix")) {
                str::BufSet(style.icon, dimof(style.icon), val);
                style.flags |= kDrawStyleIcon;
            } else if (str::Eq(key, "fn")) {
                str::BufSet(style.font, dimof(style.font), val);
                style.flags |= kDrawStyleFont;
            } else if (str::Eq(key, "sz")) {
                str::Parse(val, "%d", &style.textSize);
                style.flags |= kDrawStyleTextSize;
            } else if (str::Eq(key, "al")) {
                str::Parse(val, "%d", &style.align);
                style.flags |= kDrawStyleAlign;
            } else if (str::Eq(key, "bc") && ParseHexColor(val, &style.borderColor)) {
                style.flags |= kDrawStyleBorderColor;
            } else if (str::Eq(key, "bt")) {
                int transparent = 1;
                str::Parse(val, "%d", &transparent);
                style.backgroundTransparent = transparent != 0;
                style.flags |= kDrawStyleBackground;
            } else if (str::Eq(key, "bg") && ParseHexColor(val, &style.background)) {
                style.flags |= kDrawStyleBackground;
            }
        }
        if (style.flags) {
            gDrawStyles[idx] = style;
        }
    }
    // Notes used to remember the factory cream card. That is no fill now.
    int ft = (int)AnnotationType::FreeText;
    if (ft >= 0 && ft < dimof(gDrawStyles) && gGlobalPrefs) {
        AnnotDrawStyle& style = gDrawStyles[ft];
        bool factoryPaper = (style.flags & kDrawStyleBackground) != 0 && !style.backgroundTransparent &&
                            style.background == kFreeTextPresetPaper;
        const char* pref = gGlobalPrefs->annotations.freeTextBackgroundColor;
        bool prefUnset = str::IsEmpty(pref) || str::EqI(pref, "#f4efe6");
        if (factoryPaper && prefUnset) {
            style.backgroundTransparent = true;
            style.background = 0;
            PersistDrawStyles();
        }
    }
}

static void PersistDrawStyles() {
    if (!gGlobalPrefs) {
        return;
    }
    StrBuilder out;
    for (int i = 0; i < dimof(gDrawStyles); i++) {
        AnnotDrawStyle& style = gDrawStyles[i];
        if (!style.flags) {
            continue;
        }
        const char* name = DrawStyleTypeName(style.type);
        if (!name) {
            continue;
        }
        if (out.size() > 0) {
            out.AppendChar(';');
        }
        out.Append(name);
        if (style.flags & kDrawStyleColor) {
            if (style.colorPlateKnown) {
                out.AppendFmt(",ct=%d", style.colorTransparent ? 1 : 0);
            }
            if (!style.colorTransparent) {
                AppendHexColor(out, "c", style.color);
            }
        }
        if (style.flags & kDrawStyleHighlightHeight) out.AppendFmt(",hh=%d", style.highlightHeight);
        if (style.flags & kDrawStyleWave) out.AppendFmt(",wave=%.2f", (double)style.waveHeight);
        if (style.flags & kDrawStyleWaveShape) out.AppendFmt(",ws=%d", style.waveJagged ? 1 : 0);
        if (style.flags & kDrawStyleBorder) {
            out.AppendFmt(",b=%.3f", (double)style.border);
        }
        if (style.flags & kDrawStyleOpacity) {
            out.AppendFmt(",o=%d", style.opacityPercent);
        }
        if (style.flags & kDrawStyleInterior) {
            out.AppendFmt(",it=%d", style.interiorTransparent ? 1 : 0);
            if (!style.interiorTransparent) {
                AppendHexColor(out, "in", style.interior);
            }
        }
        if (style.flags & kDrawStyleLineEnds) {
            out.AppendFmt(",ls=%d,le=%d", style.lineStart, style.lineEnd);
        }
        if ((style.flags & kDrawStyleIcon) && style.icon[0]) {
            out.AppendFmt(",ix=%s", style.icon);
        }
        if ((style.flags & kDrawStyleFont) && style.font[0]) {
            out.AppendFmt(",fn=%s", style.font);
        }
        if (style.flags & kDrawStyleTextSize) {
            out.AppendFmt(",sz=%d", style.textSize);
        }
        if (style.flags & kDrawStyleAlign) {
            out.AppendFmt(",al=%d", style.align);
        }
        if (style.flags & kDrawStyleBorderColor) {
            AppendHexColor(out, "bc", style.borderColor);
        }
        if (style.flags & kDrawStyleBackground) {
            out.AppendFmt(",bt=%d", style.backgroundTransparent ? 1 : 0);
            if (!style.backgroundTransparent) {
                AppendHexColor(out, "bg", style.background);
            }
        }
    }
    str::ReplaceWithCopy(&gGlobalPrefs->annotations.lastDrawStyle, out.Get());
}

static void ClearFreeTextDrawStyle() {
    LoadDrawStyles();
    int idx = (int)AnnotationType::FreeText;
    if (idx < 0 || idx >= dimof(gDrawStyles)) {
        return;
    }
    gDrawStyles[idx] = {};
    PersistDrawStyles();
}

bool FindAnnotDrawStyle(AnnotationType type, AnnotDrawStyle* out) {
    LoadDrawStyles();
    int idx = (int)type;
    if (!out || idx < 0 || idx >= dimof(gDrawStyles)) {
        return false;
    }
    *out = gDrawStyles[idx];
    if (!out->flags && type == AnnotationType::Square) {
        out->type = type;
        out->flags = kDrawStyleColor | kDrawStyleBorder | kDrawStyleOpacity | kDrawStyleInterior;
        out->color = RGB(255, 255, 0);
        out->border = 1.58f;
        out->opacityPercent = 64;
        out->interiorTransparent = false;
        out->interior = out->color;
    }
    return out->flags != 0;
}

bool TextNotePlateColor(AnnotationType type, COLORREF* colorOut) {
    if (type != AnnotationType::Text && type != AnnotationType::Caret) {
        return false;
    }
    AnnotDrawStyle style;
    if (FindAnnotDrawStyle(type, &style) && (style.flags & kDrawStyleColor)) {
        if (style.colorPlateKnown) {
            if (style.colorTransparent) {
                return false;
            }
            if (colorOut) {
                *colorOut = style.color;
            }
            return true;
        }
        // The old default plate was yellow and was saved automatically.
        if (style.color != RGB(255, 255, 0)) {
            if (colorOut) {
                *colorOut = style.color;
            }
            return true;
        }
    }
    if (gGlobalPrefs) {
        ParsedColor* pref =
            GetParsedColor(gGlobalPrefs->annotations.textIconColor, gGlobalPrefs->annotations.textIconColorParsed);
        if (pref && pref->parsedOk) {
            if (colorOut) {
                *colorOut = pref->col;
            }
            return true;
        }
    }
    return false;
}

void SaveAnnotDrawStyle(const AnnotDrawStyle& style) {
    LoadDrawStyles();
    int idx = (int)style.type;
    if (idx < 0 || idx >= dimof(gDrawStyles) || !style.flags) {
        return;
    }
    auto& saved = gDrawStyles[idx];
    int previousHeight = saved.highlightHeight;
    bool keepHeight = style.type == AnnotationType::Highlight && !(style.flags & kDrawStyleHighlightHeight) &&
                      (saved.flags & kDrawStyleHighlightHeight);
    float previousWave = saved.waveHeight;
    bool keepWave =
        style.type == AnnotationType::Squiggly && !(style.flags & kDrawStyleWave) && (saved.flags & kDrawStyleWave);
    bool previousJagged = saved.waveJagged;
    bool keepShape = style.type == AnnotationType::Squiggly && !(style.flags & kDrawStyleWaveShape) &&
                     (saved.flags & kDrawStyleWaveShape);
    saved = style;
    if (keepHeight) {
        saved.highlightHeight = previousHeight;
        saved.flags |= kDrawStyleHighlightHeight;
    }
    if (keepWave) {
        saved.waveHeight = previousWave;
        saved.flags |= kDrawStyleWave;
    }
    if (keepShape) {
        saved.waveJagged = previousJagged;
        saved.flags |= kDrawStyleWaveShape;
    }
    PersistDrawStyles();
}

COLORREF GetDefaultAnnotationColor(AnnotationType type);

COLORREF MarkupColorOrDefault(AnnotationType type) {
    AnnotDrawStyle style;
    if (FindAnnotDrawStyle(type, &style) && (style.flags & kDrawStyleColor) && !style.colorTransparent) {
        return style.color;
    }
    if (type == AnnotationType::Highlight || type == AnnotationType::Underline || type == AnnotationType::Squiggly ||
        type == AnnotationType::StrikeOut) {
        return GetDefaultAnnotationColor(type);
    }
    return FactoryAnnotationColor(type);
}

void RememberMarkupColor(AnnotationType type, COLORREF color) {
    AnnotDrawStyle style{};
    if (!FindAnnotDrawStyle(type, &style)) {
        style = {};
    }
    style.type = type;
    style.color = color;
    style.colorTransparent = false;
    style.flags |= kDrawStyleColor;
    SaveAnnotDrawStyle(style);
}

void ClearAnnotDrawStyleColor(AnnotationType type) {
    LoadDrawStyles();
    int idx = (int)type;
    if (idx < 0 || idx >= dimof(gDrawStyles)) {
        return;
    }
    AnnotDrawStyle& style = gDrawStyles[idx];
    style.flags &= ~kDrawStyleColor;
    style.color = 0;
    style.colorTransparent = false;
    style.colorPlateKnown = false;
    if (!style.flags) {
        style = {};
    }
    PersistDrawStyles();
}

void ForceAnnotationColor(Annotation* annot, COLORREF color) {
    if (!annot) {
        return;
    }
    SetColor(annot, DrawPdfFromColorRef(color));
}

static int EbookBorderFromPoints(float points) {
    if (points < 0.5f) {
        return 0;
    }
    return std::clamp((int)(points + 0.5f), 0, 12);
}

static const char* kRectangleOutlineKey = "SumatraRectangleOutline";

bool IsPdfRectangleOutline(Annotation* annot) {
    if (!annot || annot->type != AnnotationType::Square || !annot->pdfannot) {
        return false;
    }
    auto e = annot->engine;
    ScopedCritSec lock(&e->docLock);
    auto ctx = e->Ctx();
    bool outline = false;
    fz_var(outline);
    fz_try(ctx) {
        outline = pdf_to_bool(ctx, pdf_dict_gets(ctx, pdf_annot_obj(ctx, annot->pdfannot), kRectangleOutlineKey));
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    return outline;
}

static AnnotationType PdfDrawStyleType(Annotation* annot) {
    return IsPdfRectangleOutline(annot) ? AnnotationType::SquareOutline : annot->type;
}

void RememberPdfDrawStyle(Annotation* annot) {
    if (!annot) {
        return;
    }
    AnnotDrawStyle style{};
    style.type = PdfDrawStyleType(annot);
    if (annot->type == AnnotationType::FreeText) {
        PdfColor text = DefaultAppearanceTextColor(annot);
        style.color = text ? ColorRefFromDrawPdf(text) : RGB(0, 0, 0);
        style.flags |= kDrawStyleColor;
        PdfColor bg = GetColor(annot);
        style.backgroundTransparent = bg == 0;
        if (!style.backgroundTransparent) {
            style.background = ColorRefFromDrawPdf(bg);
        }
        style.flags |= kDrawStyleBackground;
        style.borderColor = ColorRefFromDrawPdf(FreeTextBorderColor(annot));
        style.flags |= kDrawStyleBorderColor;
        const char* font = DefaultAppearanceTextFont(annot);
        if (!str::IsEmpty(font)) {
            str::BufSet(style.font, dimof(style.font), font);
            style.flags |= kDrawStyleFont;
        }
        style.textSize = DefaultAppearanceTextSize(annot);
        style.flags |= kDrawStyleTextSize;
        style.align = Quadding(annot);
        style.flags |= kDrawStyleAlign;
        style.border = (float)BorderWidth(annot);
        style.flags |= kDrawStyleBorder;
    } else {
        if (annot->type == AnnotationType::Text || annot->type == AnnotationType::Caret) {
            PdfColor c = GetColor(annot);
            style.colorPlateKnown = true;
            style.colorTransparent = c == 0;
            if (c) {
                style.color = ColorRefFromDrawPdf(c);
            }
            style.flags |= kDrawStyleColor;
        } else if (AnnotationSupportsColor(annot->type)) {
            PdfColor c = GetColor(annot);
            if (c) {
                style.color = ColorRefFromDrawPdf(c);
                style.flags |= kDrawStyleColor;
            }
        }
        if (AnnotationSupportsBorder(annot->type)) {
            style.border = BorderWidthF(annot);
            style.flags |= kDrawStyleBorder;
        }
        if (AnnotationSupportsOpacity(annot->type)) {
            int opacity = Opacity(annot);
            style.opacityPercent = std::clamp((opacity * 100 + 127) / 255, 0, 100);
            style.flags |= kDrawStyleOpacity;
        }
        if (style.type != AnnotationType::SquareOutline && AnnotationSupportsInteriorColor(annot->type)) {
            PdfColor interior = InteriorColor(annot);
            style.interiorTransparent = interior == 0;
            if (!style.interiorTransparent) {
                style.interior = ColorRefFromDrawPdf(interior);
            }
            style.flags |= kDrawStyleInterior;
        }
        if (annot->type == AnnotationType::Line) {
            GetLineEndingStyles(annot, &style.lineStart, &style.lineEnd);
            style.flags |= kDrawStyleLineEnds;
        }
        if (annot->type == AnnotationType::Squiggly) {
            style.waveJagged = PdfWaveJagged(annot);
            style.flags |= kDrawStyleWaveShape;
        }
        if (annot->type == AnnotationType::Text || annot->type == AnnotationType::Stamp ||
            annot->type == AnnotationType::FileAttachment || annot->type == AnnotationType::Sound) {
            const char* icon = IconName(annot);
            if (!str::IsEmpty(icon)) {
                str::BufSet(style.icon, dimof(style.icon), icon);
                style.flags |= kDrawStyleIcon;
            }
        }
        // Color edits must not drop a thickness set earlier for this line type.
        if (IsMarkupLineAnnotation(annot->type)) {
            AnnotDrawStyle prev;
            if (FindAnnotDrawStyle(annot->type, &prev) && (prev.flags & kDrawStyleBorder)) {
                style.border = prev.border;
                style.flags |= kDrawStyleBorder;
            }
        }
    }
    if (style.flags) {
        SaveAnnotDrawStyle(style);
        if (annot->type == AnnotationType::Stamp && style.icon[0]) {
            RememberStampIconName(style.icon);
        }
    }
}

void ApplyRememberedPdfDrawStyle(Annotation* annot) {
    AnnotDrawStyle style;
    if (!annot || !FindAnnotDrawStyle(PdfDrawStyleType(annot), &style)) {
        return;
    }
    if (annot->type == AnnotationType::FreeText) {
        if (style.flags & kDrawStyleFont) {
            SetDefaultAppearanceTextFont(annot, style.font);
        }
        if (style.flags & kDrawStyleTextSize) {
            SetDefaultAppearanceTextSize(annot, style.textSize);
        }
        if (style.flags & kDrawStyleColor) {
            SetDefaultAppearanceTextColor(annot, DrawPdfFromColorRef(style.color));
        }
        if (style.flags & kDrawStyleAlign) {
            SetQuadding(annot, style.align);
        }
        if (style.flags & kDrawStyleBorder) {
            SetBorderWidth(annot, EbookBorderFromPoints(style.border));
        }
        if (style.flags & kDrawStyleBorderColor) {
            SetFreeTextBorderColor(annot, DrawPdfFromColorRef(style.borderColor));
        }
        if (style.flags & kDrawStyleBackground) {
            SetColor(annot, style.backgroundTransparent ? 0 : DrawPdfFromColorRef(style.background));
        }
        return;
    }
    if (annot->type == AnnotationType::Text || annot->type == AnnotationType::Caret) {
        COLORREF plate = 0;
        if (TextNotePlateColor(annot->type, &plate)) {
            SetColor(annot, DrawPdfFromColorRef(plate));
        } else {
            SetColor(annot, 0);
        }
    } else if ((style.flags & kDrawStyleColor) && AnnotationSupportsColor(annot->type)) {
        SetColor(annot, DrawPdfFromColorRef(style.color));
    }
    if (annot->type == AnnotationType::Highlight && (style.flags & kDrawStyleHighlightHeight) &&
        style.highlightHeight != 100)
        SetPdfHighlightHeight(annot, style.highlightHeight);
    if (annot->type == AnnotationType::Squiggly && (style.flags & kDrawStyleWave))
        SetPdfWaveHeight(annot, style.waveHeight);
    if (annot->type == AnnotationType::Squiggly && (style.flags & kDrawStyleWaveShape))
        SetPdfWaveShape(annot, style.waveJagged);
    if (IsMarkupLineAnnotation(annot->type) && (style.flags & kDrawStyleBorder) &&
        style.border + 0.001f >= kMarkupLinePtMin) {
        SetMarkupLineWidthPt(annot, style.border);
    }
    if ((style.flags & kDrawStyleBorder) && AnnotationSupportsBorder(annot->type)) {
        SetBorderWidthFloat(annot, style.border);
    }
    if ((style.flags & kDrawStyleOpacity) && AnnotationSupportsOpacity(annot->type)) {
        SetOpacity(annot, std::clamp((style.opacityPercent * 255 + 50) / 100, 0, 255));
    }
    if (style.type != AnnotationType::SquareOutline && (style.flags & kDrawStyleInterior) &&
        AnnotationSupportsInteriorColor(annot->type)) {
        SetInteriorColor(annot, style.interiorTransparent ? 0 : DrawPdfFromColorRef(style.interior));
    }
    if ((style.flags & kDrawStyleLineEnds) && annot->type == AnnotationType::Line) {
        SetLineStartStyles(annot, style.lineStart);
        SetLineEndStyles(annot, style.lineEnd);
    }
    if ((style.flags & kDrawStyleIcon) && style.icon[0]) {
        SetIconName(annot, style.icon);
        if (annot->type == AnnotationType::Stamp) {
            RememberStampIconName(style.icon);
        }
    }
}

static const char* kMarkupLineWidthKey = "SumatraLineW";

static float ReadMarkupNumber(Annotation* annot, const char* key) {
    if (!annot || !annot->engine || !annot->pdfannot ||
        (!IsMarkupLineAnnotation(annot->type) && annot->type != AnnotationType::Highlight)) {
        return 0;
    }
    EngineMupdf* e = annot->engine;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    float pt = 0;
    fz_try(ctx) {
        pdf_obj* w = pdf_dict_gets(ctx, pdf_annot_obj(ctx, annot->pdfannot), key);
        if (pdf_is_number(ctx, w)) {
            pt = pdf_to_real(ctx, w);
        }
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    return pt;
}

float PdfWaveHeight(Annotation* annot) {
    return ValidWaveHeight(ReadMarkupNumber(annot, "SumatraWaveHeight"));
}

float MarkupLineWidthPt(Annotation* annot) {
    if (!annot || !IsMarkupLineAnnotation(annot->type)) return 0;
    float pt = ReadMarkupNumber(annot, kMarkupLineWidthKey);
    if (pt + 0.001f < kMarkupLinePtMin) {
        return 0;
    }
    return ClampMarkupLinePt(pt);
}

float MarkupLineAutoPt(Annotation* annot) {
    float h = 0;
    if (annot) {
        Vec<RectF> quads = GetQuadPointsAsRect(annot);
        for (RectF r : quads) {
            if (r.dy > h) {
                h = r.dy;
            }
        }
        if (h < 1.f) {
            h = GetRect(annot).dy;
        }
    }
    if (h < 1.f) {
        return 0.75f;
    }
    return h / 16.f;
}

static void WriteMarkupNumber(Annotation* annot, const char* key, float pt) {
    if (!annot || !annot->engine || !annot->pdfannot ||
        (!IsMarkupLineAnnotation(annot->type) && annot->type != AnnotationType::Highlight)) {
        return;
    }
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    {
        ScopedCritSec cs(&e->docLock);
        fz_try(ctx) {
            pdf_obj* obj = pdf_annot_obj(ctx, a);
            if (pt == 0) {
                pdf_dict_dels(ctx, obj, key);
            } else {
                pdf_dict_puts_drop(ctx, obj, key, pdf_new_real(ctx, pt));
            }
            // A custom key does not invalidate MuPDF's cached appearance.
            pdf_dirty_annot(ctx, a);
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            logf("WriteMarkupNumber: failed\n");
        }
    }
    MarkNotificationAsModified(e, annot);
}

void SetMarkupLineWidthPt(Annotation* annot, float pt) {
    if (!annot || !IsMarkupLineAnnotation(annot->type)) return;
    WriteMarkupNumber(annot, kMarkupLineWidthKey, pt + 0.001f < kMarkupLinePtMin ? 0 : ClampMarkupLinePt(pt));
}

int PdfHighlightHeight(Annotation* annot) {
    float pct = ReadMarkupNumber(annot, "SumatraHighlightHeight");
    return pct >= 50 && pct <= 150 ? (int)pct : 100;
}

void SetPdfHighlightHeight(Annotation* annot, int percent) {
    if (!annot || !annot->engine || !annot->pdfannot || annot->type != AnnotationType::Highlight) return;
    percent = ValidHighlightHeight(percent);
    WriteMarkupNumber(annot, "SumatraHighlightHeight", percent == 100 ? 0.f : (float)percent);
    annot->bounds = GetBounds(annot);
}

void RememberHighlightHeight(int percent) {
    AnnotDrawStyle style{};
    FindAnnotDrawStyle(AnnotationType::Highlight, &style);
    style.type = AnnotationType::Highlight;
    style.flags |= kDrawStyleHighlightHeight;
    style.highlightHeight = ValidHighlightHeight(percent);
    SaveAnnotDrawStyle(style);
}

void SetPdfWaveHeight(Annotation* annot, float pt) {
    if (!annot || !annot->engine || !annot->pdfannot || annot->type != AnnotationType::Squiggly) return;
    WriteMarkupNumber(annot, "SumatraWaveHeight", ValidWaveHeight(pt));
    annot->bounds = GetBounds(annot);
}

void RememberWaveHeight(float pt) {
    AnnotDrawStyle style{};
    FindAnnotDrawStyle(AnnotationType::Squiggly, &style);
    style.type = AnnotationType::Squiggly;
    style.flags |= kDrawStyleWave;
    style.waveHeight = ValidWaveHeight(pt);
    SaveAnnotDrawStyle(style);
}

bool PdfWaveJagged(Annotation* annot) {
    return ReadMarkupNumber(annot, "SumatraWaveJagged") >= 0.5f;
}

void SetPdfWaveShape(Annotation* annot, bool jagged) {
    if (!annot || !annot->engine || !annot->pdfannot || annot->type != AnnotationType::Squiggly) return;
    WriteMarkupNumber(annot, "SumatraWaveJagged", jagged ? 1.f : 0.f);
    annot->bounds = GetBounds(annot);
}

void RememberWaveShape(bool jagged) {
    AnnotDrawStyle style{};
    FindAnnotDrawStyle(AnnotationType::Squiggly, &style);
    style.type = AnnotationType::Squiggly;
    style.waveJagged = jagged;
    style.flags |= kDrawStyleWaveShape;
    SaveAnnotDrawStyle(style);
}

void RememberMarkupLineWidth(AnnotationType type, float pt) {
    if (!IsMarkupLineAnnotation(type)) {
        return;
    }
    LoadDrawStyles();
    int idx = (int)type;
    if (idx < 0 || idx >= dimof(gDrawStyles)) {
        return;
    }
    AnnotDrawStyle style = gDrawStyles[idx];
    style.type = type;
    if (pt + 0.001f < kMarkupLinePtMin) {
        style.flags &= ~kDrawStyleBorder;
        style.border = 0;
    } else {
        style.border = ClampMarkupLinePt(pt);
        style.flags |= kDrawStyleBorder;
    }
    if (style.flags) {
        SaveAnnotDrawStyle(style);
        return;
    }
    gDrawStyles[idx] = {};
    PersistDrawStyles();
}

// clang format-off

#if 0
// must match the order of enum class AnnotationType
static const char* gAnnotNames =
    "Text\0"
    "Link\0"
    "FreeText\0"
    "Line\0"
    "Square\0"
    "Circle\0"
    "Polygon\0"
    "PolyLine\0"
    "Highlight\0"
    "Underline\0"
    "Squiggly\0"
    "StrikeOut\0"
    "Redact\0"
    "Stamp\0"
    "Caret\0"
    "Ink\0"
    "Popup\0"
    "FileAttachment\0"
    "Sound\0"
    "Movie\0"
    "RichMedia\0"
    "Widget\0"
    "Screen\0"
    "PrinterMark\0"
    "TrapNet\0"
    "Watermark\0"
    "3D\0"
    "Projection\0";
#endif

static const char* gAnnotReadableNames =
    "Text\0"
    "Link\0"
    "Free Text\0"
    "Line\0"
    "Square\0"
    "Circle\0"
    "Polygon\0"
    "Poly Line\0"
    "Highlight\0"
    "Underline\0"
    "Squiggly\0"
    "StrikeOut\0"
    "Redact\0"
    "Stamp\0"
    "Caret\0"
    "Ink\0"
    "Popup\0"
    "File Attachment\0"
    "Sound\0"
    "Movie\0"
    "RichMedia\0"
    "Widget\0"
    "Screen\0"
    "Printer Mark\0"
    "Trap Net\0"
    "Watermark\0"
    "3D\0"
    "Projection\0";
// clang format-on

/*
const char* AnnotationName(AnnotationType tp) {
    int n = (int)tp;
    ReportIf(n < -1 || n > (int)AnnotationType::ThreeD);
    if (n < 0) {
        return "Unknown";
    }
    const char* s = seqstrings::IdxToStr(gAnnotNames, n);
    ReportIf(!s);
    return s;
}
*/

static bool gDebugAnnotDestructor = false;
Annotation::~Annotation() {
    if (gDebugAnnotDestructor) {
        logf("deleting an annotation\n");
    }
}

TempStr AnnotationReadableNameTemp(AnnotationType tp) {
    if (tp == AnnotationType::Cover) return (char*)"Cover";
    int n = (int)tp;
    if (n < 0) {
        return (char*)"Unknown";
    }
    char* s = (char*)seqstrings::IdxToStr(gAnnotReadableNames, n);
    ReportIf(!s);
    return s;
}

AnnotationType Type(Annotation* annot) {
    ReportIf((int)annot->type < 0);
    return annot->type;
}

int PageNo(Annotation* annot) {
    ReportIf(annot->pageNo < 1);
    return annot->pageNo;
}

RectF GetBounds(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    fz_rect rc = {};

    fz_try(ctx) {
        rc = pdf_bound_annot(ctx, a);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        logf("GetBounds(): pdf_bound_annot() failed\n");
    }
    annot->bounds = ToRectF(rc);
    return annot->bounds;
}

RectF GetRect(Annotation* annot) {
    return annot->bounds;
}

HBITMAP RenderAnnotationPreviewBitmap(Annotation* annot, float zoom, int rotation, Point* bitmapOrigin) {
    if (!annot || !annot->engine || !annot->pdfannot || zoom <= 0.f) {
        return nullptr;
    }
    EngineMupdf* e = annot->engine;
    fz_context* ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    fz_pixmap* pix = nullptr;
    HBITMAP hbmp = nullptr;
    fz_var(pix);
    fz_try(ctx) {
        fz_matrix ctm = e->viewctm(annot->pageNo, zoom, rotation);
        pix = pdf_new_pixmap_from_annot(ctx, annot->pdfannot, ctm, fz_device_rgb(ctx), nullptr, 1);
        if (pix && pix->n >= 2 && pix->alpha) {
            int w = fz_pixmap_width(ctx, pix);
            int h = fz_pixmap_height(ctx, pix);
            int comps = pix->n - 1;
            if (w > 0 && h > 0 && w <= 8000 && h <= 8000 && (comps == 1 || comps == 3)) {
                BITMAPINFO bmi{};
                bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bmi.bmiHeader.biWidth = w;
                bmi.bmiHeader.biHeight = -h;
                bmi.bmiHeader.biPlanes = 1;
                bmi.bmiHeader.biBitCount = 32;
                bmi.bmiHeader.biCompression = BI_RGB;
                void* bits = nullptr;
                hbmp = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (hbmp && bits) {
                    if (bitmapOrigin) {
                        *bitmapOrigin = {pix->x, pix->y};
                    }
                    const char* contents = pdf_annot_contents(ctx, annot->pdfannot);
                    bool remapSignature = str::Eq(contents, "Signature");
                    // The page paints free text through the theme map. The drag
                    // bitmap is the raw appearance, so near-gray paper stays white.
                    bool remapFreeText = annot->type == AnnotationType::FreeText;
                    u8 tr = 0, tg = 0, tb = 0, br = 255, bgg = 255, bb = 255;
                    if (remapSignature || remapFreeText) {
                        COLORREF bg = 0;
                        COLORREF text = ThemePageRenderColors(bg, true);
                        UnpackColor(text, tr, tg, tb);
                        UnpackColor(bg, br, bgg, bb);
                        if (remapSignature) {
                            remapSignature = (int)tr + (int)tg + (int)tb > (int)br + (int)bgg + (int)bb;
                        }
                        if (tr == 0 && tg == 0 && tb == 0 && br == 255 && bgg == 255 && bb == 255) {
                            remapFreeText = false;
                        }
                    }
                    auto mapSample = [](int src, int textC, int bgC) -> u8 {
                        int diff = bgC - textC;
                        int x = src * diff + 128;
                        x += x >> 8;
                        x >>= 8;
                        int v = textC + x;
                        if (v < 0) {
                            v = 0;
                        }
                        if (v > 255) {
                            v = 255;
                        }
                        return (u8)v;
                    };
                    u8* dst = (u8*)bits;
                    const u8* src = fz_pixmap_samples(ctx, pix);
                    int stride = pix->stride;
                    for (int y = 0; y < h; y++) {
                        const u8* row = src + (ptrdiff_t)y * stride;
                        u8* out = dst + (ptrdiff_t)y * w * 4;
                        for (int x = 0; x < w; x++) {
                            const u8* p = row + x * pix->n;
                            u8 r, g, b, a;
                            if (comps == 1) {
                                r = g = b = p[0];
                                a = p[1];
                            } else {
                                r = p[0];
                                g = p[1];
                                b = p[2];
                                a = p[3];
                            }
                            if (remapSignature && a) {
                                int ur = (int)r * 255 / a;
                                int ug = (int)g * 255 / a;
                                int ub = (int)b * 255 / a;
                                int maxC = ur > ug ? (ur > ub ? ur : ub) : (ug > ub ? ug : ub);
                                int minC = ur < ug ? (ur < ub ? ur : ub) : (ug < ub ? ug : ub);
                                int srcR = ur;
                                int srcG = ug;
                                int srcB = ub;
                                if (maxC - minC <= 28) {
                                    int srcLum = (ur * 54 + ug * 183 + ub * 19) >> 8;
                                    int t;
                                    if (srcLum < 128) {
                                        t = (srcLum * srcLum) / 128;
                                    } else {
                                        int inv = 255 - srcLum;
                                        t = 255 - (inv * inv) / 127;
                                    }
                                    srcR = srcG = srcB = t;
                                }
                                r = (u8)((int)mapSample(srcR, tr, br) * a / 255);
                                g = (u8)((int)mapSample(srcG, tg, bgg) * a / 255);
                                b = (u8)((int)mapSample(srcB, tb, bb) * a / 255);
                            } else if (remapFreeText && a) {
                                int ur = (int)r * 255 / a;
                                int ug = (int)g * 255 / a;
                                int ub = (int)b * 255 / a;
                                int maxC = ur > ug ? (ur > ub ? ur : ub) : (ug > ub ? ug : ub);
                                int minC = ur < ug ? (ur < ub ? ur : ub) : (ug < ub ? ug : ub);
                                if (maxC - minC < 40) {
                                    r = (u8)((int)mapSample(ur, tr, br) * a / 255);
                                    g = (u8)((int)mapSample(ug, tg, bgg) * a / 255);
                                    b = (u8)((int)mapSample(ub, tb, bb) * a / 255);
                                }
                            }
                            // MuPDF draw output is premultiplied; AlphaBlend wants the same, BGRA.
                            out[0] = b;
                            out[1] = g;
                            out[2] = r;
                            out[3] = a;
                            out += 4;
                        }
                    }
                }
            }
        }
    }
    fz_always(ctx) {
        fz_drop_pixmap(ctx, pix);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        if (hbmp) {
            DeleteObject(hbmp);
            hbmp = nullptr;
        }
    }
    return hbmp;
}

// Same post-render tint as view tiles. Declared here so this file does not
// include RenderCache.h (that header needs DisplayModel).
void ApplyRenderThemePostColors(EngineBase* engine, RenderedBitmap* bmp, int pageNo, float zoom, const RectF* pageRect,
                                const DarkModeProfile* profile);

// The drag preview has to show the page under the mark. Inpainting from
// neighboring screen pixels smears the glyphs the stroke crosses.
HBITMAP RenderPagePatchHidingAnnotation(Annotation* annot, float zoom, int rotation, RectF pageRect) {
    if (!annot || !annot->engine || zoom <= 0.f || pageRect.dx < 0.2f || pageRect.dy < 0.2f) {
        return nullptr;
    }
    EngineBase* engine = annot->engine;
    bool savedHide = engine->hideAnnotations;
    engine->hideAnnotations = true;
    RenderPageArgs args(annot->pageNo, zoom, rotation, &pageRect, RenderTarget::View);
    DarkModeProfile profile{};
    BuildViewDarkModeProfile(engine, &profile);
    if (profile.mode != PageColorMode::Normal) {
        args.darkProfile = &profile;
    }
    RenderedBitmap* bmp = engine->RenderPage(args);
    engine->hideAnnotations = savedHide;
    if (!bmp || !bmp->GetBitmap()) {
        delete bmp;
        return nullptr;
    }
    // View tiles tint white to the warm page color after this render. Without
    // the same pass, the patch under a dragged mark is a white rectangle.
    ApplyRenderThemePostColors(engine, bmp, annot->pageNo, zoom, &pageRect, args.darkProfile);
    BITMAP bm{};
    if (!GetObject(bmp->GetBitmap(), sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight == 0) {
        delete bmp;
        return nullptr;
    }
    int w = bm.bmWidth;
    int h = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight;
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dst = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dst || !bits) {
        if (dst) {
            DeleteObject(dst);
        }
        delete bmp;
        return nullptr;
    }
    HDC srcDc = CreateCompatibleDC(nullptr);
    HDC dstDc = CreateCompatibleDC(nullptr);
    if (!srcDc || !dstDc) {
        if (srcDc) {
            DeleteDC(srcDc);
        }
        if (dstDc) {
            DeleteDC(dstDc);
        }
        DeleteObject(dst);
        delete bmp;
        return nullptr;
    }
    HGDIOBJ oldSrc = SelectObject(srcDc, bmp->GetBitmap());
    HGDIOBJ oldDst = SelectObject(dstDc, dst);
    BitBlt(dstDc, 0, 0, w, h, srcDc, 0, 0, SRCCOPY);
    SelectObject(srcDc, oldSrc);
    SelectObject(dstDc, oldDst);
    DeleteDC(srcDc);
    DeleteDC(dstDc);
    delete bmp;
    return dst;
}

static HBITMAP RenderAnnotationIconPreviewImpl(EngineMupdf* engine, int pageNo, AnnotationType type, COLORREF swatch,
                                               const char* iconName, int size, int lineEnding, bool lineStart,
                                               Annotation* sourceColor) {
    if (!engine || !iconName || size < 1) {
        return nullptr;
    }
    fz_context* ctx = engine->Ctx();
    ScopedCritSec lock(&engine->docLock);
    pdf_document* doc = nullptr;
    pdf_obj* pageObj = nullptr;
    pdf_page* page = nullptr;
    HBITMAP bitmap = nullptr;
    fz_var(doc);
    fz_var(pageObj);
    fz_var(page);
    fz_var(bitmap);
    fz_try(ctx) {
        // Generate the actual MuPDF appearance in a disposable document, never
        // by changing the user's annotation or its dirty/save state.
        doc = pdf_create_document(ctx);
        pageObj = pdf_add_page(ctx, doc, {0, 0, 100, 100}, 0, nullptr, nullptr);
        pdf_insert_page(ctx, doc, -1, pageObj);
        page = pdf_load_page(ctx, doc, 0);
        pdf_annot* icon = pdf_create_annot(ctx, page, (enum pdf_annot_type)type);
        if (lineEnding >= 0) {
            pdf_set_annot_line(ctx, icon, {20, 30}, {50, 30});
            pdf_set_annot_border(ctx, icon, 1.5f);
            pdf_set_annot_line_ending_styles(ctx, icon, (enum pdf_line_ending)(lineStart ? lineEnding : 0),
                                             (enum pdf_line_ending)(lineStart ? 0 : lineEnding));
        } else {
            pdf_set_annot_rect(ctx, icon, {10, 10, 34, 34});
            pdf_set_annot_icon_name(ctx, icon, iconName);
        }
        float color[4] = {0, 0, 0, 0};
        int n = 3;
        if (sourceColor) {
            pdf_annot_color(ctx, sourceColor->pdfannot, &n, color);
            pdf_set_annot_color(ctx, icon, n, color);
        } else if (IsSpecialColor(swatch)) {
            pdf_set_annot_color(ctx, icon, 0, color);
        } else {
            u8 r, g, b;
            UnpackColor(swatch, r, g, b);
            color[0] = r / 255.f;
            color[1] = g / 255.f;
            color[2] = b / 255.f;
            pdf_set_annot_color(ctx, icon, 3, color);
        }
        pdf_update_annot(ctx, icon);
        fz_rect bounds = pdf_bound_annot(ctx, icon);
        float extent = std::max(bounds.x1 - bounds.x0, bounds.y1 - bounds.y0);
        if (extent > 0) {
            Annotation preview;
            preview.engine = engine;
            preview.pageNo = pageNo;
            preview.pdfannot = icon;
            bitmap = RenderAnnotationPreviewBitmap(&preview, size / extent, 0);
        }
    }
    fz_always(ctx) {
        pdf_drop_page(ctx, page);
        pdf_drop_obj(ctx, pageObj);
        pdf_drop_document(ctx, doc);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    return bitmap;
}

HBITMAP RenderAnnotationIconPreviewBitmap(EngineMupdf* engine, int pageNo, AnnotationType type, COLORREF color,
                                          const char* iconName, int size, int lineEnding, bool lineStart) {
    return RenderAnnotationIconPreviewImpl(engine, pageNo, type, color, iconName, size, lineEnding, lineStart, nullptr);
}

HBITMAP RenderAnnotationIconPreviewBitmap(Annotation* source, const char* iconName, int size, int lineEnding,
                                          bool lineStart) {
    if (!source) return nullptr;
    return RenderAnnotationIconPreviewImpl(source->engine, source->pageNo, source->type, 0, iconName, size, lineEnding,
                                           lineStart, source);
}

HBITMAP RenderPlaceIconBitmap(EngineMupdf* engine, int pageNo, AnnotationType type, const char* iconName,
                              COLORREF color, float zoom) {
    if (!engine || !iconName || iconName[0] == 0 || zoom <= 0.01f) {
        return nullptr;
    }
    if (type != AnnotationType::Text && type != AnnotationType::Stamp) {
        return nullptr;
    }
    fz_context* ctx = engine->Ctx();
    ScopedCritSec lock(&engine->docLock);
    pdf_document* doc = nullptr;
    pdf_obj* pageObj = nullptr;
    pdf_page* page = nullptr;
    pdf_annot* icon = nullptr;
    fz_pixmap* pix = nullptr;
    HBITMAP bitmap = nullptr;
    fz_var(doc);
    fz_var(pageObj);
    fz_var(page);
    fz_var(icon);
    fz_var(pix);
    fz_var(bitmap);
    fz_try(ctx) {
        doc = pdf_create_document(ctx);
        pageObj = pdf_add_page(ctx, doc, {0, 0, 400, 200}, 0, nullptr, nullptr);
        pdf_insert_page(ctx, doc, -1, pageObj);
        page = pdf_load_page(ctx, doc, 0);
        icon = pdf_create_annot(ctx, page, (enum pdf_annot_type)type);
        SizeF sz =
            type == AnnotationType::Stamp ? GetDefaultStampSize() : SizeF{kAnnotTextIconSidePt, kAnnotTextIconSidePt};
        pdf_set_annot_rect(ctx, icon, {0, 0, sz.dx, sz.dy});
        pdf_set_annot_icon_name(ctx, icon, iconName);
        if (IsSpecialColor(color)) {
            float none[3] = {0, 0, 0};
            pdf_set_annot_color(ctx, icon, 0, none);
        } else {
            u8 r, g, b;
            UnpackColor(color, r, g, b);
            float comps[3] = {r / 255.f, g / 255.f, b / 255.f};
            pdf_set_annot_color(ctx, icon, 3, comps);
        }
        pdf_update_annot(ctx, icon);
        fz_matrix ctm = engine->viewctm(pageNo, zoom, 0);
        pix = pdf_new_pixmap_from_annot(ctx, icon, ctm, fz_device_rgb(ctx), nullptr, 1);
        if (pix && pix->n >= 2 && pix->alpha) {
            int w = fz_pixmap_width(ctx, pix);
            int h = fz_pixmap_height(ctx, pix);
            int ncomp = pix->n - 1;
            if (w > 0 && h > 0 && w <= 2000 && h <= 2000 && (ncomp == 1 || ncomp == 3)) {
                BITMAPINFO bmi{};
                bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bmi.bmiHeader.biWidth = w;
                bmi.bmiHeader.biHeight = -h;
                bmi.bmiHeader.biPlanes = 1;
                bmi.bmiHeader.biBitCount = 32;
                bmi.bmiHeader.biCompression = BI_RGB;
                void* bits = nullptr;
                bitmap = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (bitmap && bits) {
                    u8* dst = (u8*)bits;
                    const u8* src = fz_pixmap_samples(ctx, pix);
                    int stride = pix->stride;
                    for (int y = 0; y < h; y++) {
                        const u8* row = src + (ptrdiff_t)y * stride;
                        u8* out = dst + (ptrdiff_t)y * w * 4;
                        for (int x = 0; x < w; x++) {
                            const u8* p = row + x * pix->n;
                            u8 pr, pg, pb, a;
                            if (ncomp == 1) {
                                pr = pg = pb = p[0];
                                a = p[1];
                            } else {
                                pr = p[0];
                                pg = p[1];
                                pb = p[2];
                                a = p[3];
                            }
                            out[0] = pb;
                            out[1] = pg;
                            out[2] = pr;
                            out[3] = a;
                            out += 4;
                        }
                    }
                }
            }
        }
    }
    fz_always(ctx) {
        fz_drop_pixmap(ctx, pix);
        pdf_drop_annot(ctx, icon);
        pdf_drop_page(ctx, page);
        pdf_drop_obj(ctx, pageObj);
        pdf_drop_document(ctx, doc);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        if (bitmap) {
            DeleteObject(bitmap);
            bitmap = nullptr;
        }
    }
    return bitmap;
}

void SetLine(Annotation* annot, PointF a, PointF b) {
    EngineMupdf* e = annot->engine;
    auto pdfannot = annot->pdfannot;
    if (!pdfannot) {
        return;
    }
    bool failed = false;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        fz_try(ctx) {
            fz_point p1 = {a.x, a.y};
            fz_point p2 = {b.x, b.y};
            pdf_set_annot_line(ctx, pdfannot, p1, p2);
            pdf_update_annot(ctx, pdfannot);
            annot->bounds = ToRectF(pdf_bound_annot(ctx, pdfannot));
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            failed = true;
            logf("SetLine(): pdf_set_annot_line() failed\n");
        }
    }
    ReportIf(failed);
    if (failed) {
        return;
    }
    MarkNotificationAsModified(e, annot);
}

// Ink rects are derived from the stroke list, so moving the box has to move the strokes.
static void MoveInkListToRect(fz_context* ctx, pdf_annot* annot, RectF oldR, RectF newR) {
    int nstrokes = pdf_annot_ink_list_count(ctx, annot);
    if (nstrokes < 1) {
        return;
    }
    int* counts = nullptr;
    fz_point* pts = nullptr;
    fz_var(counts);
    fz_var(pts);
    fz_try(ctx) {
        counts = (int*)fz_malloc(ctx, sizeof(int) * (size_t)nstrokes);
        int total = 0;
        for (int i = 0; i < nstrokes; i++) {
            int n = pdf_annot_ink_list_stroke_count(ctx, annot, i);
            if (n < 0) {
                n = 0;
            }
            counts[i] = n;
            total += n;
        }
        if (total >= 1) {
            pts = (fz_point*)fz_malloc(ctx, sizeof(fz_point) * (size_t)total);
            int dst = 0;
            bool canMap = oldR.dx > 0.01f && oldR.dy > 0.01f && newR.dx > 0.01f && newR.dy > 0.01f;
            for (int i = 0; i < nstrokes; i++) {
                for (int k = 0; k < counts[i]; k++) {
                    fz_point p = pdf_annot_ink_list_stroke_vertex(ctx, annot, i, k);
                    if (canMap) {
                        float u = (p.x - oldR.x) / oldR.dx;
                        float v = (p.y - oldR.y) / oldR.dy;
                        p.x = newR.x + u * newR.dx;
                        p.y = newR.y + v * newR.dy;
                    }
                    pts[dst++] = p;
                }
            }
            pdf_set_annot_ink_list(ctx, annot, nstrokes, counts, pts);
        }
    }
    fz_always(ctx) {
        fz_free(ctx, pts);
        fz_free(ctx, counts);
    }
    fz_catch(ctx) {
        fz_rethrow(ctx);
    }
}

// The box is derived from the vertices. Moving or resizing it has to move them
// or the stroke stays where it was drawn.
static void MovePolyLineToRect(fz_context* ctx, pdf_annot* annot, RectF oldR, RectF newR) {
    int n = pdf_annot_vertex_count(ctx, annot);
    if (n < 2) {
        return;
    }
    fz_point* pts = nullptr;
    fz_var(pts);
    fz_try(ctx) {
        pts = (fz_point*)fz_malloc(ctx, sizeof(fz_point) * (size_t)n);
        bool canMap = oldR.dx > 0.01f && oldR.dy > 0.01f && newR.dx > 0.01f && newR.dy > 0.01f;
        for (int i = 0; i < n; i++) {
            fz_point p = pdf_annot_vertex(ctx, annot, i);
            if (canMap) {
                float u = (p.x - oldR.x) / oldR.dx;
                float v = (p.y - oldR.y) / oldR.dy;
                p.x = newR.x + u * newR.dx;
                p.y = newR.y + v * newR.dy;
            }
            pts[i] = p;
        }
        pdf_set_annot_vertices(ctx, annot, n, pts);
    }
    fz_always(ctx) {
        fz_free(ctx, pts);
    }
    fz_catch(ctx) {
        fz_rethrow(ctx);
    }
}

bool AnnotationContentsEqual(Annotation* annot, const char* text) {
    if (!annot || !annot->pdfannot || !annot->engine || !text) {
        return false;
    }
    EngineMupdf* e = annot->engine;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    const char* s = nullptr;
    fz_try(ctx) {
        s = pdf_annot_contents(ctx, annot->pdfannot);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        return false;
    }
    return str::Eq(s, text);
}

void SetRect(Annotation* annot, RectF r, bool resetRectDiff) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    if (!a) {
        // pdfannot is nulled out by DeleteAnnotation; a stale reference
        // (e.g. annotationBeingDragged after a reload) must not reach mupdf
        return;
    }
    bool failed = false;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        fz_rect rc = ToFzRect(r);
        fz_try(ctx) {
            if (resetRectDiff && (annot->type == AnnotationType::Square || annot->type == AnnotationType::Circle)) {
                pdf_dict_del(ctx, pdf_annot_obj(ctx, a), PDF_NAME(RD));
            }
            if (annot->type == AnnotationType::Line) {
                // Keep the original diagonal / arrow direction. Mapping both ends
                // through a normalized rect (x0,y0)->(x1,y1) mirrors '/' into '\'.
                fz_point p1 = {}, p2 = {};
                pdf_annot_line(ctx, a, &p1, &p2);
                RectF old = annot->bounds;
                if (old.dx > 0.01f && old.dy > 0.01f) {
                    float u1 = (p1.x - old.x) / old.dx;
                    float v1 = (p1.y - old.y) / old.dy;
                    float u2 = (p2.x - old.x) / old.dx;
                    float v2 = (p2.y - old.y) / old.dy;
                    p1.x = r.x + u1 * r.dx;
                    p1.y = r.y + v1 * r.dy;
                    p2.x = r.x + u2 * r.dx;
                    p2.y = r.y + v2 * r.dy;
                } else {
                    p1 = {rc.x0, rc.y0};
                    p2 = {rc.x1, rc.y1};
                }
                pdf_set_annot_line(ctx, a, p1, p2);
            } else if (annot->type == AnnotationType::Ink) {
                MoveInkListToRect(ctx, a, annot->bounds, r);
            } else if (annot->type == AnnotationType::PolyLine) {
                MovePolyLineToRect(ctx, a, annot->bounds, r);
            } else {
                pdf_set_annot_rect(ctx, a, rc);
            }
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            // can happen for non-moveable annotations
            failed = true;
            logf("SetRect(): pdf_set_annot_rect() or pdf_update_annot() failed\n");
        }
    }
    ReportIf(failed);
    if (failed) {
        return;
    }
    annot->bounds = r;
    // must be called outside docLock to avoid deadlock with pagesLock
    MarkNotificationAsModified(e, annot);
}

bool AnnotationHasAuthor(Annotation* annot) {
    if (!annot || !annot->engine || !annot->pdfannot) {
        return false;
    }
    EngineMupdf* e = annot->engine;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    int res = 0;
    fz_try(ctx) {
        res = pdf_annot_has_author(ctx, annot->pdfannot);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        res = 0;
    }
    return res != 0;
}

bool SetAuthor(Annotation* annot, const char* sv) {
    if (!annot || !annot->engine || !annot->pdfannot || !AnnotationHasAuthor(annot)) {
        return false;
    }
    const char* curr = Author(annot);
    const char* next = sv ? sv : "";
    const char* prev = curr ? curr : "";
    if (str::Eq(next, prev)) {
        return false;
    }
    EngineMupdf* e = annot->engine;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        fz_try(ctx) {
            pdf_set_annot_author(ctx, annot->pdfannot, next);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            return false;
        }
    }
    MarkNotificationAsModified(e, annot);
    return true;
}

void SetModificationDate(Annotation* annot, time_t secs) {
    if (!annot || !annot->engine || !annot->pdfannot || secs <= 0) {
        return;
    }
    EngineMupdf* e = annot->engine;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    fz_try(ctx) {
        pdf_set_annot_modification_date(ctx, annot->pdfannot, secs);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
}

const char* Author(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);

    const char* s = nullptr;

    fz_var(s);
    fz_try(ctx) {
        s = pdf_annot_author(ctx, a);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        s = nullptr;
    }
    if (!s || str::IsEmptyOrWhiteSpace(s)) {
        return {};
    }
    return s;
}

int Quadding(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    int res = 0;
    fz_try(ctx) {
        res = pdf_annot_quadding(ctx, a);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        logf("Quadding(): pdf_annot_quadding() failed\n");
    }
    return res;
}

static bool IsValidQuadding(int i) {
    return i >= 0 && i <= 2;
}

// return true if changed
bool SetQuadding(Annotation* annot, int newQuadding) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        ReportIf(!IsValidQuadding(newQuadding));
        bool didChange = Quadding(annot) != newQuadding;
        if (!didChange) {
            return false;
        }
        fz_try(ctx) {
            pdf_set_annot_quadding(ctx, a, newQuadding);
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            logf("SetQuadding(): pdf_set_annot_quadding or pdf_update_annot() failed\n");
        }
    }
    MarkNotificationAsModified(e, annot);
    return true;
}

void SetQuadPointsAsRect(Annotation* annot, const Vec<RectF>& rects, bool followTextDirection) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        int n = rects.Size();
        if (n == 0) {
            return;
        }
        Vec<fz_quad> quads(n);
        for (RectF rect : rects) {
            fz_rect r = ToFzRect(rect);
            fz_quad q = fz_quad_from_rect(r);
            bool lineMarkup = annot->type == AnnotationType::Underline || annot->type == AnnotationType::StrikeOut ||
                              annot->type == AnnotationType::Squiggly;
            if (followTextDirection && lineMarkup && EngineMupdfTextRunsDownward(e, annot->pageNo, rect)) {
                // Rotate the baseline, not the page: its length is the column
                // height and the stroke/wave size is based on the column width.
                float offset = annot->type == AnnotationType::StrikeOut ? 0.f : rect.dx * .22f;
                q.ul = fz_make_point(r.x1 - offset, r.y0);
                q.ur = fz_make_point(r.x1 - offset, r.y1);
                q.ll = fz_make_point(r.x0 - offset, r.y0);
                q.lr = fz_make_point(r.x0 - offset, r.y1);
            }
            quads.Append(q);
        }
        fz_try(ctx) {
            pdf_clear_annot_quad_points(ctx, a);
            pdf_set_annot_quad_points(ctx, a, n, quads.LendData());
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            logf("SetQuadPointsAsRect(): mupdf calls failed\n");
        }
    }
    MarkNotificationAsModified(e, annot);
}

Vec<RectF> GetQuadPointsAsRect(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    Vec<RectF> res;
    int n = pdf_annot_quad_point_count(ctx, annot->pdfannot);
    for (int i = 0; i < n; i++) {
        fz_quad q{};
        fz_rect r{};
        fz_try(ctx) {
            q = pdf_annot_quad_point(ctx, annot->pdfannot, i);
            r = fz_rect_from_quad(q);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
        }
        RectF rect = ToRectF(r);
        res.Append(rect);
    }
    return res;
}

TempStr Contents(Annotation* annot) {
    if (!annot || !annot->engine || !annot->pdfannot) {
        return nullptr;
    }
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    const char* s = nullptr;
    fz_try(ctx) {
        s = pdf_annot_contents(ctx, a);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        s = nullptr;
        logf("Contents(): pdf_annot_contents()\n");
    }
    return (TempStr)s;
}

bool SetContents(Annotation* annot, const char* sv) {
    ReportIf(!annot);
    if (!annot || !annot->engine || !annot->pdfannot) {
        return false;
    }
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    const char* currValue = Contents(annot);
    if (str::Eq(sv, currValue)) {
        return false;
    }
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        fz_try(ctx) {
            pdf_set_annot_contents(ctx, a, sv);
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
        }
    }
    MarkNotificationAsModified(e, annot);
    return true;
}

static bool IsAnnotationInEngine(EngineMupdf* e, Annotation* annot) {
    int pageNo = annot->pageNo;
    int pageIdx = pageNo - 1;
    if (pageIdx < 0 || pageIdx >= e->pages.Size()) {
        return false;
    }
    ScopedCritSec scope(&e->pagesLock);
    FzPageInfo* pageInfo = e->pages[pageIdx];
    return pageInfo->annotations.Contains(annot);
}

void DeleteAnnotation(Annotation* annot) {
    ReportIf(!annot);
    if (!annot) {
        return;
    }
    EngineMupdf* e = annot->engine;
    if (!e) {
        return;
    }
    auto a = annot->pdfannot;
    if (!a) {
        return;
    }
    if (!IsAnnotationInEngine(e, annot)) {
        logf("DeleteAnnotation: annotation not found in engine, skipping\n");
        return;
    }
    bool failed = false;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        pdf_page* page = nullptr;
        fz_try(ctx) {
            page = pdf_annot_page(ctx, a);
            pdf_delete_annot(ctx, page, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            failed = true;
        }
    }
    if (failed) {
        logf("failed to delete annotation on page %d\n", annot->pageNo);
        return;
    }
    annot->pdfannot = nullptr;
    MarkNotificationAsModified(e, annot, AnnotationChange::Remove);
}

// -1 if not exist
int PopupId(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    pdf_obj* obj = nullptr;
    int res = -1;
    fz_try(ctx) {
        obj = pdf_dict_get(ctx, pdf_annot_obj(ctx, a), PDF_NAME(Popup));
        if (obj) {
            res = pdf_to_num(ctx, obj);
        }
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    return res;
}

/*
time_t CreationDate(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    auto pdf = annot->pdf;
    ScopedCritSec cs(&e->docLock);
    int64_t res = 0;
    fz_try(ctx)
    {
        res = pdf_annot_creation_date(ctx, a);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    return res;
}
*/

time_t ModificationDate(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    int64_t res = 0;
    fz_try(ctx) {
        res = pdf_annot_modification_date(ctx, a);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    return res;
}

// return empty() if no icon
const char* IconName(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    bool hasIcon = false;
    const char* iconName = nullptr;
    fz_try(ctx) {
        hasIcon = pdf_annot_has_icon_name(ctx, a);
        if (hasIcon) {
            // can only call if pdf_annot_has_icon_name() returned true
            iconName = pdf_annot_icon_name(ctx, a);
        }
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    return iconName;
}

void SetIconName(Annotation* annot, const char* iconName) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        fz_try(ctx) {
            pdf_set_annot_icon_name(ctx, a, iconName);
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
        }
    }
    if (annot->type == AnnotationType::Stamp) {
        RememberStampIconName(iconName);
    }
    // TODO: only if the value changed
    MarkNotificationAsModified(e, annot);
}

void SetLineEndStyles(Annotation* annot, int end) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        fz_try(ctx) {
            pdf_set_annot_line_end_style(ctx, a, (pdf_line_ending)end);
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
        }
    }
    MarkNotificationAsModified(e, annot);
}

void SetLineStartStyles(Annotation* annot, int start) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        fz_try(ctx) {
            pdf_set_annot_line_start_style(ctx, a, (pdf_line_ending)start);
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
        }
    }
    MarkNotificationAsModified(e, annot);
}

static void PdfColorToFloat(PdfColor c, float rgb[3]) {
    u8 r, g, b, a;
    UnpackPdfColor(c, r, g, b, a);
    rgb[0] = (float)r / 255.0f;
    rgb[1] = (float)g / 255.0f;
    rgb[2] = (float)b / 255.0f;
}

static float GetOpacityFloat(PdfColor c) {
    u8 alpha = GetAlpha(c);
    return alpha / 255.0f;
}

static PdfColor MkPdfColorFromFloat(float rf, float gf, float bf) {
    u8 r = (u8)(rf * 255.0f);
    u8 g = (u8)(gf * 255.0f);
    u8 b = (u8)(bf * 255.0f);
    return MkPdfColor(r, g, b, 0xff);
}

// n = 1 (grey), 3 (rgb) or 4 (cmyk).
static PdfColor PdfColorFromFloat(fz_context* ctx, int n, float color[4]) {
    if (n == 0) {
        return 0; // transparent
    }
    if (n == 1) {
        return MkPdfColorFromFloat(color[0], color[0], color[0]);
    }
    if (n == 3) {
        return MkPdfColorFromFloat(color[0], color[1], color[2]);
    }
    if (n == 4) {
        float rgb[4]{};
        fz_try(ctx) {
            fz_convert_color(ctx, fz_device_cmyk(ctx), color, fz_device_rgb(ctx), rgb, nullptr,
                             fz_default_color_params);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
        }
        return MkPdfColorFromFloat(rgb[0], rgb[1], rgb[2]);
    }
    ReportIf(true);
    return 0;
}

PdfColor GetColor(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    float color[4]{};
    int n = -1;
    fz_try(ctx) {
        pdf_annot_color(ctx, a, &n, color);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        n = -1;
    }
    if (n == -1) {
        return 0;
    }
    PdfColor res = PdfColorFromFloat(ctx, n, color);
    return res;
}

// return true if color changed
bool SetColor(Annotation* annot, PdfColor c) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        bool didChange = false;
        float color[4]{};
        int n = -1;
        float oldOpacity = 0;
        fz_try(ctx) {
            pdf_annot_color(ctx, a, &n, color);
            oldOpacity = pdf_annot_opacity(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            n = -1;
        }
        if (n == -1) {
            return false;
        }
        float newColor[3];
        PdfColorToFloat(c, newColor);
        float opacity = GetOpacityFloat(c);
        // Shapes expose an independent opacity control. Changing their border
        // RGB must not silently make an existing translucent fill opaque.
        if (annot->type == AnnotationType::Square || annot->type == AnnotationType::Circle) {
            opacity = oldOpacity;
        }
        didChange = (n != 3);
        if (!didChange) {
            for (int i = 0; i < n; i++) {
                if (color[i] != newColor[i]) {
                    didChange = true;
                }
            }
        }
        if (opacity != oldOpacity) {
            didChange = true;
        }
        if (!didChange) {
            return false;
        }
        fz_try(ctx) {
            if (c == 0) {
                pdf_set_annot_color(ctx, a, 0, newColor);
                // TODO: set opacity to 1?
                // pdf_set_annot_opacity(ctx, a, 1.f);
            } else {
                pdf_set_annot_color(ctx, a, 3, newColor);
                if (oldOpacity != opacity) {
                    pdf_set_annot_opacity(ctx, a, opacity);
                }
            }
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
        }
    }
    MarkNotificationAsModified(e, annot);
    return true;
}

PdfColor InteriorColor(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    float color[4]{};
    int n = -1;
    fz_try(ctx) {
        pdf_annot_interior_color(ctx, a, &n, color);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        n = -1;
    }
    if (n == -1) {
        return 0;
    }
    PdfColor res = PdfColorFromFloat(ctx, n, color);
    return res;
}

bool SetInteriorColor(Annotation* annot, PdfColor c) {
    if (c && IsPdfRectangleOutline(annot)) {
        return false;
    }
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        bool didChange = false;
        float color[4]{};
        int n = -1;
        fz_try(ctx) {
            pdf_annot_interior_color(ctx, a, &n, color);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            n = -1;
        }
        float newColor[3]{};
        PdfColorToFloat(c, newColor);
        int newN = (c == 0) ? 0 : 3;
        didChange = (n != newN);
        if (!didChange) {
            for (int i = 0; i < n; i++) {
                if (color[i] != newColor[i]) {
                    didChange = true;
                }
            }
        }
        if (!didChange) {
            return false;
        }
        fz_try(ctx) {
            pdf_set_annot_interior_color(ctx, a, newN, newColor);
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
        }
    }
    MarkNotificationAsModified(e, annot);
    return true;
}

const char* DefaultAppearanceTextFont(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    const char* fontName = nullptr;
    float sizeF{0.0};
    int n = 0;
    float textColor[4]{};
    char stored[128]{};
    fz_try(ctx) {
        pdf_annot_default_appearance(ctx, a, &fontName, &sizeF, &n, textColor);
        pdf_obj* custom = pdf_dict_gets(ctx, pdf_annot_obj(ctx, a), "SumatraFont");
        if (pdf_is_string(ctx, custom)) {
            fz_strlcpy(stored, pdf_to_text_string(ctx, custom), sizeof stored);
        }
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    if (stored[0]) {
        return str::DupTemp(stored);
    }
    return fontName;
}

void SetDefaultAppearanceTextFont(Annotation* annot, const char* sv) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        const char* fontName = nullptr;
        float sizeF{0.0};
        int n = 0;
        float textColor[4]{};
        fz_try(ctx) {
            pdf_annot_default_appearance(ctx, a, &fontName, &sizeF, &n, textColor);
            const char* daFont = IsBaseFreeTextFont(sv) ? sv : "Helv";
            pdf_set_annot_default_appearance(ctx, a, daFont, sizeF, n, textColor);
            pdf_obj* annotObj = pdf_annot_obj(ctx, a);
            if (IsBaseFreeTextFont(sv)) {
                pdf_dict_dels(ctx, annotObj, "SumatraFont");
            } else {
                pdf_dict_puts_drop(ctx, annotObj, "SumatraFont", pdf_new_text_string(ctx, sv));
            }
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
        }
    }
    MarkNotificationAsModified(e, annot);
}

int DefaultAppearanceTextSize(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    const char* fontName = nullptr;
    float sizeF{0.0};
    int n = 0;
    float textColor[4]{};
    fz_try(ctx) {
        pdf_annot_default_appearance(ctx, a, &fontName, &sizeF, &n, textColor);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    return (int)sizeF;
}

void SetDefaultAppearanceTextSize(Annotation* annot, int textSize) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        const char* fontName = nullptr;
        float sizeF{0.0};
        int n = 0;
        float textColor[4]{};
        fz_try(ctx) {
            pdf_annot_default_appearance(ctx, a, &fontName, &sizeF, &n, textColor);
            pdf_set_annot_default_appearance(ctx, a, fontName, (float)textSize, n, textColor);
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
        }
    }
    MarkNotificationAsModified(e, annot);
}

PdfColor DefaultAppearanceTextColor(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    const char* fontName = nullptr;
    float sizeF{0.0};
    int n = 0;
    float textColor[4]{};
    fz_try(ctx) {
        pdf_annot_default_appearance(ctx, a, &fontName, &sizeF, &n, textColor);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    PdfColor res = PdfColorFromFloat(ctx, n, textColor);
    return res;
}

void SetDefaultAppearanceTextColor(Annotation* annot, PdfColor col) {
    // The border used to follow the text color. Freeze that color before the
    // text color changes so the stroke stays put.
    if (annot && annot->type == AnnotationType::FreeText && !FreeTextBorderColorIsExplicit(annot)) {
        PdfColor frozen = DefaultAppearanceTextColor(annot);
        if (frozen == 0) {
            frozen = 0xff000000;
        }
        if (frozen != col) {
            SetFreeTextBorderColor(annot, frozen);
        }
    }
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        const char* fontName = nullptr;
        float sizeF{0.0};
        int n = 0;
        float textColor[4]{}; // must be at least 4
        fz_try(ctx) {
            pdf_annot_default_appearance(ctx, a, &fontName, &sizeF, &n, textColor);
            PdfColorToFloat(col, textColor);
            pdf_set_annot_default_appearance(ctx, a, fontName, sizeF, 3, textColor);
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
        }
    }
    MarkNotificationAsModified(e, annot);
}

void GetLineEndingStyles(Annotation* annot, int* start, int* end) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    pdf_line_ending leStart = PDF_ANNOT_LE_NONE;
    pdf_line_ending leEnd = PDF_ANNOT_LE_NONE;
    fz_try(ctx) {
        pdf_annot_line_ending_styles(ctx, a, &leStart, &leEnd);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        logf("GetLineEndingStyles: pdf_annot_line_ending_styles() failed\n");
    }
    *start = (int)leStart;
    *end = (int)leEnd;
}

float BorderWidthF(Annotation* annot) {
    if (!annot || !annot->engine || !annot->pdfannot) {
        return 1.f;
    }
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    float res = 1.f;
    fz_try(ctx) {
        // Text markup and icon annotations have no BS property. Asking MuPDF
        // for their border width reports an argument error even on deletion.
        if (pdf_annot_has_border(ctx, a)) {
            res = pdf_annot_border(ctx, a);
        }
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        logf("BorderWidth: pdf_annot_border() failed\n");
    }
    // Free text uses 0 for no frame, matching EPUB. Other marks keep a hairline
    // so a zero-width stroke does not vanish.
    if (annot->type == AnnotationType::FreeText) {
        if (res < 0.5f) {
            res = 0;
        }
    } else if (res < 0.15f) {
        res = 0.15f;
    }
    return res;
}

int BorderWidth(Annotation* annot) {
    float w = BorderWidthF(annot);
    // 0 on the slider is the hairline. A stroke of 0.8pt is the normal line
    // you just drew; truncating it to 0 made the sidebar disagree with the page.
    if (w < 0.5f) {
        return 0;
    }
    return (int)(w + 0.5f);
}

bool GetLinePoints(Annotation* annot, PointF& a, PointF& b) {
    if (!annot || !annot->engine || !annot->pdfannot || annot->type != AnnotationType::Line) {
        return false;
    }
    EngineMupdf* e = annot->engine;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    fz_point p1{}, p2{};
    bool ok = false;
    fz_try(ctx) {
        pdf_annot_line(ctx, annot->pdfannot, &p1, &p2);
        ok = true;
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    if (!ok) {
        return false;
    }
    a = PointF(p1.x, p1.y);
    b = PointF(p2.x, p2.y);
    return true;
}

void GetInkStrokes(Annotation* annot, Vec<PointF>& points, Vec<int>& counts) {
    points.Reset();
    counts.Reset();
    if (!annot || !annot->engine || !annot->pdfannot || annot->type != AnnotationType::Ink) {
        return;
    }
    EngineMupdf* e = annot->engine;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    fz_try(ctx) {
        int nstrokes = pdf_annot_ink_list_count(ctx, annot->pdfannot);
        for (int i = 0; i < nstrokes; i++) {
            int n = pdf_annot_ink_list_stroke_count(ctx, annot->pdfannot, i);
            if (n < 1) {
                continue;
            }
            counts.Append(n);
            for (int k = 0; k < n; k++) {
                fz_point p = pdf_annot_ink_list_stroke_vertex(ctx, annot->pdfannot, i, k);
                points.Append(PointF(p.x, p.y));
            }
        }
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        points.Reset();
        counts.Reset();
    }
}

void GetPolyLineVertices(Annotation* annot, Vec<PointF>& points) {
    points.Reset();
    if (!annot || !annot->engine || !annot->pdfannot || annot->type != AnnotationType::PolyLine) {
        return;
    }
    EngineMupdf* e = annot->engine;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    fz_try(ctx) {
        int n = pdf_annot_vertex_count(ctx, annot->pdfannot);
        for (int i = 0; i < n; i++) {
            fz_point p = pdf_annot_vertex(ctx, annot->pdfannot, i);
            points.Append(PointF(p.x, p.y));
        }
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        points.Reset();
    }
}

static void SetBorderWidthFloatImpl(Annotation* annot, float newWidth) {
    ReportIf(!annot);
    if (!annot) {
        return;
    }
    if (annot->type == AnnotationType::FreeText) {
        if (newWidth < 0.5f) {
            newWidth = 0;
        }
    } else if (newWidth < 0.15f) {
        newWidth = 0.15f;
    }
    // MuPDF grows Rect and RD with the stroke. A rectangle the user already
    // placed should keep that box; only the line gets thicker.
    bool pinRect = annot->type == AnnotationType::Square || annot->type == AnnotationType::Circle;
    RectF keep = annot->bounds;
    pinRect = pinRect && keep.dx > 0.01f && keep.dy > 0.01f;
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        fz_try(ctx) {
            pdf_set_annot_border_width(ctx, a, newWidth);
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            logf("SetBorderWidth: SetBorderWidth() or pdf_update_annot() failed\n");
        }
    }
    MarkNotificationAsModified(e, annot);
    if (pinRect) {
        SetRect(annot, keep, true);
    }
}

void SetBorderWidth(Annotation* annot, int newWidth) {
    SetBorderWidthFloatImpl(annot, (float)newWidth);
}

bool ClearFreeTextHairlineBorder(Annotation* annot) {
    if (!annot || annot->type != AnnotationType::FreeText || !annot->engine || !annot->pdfannot) {
        return false;
    }
    EngineMupdf* e = annot->engine;
    float stored = 0;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        fz_try(ctx) {
            stored = pdf_annot_border(ctx, annot->pdfannot);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            return false;
        }
    }
    if (!(stored > 0.f && stored < 0.5f)) {
        return false;
    }
    SetBorderWidthFloatImpl(annot, 0);
    return true;
}

void SetBorderWidthFloat(Annotation* annot, float newWidth) {
    SetBorderWidthFloatImpl(annot, newWidth);
}

static pdf_obj* FreeTextBorderArray(fz_context* ctx, pdf_annot* a) {
    return pdf_dict_gets(ctx, pdf_annot_obj(ctx, a), "SumatraBorder");
}

bool FreeTextBorderColorIsExplicit(Annotation* annot) {
    if (!annot || !annot->engine || !annot->pdfannot || annot->type != AnnotationType::FreeText) {
        return false;
    }
    EngineMupdf* e = annot->engine;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    bool has = false;
    fz_try(ctx) {
        pdf_obj* arr = FreeTextBorderArray(ctx, annot->pdfannot);
        has = pdf_is_array(ctx, arr) && pdf_array_len(ctx, arr) >= 3;
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    return has;
}

PdfColor FreeTextBorderColor(Annotation* annot) {
    if (!annot || annot->type != AnnotationType::FreeText) {
        return 0xff000000;
    }
    if (!FreeTextBorderColorIsExplicit(annot)) {
        PdfColor text = DefaultAppearanceTextColor(annot);
        return text == 0 ? 0xff000000 : text;
    }
    EngineMupdf* e = annot->engine;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    float color[3]{};
    bool ok = false;
    fz_try(ctx) {
        pdf_obj* arr = FreeTextBorderArray(ctx, annot->pdfannot);
        color[0] = pdf_array_get_real(ctx, arr, 0);
        color[1] = pdf_array_get_real(ctx, arr, 1);
        color[2] = pdf_array_get_real(ctx, arr, 2);
        ok = true;
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    if (!ok) {
        return 0xff000000;
    }
    return MkPdfColorFromFloat(color[0], color[1], color[2]);
}

void SetFreeTextBorderColor(Annotation* annot, PdfColor col) {
    if (!annot || !annot->engine || !annot->pdfannot || annot->type != AnnotationType::FreeText) {
        return;
    }
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    float rgb[3]{};
    PdfColorToFloat(col == 0 ? 0xff000000 : col, rgb);
    fz_try(ctx) {
        pdf_document* doc = e->pdfdoc;
        pdf_obj* arr = pdf_new_array(ctx, doc, 3);
        pdf_array_push_real(ctx, arr, rgb[0]);
        pdf_array_push_real(ctx, arr, rgb[1]);
        pdf_array_push_real(ctx, arr, rgb[2]);
        pdf_dict_puts_drop(ctx, pdf_annot_obj(ctx, a), "SumatraBorder", arr);
        // Custom dictionary entries do not invalidate MuPDF's cached appearance.
        // Regenerate it so the page and saved PDF use the new border color too.
        pdf_dirty_annot(ctx, a);
        pdf_update_annot(ctx, a);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
    }
    MarkNotificationAsModified(e, annot);
}

bool AnnotationSupportsOpacity(AnnotationType type) {
    return type == AnnotationType::Highlight || type == AnnotationType::Square || type == AnnotationType::Circle;
}

bool AnnotationSupportsFractionalBorder(AnnotationType type) {
    return type == AnnotationType::Square || type == AnnotationType::Circle || type == AnnotationType::Line ||
           type == AnnotationType::Ink || type == AnnotationType::PolyLine;
}

int Opacity(Annotation* annot) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    auto ctx = e->Ctx();
    ScopedCritSec cs(&e->docLock);
    float fopacity = 0;
    fz_try(ctx) {
        fopacity = pdf_annot_opacity(ctx, a);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        logf("Opacity: pdf_annot_opacity() failed\n");
    }
    int res = (int)(fopacity * 255.f + 0.5f);
    return res;
}

void SetOpacity(Annotation* annot, int newOpacity) {
    EngineMupdf* e = annot->engine;
    auto a = annot->pdfannot;
    {
        auto ctx = e->Ctx();
        ScopedCritSec cs(&e->docLock);
        ReportIf(newOpacity < 0 || newOpacity > 255);
        newOpacity = std::clamp(newOpacity, 0, 255);
        float fopacity = (float)newOpacity / 255.f;

        fz_try(ctx) {
            pdf_set_annot_opacity(ctx, a, fopacity);
            pdf_update_annot(ctx, a);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            logf("SetOpacity: pdf_set_annot_opacity() or pdf_update_annot() failed\n");
        }
    }
    MarkNotificationAsModified(e, annot);
}

static const char* getuser(void) {
    const char* u;
    u = getenv("USER");
    if (!u) {
        u = getenv("USERNAME");
    }
    if (!u) {
        u = "user";
    }
    return u;
}

static TempStr GetAnnotationTextIconTemp() {
    char* s = str::DupTemp(gGlobalPrefs->annotations.textIconType);
    // this way user can use "new paragraph" and we'll match "NewParagraph"
    str::RemoveCharsInPlace(s, " ");
    int idx = seqstrings::StrToIdxIS(gAnnotationTextIcons, s);
    if (idx < 0) {
        return (char*)"Comment";
    }
    char* real = (char*)seqstrings::IdxToStr(gAnnotationTextIcons, idx);
    return real;
}

static AnnotationType supportsInteriorColor[] = {
    AnnotationType::Circle,  AnnotationType::Line,   AnnotationType::PolyLine,
    AnnotationType::Polygon, AnnotationType::Square,
};

// matches rect_subtypes in pdf-annot.c + Line (because special case it in SetRect())
// TODO: should include AnnotationType::ThreeD but mupdf doesn't
static AnnotationType moveableAnnotations[] = {
    AnnotationType::Text,           AnnotationType::FreeText, AnnotationType::Square,   AnnotationType::Circle,
    AnnotationType::Redact,         AnnotationType::Stamp,    AnnotationType::Caret,    AnnotationType::Popup,
    AnnotationType::FileAttachment, AnnotationType::Sound,    AnnotationType::Movie,    AnnotationType::Widget,
    AnnotationType::Line,           AnnotationType::Ink,      AnnotationType::PolyLine,
};

static AnnotationType supportsBorder[] = {
    AnnotationType::FreeText, AnnotationType::Ink,     AnnotationType::Line,     AnnotationType::Square,
    AnnotationType::Circle,   AnnotationType::Polygon, AnnotationType::PolyLine,
};

static AnnotationType supportsColor[] = {
    AnnotationType::Cover,    AnnotationType::Stamp,     AnnotationType::Text,      AnnotationType::FileAttachment,
    AnnotationType::Sound,    AnnotationType::Caret,     AnnotationType::FreeText,  AnnotationType::Ink,
    AnnotationType::Line,     AnnotationType::Square,    AnnotationType::Circle,    AnnotationType::Polygon,
    AnnotationType::PolyLine, AnnotationType::Highlight, AnnotationType::Underline, AnnotationType::StrikeOut,
    AnnotationType::Squiggly,
};

static bool IsAnnotationInList(AnnotationType tp, AnnotationType* allowed, int nAllowed) {
    if (!allowed) {
        return true;
    }
    for (int i = 0; i < nAllowed; i++) {
        AnnotationType tp2 = allowed[i];
        if (tp2 == tp) {
            return true;
        }
    }
    return false;
}

bool AnnotationCanBeMoved(AnnotationType tp) {
    return IsAnnotationInList(tp, moveableAnnotations, dimofi(moveableAnnotations));
}

bool AnnotationCanBeResized(AnnotationType tp) {
    switch (tp) {
        // TODO: for now don't allow resizing text annotation because it's just an icon
        // would have to figure out how to change the size of the icon
        case AnnotationType::Text:
        case AnnotationType::Caret:
            return false;
    }
    return AnnotationCanBeMoved(tp);
}

bool AnnotationSupportsInteriorColor(AnnotationType tp) {
    return IsAnnotationInList(tp, supportsInteriorColor, dimofi(supportsInteriorColor));
}

bool AnnotationSupportsBorder(AnnotationType tp) {
    return IsAnnotationInList(tp, supportsBorder, dimofi(supportsBorder));
}

bool AnnotationSupportsColor(AnnotationType tp) {
    return IsAnnotationInList(tp, supportsColor, dimofi(supportsColor));
}

bool IsPdfTextMarkupAnnotation(AnnotationType tp) {
    switch (tp) {
        case AnnotationType::Highlight:
        case AnnotationType::Underline:
        case AnnotationType::StrikeOut:
        case AnnotationType::Squiggly:
            return true;
        default:
            return false;
    }
}

bool IsPdfTextMarkupAnnotation(Annotation* annot) {
    return annot && IsPdfTextMarkupAnnotation(annot->type);
}

bool IsMarkupLineAnnotation(AnnotationType tp) {
    switch (tp) {
        case AnnotationType::Underline:
        case AnnotationType::StrikeOut:
        case AnnotationType::Squiggly:
            return true;
        default:
            return false;
    }
}

TempStr MarkupTextTemp(Annotation* annot) {
    if (!IsPdfTextMarkupAnnotation(annot)) {
        return nullptr;
    }
    Vec<RectF> quads = GetQuadPointsAsRect(annot);
    if (quads.empty()) {
        return nullptr;
    }
    EngineMupdf* engine = annot->engine;
    if (!engine) {
        return nullptr;
    }
    // Use the same cache as selection, including OCR text already produced by
    // the user. GetTextForPageUtf8 extracts native text but never starts OCR.
    PageTextUtf8 pt;
    pt.text = (char*)engine->GetTextForPageUtf8(annot->pageNo, &pt.len, &pt.coords);
    if (!pt.text || pt.len <= 0 || !pt.coords) {
        return nullptr;
    }
    StrBuilder sb;
    /* Walk by UTF-8 codepoint — coords repeat per byte; including only some
     * bytes of a CJK character produces mojibake in the list/export. */
    bool pendingSpace = false;
    bool haveText = false;
    for (int i = 0; i < pt.len;) {
        int n = utf8RuneLen((const u8*)(pt.text + i));
        if (n < 1) {
            n = 1;
        }
        if (i + n > pt.len) {
            break;
        }
        RectF cr = ToRectF(pt.coords[i]);
        PointF center(cr.x + cr.dx / 2.f, cr.y + cr.dy / 2.f);
        bool hit = false;
        for (RectF& quad : quads) {
            if (quad.Contains(center)) {
                hit = true;
                break;
            }
        }
        if (hit) {
            if (pendingSpace && haveText) {
                sb.Append(" ");
            }
            sb.Append(pt.text + i, (size_t)n);
            pendingSpace = false;
            haveText = true;
        } else if (pt.text[i] == '\n' || pt.text[i] == '\r' || pt.text[i] == ' ' || pt.text[i] == '\t') {
            // Line separators have no glyph bounds, but selected lines must
            // remain separated when presented as a single-line excerpt.
            pendingSpace = true;
        }
        i += n;
    }
    TempStr res = sb.Get();
    if (str::IsEmptyOrWhiteSpace(res)) {
        return nullptr;
    }
    // StrBuilder::Get() points at sb's buffer; DupTemp so it survives sb's destructor.
    return str::DupTemp(res);
}

Annotation* EngineMupdfCreateAnnotation(EngineBase* engine, int pageNo, PointF pos, AnnotCreateArgs* args) {
    EngineMupdf* epdf = AsEngineMupdf(engine);
    if (!epdf || !epdf->pdfdoc) {
        return nullptr;
    }
    fz_context* ctx = epdf->Ctx();

    ScopedCritSec cs(&epdf->docLock);
    auto pageInfo = epdf->GetFzPageInfo(pageNo, true);
    if (!pageInfo || !pageInfo->page) {
        return nullptr;
    }
    pdf_annot* annot = nullptr;
    bool outline = args->annotType == AnnotationType::SquareOutline;
    auto typ = outline ? AnnotationType::Square : args->annotType;
    auto col = args->col;
    auto bgCol = args->bgCol;
    auto interiorCol = args->interiorCol;
    fz_var(annot);
    {
        fz_try(ctx) {
            auto page = pdf_page_from_fz_page(ctx, pageInfo->page);
            enum pdf_annot_type atyp = (enum pdf_annot_type)typ;

            annot = pdf_create_annot(ctx, page, atyp);

            pdf_set_annot_modification_date(ctx, annot, time(nullptr));
            if (pdf_annot_has_author(ctx, annot)) {
                char* defAuthor = gGlobalPrefs->annotations.defaultAuthor;
                // if "(none)" we don't set it
                if (!str::Eq(defAuthor, "(none)")) {
                    const char* author = getuser();
                    if (!str::IsEmptyOrWhiteSpace(defAuthor)) {
                        author = defAuthor;
                    }
                    pdf_set_annot_author(ctx, annot, author);
                }
            }

            switch (typ) {
                case AnnotationType::Link:
                case AnnotationType::Polygon:
                case AnnotationType::Redact:
                case AnnotationType::Ink:
                case AnnotationType::Popup:
                case AnnotationType::PolyLine:
                case AnnotationType::Unknown:
                case AnnotationType::FileAttachment:
                case AnnotationType::Sound:
                case AnnotationType::Movie:
                case AnnotationType::RichMedia:
                case AnnotationType::Widget:
                case AnnotationType::Screen:
                case AnnotationType::PrinterMark:
                case AnnotationType::Watermark:
                case AnnotationType::TrapNet:
                case AnnotationType::ThreeD:
                case AnnotationType::Projection:
                    // do nothing
                    break;

                case AnnotationType::Highlight:
                case AnnotationType::Underline:
                case AnnotationType::Squiggly:
                case AnnotationType::StrikeOut: {
                    if (!str::IsEmptyOrWhiteSpace(args->content)) {
                        pdf_set_annot_contents(ctx, annot, args->content);
                    }
                } break;
                case AnnotationType::Text: {
                    // Center it on the click so it lands under the icon cursor.
                    float side = kAnnotTextIconSidePt;
                    fz_rect trect;
                    trect.x0 = pos.x - side / 2.f;
                    trect.x1 = pos.x + side / 2.f;
                    trect.y0 = pos.y - side / 2.f;
                    trect.y1 = pos.y + side / 2.f;
                    pdf_set_annot_rect(ctx, annot, trect);
                } break;
                case AnnotationType::FreeText:
                case AnnotationType::Caret:
                case AnnotationType::Square:
                case AnnotationType::Circle: {
                    fz_rect trect = pdf_annot_rect(ctx, annot);
                    float dx = trect.x1 - trect.x0;
                    trect.x0 = pos.x;
                    trect.x1 = trect.x0 + dx;
                    float dy = trect.y1 - trect.y0;
                    trect.y0 = pos.y;
                    trect.y1 = trect.y0 + dy;
                    pdf_set_annot_rect(ctx, annot, trect);
                } break;
                case AnnotationType::Stamp: {
                    SizeF sz = GetDefaultStampSize();
                    fz_rect trect;
                    trect.x0 = pos.x - sz.dx / 2.f;
                    trect.x1 = pos.x + sz.dx / 2.f;
                    trect.y0 = pos.y - sz.dy / 2.f;
                    trect.y1 = pos.y + sz.dy / 2.f;
                    pdf_set_annot_rect(ctx, annot, trect);
                    pdf_update_annot(ctx, annot);
                } break;
                case AnnotationType::Line: {
                    fz_point a{pos.x, pos.y};
                    fz_point b{pos.x + 100, pos.y + 50};
                    pdf_set_annot_line(ctx, annot, a, b);
                } break;
            }
            if (typ == AnnotationType::FreeText) {
                if (args->borderWidth >= 0) {
                    pdf_set_annot_border_width(ctx, annot, (float)args->borderWidth);
                }
                pdf_set_annot_contents(ctx, annot, str::IsEmptyOrWhiteSpace(args->content) ? "" : args->content);
                int fontSize = args->textSize;
                if (fontSize <= 0) {
                    fontSize = kFreeTextPresetSize;
                }
                int nCol = 3;
                float ink[3];
                PdfColorToFloat(MkPdfColor(0x3F, 0x3A, 0x36, 0xff), ink);
                const float* fcol = ink;
                float textColor[3]{};

                if (col.parsedOk) {
                    PdfColorToFloat(col.pdfCol, textColor);
                    fcol = textColor;
                }
                const char* presetFont = FreeTextPresetFont();
                const char* daFont = IsBaseFreeTextFont(presetFont) ? presetFont : "Helv";
                pdf_set_annot_default_appearance(ctx, annot, daFont, (float)fontSize, nCol, fcol);
                if (!str::Eq(presetFont, daFont)) {
                    pdf_dict_puts_drop(ctx, pdf_annot_obj(ctx, annot), "SumatraFont",
                                       pdf_new_text_string(ctx, presetFont));
                }
                {
                    pdf_document* doc = epdf->pdfdoc;
                    pdf_obj* border = pdf_new_array(ctx, doc, 3);
                    float rule[3];
                    PdfColorToFloat(MkPdfColor(0xD9, 0xD0, 0xC3, 0xff), rule);
                    pdf_array_push_real(ctx, border, rule[0]);
                    pdf_array_push_real(ctx, border, rule[1]);
                    pdf_array_push_real(ctx, border, rule[2]);
                    pdf_dict_puts_drop(ctx, pdf_annot_obj(ctx, annot), "SumatraBorder", border);
                }
                {
                    SizeF box = FreeTextClickBoxSize(fontSize);
                    fz_rect trect = pdf_annot_rect(ctx, annot);
                    trect.x1 = trect.x0 + box.dx;
                    trect.y1 = trect.y0 + box.dy;
                    pdf_set_annot_rect(ctx, annot, trect);
                }
                if (bgCol.parsedOk) {
                    float bgColor[3]{};
                    PdfColorToFloat(bgCol.pdfCol, bgColor);
                    pdf_set_annot_color(ctx, annot, 3, bgColor);
                } else {
                    float none[3] = {0, 0, 0};
                    pdf_set_annot_color(ctx, annot, 0, none);
                }
                // 100 is fuly opaque, the default
                if (args->opacity < 100) {
                    float fop = (float)args->opacity / 100.0f;
                    pdf_set_annot_opacity(ctx, annot, fop);
                }
            }

            if (outline) {
                pdf_begin_operation(ctx, epdf->pdfdoc, "Set rectangle outline tool");
                fz_try(ctx) {
                    pdf_dict_puts(ctx, pdf_annot_obj(ctx, annot), kRectangleOutlineKey, PDF_TRUE);
                    pdf_end_operation(ctx, epdf->pdfdoc);
                }
                fz_catch(ctx) {
                    pdf_abandon_operation(ctx, epdf->pdfdoc);
                    fz_rethrow(ctx);
                }
            } else if (interiorCol.parsedOk && AnnotationSupportsInteriorColor(typ)) {
                float interiorColor[3]{};
                PdfColorToFloat(interiorCol.pdfCol, interiorColor);
                pdf_set_annot_interior_color(ctx, annot, 3, interiorColor);
            }
            // MuPDF's new text note and caret start yellow. The default plate is none.
            if ((typ == AnnotationType::Text || typ == AnnotationType::Caret) && !col.parsedOk) {
                float none[3] = {0, 0, 0};
                pdf_set_annot_color(ctx, annot, 0, none);
            }
            pdf_update_annot(ctx, annot);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            if (annot) {
                pdf_drop_annot(ctx, annot);
                annot = nullptr;
            }
        }
        if (!annot) {
            return nullptr;
        }
    }

    auto res = MakeAnnotationWrapper(epdf, annot, pageNo);
    MarkNotificationAsModified(epdf, res, AnnotationChange::Add);

    if (typ == AnnotationType::Text) {
        TempStr iconName = GetAnnotationTextIconTemp();
        if (!str::EqI(iconName, "Note")) {
            SetIconName(res, iconName);
        }
    }
    if (typ == AnnotationType::Stamp) {
        const char* iconName = DefaultStampIconName();
        if (!str::EqI(iconName, "Draft")) {
            SetIconName(res, iconName);
        }
    }
    if (col.parsedOk) {
        switch (typ) {
            case AnnotationType::FreeText:
                // do nothing. for free text we set text color via pdf_set_annot_default_appearance
                // and SetColor() sets background color
                break;
            default:
                SetColor(res, col.pdfCol);
                break;
        }
    }
    pdf_drop_annot(ctx, annot);
    return res;
}

Annotation* EngineMupdfCreateAnnotationInRect(EngineBase* engine, int pageNo, RectF rect, AnnotCreateArgs* args) {
    if (rect.dx < 1.f && rect.dy < 1.f) {
        return nullptr;
    }
    PointF pos{rect.x, rect.y};
    Annotation* annot = EngineMupdfCreateAnnotation(engine, pageNo, pos, args);
    if (!annot) {
        return nullptr;
    }
    SetRect(annot, rect);
    return annot;
}

Annotation* EngineMupdfCreateAnnotationInkStrokes(EngineBase* engine, int pageNo, PointF* pts, const int* counts,
                                                  int nstrokes, AnnotCreateArgs* args, float borderWidth) {
    if (!engine || !pts || !counts || nstrokes < 1 || !args) {
        return nullptr;
    }
    Vec<PointF> flat;
    Vec<int> validCounts;
    int src = 0;
    for (int i = 0; i < nstrokes; i++) {
        int n = counts[i];
        if (n < 0) {
            return nullptr;
        }
        if (n >= 2) {
            for (int k = 0; k < n; k++) {
                flat.Append(pts[src + k]);
            }
            validCounts.Append(n);
        }
        src += n;
    }
    if (validCounts.Size() < 1) {
        return nullptr;
    }
    EngineMupdf* epdf = AsEngineMupdf(engine);
    if (!epdf) {
        return nullptr;
    }
    fz_context* ctx = epdf->Ctx();
    ScopedCritSec cs(&epdf->docLock);
    auto pageInfo = epdf->GetFzPageInfo(pageNo, true);
    if (!pageInfo || !pageInfo->page) {
        return nullptr;
    }
    pdf_annot* annot = nullptr;
    {
        fz_try(ctx) {
            auto page = pdf_page_from_fz_page(ctx, pageInfo->page);
            annot = pdf_create_annot(ctx, page, PDF_ANNOT_INK);
            pdf_set_annot_modification_date(ctx, annot, time(nullptr));
            if (pdf_annot_has_author(ctx, annot)) {
                char* defAuthor = gGlobalPrefs->annotations.defaultAuthor;
                if (!str::Eq(defAuthor, "(none)")) {
                    const char* author = getuser();
                    if (!str::IsEmptyOrWhiteSpace(defAuthor)) {
                        author = defAuthor;
                    }
                    pdf_set_annot_author(ctx, annot, author);
                }
            }
            int nFlat = flat.Size();
            fz_point* fzpts = (fz_point*)fz_malloc(ctx, sizeof(fz_point) * (size_t)nFlat);
            for (int i = 0; i < nFlat; i++) {
                fzpts[i].x = flat.at(i).x;
                fzpts[i].y = flat.at(i).y;
            }
            pdf_set_annot_ink_list(ctx, annot, validCounts.Size(), validCounts.LendData(), fzpts);
            fz_free(ctx, fzpts);
            if (borderWidth >= 0) {
                float black[3] = {0, 0, 0};
                pdf_set_annot_color(ctx, annot, 3, black);
                pdf_set_annot_border_width(ctx, annot, borderWidth);
                pdf_set_annot_contents(ctx, annot, "Signature");
            }
            pdf_update_annot(ctx, annot);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            if (annot) {
                pdf_drop_annot(ctx, annot);
                annot = nullptr;
            }
        }
    }
    if (!annot) {
        return nullptr;
    }
    auto res = MakeAnnotationWrapper(epdf, annot, pageNo);
    MarkNotificationAsModified(epdf, res, AnnotationChange::Add);
    if (args->col.parsedOk) {
        SetColor(res, args->col.pdfCol);
    }
    pdf_drop_annot(ctx, annot);
    return res;
}

Annotation* EngineMupdfCreateAnnotationPolyLine(EngineBase* engine, int pageNo, PointF* pts, int count,
                                                AnnotCreateArgs* args) {
    if (!engine || !pts || count < 2 || !args) {
        return nullptr;
    }
    EngineMupdf* epdf = AsEngineMupdf(engine);
    if (!epdf) {
        return nullptr;
    }
    fz_context* ctx = epdf->Ctx();
    ScopedCritSec cs(&epdf->docLock);
    auto pageInfo = epdf->GetFzPageInfo(pageNo, true);
    if (!pageInfo || !pageInfo->page) {
        return nullptr;
    }
    pdf_annot* annot = nullptr;
    fz_point* fzpts = nullptr;
    fz_var(annot);
    fz_var(fzpts);
    fz_try(ctx) {
        auto page = pdf_page_from_fz_page(ctx, pageInfo->page);
        annot = pdf_create_annot(ctx, page, PDF_ANNOT_POLY_LINE);
        pdf_set_annot_modification_date(ctx, annot, time(nullptr));
        if (pdf_annot_has_author(ctx, annot)) {
            char* defAuthor = gGlobalPrefs->annotations.defaultAuthor;
            if (!str::Eq(defAuthor, "(none)")) {
                const char* author = getuser();
                if (!str::IsEmptyOrWhiteSpace(defAuthor)) {
                    author = defAuthor;
                }
                pdf_set_annot_author(ctx, annot, author);
            }
        }
        fzpts = (fz_point*)fz_malloc(ctx, sizeof(fz_point) * (size_t)count);
        for (int i = 0; i < count; i++) {
            fzpts[i].x = pts[i].x;
            fzpts[i].y = pts[i].y;
        }
        pdf_set_annot_vertices(ctx, annot, count, fzpts);
        pdf_update_annot(ctx, annot);
    }
    fz_always(ctx) {
        fz_free(ctx, fzpts);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        if (annot) {
            pdf_drop_annot(ctx, annot);
            annot = nullptr;
        }
    }
    if (!annot) {
        return nullptr;
    }
    auto res = MakeAnnotationWrapper(epdf, annot, pageNo);
    MarkNotificationAsModified(epdf, res, AnnotationChange::Add);
    if (args->col.parsedOk) {
        SetColor(res, args->col.pdfCol);
    }
    pdf_drop_annot(ctx, annot);
    return res;
}

Annotation* EngineMupdfCreateAnnotationInkStroke(EngineBase* engine, int pageNo, PointF* pts, int count,
                                                 AnnotCreateArgs* args) {
    if (!pts || count < 2) {
        return nullptr;
    }
    int strokeCounts[1] = {count};
    return EngineMupdfCreateAnnotationInkStrokes(engine, pageNo, pts, strokeCounts, 1, args, -1.f);
}

Annotation* EngineMupdfCreateAnnotationStampPng(EngineBase* engine, int pageNo, RectF rect, const ByteSlice& png) {
    if (!engine || png.empty() || rect.dx < 1.f || rect.dy < 1.f) {
        return nullptr;
    }
    EngineMupdf* epdf = AsEngineMupdf(engine);
    if (!epdf) {
        return nullptr;
    }
    fz_context* ctx = epdf->Ctx();
    ScopedCritSec cs(&epdf->docLock);
    auto pageInfo = epdf->GetFzPageInfo(pageNo, true);
    if (!pageInfo || !pageInfo->page) {
        return nullptr;
    }
    pdf_annot* annot = nullptr;
    {
        fz_image* img = nullptr;
        fz_buffer* buf = nullptr;
        fz_var(img);
        fz_var(buf);
        fz_try(ctx) {
            auto page = pdf_page_from_fz_page(ctx, pageInfo->page);
            annot = pdf_create_annot(ctx, page, PDF_ANNOT_STAMP);
            pdf_set_annot_modification_date(ctx, annot, time(nullptr));
            if (pdf_annot_has_author(ctx, annot)) {
                char* defAuthor = gGlobalPrefs->annotations.defaultAuthor;
                if (!str::Eq(defAuthor, "(none)")) {
                    const char* author = getuser();
                    if (!str::IsEmptyOrWhiteSpace(defAuthor)) {
                        author = defAuthor;
                    }
                    pdf_set_annot_author(ctx, annot, author);
                }
            }
            fz_rect rc = ToFzRect(rect);
            pdf_set_annot_rect(ctx, annot, rc);
            buf = fz_new_buffer_from_copied_data(ctx, png.data(), png.size());
            img = fz_new_image_from_buffer(ctx, buf);
            pdf_set_annot_stamp_image(ctx, annot, img);
            pdf_set_annot_contents(ctx, annot, "Signature");
            pdf_update_annot(ctx, annot);
        }
        fz_always(ctx) {
            fz_drop_image(ctx, img);
            fz_drop_buffer(ctx, buf);
        }
        fz_catch(ctx) {
            fz_report_error(ctx);
            if (annot) {
                pdf_drop_annot(ctx, annot);
                annot = nullptr;
            }
        }
    }
    if (!annot) {
        return nullptr;
    }
    auto res = MakeAnnotationWrapper(epdf, annot, pageNo);
    MarkNotificationAsModified(epdf, res, AnnotationChange::Add);
    pdf_drop_annot(ctx, annot);
    if (res) {
        res->bounds = rect;
    }
    return res;
}

AnnotationType CmdIdToAnnotationType(int cmdId) {
    // clang-format off
    switch (cmdId) {
        case CmdCreateAnnotText:           return AnnotationType::Text;
        case CmdCreateAnnotLink:           return AnnotationType::Link;
        case CmdCreateAnnotFreeText:       return AnnotationType::FreeText;
        case CmdCreateAnnotLine:           return AnnotationType::Line;
        case CmdCreateAnnotSquareOutline:
        case CmdCreateAnnotSquare:         return AnnotationType::Square;
        case CmdCreateAnnotCircle:         return AnnotationType::Circle;
        case CmdCreateAnnotPolygon:        return AnnotationType::Polygon;
        case CmdCreateAnnotPolyLine:       return AnnotationType::PolyLine;
        case CmdCreateAnnotHighlight:      return AnnotationType::Highlight;
        case CmdCreateAnnotUnderline:      return AnnotationType::Underline;
        case CmdCreateAnnotSquiggly:       return AnnotationType::Squiggly;
        case CmdCreateAnnotStrikeOut:      return AnnotationType::StrikeOut;
        case CmdCreateAnnotRedact:         return AnnotationType::Redact;
        case CmdCreateAnnotStamp:          return AnnotationType::Stamp;
        case CmdCreateAnnotCaret:          return AnnotationType::Caret;
        case CmdCreateAnnotInk:            return AnnotationType::Ink;
        case CmdCreateAnnotPopup:          return AnnotationType::Popup;
        case CmdCreateAnnotFileAttachment: return AnnotationType::FileAttachment;
    }
    // clang-format on
    return AnnotationType::Unknown;
}

enum class PdfSoundEncoding {
    Raw,
    Signed,
    MuLaw,
    ALaw,
    Unknown,
};

static void WriteLE16(u8* p, u16 v) {
    p[0] = (u8)(v & 0xFF);
    p[1] = (u8)((v >> 8) & 0xFF);
}

static void WriteLE32(u8* p, u32 v) {
    p[0] = (u8)(v & 0xFF);
    p[1] = (u8)((v >> 8) & 0xFF);
    p[2] = (u8)((v >> 16) & 0xFF);
    p[3] = (u8)((v >> 24) & 0xFF);
}

static PdfSoundEncoding PdfSoundEncodingFromObj(fz_context* ctx, pdf_obj* enc) {
    if (!enc || !pdf_is_name(ctx, enc)) {
        return PdfSoundEncoding::Raw;
    }
    const char* n = pdf_to_name(ctx, enc);
    if (!n || !*n) {
        return PdfSoundEncoding::Raw;
    }
    if (str::EqI(n, "Raw")) {
        return PdfSoundEncoding::Raw;
    }
    if (str::EqI(n, "Signed")) {
        return PdfSoundEncoding::Signed;
    }
    if (str::EqI(n, "MuLaw")) {
        return PdfSoundEncoding::MuLaw;
    }
    if (str::EqI(n, "ALaw")) {
        return PdfSoundEncoding::ALaw;
    }
    return PdfSoundEncoding::Unknown;
}

static bool PdfSoundLooksLikeWav(const u8* data, size_t size, size_t* offsetOut) {
    if (!data || size < 12) {
        return false;
    }
    if (data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F') {
        if (offsetOut) {
            *offsetOut = 0;
        }
        return true;
    }
    // Acrobat/iText quirk: first stream byte may be padding before "RIFF".
    if (size >= 13 && data[1] == 'R' && data[2] == 'I' && data[3] == 'F' && data[4] == 'F') {
        if (offsetOut) {
            *offsetOut = 1;
        }
        return true;
    }
    return false;
}

static bool PdfSoundLooksLikeMp3(const u8* data, size_t size) {
    if (!data || size < 3) {
        return false;
    }
    if (data[0] == 'I' && data[1] == 'D' && data[2] == '3') {
        return true;
    }
    if (size >= 2 && data[0] == 0xFF && (data[1] & 0xE0) == 0xE0) {
        return true;
    }
    return false;
}

static pdf_obj* PdfResolveSoundObject(fz_context* ctx, pdf_obj* annotObj) {
    if (!annotObj) {
        return nullptr;
    }
    pdf_obj* sound = pdf_dict_get(ctx, annotObj, PDF_NAME(Sound));
    if (sound) {
        return sound;
    }
    auto tryAction = [&](pdf_obj* action) -> pdf_obj* {
        if (!action) {
            return nullptr;
        }
        if (!pdf_name_eq(ctx, pdf_dict_get(ctx, action, PDF_NAME(S)), PDF_NAME(Sound))) {
            return nullptr;
        }
        return pdf_dict_get(ctx, action, PDF_NAME(Sound));
    };
    sound = tryAction(pdf_dict_get(ctx, annotObj, PDF_NAME(A)));
    if (sound) {
        return sound;
    }
    pdf_obj* aa = pdf_dict_get(ctx, annotObj, PDF_NAME(AA));
    if (!aa) {
        return nullptr;
    }
    static const char* kActionKeys[] = {"U", "D", "E", "X"};
    for (const char* key : kActionKeys) {
        sound = tryAction(pdf_dict_gets(ctx, aa, key));
        if (sound) {
            return sound;
        }
    }
    return nullptr;
}

static u8* PdfBuildWavFromPcm(const u8* pcm, size_t pcmSize, int sampleRate, int channels, int bitsPerSample,
                              u16 audioFormat, size_t* outSize) {
    if (!pcm || pcmSize == 0 || sampleRate <= 0 || channels <= 0 || bitsPerSample <= 0 || !outSize) {
        return nullptr;
    }
    u32 blockAlign = (u32)channels * (u32)bitsPerSample / 8;
    u32 byteRate = (u32)sampleRate * blockAlign;
    size_t wavSize = 44 + pcmSize;
    u8* wav = AllocArray<u8>(wavSize);
    if (!wav) {
        return nullptr;
    }
    memcpy(wav, "RIFF", 4);
    WriteLE32(wav + 4, (u32)(wavSize - 8));
    memcpy(wav + 8, "WAVE", 4);
    memcpy(wav + 12, "fmt ", 4);
    WriteLE32(wav + 16, 16);
    WriteLE16(wav + 20, audioFormat);
    WriteLE16(wav + 22, (u16)channels);
    WriteLE32(wav + 24, (u32)sampleRate);
    WriteLE32(wav + 28, byteRate);
    WriteLE16(wav + 32, (u16)blockAlign);
    WriteLE16(wav + 34, (u16)bitsPerSample);
    memcpy(wav + 36, "data", 4);
    WriteLE32(wav + 40, (u32)pcmSize);
    memcpy(wav + 44, pcm, pcmSize);
    *outSize = wavSize;
    return wav;
}

static u8* PdfSoundPcmToWav(fz_context* ctx, const u8* pcm, size_t pcmSize, pdf_obj* sound, size_t* outSize) {
    int sampleRate = pdf_dict_get_int(ctx, sound, PDF_NAME(R));
    if (sampleRate <= 0) {
        return nullptr;
    }
    int channels = pdf_dict_get(ctx, sound, PDF_NAME(C)) ? pdf_dict_get_int(ctx, sound, PDF_NAME(C)) : 1;
    if (channels <= 0) {
        channels = 1;
    }
    int bits = pdf_dict_get(ctx, sound, PDF_NAME(B)) ? pdf_dict_get_int(ctx, sound, PDF_NAME(B)) : 8;
    if (bits <= 0) {
        bits = 8;
    }
    PdfSoundEncoding enc = PdfSoundEncodingFromObj(ctx, pdf_dict_get(ctx, sound, PDF_NAME(E)));

    u16 audioFormat = 1;
    const u8* src = pcm;
    u8* swapped = nullptr;
    if (enc == PdfSoundEncoding::MuLaw) {
        audioFormat = 7;
        bits = 8;
    } else if (enc == PdfSoundEncoding::ALaw) {
        audioFormat = 6;
        bits = 8;
    } else if (enc == PdfSoundEncoding::Signed && bits == 16) {
        swapped = AllocArray<u8>(pcmSize);
        if (!swapped) {
            return nullptr;
        }
        for (size_t i = 0; i + 1 < pcmSize; i += 2) {
            swapped[i] = pcm[i + 1];
            swapped[i + 1] = pcm[i];
        }
        src = swapped;
    } else if (enc == PdfSoundEncoding::Unknown) {
        free(swapped);
        return nullptr;
    }

    u8* wav = PdfBuildWavFromPcm(src, pcmSize, sampleRate, channels, bits, audioFormat, outSize);
    free(swapped);
    return wav;
}

static bool CopySoundAnnotationAudio(fz_context* ctx, Annotation* annot, u8** dataOut, size_t* sizeOut) {
    pdf_annot* pdfannot = annot->pdfannot;
    pdf_obj* annotObj = pdf_annot_obj(ctx, pdfannot);
    pdf_obj* sound = PdfResolveSoundObject(ctx, annotObj);
    if (!sound) {
        return false;
    }

    fz_buffer* buf = nullptr;
    fz_var(buf);
    fz_try(ctx) {
        buf = pdf_load_stream(ctx, sound);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        return false;
    }
    if (!buf) {
        return false;
    }

    unsigned char* data = nullptr;
    size_t size = fz_buffer_storage(ctx, buf, &data);
    if (!data || size == 0) {
        fz_drop_buffer(ctx, buf);
        return false;
    }

    size_t offset = 0;
    if (PdfSoundLooksLikeWav(data, size, &offset)) {
        size_t playSize = size - offset;
        u8* owned = AllocArray<u8>(playSize);
        if (!owned) {
            fz_drop_buffer(ctx, buf);
            return false;
        }
        memcpy(owned, data + offset, playSize);
        fz_drop_buffer(ctx, buf);
        *dataOut = owned;
        *sizeOut = playSize;
        return true;
    }
    if (PdfSoundLooksLikeMp3(data, size)) {
        u8* owned = AllocArray<u8>(size);
        if (!owned) {
            fz_drop_buffer(ctx, buf);
            return false;
        }
        memcpy(owned, data, size);
        fz_drop_buffer(ctx, buf);
        *dataOut = owned;
        *sizeOut = size;
        return true;
    }

    size_t wavSize = 0;
    u8* wav = PdfSoundPcmToWav(ctx, data, size, sound, &wavSize);
    fz_drop_buffer(ctx, buf);
    if (!wav) {
        return false;
    }
    *dataOut = wav;
    *sizeOut = wavSize;
    return true;
}

static bool PdfFilenameExtIsVideo(const char* ext) {
    if (!ext || !*ext) {
        return false;
    }
    return str::EqI(ext, ".mp4") || str::EqI(ext, ".mov") || str::EqI(ext, ".avi") || str::EqI(ext, ".webm") ||
           str::EqI(ext, ".m4v");
}

static bool PdfFilenameExtIsNonAudioMedia(const char* ext) {
    if (!ext || !*ext) {
        return false;
    }
    return str::EqI(ext, ".swf") || PdfFilenameExtIsVideo(ext);
}

static const char* PdfAudioExtWithoutDot(TempStr ext) {
    if (!ext || !*ext) {
        return nullptr;
    }
    return ext[0] == '.' ? ext + 1 : ext;
}

static const char* PdfGuessAudioExtFromBytes(const u8* data, size_t size) {
    size_t off = 0;
    if (PdfSoundLooksLikeWav(data, size, &off)) {
        return "wav";
    }
    if (PdfSoundLooksLikeMp3(data, size)) {
        return "mp3";
    }
    if (size >= 4 && data[0] == 'f' && data[1] == 'L' && data[2] == 'a' && data[3] == 'C') {
        return "flac";
    }
    if (size >= 4 && data[0] == 0x4F && data[1] == 0x67 && data[2] == 0x67 && data[3] == 0x53) {
        return "ogg";
    }
    if (size >= 12 && data[4] == 'f' && data[5] == 't' && data[6] == 'y' && data[7] == 'p') {
        return "m4a";
    }
    return nullptr;
}

struct PdfEmbeddedAudioFindCtx {
    fz_context* ctx = nullptr;
    u8* data = nullptr;
    size_t size = 0;
    char* ext = nullptr;
    const char* preferredFilename = nullptr;
    bool requirePreferred = false;
};

static bool PdfEmbeddedFilenameMatchesPreferred(const char* filename, const char* preferred) {
    if (!preferred || !*preferred) {
        return true;
    }
    if (!filename || !*filename) {
        return false;
    }
    if (str::EqI(filename, preferred)) {
        return true;
    }
    TempStr baseName = path::GetBaseNameTemp(filename);
    return str::EqI(baseName, preferred);
}

static void PdfTryLoadEmbeddedAudioFilespec(PdfEmbeddedAudioFindCtx* fc, pdf_obj* fs) {
    if (!fc || fc->data || !fc->ctx || !fs || !pdf_is_embedded_file(fc->ctx, fs)) {
        return;
    }
    pdf_filespec_params params{};
    pdf_get_filespec_params(fc->ctx, fs, &params);
    if (fc->requirePreferred && !PdfEmbeddedFilenameMatchesPreferred(params.filename, fc->preferredFilename)) {
        return;
    }
    TempStr fileExt = path::GetExtTemp(params.filename);
    if (PdfFilenameExtIsNonAudioMedia(fileExt)) {
        return;
    }

    fz_buffer* buf = nullptr;
    fz_var(buf);
    fz_try(fc->ctx) {
        buf = pdf_load_embedded_file_contents(fc->ctx, fs);
        if (!buf) {
            fz_throw(fc->ctx, FZ_ERROR_GENERIC, "empty embedded file");
        }
        unsigned char* bytes = nullptr;
        size_t len = fz_buffer_storage(fc->ctx, buf, &bytes);
        if (!bytes || len == 0) {
            fz_throw(fc->ctx, FZ_ERROR_GENERIC, "empty embedded stream");
        }
        const char* playExt = PdfAudioExtWithoutDot(fileExt);
        if (!playExt) {
            playExt = PdfGuessAudioExtFromBytes(bytes, len);
        }
        if (!playExt) {
            fz_throw(fc->ctx, FZ_ERROR_GENERIC, "unknown embedded audio format");
        }
        u8* owned = AllocArray<u8>(len);
        if (!owned) {
            fz_throw(fc->ctx, FZ_ERROR_GENERIC, "alloc failed");
        }
        memcpy(owned, bytes, len);
        fc->data = owned;
        fc->size = len;
        fc->ext = str::Dup(playExt);
    }
    fz_always(fc->ctx) {
        fz_drop_buffer(fc->ctx, buf);
    }
    fz_catch(fc->ctx) {
        fz_report_error(fc->ctx);
    }
}

static void PdfWalkNameTreeNode(fz_context* ctx, pdf_obj* node, PdfEmbeddedAudioFindCtx* fc) {
    if (!node || fc->data) {
        return;
    }
    pdf_obj* names = pdf_dict_get(ctx, node, PDF_NAME(Names));
    if (names) {
        int n = pdf_array_len(ctx, names);
        for (int i = 1; i < n; i += 2) {
            PdfTryLoadEmbeddedAudioFilespec(fc, pdf_array_get(ctx, names, i));
            if (fc->data) {
                return;
            }
        }
    }
    pdf_obj* kids = pdf_dict_get(ctx, node, PDF_NAME(Kids));
    if (kids) {
        int n = pdf_array_len(ctx, kids);
        for (int i = 0; i < n; i++) {
            PdfWalkNameTreeNode(ctx, pdf_array_get(ctx, kids, i), fc);
            if (fc->data) {
                return;
            }
        }
    }
}

static char* PdfRichMediaPreferredAudioFilename(fz_context* ctx, pdf_obj* annotObj) {
    pdf_obj* settings = pdf_dict_gets(ctx, annotObj, "RichMediaSettings");
    if (!settings) {
        return nullptr;
    }
    pdf_obj* activation = pdf_dict_gets(ctx, settings, "Activation");
    if (!activation) {
        return nullptr;
    }
    pdf_obj* config = pdf_dict_gets(ctx, activation, "Configuration");
    if (!config) {
        return nullptr;
    }
    pdf_obj* instances = pdf_dict_gets(ctx, config, "Instances");
    if (!instances || pdf_array_len(ctx, instances) == 0) {
        return nullptr;
    }
    pdf_obj* instance = pdf_array_get(ctx, instances, 0);
    if (!instance) {
        return nullptr;
    }
    pdf_obj* params = pdf_dict_gets(ctx, instance, "Params");
    if (!params) {
        return nullptr;
    }
    pdf_obj* flashVars = pdf_dict_gets(ctx, params, "FlashVars");
    if (!flashVars) {
        return nullptr;
    }
    const char* fv = pdf_to_text_string(ctx, flashVars);
    if (!fv) {
        return nullptr;
    }
    const char* source = str::Find(fv, "source=");
    if (!source) {
        source = str::Find(fv, "Source=");
    }
    if (!source) {
        return nullptr;
    }
    source += 7;
    size_t len = 0;
    while (source[len] && source[len] != '&') {
        len++;
    }
    if (len == 0) {
        return nullptr;
    }
    return str::Dup(source, len);
}

static bool CopyRichMediaAnnotationAudio(fz_context* ctx, pdf_obj* annotObj, u8** dataOut, size_t* sizeOut) {
    pdf_obj* content = pdf_dict_gets(ctx, annotObj, "RichMediaContent");
    if (!content) {
        return false;
    }
    pdf_obj* assets = pdf_dict_gets(ctx, content, "Assets");
    if (!assets) {
        return false;
    }
    char* preferred = PdfRichMediaPreferredAudioFilename(ctx, annotObj);
    PdfEmbeddedAudioFindCtx fc{};
    fc.ctx = ctx;
    fc.preferredFilename = preferred;
    fc.requirePreferred = preferred != nullptr;
    PdfWalkNameTreeNode(ctx, assets, &fc);
    if (!fc.data && preferred) {
        fc.requirePreferred = false;
        PdfWalkNameTreeNode(ctx, assets, &fc);
    }
    str::Free(preferred);
    if (!fc.data) {
        return false;
    }
    *dataOut = fc.data;
    *sizeOut = fc.size;
    str::Free(fc.ext);
    return true;
}

static bool PdfObjNameEquals(fz_context* ctx, pdf_obj* obj, const char* name) {
    return obj && pdf_is_name(ctx, obj) && str::Eq(pdf_to_name(ctx, obj), name);
}

static pdf_obj* PdfScreenRenditionFromAction(fz_context* ctx, pdf_obj* action) {
    if (!action) {
        return nullptr;
    }
    if (pdf_is_array(ctx, action)) {
        int n = pdf_array_len(ctx, action);
        for (int i = 0; i < n; i++) {
            pdf_obj* one = pdf_array_get(ctx, action, i);
            if (!PdfObjNameEquals(ctx, pdf_dict_get(ctx, one, PDF_NAME(S)), "Rendition")) {
                continue;
            }
            pdf_obj* r = pdf_dict_get(ctx, one, PDF_NAME(R));
            if (pdf_is_array(ctx, r)) {
                r = pdf_array_get(ctx, r, 0);
            }
            if (r) {
                return r;
            }
        }
        return nullptr;
    }
    if (!PdfObjNameEquals(ctx, pdf_dict_get(ctx, action, PDF_NAME(S)), "Rendition")) {
        return nullptr;
    }
    pdf_obj* r = pdf_dict_get(ctx, action, PDF_NAME(R));
    if (pdf_is_array(ctx, r)) {
        r = pdf_array_get(ctx, r, 0);
    }
    return r;
}

// Screen annotations often put the media rendition on an /A action
// (/S /Rendition /R <<...>>) rather than on the annotation itself.
static pdf_obj* PdfScreenResolveRendition(fz_context* ctx, pdf_obj* annotObj) {
    pdf_obj* rendition = pdf_dict_get(ctx, annotObj, PDF_NAME(R));
    if (pdf_is_array(ctx, rendition)) {
        rendition = pdf_array_get(ctx, rendition, 0);
    }
    if (rendition) {
        return rendition;
    }

    rendition = PdfScreenRenditionFromAction(ctx, pdf_dict_get(ctx, annotObj, PDF_NAME(A)));
    if (rendition) {
        return rendition;
    }

    // Additional actions (e.g. /AA /U for mouse-up)
    pdf_obj* aa = pdf_dict_get(ctx, annotObj, PDF_NAME(AA));
    if (!aa) {
        return nullptr;
    }
    const char* keys[] = {"U", "D", "E", "X", "Fo", "Bl", "PO", "PC", "PV", "PI"};
    for (const char* key : keys) {
        rendition = PdfScreenRenditionFromAction(ctx, pdf_dict_gets(ctx, aa, key));
        if (rendition) {
            return rendition;
        }
    }
    return nullptr;
}

// Media Rendition (/S /MR) -> Media Clip Data (/S /MCD) -> /D filespec
static pdf_obj* PdfScreenResolveFilespec(fz_context* ctx, pdf_obj* annotObj) {
    pdf_obj* rendition = PdfScreenResolveRendition(ctx, annotObj);
    if (!rendition) {
        return nullptr;
    }

    pdf_obj* clip = pdf_dict_get(ctx, rendition, PDF_NAME(C));
    if (clip) {
        // Media Clip Data: the embedded file is in /D
        pdf_obj* data = pdf_dict_get(ctx, clip, PDF_NAME(D));
        if (data && pdf_is_embedded_file(ctx, data)) {
            return data;
        }
        if (pdf_is_embedded_file(ctx, clip)) {
            return clip;
        }
        if (data) {
            return data;
        }
        return clip;
    }
    return pdf_dict_get(ctx, rendition, PDF_NAME(D));
}

static bool CopyScreenAnnotationAudio(fz_context* ctx, pdf_obj* annotObj, u8** dataOut, size_t* sizeOut) {
    pdf_obj* fs = PdfScreenResolveFilespec(ctx, annotObj);
    if (!fs) {
        return false;
    }
    PdfEmbeddedAudioFindCtx fc{};
    fc.ctx = ctx;
    PdfTryLoadEmbeddedAudioFilespec(&fc, fs);
    if (!fc.data) {
        return false;
    }
    *dataOut = fc.data;
    *sizeOut = fc.size;
    str::Free(fc.ext);
    return true;
}

bool AnnotationSupportsMediaPlayback(AnnotationType tp) {
    return tp == AnnotationType::Sound || tp == AnnotationType::RichMedia || tp == AnnotationType::Screen;
}

static u64 PdfMediaPlayToken(EngineMupdf* engine, int objNum) {
    return ((u64)(uintptr_t)engine) ^ (((u64)(u32)objNum << 1) | 1ull);
}

u64 AnnotationEmbeddedAudioToken(Annotation* annot) {
    if (!annot || !annot->pdfannot || !annot->engine) {
        return 0;
    }
    EngineMupdf* engine = annot->engine;
    fz_context* ctx = engine->Ctx();
    if (!ctx) {
        return 0;
    }
    int objNum = 0;
    ScopedCritSec cs(&engine->docLock);
    fz_try(ctx) {
        objNum = pdf_to_num(ctx, pdf_annot_obj(ctx, annot->pdfannot));
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        return 0;
    }
    if (objNum <= 0) {
        return 0;
    }
    return PdfMediaPlayToken(engine, objNum);
}

bool AnnotationCopyEmbeddedAudio(Annotation* annot, u8** dataOut, size_t* sizeOut) {
    if (!annot || !dataOut || !sizeOut || !annot->pdfannot || !annot->engine) {
        return false;
    }
    *dataOut = nullptr;
    *sizeOut = 0;
    if (!AnnotationSupportsMediaPlayback(annot->type)) {
        return false;
    }
    EngineMupdf* engine = annot->engine;
    fz_context* ctx = engine->Ctx();
    if (!ctx || !engine->pdfdoc) {
        return false;
    }
    bool ok = false;
    ScopedCritSec cs(&engine->docLock);
    fz_try(ctx) {
        pdf_obj* annotObj = pdf_annot_obj(ctx, annot->pdfannot);
        switch (annot->type) {
            case AnnotationType::Sound:
                ok = CopySoundAnnotationAudio(ctx, annot, dataOut, sizeOut);
                break;
            case AnnotationType::RichMedia:
                ok = CopyRichMediaAnnotationAudio(ctx, annotObj, dataOut, sizeOut);
                break;
            case AnnotationType::Screen:
                ok = CopyScreenAnnotationAudio(ctx, annotObj, dataOut, sizeOut);
                break;
            default:
                break;
        }
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        ok = false;
    }
    if (!ok) {
        free(*dataOut);
        *dataOut = nullptr;
        *sizeOut = 0;
    }
    return ok && *dataOut != nullptr && *sizeOut > 0;
}

bool PlaySoundAnnotation(Annotation* annot) {
    if (!annot || !AnnotationSupportsMediaPlayback(annot->type)) {
        return false;
    }
    u64 token = AnnotationEmbeddedAudioToken(annot);
    if (token != 0 && LookupAudioIsPlaying() && LookupAudioPlayToken() == token) {
        LookupAudioStop();
        return true;
    }
    u8* data = nullptr;
    size_t size = 0;
    if (!AnnotationCopyEmbeddedAudio(annot, &data, &size)) {
        return false;
    }
    return PdfPageAudioPlayClip(annot, data, size);
}
