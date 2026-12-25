/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

#include "utils/BaseUtil.h"
#include "utils/GdiPlusUtil.h"
#include "utils/HtmlParserLookup.h"
#include "utils/CssParser.h"
#include "utils/HtmlPullParser.h"
#include "mui/Mui.h"
#include "utils/Timer.h"

#include "EbookBase.h"
#include "EbookTypography.h"
#include "EbookFontConfig.h"
#include "FzImgReader.h"
#include "PdfDarkMode.h"

#include "HtmlFormatter.h"

#include "utils/Log.h"

// Reader AZW3/MOBI draws with the same unhinted grayscale MuPDF uses for TXT.
// The shared measure Graphics must use that hint too, or advances and glyphs disagree.
static void SetFormatterTextGraphics(Graphics* gfx, mui::TextRenderMethod method) {
    if (!gfx) {
        return;
    }
    if (method == mui::TextRenderMethod::GdiplusTypographic) {
        gfx->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        gfx->SetTextContrast(2);
    } else {
        gfx->SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    }
}

static bool HasLatinLetters(const WCHAR* s, size_t len) {
    for (size_t i = 0; i < len; i++) {
        WCHAR c = s[i];
        if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z')) {
            return true;
        }
    }
    return false;
}

static bool IsPureLatinRun(const WCHAR* s, size_t len) {
    if (!HasLatinLetters(s, len)) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        WCHAR c = s[i];
        if ((c >= 0x2E80 && c <= 0xA4CF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF)) {
            return false;
        }
    }
    return true;
}

// MeasureTextQuick shrinks Latin width; pure-Latin runs are drawn with DrawString
// (natural width). Expand bbox only for those runs so the next element is not placed too early.
static void ExpandBboxForPureLatinDraw(Graphics* g, mui::CachedFont* font, mui::TextRenderMethod method, const WCHAR* s,
                                       size_t len, RectF& bbox) {
    if (method != mui::TextRenderMethod::GdiplusQuick && method != mui::TextRenderMethod::Gdiplus) {
        return;
    }
    if (!IsPureLatinRun(s, len)) {
        return;
    }
    float stdDx = MeasureTextStandard(g, font->font, s, (int)len).dx;
    if (stdDx > bbox.dx) {
        bbox.dx = stdDx;
    }
}

/*
Given size of a page, we format html into a set of pages. We handle only a small
subset of html commonly present in ebooks.

Formatting is a delayed affair, divided into 2 stages.

1. We gather elements and their sizes for the current line. When we detect that
adding another element would overflow current line, we position elements in
current line (stage 2) and start a new line. When we detect that adding a new
line would overflow current page, we start a new page.

2. When we position elements in current line, we calculate their x/y positions.

Delaying this calculation until we have all elements of the line is necessary
to implement e.g. justification. It's also simpler to have formatting logic in
2 simpler phases than a single, more complicated step. We still need to make sure
that both stages use the same logic for determining line/page overflow, otherwise
elements will be drawn outside page bounds. This shouldn't be hard because only
stage 1 calculates the sizes of elements.
*/

/*
TODO: Instead of inserting explicit SetFont, StartLink, etc. instructions
at the beginning of every page, DrawHtmlPage could always start with
that page's nextPageStyle.font, etc.
The information that we need to remember:
* font name (if different from default font name, nullptr otherwise)
* font size scale i.e. 1.f means "default font size". This is to allow the user to change
  default font size and allow us to relayout from arbitrary page
* font style (bold/italic etc.)
* a link url if we're carrying over a text for a link (nullptr if no link)
* text color (when/if we support changing text color)
* more ?

TODO: fix http://code.google.com/p/sumatrapdf/issues/detail?id=2183

TODO: HtmlFormatter could be split into DrawInstrBuilder which knows pageDx, pageDy
and generates DrawInstr and splits them into pages and a better named class that
does the parsing of the document builds pages by invoking methods on DrawInstrBuilders.

TODO: support <figure> and <figcaption> as e.g in http://ebookarchitects.com/files/BookOfTexas.mobi

TODO: instead of generating list of DrawInstr objects, we could add neccessary
support to mui and use list of Control objects instead (especially if we slim down
Control objects further to make allocating hundreds of them cheaper or introduce some
other base element(s) with less functionality and less overhead).
*/

bool ValidReparseIdx(ptrdiff_t idx, HtmlPullParser* parser) {
    return !((idx < 0) || (idx > (int)parser->Len()));
}

DrawInstr DrawInstr::Str(const char* s, size_t len, RectF bbox, bool rtl) {
    DrawInstr di(rtl ? DrawInstrType::RtlString : DrawInstrType::String, bbox);
    di.str.s = s;
    di.str.len = len;
    return di;
}

DrawInstr DrawInstr::SetFont(mui::CachedFont* font) {
    DrawInstr di(DrawInstrType::SetFont);
    di.font = font;
    return di;
}

DrawInstr DrawInstr::FixedSpace(float dx) {
    DrawInstr di(DrawInstrType::FixedSpace);
    di.bbox.dx = dx;
    return di;
}

DrawInstr DrawInstr::Image(const ByteSlice& img, RectF bbox) {
    DrawInstr di(DrawInstrType::Image);
    di.str.s = (const char*)img.data();
    di.str.len = img.size();
    di.bbox = bbox;
    return di;
}

DrawInstr DrawInstr::LinkStart(const char* s, size_t len) {
    DrawInstr di(DrawInstrType::LinkStart);
    di.str.s = s;
    di.str.len = len;
    return di;
}

DrawInstr DrawInstr::Anchor(const char* s, size_t len, RectF bbox) {
    DrawInstr di(DrawInstrType::Anchor);
    di.str.s = s;
    di.str.len = len;
    di.bbox = bbox;
    return di;
}

static bool FontNameBytesHaveCjk(const char* name, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if ((unsigned char)name[i] >= 0x80) {
            return true;
        }
    }
    return false;
}

static bool IsMonospaceFontName(const char* name, size_t len) {
    return str::EqN(name, "Courier", len) || str::EqN(name, "Consolas", len) || str::EqN(name, "monospace", len);
}

static bool IsPublisherFace(const WCHAR* face) {
    return face && (str::EqI(face, L"KaiTi") || str::EqI(face, L"SimHei") || str::EqI(face, L"FangSong") ||
                    str::EqI(face, L"Microsoft YaHei"));
}

static bool IsCjkSansFaceW(const WCHAR* face) {
    if (!face) {
        return false;
    }
    if (str::EqI(face, L"SimHei") || str::EqI(face, L"Microsoft YaHei") || str::EqI(face, L"DengXian") ||
        str::EqI(face, L"Microsoft JhengHei") || str::EqI(face, L"PingFang SC") || str::EqI(face, L"STHeiti") ||
        str::EqI(face, L"黑体") || str::EqI(face, L"微软雅黑")) {
        return true;
    }
    return str::Find(face, L"黑") || str::Find(face, L"黒") || str::Find(face, L"YaHei") || str::Find(face, L"QiHei") ||
           str::Find(face, L"Heiti");
}

static const WCHAR* KindleFontAlias(const char* name, size_t len) {
    static const struct {
        const char* alias;
        const WCHAR* face;
    } aliases[] = {{"STKai", L"KaiTi"},
                   {"MKai PRC", L"KaiTi"},
                   {"Kai", L"KaiTi"},
                   {"KaiTi", L"KaiTi"},
                   {"Kaiti SC", L"KaiTi"},
                   {"KaiTi_GB2312", L"KaiTi"},
                   {"楷体", L"KaiTi"},
                   {"华文楷体", L"KaiTi"},
                   {"MYing Hei S", L"SimHei"},
                   {"Hei", L"SimHei"},
                   {"SimHei", L"SimHei"},
                   {"STHeiti", L"SimHei"},
                   {"黑体", L"SimHei"},
                   {"Microsoft YaHei", L"Microsoft YaHei"},
                   {"微软雅黑", L"Microsoft YaHei"},
                   {"FangSong", L"FangSong"},
                   {"STFangsong", L"FangSong"},
                   {"FangSong_GB2312", L"FangSong"},
                   {"仿宋", L"FangSong"}};
    for (auto& a : aliases) {
        if (str::EqNIx(name, len, a.alias)) return a.face;
    }
    return nullptr;
}

// MOBI/CJK ebooks often specify Times New Roman etc. in HTML; map those to the reader Latin font.
static const WCHAR* ResolveReaderFontFaceW(const WCHAR* fontName, bool cjkTypography, bool mobiReaderStyle,
                                           bool keepBookFace) {
    // Headings keep the face the book named. The override switch only replaces body text.
    if (keepBookFace && fontName) {
        return fontName;
    }
    if (!fontName || (!cjkTypography && !mobiReaderStyle)) {
        return fontName;
    }
    if (mobiReaderStyle && !EbookOverridesBookFont() && IsPublisherFace(fontName)) {
        return fontName;
    }
    if (str::EqI(fontName, GetEbookCjkFontFamilyW()) || str::EqI(fontName, GetEbookLatinFontFamilyW())) {
        return fontName;
    }
    if (str::EqI(fontName, L"Courier New") || str::EqI(fontName, L"Consolas")) {
        if (mobiReaderStyle && cjkTypography) {
            return GetEbookLatinFontFamilyW();
        }
        return fontName;
    }
    TempStr utf8 = ToUtf8Temp(fontName);
    if (!utf8) {
        return fontName;
    }
    size_t len = str::Len(utf8);
    if (IsMonospaceFontName(utf8, len)) {
        if (mobiReaderStyle && cjkTypography) {
            return GetEbookLatinFontFamilyW();
        }
        return fontName;
    }
    if (FontNameBytesHaveCjk(utf8, len) || IsEbookCjkFontRequestW(fontName)) {
        return GetEbookCjkFontFamilyW();
    }
    return GetEbookLatinFontFamilyW();
}

static bool IsReaderLatinFontFaceW(const WCHAR* face) {
    return face && str::EqI(face, GetEbookLatinFontFamilyW());
}

static TempWStr MapGenericFontFamily(const char* name, size_t len, EbookTypographyKind kind, bool mobiReaderStyle) {
    bool cjkPrimary = kind == EbookTypographyKind::Cjk || kind == EbookTypographyKind::Bilingual;
    const WCHAR* cjkFont = GetEbookCjkFontFamilyW();
    const WCHAR* latinFont = GetEbookLatinFontFamilyW();

    if (str::EqN(name, "SimSun", len) || str::EqN(name, "NSimSun", len) ||
        str::EqN(name, "\xe5\xae\x8b\xe4\xbd\x93", len) || str::EqN(name, "STSong", len) ||
        str::EqN(name, "STSongti", len) || str::EqN(name, "Songti SC", len) || str::EqN(name, "Songti TC", len)) {
        return (TempWStr)cjkFont;
    }
    if (str::EqN(name, "serif", len)) {
        if (kind == EbookTypographyKind::Bilingual) {
            return (TempWStr)latinFont;
        }
        return cjkPrimary ? (TempWStr)cjkFont : (TempWStr)latinFont;
    }
    if (str::EqN(name, "Literata", len) || str::EqN(name, GetEbookLatinFontFamily(), len)) {
        return (TempWStr)latinFont;
    }
    if (str::EqN(name, GetEbookCjkFontFamily(), len) || str::EqN(name, "Source Han Serif SC", len) ||
        str::EqN(name, "\xe6\x80\x9d\xe6\xba\x90\xe5\xae\x8b\xe4\xbd\x93", len)) {
        return (TempWStr)cjkFont;
    }
    if (str::EqN(name, "sans-serif", len)) {
        if (kind == EbookTypographyKind::Bilingual) {
            return (TempWStr)latinFont;
        }
        return cjkPrimary ? (TempWStr)cjkFont : (TempWStr)latinFont;
    }
    if (str::EqN(name, "monospace", len)) {
        return (TempWStr)L"Courier New";
    }
    if (str::EqN(name, "Microsoft YaHei", len) ||
        str::EqN(name, "\xe5\xbe\xae\xe8\xbd\xaf\xe9\x9b\x85\xe9\xbb\x91", len)) {
        return (TempWStr)L"Microsoft YaHei";
    }
    if (str::EqN(name, "SimHei", len) || str::EqN(name, "\xe9\xbb\x91\xe4\xbd\x93", len)) {
        return (TempWStr)L"SimHei";
    }
    if (cjkPrimary || mobiReaderStyle) {
        if (FontNameBytesHaveCjk(name, len)) {
            return (TempWStr)cjkFont;
        }
        if (!IsMonospaceFontName(name, len)) {
            return (TempWStr)latinFont;
        }
    }
    return ToWStrTemp(name, len);
}

static TempWStr ParseFirstFontFamily(const char* s, size_t len, EbookTypographyKind kind, bool mobiReaderStyle,
                                     StyleRule& rule) {
    const char* end = s + len;
    const char* cur = s;
    const char* first = nullptr;
    size_t firstLen = 0;
    while (cur < end) {
        while (cur < end && (*cur == ',' || str::IsWs(*cur))) {
            cur++;
        }
        if (cur >= end) {
            break;
        }

        const char* nameStart = cur;
        const char* nameEnd = cur;
        if (*cur == '"' || *cur == '\'') {
            char quote = *cur++;
            nameStart = cur;
            while (cur < end && *cur != quote) {
                cur++;
            }
            nameEnd = cur;
            if (cur < end) {
                cur++;
            }
        } else {
            while (cur < end && *cur != ',') {
                cur++;
            }
            nameEnd = cur;
        }

        size_t nameLen = nameEnd - nameStart;
        while (nameLen > 0 && str::IsWs(nameStart[nameLen - 1])) {
            nameLen--;
        }
        while (nameLen > 0 && str::IsWs(*nameStart)) {
            nameStart++;
            nameLen--;
        }
        if (nameLen > 0) {
            if (!first) {
                first = nameStart;
                firstLen = nameLen;
                str::BufSet(rule.cssFamily, dimof(rule.cssFamily), ToWStrTemp(first, firstLen));
            }
            if (!mobiReaderStyle || kind == EbookTypographyKind::Latin) break;
            if (auto face = KindleFontAlias(nameStart, nameLen)) return (TempWStr)face;
            if (str::EqNIx(nameStart, nameLen, "serif"))
                return MapGenericFontFamily(nameStart, nameLen, kind, mobiReaderStyle);
            if (str::EqNIx(nameStart, nameLen, "Song") || str::EqNIx(nameStart, nameLen, "STSong") ||
                str::EqNIx(nameStart, nameLen, "SimSun") || str::EqNIx(nameStart, nameLen, "宋体"))
                return (TempWStr)GetEbookCjkFontFamilyW();
            if (str::EqNIx(nameStart, nameLen, "sans-serif")) return (TempWStr)L"Microsoft YaHei";
        }
    }
    return first ? MapGenericFontFamily(first, firstLen, kind, mobiReaderStyle) : nullptr;
}

// Readest absolute keywords, as a fraction of the reader size (1 = body).
static bool ReadestFontSizeKeyword(const char* s, size_t len, float* rem) {
    if (str::EqNIx(s, len, "xx-small")) {
        *rem = 0.6f;
    } else if (str::EqNIx(s, len, "x-small")) {
        *rem = 0.75f;
    } else if (str::EqNIx(s, len, "small")) {
        *rem = 0.875f;
    } else if (str::EqNIx(s, len, "medium")) {
        *rem = 1.f;
    } else if (str::EqNIx(s, len, "large")) {
        *rem = 1.2f;
    } else if (str::EqNIx(s, len, "x-large")) {
        *rem = 1.5f;
    } else if (str::EqNIx(s, len, "xx-large")) {
        *rem = 2.f;
    } else if (str::EqNIx(s, len, "xxx-large")) {
        *rem = 3.f;
    } else {
        return false;
    }
    return true;
}

// parses size in the form "1em", "3pt" or "15px"
static void ParseSizeWithUnit(const char* s, size_t len, float* size, StyleRule::Unit* unit) {
    if (str::Parse(s, len, "%fem", size)) {
        *unit = StyleRule::em;
    } else if (str::Parse(s, len, "%fin", size)) {
        *unit = StyleRule::pt;
        *size *= 72; // 1 inch is 72 points
    } else if (str::Parse(s, len, "%fpt", size)) {
        *unit = StyleRule::pt;
    } else if (str::Parse(s, len, "%fpx", size)) {
        *unit = StyleRule::px;
    } else {
        *unit = StyleRule::inherit;
    }
}

StyleRule StyleRule::Parse(CssPullParser* parser, EbookTypographyKind kind, bool mobiReaderStyle) {
    StyleRule rule;
    const CssProperty* prop;
    while ((prop = parser->NextProperty()) != nullptr) {
        switch (prop->type) {
            case Css_Page_Break_Before:
            case Css_Page_Break_After: {
                bool force = str::EqNIx(prop->s, prop->sLen, "always");
                if (prop->type == Css_Page_Break_Before)
                    rule.breakBefore = force;
                else
                    rule.breakAfter = force;
                break;
            }
            case Css_Border_Top:
            case Css_Border_Bottom: {
                if (!mobiReaderStyle) break;
                HeadingBorder b{};
                b.color = 0xffaaaaaa;
                size_t pos = 0;
                while (pos < prop->sLen) {
                    while (pos < prop->sLen && str::IsWs(prop->s[pos])) pos++;
                    size_t start = pos;
                    while (pos < prop->sLen && !str::IsWs(prop->s[pos])) pos++;
                    size_t len = pos - start;
                    const char* token = prop->s + start;
                    float width = 0;
                    if (!len) break;
                    if (str::EqNIx(token, len, "dashed"))
                        b.dashed = true;
                    else if (str::Parse(token, len, "%fpx%$", &width) && width > 0 && width <= 12)
                        b.width = width;
                    else if (len == 7 && token[0] == '#')
                        b.color = 0xff000000 | (u32)strtoul(str::DupTemp(token + 1, 6), nullptr, 16);
                }
                if (prop->type == Css_Border_Top)
                    rule.borderTop = b;
                else
                    rule.borderBottom = b;
                break;
            }
            case Css_Padding:
            case Css_Padding_Top:
            case Css_Padding_Bottom:
            case Css_Margin:
            case Css_Margin_Top:
            case Css_Margin_Bottom: {
                if (!mobiReaderStyle) break;
                // Only vertical heading margins are used. Keep unsupported units at their defaults.
                float values[4] = {-1, -1, -1, -1};
                int n = 0;
                size_t pos = 0;
                while (pos < prop->sLen && n < 4) {
                    while (pos < prop->sLen && str::IsWs(prop->s[pos])) pos++;
                    size_t start = pos;
                    while (pos < prop->sLen && !str::IsWs(prop->s[pos])) pos++;
                    if (pos == start) break;
                    float v = 0;
                    if (str::EqNIx(prop->s + start, pos - start, "0"))
                        values[n] = 0;
                    else if (str::Parse(prop->s + start, pos - start, "%fem%$", &v) && v >= 0 && v <= 4)
                        values[n] = v;
                    n++;
                }
                if (prop->type == Css_Padding || prop->type == Css_Padding_Top || prop->type == Css_Padding_Bottom) {
                    if (prop->type != Css_Padding_Bottom) rule.paddingTopEm = values[0];
                    if (prop->type != Css_Padding_Top) rule.paddingBottomEm = values[n >= 3 ? 2 : 0];
                    break;
                }
                if (prop->type != Css_Margin_Bottom) rule.marginTopEm = values[0];
                if (prop->type != Css_Margin_Top) rule.marginBottomEm = values[n >= 3 ? 2 : 0];
                break;
            }
            case Css_Line_Height: {
                float value = 0;
                if (str::Parse(prop->s, prop->sLen, "%f%%%$", &value))
                    value /= 100.f;
                else if (!str::Parse(prop->s, prop->sLen, "%fem%$", &value) &&
                         !str::Parse(prop->s, prop->sLen, "%f%$", &value))
                    break;
                if (value >= 1 && value <= 3) rule.lineHeightEm = value;
                break;
            }
            case Css_Text_Align:
                rule.textAlign = FindAlignAttr(prop->s, prop->sLen);
                break;
            // TODO: some documents use Css_Padding_Left for indentation
            case Css_Text_Indent:
                if (str::EqNIx(prop->s, prop->sLen, "0"))
                    rule.textIndentUnit = StyleRule::em;
                else
                    ParseSizeWithUnit(prop->s, prop->sLen, &rule.textIndent, &rule.textIndentUnit);
                break;
            case Css_Font_Family: {
                TempWStr family = ParseFirstFontFamily(prop->s, prop->sLen, kind, mobiReaderStyle, rule);
                if (family) {
                    str::BufSet(rule.fontFamily, dimof(rule.fontFamily), family);
                }
            } break;
            case Css_Font_Size:
                if (mobiReaderStyle && str::Parse(prop->s, prop->sLen, "%f%%%$", &rule.fontSize)) {
                    rule.fontSize /= 100.f;
                    rule.fontSizeUnit = StyleRule::em;
                } else if (mobiReaderStyle && str::Parse(prop->s, prop->sLen, "%frem", &rule.fontSize)) {
                    rule.fontSizeUnit = StyleRule::rem;
                } else if (mobiReaderStyle && ReadestFontSizeKeyword(prop->s, prop->sLen, &rule.fontSize)) {
                    rule.fontSizeUnit = StyleRule::rem;
                } else if (mobiReaderStyle && str::EqNIx(prop->s, prop->sLen, "larger")) {
                    rule.fontSize = 1.2f;
                    rule.fontSizeUnit = StyleRule::em;
                } else if (mobiReaderStyle && str::EqNIx(prop->s, prop->sLen, "smaller")) {
                    rule.fontSize = 1.f / 1.2f;
                    rule.fontSizeUnit = StyleRule::em;
                } else {
                    ParseSizeWithUnit(prop->s, prop->sLen, &rule.fontSize, &rule.fontSizeUnit);
                }
                break;
            case Css_Font_Weight: {
                if (!mobiReaderStyle) {
                    break;
                }
                int weight = 0;
                if (str::EqNIx(prop->s, prop->sLen, "bold")) {
                    rule.fontBold = 1;
                } else if (str::EqNIx(prop->s, prop->sLen, "normal")) {
                    rule.fontBold = 0;
                } else if (str::Parse(prop->s, prop->sLen, "%d%$", &weight) && weight >= 1 && weight <= 1000) {
                    rule.fontBold = weight >= 600;
                }
            } break;
            case Css_Font_Style:
                if (mobiReaderStyle) {
                    if (str::EqNIx(prop->s, prop->sLen, "italic") || str::EqNIx(prop->s, prop->sLen, "oblique")) {
                        rule.fontItalic = 1;
                    } else if (str::EqNIx(prop->s, prop->sLen, "normal")) {
                        rule.fontItalic = 0;
                    }
                }
                break;
        }
    }
    return rule;
}

StyleRule StyleRule::Parse(const char* s, size_t len, EbookTypographyKind kind, bool mobiReaderStyle) {
    CssPullParser parser(s, len);
    return Parse(&parser, kind, mobiReaderStyle);
}

void StyleRule::Merge(StyleRule& source) {
    if (source.lineHeightEm > 0) lineHeightEm = source.lineHeightEm;
    if (source.textAlign != AlignAttr::NotFound) {
        textAlign = source.textAlign;
    }
    if (source.textIndentUnit != StyleRule::inherit) {
        textIndent = source.textIndent;
        textIndentUnit = source.textIndentUnit;
    }
    if (*source.fontFamily) {
        str::BufSet(fontFamily, dimof(fontFamily), source.fontFamily);
        str::BufSet(cssFamily, dimof(cssFamily), source.cssFamily);
    }
    if (source.breakBefore >= 0) breakBefore = source.breakBefore;
    if (source.breakAfter >= 0) breakAfter = source.breakAfter;
    if (source.borderTop.width) borderTop = source.borderTop;
    if (source.borderBottom.width) borderBottom = source.borderBottom;
    if (source.paddingTopEm >= 0) paddingTopEm = source.paddingTopEm;
    if (source.paddingBottomEm >= 0) paddingBottomEm = source.paddingBottomEm;
    if (source.marginTopEm >= 0) marginTopEm = source.marginTopEm;
    if (source.marginBottomEm >= 0) marginBottomEm = source.marginBottomEm;
    if (source.fontSizeUnit != StyleRule::inherit) {
        fontSize = source.fontSize;
        fontSizeUnit = source.fontSizeUnit;
    }
    if (source.fontBold >= 0) {
        fontBold = source.fontBold;
    }
    if (source.fontItalic >= 0) {
        fontItalic = source.fontItalic;
    }
}

HtmlFormatter::HtmlFormatter(HtmlFormatterArgs* args)
    : pageDx(args->pageDx), pageDy(args->pageDy), textAllocator(args->textAllocator) {
    currReparseIdx = args->reparseIdx;
    htmlParser = new HtmlPullParser((const char*)args->htmlStr.data(), args->htmlStr.size());
    htmlParser->SetCurrPosOff(currReparseIdx);
    ReportIf(!ValidReparseIdx(currReparseIdx, htmlParser));

    gfx = mui::AllocGraphicsForMeasureText();
    textRenderMethod = args->textRenderMethod;
    SetFormatterTextGraphics(gfx, textRenderMethod);
    textMeasure = CreateTextRender(args->textRenderMethod, gfx, 10, 10);
    defaultFontName.SetCopy(args->GetFontName());
    defaultFontSize = args->fontSize;
    readerTypographyKind = GetEbookTypographyKind();
    cjkTypography = readerTypographyKind != EbookTypographyKind::Latin;
    mobiReaderStyle = EbookReaderStyleMobi();

    DrawStyle style;
    style.font = mui::GetCachedFont(defaultFontName, defaultFontSize, FontStyleRegular);
    style.align = AlignAttr::Justify;
    style.dirRtl = false;
    styleStack.Append(style);
    nextPageStyle = styleStack.Last();

    textMeasure->SetFont(CurrFont());

    lineSpacing = textMeasure->GetCurrFontLineSpacing();
    spaceDx = CurrFont()->GetSize() / 2.5f; // note: a heuristic
    float spaceDx2 = GetSpaceDx(textMeasure);
    if (spaceDx2 < spaceDx) {
        spaceDx = spaceDx2;
    }

    EmitNewPage();
}

HtmlFormatter::~HtmlFormatter() {
    // delete all pages that were not consumed by the caller
    DeleteVecMembers(pagesToSend);
    delete currPage;
    delete textMeasure;
    mui::FreeGraphicsForMeasureText(gfx);
    delete htmlParser;
}

void HtmlFormatter::RecreateGfxForCurrentThread() {
    delete textMeasure;
    textMeasure = nullptr;
    mui::FreeGraphicsForMeasureTextAnyThread(gfx);
    gfx = nullptr;
    gfx = mui::AllocGraphicsForMeasureText();
    SetFormatterTextGraphics(gfx, textRenderMethod);
    textMeasure = CreateTextRender(textRenderMethod, gfx, 10, 10);
    for (DrawStyle& s : styleStack) {
        mui::CachedFont* f = s.font;
        if (f && f->GetName()) {
            s.font = f->ForCurrentThread();
        }
    }
    if (nextPageStyle.font && nextPageStyle.font->GetName()) {
        mui::CachedFont* f = nextPageStyle.font;
        nextPageStyle.font = f->ForCurrentThread();
    }
    if (CurrFont()) {
        textMeasure->SetFont(CurrFont());
        lineSpacing = textMeasure->GetCurrFontLineSpacing();
    }
}

void HtmlFormatter::AppendInstr(const DrawInstr& di) {
    if (paragraphLayoutOverride && paragraphLayoutOverride->paragraphSpacing && !paragraphHasContent) {
        paragraphHasContent = di.type == DrawInstrType::Image ||
                              ((di.type == DrawInstrType::String || di.type == DrawInstrType::RtlString) &&
                               SkipEbookLeadingIndent(di.str.s, di.str.s + di.str.len) != di.str.s + di.str.len);
    }
    currLineInstr.Append(di);
    if (-1 == currLineReparseIdx) {
        currLineReparseIdx = currReparseIdx;
        ReportIf(!ValidReparseIdx(currReparseIdx, htmlParser));
    }
}

void HtmlFormatter::AppendStringInstr(const char* s, size_t utf8Len, RectF bbox, bool rtl, const WCHAR* wbuf,
                                      size_t wlen) {
    DrawInstr di = DrawInstr::Str(s, utf8Len, bbox, rtl);
    di.scriptOffset = CurrStyle()->scriptOffset;
    di.textOffset = textOffset;
    di.textLen = (int)wlen;
    textOffset += (int)wlen;
    if (textAllocator && wbuf && wlen > 0 && wlen <= 8192 && textMeasure && CurrFont()) {
        WCHAR measureBuf[8192];
        size_t measureLen = 0;
        for (size_t k = 0; k < wlen && measureLen < 8192; k++) {
            if (wbuf[k] != L'\xad') {
                measureBuf[measureLen++] = wbuf[k];
            }
        }
        measureBuf[measureLen] = 0;
        if (measureLen == 0) {
            AppendInstr(di);
            return;
        }
        float* rel = AllocArray<float>(textAllocator, measureLen + 1);
        if (rel) {
            textMeasure->SetFont(CurrFont());
            bool ok = false;
            if (!rtl && textRenderMethod == mui::TextRenderMethod::Gdi) {
                auto* gdi = static_cast<mui::TextRenderGdi*>(textMeasure);
                ok = gdi->MeasureCharRelX(measureBuf, (int)measureLen, rel);
            } else if (!rtl && textRenderMethod == mui::TextRenderMethod::GdiplusTypographic &&
                       (measureLen == 1 || measureLen >= 8)) {
                auto* gdiplus = static_cast<mui::TextRenderGdiplus*>(textMeasure);
                ok = gdiplus->MeasureTypographicCharRelX(measureBuf, (int)measureLen, bbox.dx, rel);
            }
            if (!ok) {
                rel[0] = 0.f;
                mui::CachedFont* font = CurrFont();
                // charRelX must match GDI+ DrawString layout (MeasureString), not the
                // MeasureTextQuick shrink heuristic used for line-width estimates.
                bool useStdPrefix = textRenderMethod == mui::TextRenderMethod::GdiplusQuick ||
                                    textRenderMethod == mui::TextRenderMethod::Gdiplus;
                for (size_t k = 1; k <= measureLen; k++) {
                    if (useStdPrefix) {
                        rel[k] = MeasureTextStandard(gfx, font->font, measureBuf, (int)k).dx;
                    } else {
                        rel[k] = textMeasure->Measure(measureBuf, k).dx;
                    }
                    if (rel[k] <= rel[k - 1]) {
                        ok = false;
                        break;
                    }
                    if (k == measureLen) {
                        ok = rel[measureLen] > 0.f;
                    }
                }
                // GDI+ MeasureString bakes a constant left padding into cumulative
                // widths. Estimate it as (isolated 2nd-char width) - (2nd-char
                // increment in the prefix measure), which equals P regardless of
                // whether the first two glyphs differ in width.
                if (ok && measureLen >= 2 && textRenderMethod != mui::TextRenderMethod::GdiplusTypographic) {
                    float inc1 = rel[2] - rel[1];
                    float iso1 = useStdPrefix ? MeasureTextStandard(gfx, font->font, measureBuf + 1, 1).dx
                                              : textMeasure->Measure(measureBuf + 1, 1).dx;
                    float pad = iso1 - inc1;
                    if (pad > 0.f && pad < rel[1]) {
                        for (size_t k = 1; k <= measureLen; k++) {
                            rel[k] -= pad;
                        }
                    }
                }
            }
            if (ok && rel[measureLen] > 0.f) {
                di.charRelX = rel;
                di.charRelXLen = (int)measureLen;
            }
        }
    }
    AppendInstr(di);
}

void HtmlFormatter::SetFont(const WCHAR* fontName, FontStyle fs, float fontSize, mui::DocumentFont* source) {
    if (fontSize < 0) {
        fontSize = CurrFont()->GetSize();
    }
    if (CurrStyle()->scriptSize > 0) fontSize = CurrStyle()->scriptSize;
    if (CurrStyle()->headingLimit > 0) {
        float limit = CurrStyle()->headingLimit;
        // A smaller run after an explicit heading line break is a subtitle.
        if (headingContinuation && fontSize < CurrFont()->GetSize()) limit = std::min(limit, 1.3f * defaultFontSize);
        fontSize = std::min(fontSize, limit);
    }
    bool keepBookFace = CurrStyle()->headingLimit > 0;
    const WCHAR* resolved = ResolveReaderFontFaceW(fontName, cjkTypography, mobiReaderStyle, keepBookFace);
    if (!mobiReaderStyle && cjkTypography && IsReaderLatinFontFaceW(resolved) && (fs & FontStyleBold)) {
        fs = (FontStyle)(fs & ~FontStyleBold);
    }
    // 黑体 is already a heavy face. Keep regular unless <b>/<strong> or CSS asked for bold.
    if (cjkTypography && IsCjkSansFaceW(resolved) && (fs & FontStyleBold) && !CurrStyle()->emphasisBold) {
        fs = (FontStyle)(fs & ~FontStyleBold);
    }
    if (!source && CurrFont()->source && str::EqI(fontName, CurrFont()->GetName())) source = CurrFont()->source;
    mui::CachedFont* newFont = source ? source->Get(fontSize, fs) : nullptr;
    if (!newFont) newFont = mui::GetCachedFont(resolved, fontSize, fs);
    if (!newFont || !newFont->font) {
        return;
    }
    if (CurrFont() != newFont) {
        AppendInstr(DrawInstr::SetFont(newFont));
    }

    DrawStyle style = styleStack.Last();
    style.font = newFont;
    styleStack.Append(style);

    textMeasure->SetFont(CurrFont());
    lineSpacing = textMeasure->GetCurrFontLineSpacing();
    spaceDx = CurrFont()->GetSize() / 2.5f;
    float spaceDx2 = GetSpaceDx(textMeasure);
    if (spaceDx2 < spaceDx) {
        spaceDx = spaceDx2;
    }
}

void HtmlFormatter::ApplyStyleRule(const StyleRule& rule) {
    const WCHAR* faceName = nullptr;
    float fontSize = -1;
    if (*rule.fontFamily) {
        faceName = rule.fontFamily;
    }
    if (rule.fontSizeUnit != StyleRule::inherit && rule.fontSize >= 0) {
        float factor = defaultFontSize;
        if (rule.fontSizeUnit == StyleRule::em) {
            factor = CurrFont()->GetSize();
        } else if (rule.fontSizeUnit == StyleRule::rem) {
            factor = mobiReaderStyle && defaultFontSize > 0.f ? defaultFontSize : 12.f;
        } else if (mobiReaderStyle && defaultFontSize > 0.f && rule.fontSizeUnit == StyleRule::px) {
            // 16px is the CSS reference body. Map it onto the reader size, as TXT's
            // font-size !important does, so a publisher px does not replace it.
            factor = defaultFontSize / 16.f;
        } else if (mobiReaderStyle && defaultFontSize > 0.f && rule.fontSizeUnit == StyleRule::pt) {
            factor = defaultFontSize / 12.f;
        } else if (rule.fontSizeUnit == StyleRule::px || rule.fontSizeUnit == StyleRule::pt) {
            factor = 1;
        }
        fontSize = rule.fontSize * factor;
    }
    int style = CurrFont()->GetStyle();
    bool bumpedEmphasis = false;
    bool prevEmphasis = CurrStyle()->emphasisBold;
    size_t styleDepth = styleStack.size();
    if (rule.fontBold >= 0) {
        style = (style & ~FontStyleBold) | (rule.fontBold ? FontStyleBold : 0);
        if (rule.fontBold) {
            CurrStyle()->emphasisBold = true;
            bumpedEmphasis = true;
        }
    }
    if (rule.fontItalic >= 0) {
        style = (style & ~FontStyleItalic) | (rule.fontItalic ? FontStyleItalic : 0);
    }
    if (faceName || fontSize >= 0 || style != CurrFont()->GetStyle()) {
        if (!faceName) {
            faceName = CurrFont()->GetName();
        }
        mui::DocumentFont* source = nullptr;
        for (auto& binding : fontBindings) {
            if (str::EqI(rule.cssFamily, binding.alias)) source = binding.source;
        }
        SetFont(faceName, (FontStyle)style, fontSize, source);
    }
    if (bumpedEmphasis && styleStack.size() > styleDepth) {
        styleStack[styleDepth - 1].emphasisBold = prevEmphasis;
    }
}

void HtmlFormatter::SetFontBasedOn(mui::CachedFont* font, FontStyle fs, float fontSize) {
    const WCHAR* fontName = font->GetName();
    if (nullptr == fontName) {
        fontName = defaultFontName;
    }
    SetFont(fontName, fs, fontSize);
}

bool ValidStyleForChangeFontStyle(FontStyle fs) {
    return (FontStyleBold == fs) || (FontStyleItalic == fs) || (FontStyleUnderline == fs) || (FontStyleStrikeout == fs);
}

// change the current font by adding (if addStyle is true) or removing
// a given font style from current font style
// TODO: it doesn't corrctly support the case where a style is wrongly nested
// like "<b>fo<i>oo</b>bar</i>" - "bar" should be italic but will be bold
void HtmlFormatter::ChangeFontStyle(FontStyle fs, bool addStyle) {
    ReportIf(!ValidStyleForChangeFontStyle(fs));
    if (addStyle) {
        SetFontBasedOn(CurrFont(), (FontStyle)(fs | CurrFont()->GetStyle()));
    } else {
        RevertStyleChange();
    }
}

void HtmlFormatter::SetAlignment(AlignAttr align) {
    DrawStyle style = styleStack.Last();
    style.align = align;
    styleStack.Append(style);
}

void HtmlFormatter::RevertStyleChange() {
    if (styleStack.size() > 1) {
        DrawStyle style = styleStack.Pop();
        if (style.font != CurrFont()) {
            AppendInstr(DrawInstr::SetFont(CurrFont()));
            if (mobiReaderStyle && !kf8Layout) {
                textMeasure->SetFont(CurrFont());
                lineSpacing = textMeasure->GetCurrFontLineSpacing();
                spaceDx = std::min(CurrFont()->GetSize() / 2.5f, GetSpaceDx(textMeasure));
            }
        }
        dirRtl = style.dirRtl;
    }
}

static bool IsVisibleDrawInstr(DrawInstr& i) {
    switch (i.type) {
        case DrawInstrType::String:
        case DrawInstrType::RtlString:
        case DrawInstrType::Line:
        case DrawInstrType::Image:
            return true;
    }
    return false;
}

// sum of widths of all elements with a fixed size and flexible
// spaces (using minimum value for its width)
float HtmlFormatter::CurrLineDx() {
    float dx = NewLineX();
    for (DrawInstr& i : currLineInstr) {
        if (DrawInstrType::String == i.type || DrawInstrType::RtlString == i.type) {
            dx += i.bbox.dx;
        } else if (DrawInstrType::Image == i.type) {
            dx += i.bbox.dx;
        } else if (DrawInstrType::ElasticSpace == i.type) {
            dx += spaceDx;
        } else if (DrawInstrType::FixedSpace == i.type) {
            dx += i.bbox.dx;
        }
    }
    return dx;
}

// return the height of the tallest element on the line
float HtmlFormatter::CurrLineDy() {
    float dy = lineSpacing;
    // Same 1.25 / 1.55 / 1.85 steps as the EPUB stylesheet. Multiplying the
    // 1.68 reader default by 0.95 made Compact look like Default.
    const EpubParagraphLayout* layout = paragraphLayoutOverride ? paragraphLayoutOverride : bodyParagraphLayout;
    if (CurrStyle()->headingLimit > 0) {
        dy = CurrFont()->GetSize() * gfx->GetDpiY() / 72.f * 1.25f;
    } else if (layout && layout->lineSpacing >= 1 && layout->lineSpacing <= 3) {
        const float heights[] = {1.25f, 1.55f, 1.85f};
        dy = CurrFont()->GetSize() * gfx->GetDpiY() / 72.f * heights[layout->lineSpacing - 1];
    } else if (readerLineHeightEm > 0 && CurrStyle()->lineHeightEm > 0) {
        dy = CurrFont()->GetSize() * gfx->GetDpiY() / 72.f * CurrStyle()->lineHeightEm;
    } else if (readerLineHeightEm > 0) {
        // GDI+ font sizes are in points, while the formatter lays out in pixels.
        dy = CurrFont()->GetSize() * gfx->GetDpiY() / 72.f * readerLineHeightEm;
    }
    for (DrawInstr& i : currLineInstr) {
        if (IsVisibleDrawInstr(i)) {
            dy = std::max(dy, i.bbox.dy + std::max(0.f, i.scriptOffset));
        }
    }
    return dy;
}

// return the width of the left margin (used for paragraph
// indentation inside lists)
float HtmlFormatter::ExtraParagraphDy() {
    float em = defaultFontSize > 0 ? defaultFontSize : 12.f;
    return 0.4f * em;
}

float HtmlFormatter::NewLineX() const {
    float x = std::max(floatLeft, ListIndentDx());
    if (x < pageDx - 20.f) {
        return x;
    }
    if (pageDx < 20.f) {
        return 0.f;
    }
    return pageDx - 20.f;
}

// When this is called, Width and Height of each element is already set
// We set position x of each visible element
void HtmlFormatter::LayoutLeftStartingAt(float offX) {
    DrawInstr* lastInstr = nullptr;
    int instrCount = 0;

    float x = offX + NewLineX();
    for (DrawInstr& i : currLineInstr) {
        if (DrawInstrType::String == i.type || DrawInstrType::RtlString == i.type || DrawInstrType::Image == i.type) {
            i.bbox.x = x;
            x += i.bbox.dx;
            lastInstr = &i;
            instrCount++;
        } else if (DrawInstrType::ElasticSpace == i.type) {
            x += spaceDx;
        } else if (DrawInstrType::FixedSpace == i.type) {
            x += i.bbox.dx;
        }
    }

    // Center the complete illustration row. Centering only the last image
    // can paint it on top of its neighbour.
    if (mobiReaderStyle && !kf8Layout && lastInstr && lastInstr->type == DrawInstrType::Image) {
        DrawInstr* first = nullptr;
        for (auto& i : currLineInstr) {
            if (i.type == DrawInstrType::String || i.type == DrawInstrType::RtlString) return;
            if (!first && i.type == DrawInstrType::Image) first = &i;
        }
        if (first) {
            float shift = (pageDx + NewLineX() - first->bbox.x - lastInstr->bbox.x - lastInstr->bbox.dx) / 2;
            for (auto& i : currLineInstr)
                if (i.type == DrawInstrType::Image) i.bbox.x += shift;
        }
        return;
    }
    // center a single image (ignoring spaces and anchors)
    if (lastInstr && DrawInstrType::Image == lastInstr->type) {
        bool onlyImageAndSpaces = true;
        for (DrawInstr& i : currLineInstr) {
            if (DrawInstrType::String == i.type || DrawInstrType::RtlString == i.type) {
                onlyImageAndSpaces = false;
                break;
            }
        }
        if (onlyImageAndSpaces) {
            lastInstr->bbox.x = (pageDx - lastInstr->bbox.dx) / 2.f;
        }
    }
}

static void SetYPos(Vec<DrawInstr>& instr, float y) {
    float textHeight = 0;
    for (DrawInstr& i : instr) {
        if (i.type == DrawInstrType::String || i.type == DrawInstrType::RtlString) {
            textHeight = std::max(textHeight, i.bbox.dy);
        }
        if (IsVisibleDrawInstr(i)) {
            i.bbox.y = std::max(0.f, y + i.scriptOffset);
        }
    }
    for (DrawInstr& i : instr) {
        if (i.alignToTextMiddle && textHeight > i.bbox.dy) {
            i.bbox.y += (textHeight - i.bbox.dy) * 0.5f;
        }
    }
}

void HtmlFormatter::DumpLineDebugInfo() {
    // TODO: write me
    // like CurrLineDx() but dumps info about draw instructions to dbg out
}

// Redistribute extra space in the line equally among the spaces
static bool HtmlUtf8SliceHasCjk(const char* s, size_t len);

void HtmlFormatter::JustifyLineBoth() {
    float extraSpaceDxTotal = pageDx - currX;
    if (extraSpaceDxTotal <= 0.f) {
        // line already fills or exceeds the page width; can't justify further
        LayoutLeftStartingAt(0.f);
        return;
    }

    LayoutLeftStartingAt(0.f);
    size_t spaces = 0;
    bool endsWithSpace = false;
    for (DrawInstr& i : currLineInstr) {
        if (DrawInstrType::ElasticSpace == i.type) {
            ++spaces;
            endsWithSpace = true;
        } else if (DrawInstrType::String == i.type || DrawInstrType::RtlString == i.type) {
            endsWithSpace = false;
        } else if (DrawInstrType::Image == i.type) {
            endsWithSpace = false;
        }
    }
    // don't take a space at the end of the line into account
    // (the last word is explicitly right-aligned below)
    if (endsWithSpace) {
        spaces--;
    }
    const EpubParagraphLayout* layout = paragraphLayoutOverride ? paragraphLayoutOverride : bodyParagraphLayout;
    bool justifyCjk = layout && layout->alignment == 2 && cjkTypography;
    if (justifyCjk && (spaces == 0 || (mobiReaderStyle && !kf8Layout))) {
        // Chinese text often has no elastic spaces. Use the measured glyph
        // positions so both drawing and text selection see the same spacing.
        auto cjkGaps = [](const DrawInstr& i) {
            return i.type == DrawInstrType::String && i.charRelXLen > 1 && HtmlUtf8SliceHasCjk(i.str.s, i.str.len)
                       ? i.charRelXLen - 1
                       : 0;
        };
        int gaps = 0;
        for (const DrawInstr& i : currLineInstr) {
            gaps += cjkGaps(i);
        }
        if (!gaps && !spaces) return;
        float space = extraSpaceDxTotal / (gaps + spaces);
        if (mobiReaderStyle && !kf8Layout && space > defaultFontSize * 0.35f) return;
        float offset = 0.f;
        for (DrawInstr& i : currLineInstr) {
            if (IsVisibleDrawInstr(i)) {
                i.bbox.x += offset;
            }
            int count = cjkGaps(i);
            if (i.type == DrawInstrType::ElasticSpace) offset += space;
            if (count) {
                for (int j = 1; j <= count; ++j) {
                    i.charRelX[j] += j * space;
                }
                float added = count * space;
                i.charRelX[i.charRelXLen] += added;
                i.bbox.dx += added;
                offset += added;
            }
        }
        return;
    }
    // redistribute extra dx space among elastic spaces
    if (!spaces) return;
    float extraSpaceDx = extraSpaceDxTotal / (float)spaces;
    float offX = 0.f;
    DrawInstr* lastStr = nullptr;
    for (DrawInstr& i : currLineInstr) {
        if (DrawInstrType::ElasticSpace == i.type) {
            offX += extraSpaceDx;
        } else if (DrawInstrType::String == i.type || DrawInstrType::RtlString == i.type ||
                   DrawInstrType::Image == i.type) {
            i.bbox.x += offX;
            lastStr = &i;
        }
    }
    // align the last element perfectly against the right edge in case
    // we've accumulated rounding errors
    if (lastStr) {
        lastStr->bbox.x = pageDx - lastStr->bbox.dx;
    }
}

// A wrapper div may add its first-line indent before the first child block.
// Flushing just that indent would produce a phantom line before the child.
void HtmlFormatter::DiscardUnusedIndent() {
    for (auto& i : currLineInstr)
        if (IsVisibleDrawInstr(i)) return;
    for (size_t k = currLineInstr.size(); k > 0; k--) {
        auto& i = currLineInstr.at(k - 1);
        if (i.type == DrawInstrType::FixedSpace) {
            currX -= i.bbox.dx;
            if (k < currLinkIdx) --currLinkIdx;
            currLineInstr.RemoveAt(k - 1);
        }
    }
    paragraphIndentEmitted = false;
}

bool HtmlFormatter::IsCurrLineEmpty() {
    for (DrawInstr& i : currLineInstr) {
        if (IsVisibleDrawInstr(i)) {
            return false;
        }
        if (DrawInstrType::FixedSpace == i.type) {
            return false;
        }
    }
    return true;
}

void HtmlFormatter::JustifyCurrLine(AlignAttr align) {
    // currX is a running estimate; instructions are authoritative
    currX = CurrLineDx();

    switch (align) {
        case AlignAttr::Left:
            LayoutLeftStartingAt(0.f);
            break;
        case AlignAttr::Right:
            LayoutLeftStartingAt(std::max(0.f, pageDx - currX));
            break;
        case AlignAttr::Center:
            LayoutLeftStartingAt(std::max(0.f, (pageDx - currX) / 2.f));
            break;
        case AlignAttr::Justify:
            JustifyLineBoth();
            break;
        default:
            ReportIf(true);
            break;
    }

    // when the reading direction is right-to-left, mirror the entire page
    // so that the first element on a line is the right-most, etc.
    if (dirRtl) {
        for (DrawInstr& i : currLineInstr) {
            if (IsVisibleDrawInstr(i)) {
                i.bbox.x = pageDx - i.bbox.x - i.bbox.dx;
            }
        }
    }
}

static RectF RectFUnion(RectF& r1, RectF& r2) {
    if (r2.IsEmpty()) {
        return r1;
    }
    if (r1.IsEmpty()) {
        return r2;
    }
    return r1.Union(r2);
}

void HtmlFormatter::UpdateLinkBboxes(HtmlPage* page) {
    Vec<DrawInstr>& a = page->instructions;
    size_t n = a.size();
    for (size_t i = 0; i < n; i++) {
        DrawInstr& instr = a[i];
        if (DrawInstrType::LinkStart != instr.type) {
            continue;
        }
        for (size_t j = i + 1; j < n; j++) {
            DrawInstr& linkInstr = a[j];
            if (DrawInstrType::LinkEnd == linkInstr.type) {
                break;
            }
            if (IsVisibleDrawInstr(linkInstr)) {
                instr.bbox = RectFUnion(instr.bbox, linkInstr.bbox);
            }
        }
    }
}

// Kindle often emits both a CSS break and a separate empty marker for the same boundary.
void HtmlFormatter::Kf8PageBreak() {
    FlushCurrLine(true);
    if (!IsEmptyPage(currPage)) {
        ForceNewPage();
    } else {
        currY = 0;
        currLineTopPadding = 0;
    }
}

void HtmlFormatter::ForceNewPage() {
    bool createdNewPage = FlushCurrLine(true);
    if (createdNewPage) {
        return;
    }
    UpdateLinkBboxes(currPage);
    pagesToSend.Append(currPage);

    EmitNewPage();
    currX = NewLineX();
    currLineTopPadding = 0.f;
}

static bool LineHasText(Vec<DrawInstr>& line) {
    for (DrawInstr& i : line) {
        if (i.type == DrawInstrType::String || i.type == DrawInstrType::RtlString) {
            return true;
        }
    }
    return false;
}

// Center each line first, then pull shorter lines to the longest line's left edge.
void HtmlFormatter::RealignCenteredParagraph() {
    if (centerLineStarts.size() < 2 || !currPage) {
        centerLineStarts.Reset();
        return;
    }
    Vec<size_t> starts = centerLineStarts;
    centerLineStarts.Reset();
    Vec<DrawInstr>& instr = currPage->instructions;
    size_t n = starts.size();
    Vec<float> minX;
    Vec<size_t> ends;
    float maxW = 0;
    for (size_t i = 0; i < n; i++) {
        size_t a = starts.at(i);
        size_t b = (i + 1 < n) ? starts.at(i + 1) : instr.size();
        if (a > instr.size()) {
            a = instr.size();
        }
        if (b > instr.size() || b < a) {
            b = instr.size();
        }
        float lo = pageDx;
        float hi = 0;
        bool any = false;
        for (size_t k = a; k < b; k++) {
            DrawInstr& di = instr.at(k);
            if (di.type != DrawInstrType::String && di.type != DrawInstrType::RtlString &&
                di.type != DrawInstrType::Image) {
                continue;
            }
            lo = std::min(lo, di.bbox.x);
            hi = std::max(hi, di.bbox.x + di.bbox.dx);
            any = true;
        }
        if (!any) {
            lo = 0;
            hi = 0;
        }
        minX.Append(lo);
        ends.Append(b);
        maxW = std::max(maxW, hi - lo);
    }
    float left = std::max(0.f, (pageDx - maxW) / 2.f);
    for (size_t i = 0; i < n; i++) {
        float delta = left - minX.at(i);
        if (delta > -0.5f && delta < 0.5f) {
            continue;
        }
        for (size_t k = starts.at(i); k < ends.at(i); k++) {
            DrawInstr& di = instr.at(k);
            if (di.type == DrawInstrType::String || di.type == DrawInstrType::RtlString ||
                di.type == DrawInstrType::Image) {
                di.bbox.x += delta;
            }
        }
    }
}

// returns true if created a new page
bool HtmlFormatter::FlushCurrLine(bool isParagraphBreak) {
    if (IsCurrLineEmpty()) {
        currX = NewLineX();
        currLineTopPadding = 0;
        // remove elastic spaces (keep paragraph-indent FixedSpace)
        for (size_t k = currLineInstr.size(); k > 0; k--) {
            DrawInstr& i = currLineInstr.at(k - 1);
            if (DrawInstrType::ElasticSpace == i.type) {
                currLineInstr.RemoveAt(k - 1);
            }
        }
        if (isParagraphBreak) {
            RealignCenteredParagraph();
        }
        return false;
    }
    AlignAttr align = CurrStyle()->align;
    if (isParagraphBreak && (AlignAttr::Justify == align)) {
        align = AlignAttr::Left;
    }
    // overflowing lines can't be justified (or right/center aligned reliably)
    currX = CurrLineDx();
    if (currX > pageDx) {
        align = AlignAttr::Left;
    }
    JustifyCurrLine(align);
    bool centerText = align == AlignAttr::Center && !dirRtl && LineHasText(currLineInstr);
    if (!centerText) {
        RealignCenteredParagraph();
    }

    // create a new page if necessary
    float totalLineDy = CurrLineDy() + currLineTopPadding;
    bool createdPage = false;
    bool orphan = firstBodyLine && !isParagraphBreak && currY > 0 &&
                  currY + totalLineDy + (totalLineDy - currLineTopPadding) > pageDy && !IsEmptyPage(currPage);
    firstBodyLine = false;
    if (currY + totalLineDy > pageDy || orphan) {
        // Finish the centered block before this page is sent. The current line
        // has not been appended yet and starts again on the next page.
        RealignCenteredParagraph();
        // A final line alone at the top of a page can take the previous line
        // with it if the old page keeps at least two lines of this paragraph.
        Vec<DrawInstr> carry;
        float carryHeight = currY - lastLineTop;
        auto& prev = currPage->instructions;
        if (isParagraphBreak && bodyLinesOnPage >= 3 && lastLineSource >= 0 && lastLineFont &&
            lastLineIndex < prev.size() && !floatFullWidth && !currLinkIdx && carryHeight > 0 &&
            carryHeight + totalLineDy <= pageDy) {
            for (size_t k = lastLineIndex; k < prev.size(); k++) {
                auto item = prev[k];
                if (item.type == DrawInstrType::String || item.type == DrawInstrType::RtlString)
                    item.bbox.y -= lastLineTop;
                else if (item.type != DrawInstrType::ElasticSpace && item.type != DrawInstrType::SetFont) {
                    carry.Reset();
                    break;
                }
                carry.Append(item);
            }
            if (carry.size()) prev.RemoveAt(lastLineIndex, carry.size());
        }
        // current line too big to fit in current page,
        // so need to start another page
        UpdateLinkBboxes(currPage);
        pagesToSend.Append(currPage);
        // instructions for each page need to be self-contained
        // so we have to carry over some state (like current font)
        ReportIf(!CurrFont());
        EmitNewPage();
        ReportIf(currLineReparseIdx > INT_MAX);
        currPage->reparseIdx = (int)currLineReparseIdx;
        if (carry.size()) {
            currPage->reparseIdx = (int)lastLineSource;
            currPage->instructions.Append(DrawInstr::SetFont(lastLineFont));
            currPage->instructions.Append(carry.LendData(), carry.size());
            currPage->instructions.Append(DrawInstr::SetFont(nextPageStyle.font));
            currY = carryHeight;
        }
        createdPage = true;
    }
    if (!isParagraphBreak && mobiReaderStyle && !kf8Layout && !floatFullWidth && tagNesting.Contains(Tag_P)) {
        bodyLinesOnPage++;
        lastLineIndex = currPage->instructions.size();
        lastLineTop = currY;
        lastLineSource = currLineReparseIdx;
        lastLineFont = nextPageStyle.font;
    } else
        bodyLinesOnPage = 0;
    SetYPos(currLineInstr, currY + currLineTopPadding);
    currY += totalLineDy;
    if (currY >= floatBottom) EndFloat(false);

    DrawInstr link;
    if (currLinkIdx) {
        link = currLineInstr.at(currLinkIdx - 1);
        // TODO: this occasionally leads to empty links
        AppendInstr(DrawInstr(DrawInstrType::LinkEnd));
    }
    size_t centerAt = currPage->instructions.size();
    currPage->instructions.Append(currLineInstr.LendData(), currLineInstr.size());
    if (centerText) {
        centerLineStarts.Append(centerAt);
    }
    currLineInstr.Reset();
    currLineReparseIdx = -1; // mark as not set
    currLineTopPadding = 0;
    currX = NewLineX();
    if (currLinkIdx) {
        AppendInstr(DrawInstr::LinkStart(link.str.s, link.str.len));
        currLinkIdx = currLineInstr.size();
    }
    nextPageStyle = styleStack.Last();
    if (isParagraphBreak) {
        RealignCenteredParagraph();
    }
    return createdPage;
}

void HtmlFormatter::EndFloat(bool clear) {
    if (!floatFullWidth) return;
    if (clear) {
        float bottom = currY;
        for (auto& slot : sideFloats)
            if (slot.used && slot.bottom > bottom) bottom = slot.bottom;
        currY = bottom;
        for (auto& slot : sideFloats) slot.used = false;
    } else {
        for (auto& slot : sideFloats)
            if (slot.used && currY >= slot.bottom - 0.5f) slot.used = false;
    }
    bool any = false;
    for (auto& slot : sideFloats)
        if (slot.used) any = true;
    float full = pageDxFull > 0 ? pageDxFull : pageDx;
    if (!any) {
        if (pageDxFull > 0) pageDx = pageDxFull;
        pageDxFull = floatFullWidth = floatLeft = floatBottom = 0;
        currX = NewLineX();
        return;
    }
    float right = full;
    float left = 0;
    float next = 1e9f;
    for (auto& slot : sideFloats) {
        if (!slot.used) continue;
        if (currY + 0.5f < slot.top) next = std::min(next, slot.top);
        if (currY < slot.bottom - 0.5f && currY + 0.5f >= slot.top) {
            if (slot.right)
                right = std::min(right, slot.edge);
            else
                left = std::max(left, slot.edge);
            next = std::min(next, slot.bottom);
        }
    }
    pageDx = right;
    floatLeft = left;
    floatBottom = next < 1e8f ? next : currY;
    floatFullWidth = full;
    currX = NewLineX();
}

void HtmlFormatter::EmitNewPage() {
    bodyLinesOnPage = 0;
    for (auto& slot : sideFloats) slot.used = false;
    if (pageDxFull > 0) pageDx = pageDxFull;
    pageDxFull = floatFullWidth = floatLeft = floatBottom = 0;
    ReportIf(currReparseIdx > INT_MAX);
    currPage = new HtmlPage((int)currReparseIdx);
    currPage->instructions.Append(DrawInstr::SetFont(nextPageStyle.font));
    currY = 0.f;
    currX = NewLineX();
}

void HtmlFormatter::EmitEmptyLine(float lineDy) {
    if (!IsCurrLineEmpty()) {
        return;
    }
    currY += lineDy;
    if (currY >= floatBottom) EndFloat(false);
    if (currY <= pageDy) {
        currX = NewLineX();
        // remove elastic spaces (keep paragraph-indent FixedSpace)
        for (size_t k = currLineInstr.size(); k > 0; k--) {
            DrawInstr& i = currLineInstr.at(k - 1);
            if (DrawInstrType::ElasticSpace == i.type) {
                currLineInstr.RemoveAt(k - 1);
            }
        }
        return;
    }
    ForceNewPage();
}

static bool HasPreviousLineSingleImage(Vec<DrawInstr>& instrs) {
    float imageY = -1;
    for (size_t idx = instrs.size(); idx > 0; idx--) {
        DrawInstr& i = instrs.at(idx - 1);
        if (!IsVisibleDrawInstr(i)) {
            continue;
        }
        if (-1 != imageY) {
            // if another visible item precedes the image,
            // it must be completely above it (previous line)
            return i.bbox.y + i.bbox.dy <= imageY;
        }
        if (DrawInstrType::Image != i.type) {
            return false;
        }
        imageY = i.bbox.y;
    }
    return imageY != -1;
}

bool HtmlFormatter::EmitImage(const ByteSlice* img, const SizeF* maxSize, bool center, bool allowEnlarge) {
    ReportIf(img->empty());
    Size imgSize = ImageSizeFromData(*img);
    if (imgSize.IsEmpty()) {
        return false;
    }

    SizeF newSize((float)imgSize.dx, (float)imgSize.dy);
    // Fit inside the ceiling. Scaling up made a 30px formula as tall as the page,
    // while a wider one of the same kind stayed near the text.
    if (maxSize && maxSize->dx > 0 && maxSize->dy > 0) {
        float scale = std::min(maxSize->dx / newSize.dx, maxSize->dy / newSize.dy);
        if (scale < 1.f || (allowEnlarge && scale > 1.f)) {
            newSize.dx *= scale;
            newSize.dy *= scale;
        }
    }
    // move overly large images to a new line (if they don't fit entirely)
    if (!IsCurrLineEmpty() && (currX + newSize.dx > pageDx || currY + newSize.dy > pageDy)) {
        FlushCurrLine(false);
    }
    // move overly large images to a new page
    // (if they don't fit even when scaled down to 75%)
    float scalePage = std::min((pageDx - currX) / newSize.dx, pageDy / newSize.dy);
    if (currY > 0 && currY + newSize.dy * std::min(scalePage, 0.75f) > pageDy) {
        ForceNewPage();
    }
    // if image is bigger than the available space, scale it down
    if (newSize.dx > pageDx - currX || newSize.dy > pageDy - currY) {
        float scale = std::min(scalePage, (pageDy - currY) / newSize.dy);
        // scale down images that follow right after a line
        // containing a single image as little as possible,
        // as they might be intended to be of the same size
        if (scale < scalePage && HasPreviousLineSingleImage(currPage->instructions)) {
            ForceNewPage();
            scale = scalePage;
        }
        if (scale < 1) {
            newSize.dx = std::min(newSize.dx * scale, pageDx - currX);
            newSize.dy = std::min(newSize.dy * scale, pageDy - currY);
        }
    }

    if (center && !(mobiReaderStyle && !kf8Layout) && newSize.dx < pageDx - currX) {
        currX = std::max(currX, (pageDx - newSize.dx) / 2);
    }
    RectF bbox(PointF(currX, 0), newSize);
    AppendInstr(DrawInstr::Image(*img, bbox));
    currX += bbox.dx;

    return true;
}

// add horizontal line (<hr> in html terms)
void HtmlFormatter::EmitHr() {
    // hr creates an implicit paragraph break
    FlushCurrLine(true);
    ReportIf(NewLineX() != currX);
    RectF bbox(0.f, 0.f, pageDx, lineSpacing);
    DrawInstr line(DrawInstrType::Line, bbox);
    line.border = {};
    AppendInstr(line);
    FlushCurrLine(true);
}

void HtmlFormatter::EmitParagraph(float indent) {
    FlushCurrLine(true);
    ReportIf(NewLineX() != currX);
    bool needsIndent = AlignAttr::Left == CurrStyle()->align || AlignAttr::Justify == CurrStyle()->align;
    if (indent > 0 && needsIndent && EnsureDx(indent)) {
        AppendInstr(DrawInstr::FixedSpace(indent));
        currX += indent;
        paragraphIndentEmitted = true;
    }
}

// ensure there is enough dx space left in the current line
// if there isn't, we start a new line
// returns false if dx is bigger than pageDx
bool HtmlFormatter::EnsureDx(float dx) {
    if (currX + dx <= pageDx) {
        return true;
    }
    FlushCurrLine(false);
    return dx <= pageDx;
}

// don't emit multiple spaces and don't emit spaces
// at the beginning of the line
static bool CanEmitElasticSpace(float currX, float NewLineX, float maxCurrX, Vec<DrawInstr>& currLineInstr) {
    if (NewLineX == currX || 0 == currLineInstr.size()) {
        return false;
    }
    // prevent elastic spaces from being flushed to the
    // beginning of the next line
    if (currX > maxCurrX) {
        return false;
    }
    DrawInstr& di = currLineInstr.Last();
    // don't add a space if only an anchor would be in between them
    if (DrawInstrType::Anchor == di.type && currLineInstr.size() > 1) {
        di = currLineInstr.at(currLineInstr.size() - 2);
    }
    return (DrawInstrType::ElasticSpace != di.type) && (DrawInstrType::FixedSpace != di.type);
}

void HtmlFormatter::EmitElasticSpace() {
    if (!CanEmitElasticSpace(currX, NewLineX(), pageDx - spaceDx, currLineInstr)) {
        return;
    }
    EnsureDx(spaceDx);
    currX += spaceDx;
    AppendInstr(DrawInstr(DrawInstrType::ElasticSpace));
}

static bool IsCjkChar(WCHAR c) {
    return (c >= 0x2E80 && c <= 0xA4CF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF);
}

// return true if we can break a word on a given character during layout
static bool CanBreakWordOnChar(WCHAR c) {
    // https://github.com/sumatrapdfreader/sumatrapdf/issues/250
    // https://github.com/sumatrapdfreader/sumatrapdf/pull/1057
    if (c == ' ' || c == '\t' || c == '-' || c == '/') {
        return true;
    }
    return IsCjkChar(c);
}

static bool IsCjkLineStartForbidden(WCHAR c) {
    return str::FindChar(L"，。、．！？；：）】」〉》』〕〗］｝％℃°”’…", c) != nullptr;
}

static bool IsCjkLineEndForbidden(WCHAR c) {
    return str::FindChar(L"（【「〈《『〔〖［｛￥＄“‘", c) != nullptr;
}

size_t HtmlFormatter::AdjustCjkLineBreak(const WCHAR* buf, size_t strLen, size_t lenThatFits) {
    if (lenThatFits == 0 || lenThatFits >= strLen) {
        return lenThatFits;
    }
    // never reduce to 0; that would stall EmitTextRun without advancing s
    while (lenThatFits > 1 &&
           (IsCjkLineStartForbidden(buf[lenThatFits]) || IsCjkLineEndForbidden(buf[lenThatFits - 1]) ||
            (buf[lenThatFits] == L'—' && buf[lenThatFits - 1] == L'—'))) {
        lenThatFits--;
    }
    return lenThatFits;
}

// a text run is a string of consecutive text with uniform style
enum class MixedScriptKind {
    Neutral,
    Latin,
    Cjk
};

static MixedScriptKind ClassifyMixedScriptChar(WCHAR c) {
    if (IsCjkChar(c)) {
        return MixedScriptKind::Cjk;
    }
    if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z')) {
        return MixedScriptKind::Latin;
    }
    return MixedScriptKind::Neutral;
}

static bool HtmlUtf8SliceHasCjk(const char* s, size_t len) {
    bool inTag = false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '<') {
            inTag = true;
            continue;
        }
        if (c == '>') {
            inTag = false;
            continue;
        }
        if (inTag) {
            continue;
        }
        if (c < 0x80) {
            continue;
        }
        if ((c & 0xE0) == 0xC0 && i + 1 < len) {
            i += 1;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < len) {
            unsigned char c1 = (unsigned char)s[i + 1];
            unsigned char c2 = (unsigned char)s[i + 2];
            uint cp = ((uint)(c & 0x0F) << 12) | ((uint)(c1 & 0x3F) << 6) | (uint)(c2 & 0x3F);
            if ((cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF)) {
                return true;
            }
            i += 2;
        } else if ((c & 0xF8) == 0xF0) {
            i += 3;
        }
    }
    return false;
}

static bool CloseTagNameFor(HtmlTag tag, char* buf, size_t bufSize) {
    switch (tag) {
        case Tag_P:
            str::BufSet(buf, bufSize, "p");
            return true;
        case Tag_Div:
            str::BufSet(buf, bufSize, "div");
            return true;
        case Tag_Blockquote:
            str::BufSet(buf, bufSize, "blockquote");
            return true;
        case Tag_H1:
        case Tag_H2:
        case Tag_H3:
        case Tag_H4:
        case Tag_H5:
        case Tag_H6:
            buf[0] = 'h';
            buf[1] = (char)('1' + (tag - Tag_H1));
            buf[2] = '\0';
            return true;
        default:
            return false;
    }
}

static const char* FindParagraphHtmlEnd(const char* html, size_t htmlLen, ptrdiff_t startIdx, HtmlTag closeTag) {
    char tagName[8];
    if (!CloseTagNameFor(closeTag, tagName, dimof(tagName))) {
        return html + htmlLen;
    }
    char closePat[16];
    str::BufSet(closePat, dimof(closePat), "</");
    str::BufAppend(closePat, dimof(closePat), tagName);
    str::BufAppend(closePat, dimof(closePat), ">");

    if (startIdx < 0 || (size_t)startIdx >= htmlLen) {
        return html + htmlLen;
    }
    const char* start = html + startIdx;
    const char* end = html + htmlLen;
    size_t patLen = str::Len(closePat);
    for (const char* p = start; p + patLen <= end; p++) {
        if (str::EqNI(p, closePat, patLen)) {
            return p;
        }
    }
    return end;
}

void HtmlFormatter::BeginParagraphScope(HtmlTag closeTag) {
    paragraphCloseTag = closeTag;
    paragraphStartReparseIdx = currReparseIdx;
    paragraphScanned = false;
    paragraphHasCjk = false;
    paragraphIndentEmitted = false;
}

void HtmlFormatter::EnsureParagraphCjkScanned() {
    if (paragraphScanned || paragraphStartReparseIdx < 0 || !htmlParser) {
        return;
    }
    paragraphScanned = true;
    const char* html = htmlParser->Start();
    size_t htmlLen = htmlParser->Len();
    const char* paraStart = html + paragraphStartReparseIdx;
    const char* paraEnd = FindParagraphHtmlEnd(html, htmlLen, paragraphStartReparseIdx, paragraphCloseTag);
    if (paraEnd > paraStart) {
        paragraphHasCjk = HtmlUtf8SliceHasCjk(paraStart, (size_t)(paraEnd - paraStart));
    }
}

bool HtmlFormatter::InlineLatinUsesCjkFont() {
    if (!cjkTypography) {
        return false;
    }
    EnsureParagraphCjkScanned();
    if (paragraphStartReparseIdx >= 0) {
        return paragraphHasCjk;
    }
    // Text outside explicit <p>/<div> wrappers still needs CJK typography on Chinese MOBI.
    return cjkTypography;
}

void HtmlFormatter::EmitMixedScriptTextRun(const char* s, const char* end) {
    ptrdiff_t savedReparseIdx = currReparseIdx;
    mui::CachedFont* baseFont = CurrFont();
    if (!baseFont || !baseFont->font) {
        return;
    }
    TempWStr w = ToWStrTemp(s, end - s);
    size_t n = str::Len(w);
    bool inlineLatinUsesCjk = InlineLatinUsesCjkFont();
    size_t i = 0;
    while (i < n) {
        MixedScriptKind segScript = ClassifyMixedScriptChar(w[i]);
        if (segScript == MixedScriptKind::Neutral) {
            segScript = MixedScriptKind::Latin;
        }
        size_t j = i + 1;
        while (j < n) {
            MixedScriptKind sc = ClassifyMixedScriptChar(w[j]);
            if (sc == MixedScriptKind::Neutral) {
                j++;
                continue;
            }
            if (sc != segScript) {
                break;
            }
            j++;
        }
        const WCHAR* fontName = nullptr;
        if (segScript == MixedScriptKind::Cjk || inlineLatinUsesCjk) {
            fontName = mobiReaderStyle && !EbookOverridesBookFont() && IsPublisherFace(baseFont->GetName())
                           ? baseFont->GetName()
                           : GetEbookCjkFontFamilyW();
        } else {
            fontName = GetEbookLatinFontFamilyW();
        }
        FontStyle segStyle = (FontStyle)baseFont->GetStyle();
        mui::CachedFont* segFont = baseFont;
        if (!str::EqI(fontName, baseFont->GetName())) {
            segFont = mui::GetCachedFont(fontName, baseFont->GetSize(), segStyle);
        }
        if (!segFont || !segFont->font) {
            segFont = baseFont;
        }
        int stackDepth = (int)styleStack.size();
        if (segFont != CurrFont()) {
            SetFont(segFont->GetName(), (FontStyle)segFont->GetStyle(), segFont->GetSize());
        }
        // Preserve source pointers so filepos destinations can resolve to a line.
        int bytes = WideCharToMultiByte(CP_UTF8, 0, w + i, (int)(j - i), nullptr, 0, nullptr, nullptr);
        if (bytes > 0 && bytes <= end - s) {
            EmitTextRun(s, s + bytes, false, true);
            s += bytes;
        }
        while ((int)styleStack.size() > stackDepth) {
            RevertStyleChange();
        }
        i = j;
    }
    if (CurrFont()) {
        textMeasure->SetFont(CurrFont());
    }
    currReparseIdx = savedReparseIdx;
}

void HtmlFormatter::EmitTextRun(const char* s, const char* end, bool allowScriptSplit, bool trackSourcePos) {
    if (trackSourcePos) {
        currReparseIdx = s - htmlParser->Start();
        ReportIf(!ValidReparseIdx(currReparseIdx, htmlParser));
    }
    ReportIf(IsSpaceOnly(s, end) && !preFormatted);
    const char* tmp = ResolveHtmlEntities(s, end, textAllocator);
    bool resolved = tmp != s;
    if (resolved) {
        s = tmp;
        end = s + str::Len(s);
    }
    if (replaceLeadingParagraphWhitespace) {
        s = SkipEbookLeadingIndent(s, end);
        if (s == end) {
            return;
        }
        replaceLeadingParagraphWhitespace = false;
    }
    bool useMixedScript = allowScriptSplit && trackSourcePos && !resolved && cjkTypography && !CurrFont()->source &&
                          CurrStyle()->headingLimit <= 0;
    if (useMixedScript) {
        EmitMixedScriptTextRun(s, end);
        return;
    }

    while (s < end) {
        // don't update the reparseIdx if s doesn't point into the original source
        if (!resolved && trackSourcePos) {
            currReparseIdx = s - htmlParser->Start();
        }

        WCHAR* buf = ToWStrTemp(s, end - s);
        size_t strLen = str::Len(buf);
        // soft hyphens should not be displayed
        strLen -= str::RemoveCharsInPlace(buf, L"\xad");
        if (0 == strLen) {
            break;
        }
        mui::CachedFont* font = CurrFont();
        if (!font || !font->font) {
            break;
        }
        textMeasure->SetFont(font);
        RectF bbox = textMeasure->Measure(buf, strLen);
        ExpandBboxForPureLatinDraw(gfx, font, textRenderMethod, buf, strLen, bbox);
        float remDx = pageDx - currX;
        if (remDx <= 0) {
            if (!IsCurrLineEmpty()) {
                FlushCurrLine(false);
                continue;
            }
            currX = NewLineX();
            remDx = pageDx - currX;
            if (remDx <= 0) {
                bbox = textMeasure->Measure(buf, 1);
                ExpandBboxForPureLatinDraw(gfx, CurrFont(), textRenderMethod, buf, 1, bbox);
                char* utf8Part = strconv::WStrToUtf8(buf, 1, textAllocator);
                size_t utf8Len = str::Len(utf8Part);
                if (utf8Len == 0) {
                    break;
                }
                AppendStringInstr(s, utf8Len, bbox, dirRtl, buf, 1);
                currX += bbox.dx;
                s += utf8Len;
                continue;
            }
            continue;
        }
        if (bbox.dx <= remDx) {
            AppendStringInstr(s, end - s, bbox, dirRtl, buf, strLen);
            currX += bbox.dx;
            break;
        }
        // get len That Fits the remaining space in the line
        size_t lenThatFits = StringLenForWidth(textMeasure, buf, strLen, remDx);
        // try to prevent a break in the middle of a word
        if (lenThatFits > 0) {
            if (!CanBreakWordOnChar(buf[lenThatFits])) {
                size_t lenTmp;
                for (lenTmp = lenThatFits; lenTmp > 0; lenTmp--) {
                    if (CanBreakWordOnChar(buf[lenTmp - 1])) {
                        break;
                    }
                }
                if (lenTmp == 0) {
                    // make a new line if the word need to show in another line
                    if (currX != NewLineX()) {
                        FlushCurrLine(false);
                        continue;
                    }
                    // split the word (or CJK sentence) if it is too long to show in one line
                } else {
                    // renew lenThatFits
                    lenThatFits = lenTmp;
                }
            }
            // Avoid leaving a single Han character on the last line of a run.
            if (mobiReaderStyle && !kf8Layout && lenThatFits >= 6 && lenThatFits + 1 == strLen &&
                IsCjkChar(buf[lenThatFits]) && IsCjkChar(buf[lenThatFits - 1]))
                lenThatFits--;
            lenThatFits = AdjustCjkLineBreak(buf, strLen, lenThatFits);
            if (lenThatFits == 0) {
                FlushCurrLine(false);
                continue;
            }
        } else {
            // make a new line when current line is fullfilled
            FlushCurrLine(false);
            continue;
        }

        textMeasure->SetFont(CurrFont());
        bbox = textMeasure->Measure(buf, lenThatFits);
        ExpandBboxForPureLatinDraw(gfx, CurrFont(), textRenderMethod, buf, lenThatFits, bbox);
        if (bbox.dx > remDx) {
            if (currX != NewLineX()) {
                FlushCurrLine(false);
                continue;
            }
            // at line start: shrink until it fits, or emit one char to guarantee progress
            while (lenThatFits > 1 && bbox.dx > remDx) {
                lenThatFits--;
                lenThatFits = AdjustCjkLineBreak(buf, strLen, lenThatFits);
                if (lenThatFits == 0) {
                    lenThatFits = 1;
                    break;
                }
                bbox = textMeasure->Measure(buf, lenThatFits);
                ExpandBboxForPureLatinDraw(gfx, CurrFont(), textRenderMethod, buf, lenThatFits, bbox);
            }
        }
        char* utf8Part = strconv::WStrToUtf8(buf, lenThatFits, textAllocator);
        size_t utf8Len = str::Len(utf8Part);
        if (utf8Len == 0) {
            break;
        }
        AppendStringInstr(s, utf8Len, bbox, dirRtl, buf, lenThatFits);
        currX += bbox.dx;
        s += utf8Len;
        // Otherwise the next iteration can put the backed-off character straight back.
        if (mobiReaderStyle && !kf8Layout && s < end && lenThatFits < strLen &&
            (IsCjkChar(buf[lenThatFits - 1]) || IsCjkChar(buf[lenThatFits]) || IsCjkLineEndForbidden(buf[lenThatFits])))
            FlushCurrLine(false);
    }
}

void HtmlFormatter::HandleAnchorAttr(HtmlToken* t, bool idsOnly) {
    if (t->IsEndTag()) {
        return;
    }

    AttrInfo* attr = t->GetAttrByName("id");
    if (!attr && !idsOnly && Tag_A == t->tag) {
        attr = t->GetAttrByName("name");
    }
    if (!attr) {
        return;
    }

    // TODO: make anchors more specific than the top of the current line?
    RectF bbox(0, currY, pageDx, 0);
    // append at the start of the line to prevent the anchor
    // from being flushed to the next page (with wrong currY value)
    currPage->instructions.Append(DrawInstr::Anchor(attr->val, attr->valLen, bbox));
}

void HtmlFormatter::HandleDirAttr(HtmlToken* t) {
    // only apply reading direction changes to block elements (for now)
    if (t->IsStartTag() && !IsInlineTag(t->tag)) {
        AttrInfo* attr = t->GetAttrByName("dir");
        if (attr) {
            dirRtl = CurrStyle()->dirRtl = attr->ValIs("RTL");
        }
    }
}

void HtmlFormatter::HandleTagBr() {
    bool hasGapOverride = paragraphLayoutOverride && paragraphLayoutOverride->paragraphSpacing;
    if (hasGapOverride && !paragraphHasContent) {
        return;
    }
    // make sure to always emit a line
    if (IsCurrLineEmpty()) {
        if (!hasGapOverride) {
            EmitEmptyLine(lineSpacing);
        }
    } else {
        FlushCurrLine(true);
    }
}

static AlignAttr GetAlignAttr(HtmlToken* t, AlignAttr defVal) {
    AttrInfo* attr = t->GetAttrByName("align");
    if (!attr) {
        return defVal;
    }
    AlignAttr align = FindAlignAttr(attr->val, attr->valLen);
    if (AlignAttr::NotFound == align) {
        return defVal;
    }
    return align;
}

void HtmlFormatter::HandleTagP(HtmlToken* t, bool isDiv) {
    if (!t->IsEndTag()) {
        AlignAttr align = CurrStyle()->align;
        float indent = 0;

        StyleRule rule = ComputeStyleRule(t);
        auto marker = kf8Layout && isDiv ? t->GetAttrByName("data-AmznPageBreak") : nullptr;
        bool kindleBreak = marker && marker->ValIs("always");
        if (kf8Layout && (kindleBreak || rule.breakBefore == 1)) Kf8PageBreak();
        if (kf8Layout && t->IsEmptyElementEndTag()) {
            if (rule.breakAfter == 1) Kf8PageBreak();
            return;
        }
        size_t paragraphStyle = styleStack.size();
        ApplyStyleRule(rule);
        if (rule.textAlign != AlignAttr::NotFound) {
            align = rule.textAlign;
        } else if (!isDiv) {
            // prefer CSS styling to align attribute
            align = GetAlignAttr(t, align);
        }
        bool skipDefaultIndent = rule.textIndentUnit != StyleRule::inherit && rule.textIndent == 0;
        if (rule.textIndentUnit != StyleRule::inherit && rule.textIndent > 0) {
            float factor = CurrFont()->GetSize();
            if (rule.textIndentUnit != StyleRule::em) {
                factor = 1;
#if 0
                if (rule.textIndentUnit == StyleRule::pt) {
                    /* TODO: take DPI into account */
                    factor = 1;
                }
#endif
            }
            indent = rule.textIndent * factor;
            // CJK: publisher em counts characters; each glyph advance ≈ 1.6× font em.
            if (mobiReaderStyle && cjkTypography && rule.textIndentUnit == StyleRule::em) {
                indent *= kCjkMobiCharAdvanceEm;
            }
        } else if (!skipDefaultIndent && mobiReaderStyle) {
            float hint = isDiv ? -1.f : ParagraphIndentHint(t);
            if (hint >= 0)
                indent = hint;
            else if (cjkTypography)
                indent = CjkMobiIndentForChars(CurrFont()->GetSize());
        }

        // Divs are often a chapter wrapper, so they don't own the paragraph
        // gap. An explicit indent still replaces the default CJK indent.
        const auto* layout = GetParagraphLayoutOverride(t, align);
        bool explicitIndent = layout && (layout->firstLineIndent == 1 || layout->firstLineIndent == 2);
        if (layout) {
            if (!isDiv && (layout->alignment == 1 || layout->alignment == 2)) {
                align = layout->alignment == 1 ? AlignAttr::Left : AlignAttr::Justify;
            }
            if (explicitIndent) {
                // Page coordinates are pixels. Font size is points on a 96 DPI
                // measure DC, so a raw point em is a fraction of one character.
                float emPx = CurrFont()->GetSize() * gfx->GetDpiY() / 72.f;
                indent = layout->firstLineIndent == 1 ? 0.f : 2.f * emPx;
            }
        }
        if (isDiv) {
            layout = nullptr;
        }
        if (IsFigureCaption(t)) {
            align = AlignAttr::Center;
            indent = 0;
            layout = nullptr;
        }
        SetAlignment(align);
        CurrStyle()->kindleBreakMarker = kindleBreak;
        CurrStyle()->breakAfter = kf8Layout && rule.breakAfter == 1;
        if (rule.lineHeightEm > 0) CurrStyle()->lineHeightEm = rule.lineHeightEm;
        if (mobiReaderStyle && styleStack.size() > paragraphStyle + 1) {
            styleStack.RemoveAt(paragraphStyle);
        }
        BeginParagraphScope(isDiv ? Tag_Div : Tag_P);
        EmitParagraph(kindleBreak ? 0 : indent);
        firstBodyLine = mobiReaderStyle && !kf8Layout && !isDiv;
        bodyLinesOnPage = 0;
        paragraphLayoutOverride = layout;
        replaceLeadingParagraphWhitespace = (layout && layout->firstLineIndent != 0) || (isDiv && explicitIndent);
        paragraphHasContent = false;
    } else {
        firstBodyLine = false;
        bool breakAfter = CurrStyle()->breakAfter;
        bool emptyMarker = CurrStyle()->kindleBreakMarker && IsCurrLineEmpty();
        if (breakAfter ||
            (paragraphLayoutOverride && paragraphLayoutOverride->paragraphSpacing && !paragraphHasContent)) {
            // A blank publisher paragraph is a spacer. The selected gap
            // already supplies that space after the previous paragraph.
            for (size_t i = currLineInstr.size(); i > 0; --i) {
                const DrawInstr& instr = currLineInstr.at(i - 1);
                if (breakAfter && IsVisibleDrawInstr(currLineInstr.at(i - 1))) break;
                if (instr.type == DrawInstrType::String || instr.type == DrawInstrType::RtlString ||
                    instr.type == DrawInstrType::FixedSpace || instr.type == DrawInstrType::ElasticSpace) {
                    if (i < currLinkIdx) {
                        --currLinkIdx;
                    }
                    currLineInstr.RemoveAt(i - 1);
                }
            }
        }
        FlushCurrLine(true);
        int spacing = paragraphLayoutOverride ? paragraphLayoutOverride->paragraphSpacing : 0;
        paragraphLayoutOverride = nullptr;
        replaceLeadingParagraphWhitespace = false;
        RevertStyleChange();
        float gap = ExtraParagraphDy();
        if (spacing >= 1 && spacing <= 3) {
            const float margins[] = {0.15f, 0.6f, 1.f};
            float emPx = CurrFont()->GetSize() * gfx->GetDpiY() / 72.f;
            gap = paragraphHasContent ? emPx * margins[spacing - 1] : 0.f;
        }
        if (breakAfter)
            Kf8PageBreak();
        else if (!emptyMarker)
            EmitEmptyLine(gap);
    }
}

void HtmlFormatter::HandleTagFont(HtmlToken* t) {
    if (t->IsEndTag()) {
        RevertStyleChange();
        return;
    }

    AttrInfo* attr = t->GetAttrByName("face");
    const WCHAR* faceName = CurrFont()->GetName();
    if (attr) {
        WCHAR* buf = ToWStrTemp(attr->val, attr->valLen);
        size_t strLen = str::Len(buf);
        // multiple font names can be comma separated
        if (strLen > 0 && *buf != ',') {
            str::TransCharsInPlace(buf, L",", L"\0");
            faceName = ResolveReaderFontFaceW(buf, cjkTypography, mobiReaderStyle, CurrStyle()->headingLimit > 0);
        }
    }

    float fontSize = CurrFont()->GetSize();
    attr = t->GetAttrByName("size");
    if (attr) {
        // the sizes are in the range from 1 (tiny) to 7 (huge)
        int size = 3; // normal size
        str::Parse(attr->val, attr->valLen, "%d", &size);
        // sizes can also be relative to the current size
        if (attr->valLen > 0 && ('-' == *attr->val || '+' == *attr->val)) {
            size += 3;
        }
        size = limitValue(size, 1, 7);
        if (mobiReaderStyle) {
            // Readest: 1 = half the reader size, 3 = the reader size, 7 = three times.
            static const float kReadestHtmlFontScale[7] = {0.5f, 0.75f, 1.f, 1.2f, 1.5f, 2.f, 3.f};
            fontSize = defaultFontSize * kReadestHtmlFontScale[size - 1];
        } else {
            float scale = (float)pow(1.2f, size - 3);
            fontSize = defaultFontSize * scale;
        }
    }

    SetFont(faceName, (FontStyle)CurrFont()->GetStyle(), fontSize);
}

bool HtmlFormatter::HandleTagA(HtmlToken* t, const char* linkAttr, const char* attrNS) {
    if (t->IsStartTag() && !currLinkIdx) {
        AttrInfo* attr = attrNS ? t->GetAttrByNameNS(linkAttr, attrNS) : t->GetAttrByName(linkAttr);
        if (attr) {
            AppendInstr(DrawInstr::LinkStart(attr->val, attr->valLen));
            currLinkIdx = currLineInstr.size();
            return true;
        }
    } else if (t->IsEndTag() && currLinkIdx) {
        AppendInstr(DrawInstr(DrawInstrType::LinkEnd));
        currLinkIdx = 0;
        return true;
    }
    return false;
}

inline bool IsTagH(HtmlTag tag) {
    switch (tag) {
        case Tag_H1:
        case Tag_H2:
        case Tag_H3:
        case Tag_H4:
        case Tag_H5:
        case Tag_H6:
            return true;
    }
    return false;
}

void HtmlFormatter::HandleTagHx(HtmlToken* t) {
    auto drawBorder = [&](HeadingBorder border) {
        if (border.width <= 0 || currY + border.width > pageDy) return;
        DrawInstr line(DrawInstrType::Line, RectF(0, currY, pageDx, border.width));
        line.border = border;
        currPage->instructions.Append(line);
        currY += border.width;
    };
    if (t->IsEndTag()) {
        FlushCurrLine(true);
        currY += CurrStyle()->headingPaddingEm * CurrFont()->GetSize() * gfx->GetDpiY() / 72.f;
        drawBorder(CurrStyle()->headingBorder);
        float gap = CurrStyle()->headingBottomEm;
        currY += CurrFont()->GetSize() * (gap >= 0 ? gap * gfx->GetDpiY() / 72.f : 0.5f);
        bool breakAfter = CurrStyle()->breakAfter;
        RevertStyleChange();
        headingContinuation = false;
        if (breakAfter) Kf8PageBreak();
    } else {
        StyleRule rule = ComputeStyleRule(t);
        if (kf8Layout && rule.breakBefore == 1) Kf8PageBreak();
        BeginParagraphScope(t->tag);
        EmitParagraph(0);
        int level = t->s[1] - '1';
        float fontSize = defaultFontSize * (float)pow(1.1f, 4 - level);
        if (mobiReaderStyle) {
            // Match the default HTML heading sizes used by MuPDF's EPUB layout.
            const float headingSizes[] = {2.f, 1.5f, 1.17f, 1.f, 0.83f, 0.67f};
            fontSize = CurrFont()->GetSize();
            if (rule.fontSizeUnit == StyleRule::inherit) {
                fontSize *= headingSizes[level];
            }
        }
        float limit = 0;
        if (mobiReaderStyle) {
            const float limits[] = {1.8f, 1.4f, 1.2f, 1.2f, 1.1f, 1.f};
            limit = defaultFontSize * limits[level];
            fontSize = std::min(fontSize, limit);
        }
        FontStyle headingFontStyle = FontStyleBold;
        if (cjkTypography && IsCjkSansFaceW(CurrFont()->GetName()) && !CurrStyle()->emphasisBold) {
            headingFontStyle = FontStyleRegular;
        }
        SetFontBasedOn(CurrFont(), headingFontStyle, fontSize);
        CurrStyle()->headingLimit = limit;
        CurrStyle()->breakAfter = kf8Layout && rule.breakAfter == 1;

        size_t headingStyle = styleStack.size() - 1;
        ApplyStyleRule(rule);
        if (mobiReaderStyle && styleStack.size() > headingStyle + 1) {
            styleStack.RemoveAt(headingStyle);
        }
        CurrStyle()->headingBottomEm = rule.marginBottomEm;
        CurrStyle()->headingBorder = rule.borderBottom;
        CurrStyle()->headingPaddingEm = std::max(0.f, rule.paddingBottomEm);
        float paddingTop = std::max(0.f, rule.paddingTopEm) * CurrFont()->GetSize() * gfx->GetDpiY() / 72.f;
        if (currY > 0) {
            float em = CurrFont()->GetSize() * gfx->GetDpiY() / 72.f;
            float top = rule.marginTopEm >= 0 ? rule.marginTopEm * em : fontSize / 2;
            // Keep room for the heading and at least one following line.
            if (mobiReaderStyle &&
                currY + top + paddingTop + rule.borderTop.width + (2.5f + std::max(0.f, rule.marginBottomEm)) * em >
                    pageDy)
                ForceNewPage();
            else
                currY += top;
        }
        drawBorder(rule.borderTop);
        currY += paddingTop;
        if (AlignAttr::NotFound == rule.textAlign) {
            bool centerHeading = mobiReaderStyle && (t->tag == Tag_H1 || t->tag == Tag_H2);
            rule.textAlign = GetAlignAttr(t, centerHeading ? AlignAttr::Center : AlignAttr::Left);
        }
        CurrStyle()->align = rule.textAlign;
    }
}

void HtmlFormatter::HandleTagList(HtmlToken* t) {
    FlushCurrLine(true);
    if (t->IsStartTag()) {
        listDepth++;
    } else if (t->IsEndTag() && listDepth > 0) {
        listDepth--;
    }
    currX = NewLineX();
}

void HtmlFormatter::HandleTagPre(HtmlToken* t) {
    FlushCurrLine(true);
    if (t->IsStartTag()) {
        SetFont(L"Courier New", (FontStyle)CurrFont()->GetStyle());
        CurrStyle()->align = AlignAttr::Left;
        preFormatted = true;
    } else if (t->IsEndTag()) {
        RevertStyleChange();
        preFormatted = false;
    }
}

StyleRule* HtmlFormatter::FindStyleRule(HtmlTag tag, const char* clazz, size_t clazzLen) {
    u32 classHash = clazz ? MurmurHash2(clazz, clazzLen) : 0;
    for (size_t i = 0; i < styleRules.size(); i++) {
        StyleRule& rule = styleRules.at(i);
        if (tag == rule.tag && classHash == rule.classHash) {
            return &rule;
        }
    }
    return nullptr;
}

StyleRule HtmlFormatter::ComputeStyleRule(HtmlToken* t) {
    StyleRule rule;
    // get style rules ordered by specificity
    StyleRule* prevRule = FindStyleRule(Tag_Body, nullptr, 0);
    if (prevRule) {
        rule.Merge(*prevRule);
        if (mobiReaderStyle) {
            // The reader's base size wins on body, as in the EPUB reader CSS.
            rule.fontSizeUnit = StyleRule::inherit;
            rule.fontFamily[0] = rule.cssFamily[0] = 0;
        }
    }
    prevRule = FindStyleRule(Tag_Any, nullptr, 0);
    if (prevRule) {
        rule.Merge(*prevRule);
    }
    prevRule = FindStyleRule(t->tag, nullptr, 0);
    if (prevRule) {
        rule.Merge(*prevRule);
    }
    AttrInfo* attr = t->GetAttrByName("class");
    if (attr) {
        // Class order in the markup does not determine CSS precedence.
        Vec<u32> classes;
        size_t pos = 0;
        while (pos < attr->valLen) {
            while (pos < attr->valLen && str::IsWs(attr->val[pos])) pos++;
            size_t start = pos;
            while (pos < attr->valLen && !str::IsWs(attr->val[pos])) pos++;
            if (pos > start) classes.Append(MurmurHash2(attr->val + start, pos - start));
        }
        HtmlTag levels[] = {Tag_Any, t->tag};
        for (auto tag : levels) {
            for (auto& candidate : styleRules) {
                if (candidate.tag == tag && candidate.classHash && classes.Contains(candidate.classHash))
                    rule.Merge(candidate);
            }
        }
    }
    attr = t->GetAttrByName("style");
    if (attr) {
        StyleRule newRule = StyleRule::Parse(attr->val, attr->valLen, readerTypographyKind, mobiReaderStyle);
        rule.Merge(newRule);
    }
    return rule;
}

void HtmlFormatter::ParseStyleSheet(const char* data, size_t len) {
    CssPullParser parser(data, len);
    while (parser.NextRule()) {
        const CssSelector* sel = parser.NextSelector();
        if (!sel) continue;
        if (str::EqNIx(sel->s, sel->sLen, "@font-face")) {
            HandleFontFace(parser);
            continue;
        }
        StyleRule rule = StyleRule::Parse(&parser, readerTypographyKind, mobiReaderStyle);
        do {
            if (Tag_NotFound == sel->tag) {
                continue;
            }
            StyleRule* prevRule = FindStyleRule(sel->tag, sel->clazz, sel->clazzLen);
            if (prevRule) {
                prevRule->Merge(rule);
            } else {
                rule.tag = sel->tag;
                rule.classHash = sel->clazz ? MurmurHash2(sel->clazz, sel->clazzLen) : 0;
                styleRules.Append(rule);
            }
        } while ((sel = parser.NextSelector()) != nullptr);
    }
}

void HtmlFormatter::HandleTagStyle(HtmlToken* t) {
    if (!t->IsStartTag()) {
        return;
    }
    AttrInfo* attr = t->GetAttrByName("type");
    if (attr && !attr->ValIs("text/css")) {
        return;
    }

    const char* start = t->s + t->sLen + 1;
    while (t && !t->IsError() && (!t->IsEndTag() || t->tag != Tag_Style)) {
        t = htmlParser->Next();
    }
    if (!t || !t->IsEndTag() || Tag_Style != t->tag) {
        return;
    }
    const char* end = t->s - 2;
    ReportIf(start > end);
    ParseStyleSheet(start, end - start);
    UpdateTagNesting(t);
}

// returns true if prev can't contain curr and should thus be closed
static bool AutoCloseOnOpen(HtmlTag curr, HtmlTag prev) {
    ReportIf(IsInlineTag(curr));
    // always start afresh for a new <body>
    if (Tag_Body == curr) {
        return true;
    }
    // allow <div>s to be contained within inline tags
    // (e.g. <i><div>...</div></i> from pg12.mobi)
    if (Tag_Div == curr) {
        return false;
    }

    switch (prev) {
        case Tag_Dd:
        case Tag_Dt:
            return Tag_Dd == curr || Tag_Dt == curr;
        case Tag_H1:
        case Tag_H2:
        case Tag_H3:
        case Tag_H4:
        case Tag_H5:
        case Tag_H6:
            return IsTagH(curr);
        case Tag_Lh:
        case Tag_Li:
            return Tag_Lh == curr || Tag_Li == curr;
        case Tag_P:
            return true; // <p> can't contain any block-level elements
        case Tag_Td:
        case Tag_Tr:
            return Tag_Tr == curr;
        default:
            return IsInlineTag(prev);
    }
}

void HtmlFormatter::AutoCloseTags(size_t count) {
    keepTagNesting = true; // prevent recursion
    HtmlToken tok{};
    tok.type = HtmlToken::EndTag;
    tok.sLen = 0;
    // let HandleHtmlTag clean up (in reverse order)
    for (size_t i = 0; i < count; i++) {
        tok.tag = tagNesting.Pop();
        HandleHtmlTag(&tok);
    }
    keepTagNesting = false;
}

void HtmlFormatter::UpdateTagNesting(HtmlToken* t) {
    ReportIf(!t->IsTag());
    if (keepTagNesting || Tag_NotFound == t->tag || t->IsEmptyElementEndTag() || IsTagSelfClosing(t->tag)) {
        return;
    }

    size_t idx = tagNesting.size();
    bool isInline = IsInlineTag(t->tag);
    if (t->IsStartTag()) {
        if (IsInlineTag(t->tag)) {
            tagNesting.Append(t->tag);
            return;
        }
        // close all tags that can't contain this new block-level tag
        for (; idx > 0 && AutoCloseOnOpen(t->tag, tagNesting.at(idx - 1)); idx--) {
            // no-op
        }
    } else {
        // close all tags that were contained within the current tag
        // (for inline tags just up to the next block-level tag)
        for (; idx > 0 && (!isInline || IsInlineTag(tagNesting.at(idx - 1))) && t->tag != tagNesting.at(idx - 1);
             idx--) {
            // no-op
        }
        if (0 == idx || tagNesting.at(idx - 1) != t->tag) {
            return;
        }
    }

    AutoCloseTags(tagNesting.size() - idx);

    if (t->IsStartTag()) {
        tagNesting.Append(t->tag);
    } else {
        ReportIf(!t->IsEndTag() || t->tag != tagNesting.Last());
        tagNesting.Pop();
    }
}

void HtmlFormatter::HandleHtmlTag(HtmlToken* t) {
    ReportIf(!t->IsTag());

    UpdateTagNesting(t);

    HtmlTag tag = t->tag;
    if (Tag_P == tag) {
        HandleTagP(t);
    } else if (Tag_Hr == tag) {
        EmitHr();
    } else if ((Tag_B == tag) || (Tag_Strong == tag)) {
        if (t->IsStartTag()) {
            bool prevEmphasis = CurrStyle()->emphasisBold;
            size_t styleDepth = styleStack.size();
            CurrStyle()->emphasisBold = true;
            ChangeFontStyle(FontStyleBold, true);
            if (styleStack.size() > styleDepth) {
                styleStack[styleDepth - 1].emphasisBold = prevEmphasis;
            }
        } else {
            ChangeFontStyle(FontStyleBold, false);
        }
    } else if ((Tag_I == tag) || (Tag_Em == tag)) {
        ChangeFontStyle(FontStyleItalic, t->IsStartTag());
    } else if (Tag_U == tag) {
        if (!currLinkIdx) {
            ChangeFontStyle(FontStyleUnderline, t->IsStartTag());
        }
    } else if (Tag_Strike == tag) {
        ChangeFontStyle(FontStyleStrikeout, t->IsStartTag());
    } else if (Tag_Br == tag) {
        HandleTagBr();
    } else if (Tag_Font == tag) {
        HandleTagFont(t);
    } else if (Tag_A == tag) {
        HandleTagA(t);
    } else if (Tag_Blockquote == tag) {
        // TODO: implement me
        HandleTagList(t);
    } else if (Tag_Div == tag) {
        // TODO: implement me
        HandleTagP(t, true);
    } else if (IsTagH(tag)) {
        HandleTagHx(t);
    } else if (Tag_Sup == tag) {
        // TODO: implement me
    } else if (Tag_Sub == tag) {
        // TODO: implement me
    } else if (Tag_Span == tag) {
        if (t->IsStartTag()) {
            StyleRule rule = ComputeStyleRule(t);
            size_t depth = styleStack.size();
            ApplyStyleRule(rule);
            if (mobiReaderStyle && styleStack.size() == depth) {
                SetAlignment(CurrStyle()->align);
            }
        } else if (t->IsEndTag()) {
            RevertStyleChange();
        }
    } else if (Tag_Center == tag) {
        HandleTagP(t, true);
        if (!t->IsEndTag()) {
            CurrStyle()->align = AlignAttr::Center;
        }
    } else if ((Tag_Ul == tag) || (Tag_Ol == tag)) {
        HandleTagList(t);
    } else if (Tag_Li == tag) {
        // TODO: display bullet/number
        FlushCurrLine(true);
    } else if (Tag_Dt == tag) {
        FlushCurrLine(true);
        ChangeFontStyle(FontStyleBold, t->IsStartTag());
        if (t->IsStartTag()) {
            CurrStyle()->align = AlignAttr::Left;
        }
    } else if (Tag_Dd == tag) {
        // TODO: separate indentation from list depth
        HandleTagList(t);
    } else if (Tag_Table == tag) {
        // TODO: implement me
        HandleTagList(t);
    } else if (Tag_Tr == tag) {
        // display tables row-by-row for now
        FlushCurrLine(true);
        if (t->IsStartTag()) {
            SetAlignment(AlignAttr::Left);
        } else if (t->IsEndTag()) {
            RevertStyleChange();
        }
    } else if (Tag_Code == tag || Tag_Tt == tag) {
        if (t->IsStartTag()) {
            SetFont(L"Courier New", (FontStyle)CurrFont()->GetStyle());
        } else if (t->IsEndTag()) {
            RevertStyleChange();
        }
    } else if (Tag_Pre == tag) {
        HandleTagPre(t);
    } else if (Tag_Img == tag) {
        HandleTagImg(t);
    } else if (Tag_Pagebreak == tag) {
        // not really a HTML tag, but many ebook
        // formats use it
        HandleTagPagebreak(t);
    } else if (Tag_Link == tag) {
        HandleTagLink(t);
    } else if (Tag_Style == tag) {
        HandleTagStyle(t);
    } else {
        // TODO: temporary debugging
        // lf("unhandled tag: %d", tag);
    }

    // any tag could contain anchor information
    HandleAnchorAttr(t);
    // any tag could contain a reading direction change
    HandleDirAttr(t);
}

void HtmlFormatter::HandleText(HtmlToken* t) {
    ReportIf(!t->IsText());
    HandleText(t->s, t->sLen);
}

void HtmlFormatter::HandleText(const char* s, size_t sLen) {
    const char* curr = s;
    const char* end = s + sLen;

    if (preFormatted) {
        // don't collapse whitespace and respect text newlines
        while (curr < end) {
            const char* text = curr;
            currReparseIdx = curr - htmlParser->Start();
            // skip to the next newline
            for (; curr < end && *curr != '\n'; curr++) {
                ;
            }
            if (curr < end && curr > text && *(curr - 1) == '\r') {
                curr--;
            }
            EmitTextRun(text, curr);
            if ('\n' == *curr || '\r' == *curr) {
                curr += '\r' == *curr ? 2 : 1;
                HandleTagBr();
            }
        }
        return;
    }

    // break text into runs i.e. chunks that are either all
    // whitespace or all non-whitespace
    while (curr < end) {
        // collapse multiple, consecutive white-spaces into a single space
        currReparseIdx = curr - htmlParser->Start();
        bool skipped = SkipWs(curr, end);
        if (skipped && !replaceLeadingParagraphWhitespace) {
            EmitElasticSpace();
        }

        const char* text = curr;
        currReparseIdx = curr - htmlParser->Start();
        skipped = SkipNonWs(curr, end);
        if (skipped) {
            if (BeforeTextRun(text, (size_t)(curr - text))) {
                EmitTextRun(text, curr);
            }
        }
    }
}

// we ignore the content of <head>, <script>, <style> and <title> tags
bool HtmlFormatter::IgnoreText() {
    for (HtmlTag& tag : tagNesting) {
        if ((Tag_Head == tag) || (Tag_Script == tag) || (Tag_Style == tag) || (Tag_Title == tag)) {
            return true;
        }
    }
    return false;
}

// empty page is one that consists of only invisible instructions
bool HtmlFormatter::IsEmptyPage(HtmlPage* p) {
    if (!p) {
        return false;
    }
    for (DrawInstr& i : p->instructions) {
        // if a page only consits of lines we consider it empty. It's different
        // than what Kindle does but I don't see the purpose of showing such
        // pages to the user
        if (DrawInstrType::Line == i.type) {
            continue;
        }
        if (IsVisibleDrawInstr(i)) {
            return false;
        }
    }
    // all instructions were invisible
    return true;
}

// Return the next parsed page. Returns nullptr if finished parsing.
// For simplicity of implementation, we parse xml text node or
// xml element at a time. This might cause a creation of one
// or more pages, which we remeber and send to the caller
// if we detect accumulated pages.
HtmlPage* HtmlFormatter::Next(bool skipEmptyPages) {
    InterlockedIncrement(&gAllowAllocFailure);
    defer {
        InterlockedDecrement(&gAllowAllocFailure);
    };

    int loopCount = 0;
    for (;;) {
        loopCount++;
        // send out all pages accumulated so far
        while (pagesToSend.size() > 0) {
            HtmlPage* ret = pagesToSend.PopAt(0);
            pageCount++;
            if ((skipEmptyPages || kf8Layout) && IsEmptyPage(ret)) {
                delete ret;
            } else {
                return ret;
            }
        }
        // we can call ourselves recursively to send outstanding
        // pages after parsing has finished so this is to detect
        // that case and really end parsing
        if (finishedParsing) {
            return nullptr;
        }
        HtmlToken* t = htmlParser->Next();
        if (!t || t->IsError()) {
            break;
        }

        currReparseIdx = t->GetReparsePoint() - htmlParser->Start();
        ReportIf(!ValidReparseIdx(currReparseIdx, htmlParser));
        OnParserProgress();
        if (t->IsTag()) {
            HandleHtmlTag(t);
        } else if (!IgnoreText()) {
            HandleText(t);
        }
    }
    // force layout of the last line
    AutoCloseTags(tagNesting.size());
    FlushCurrLine(true);

    UpdateLinkBboxes(currPage);
    pagesToSend.Append(currPage);
    currPage = nullptr;
    // call ourselves recursively to return accumulated pages
    finishedParsing = true;
    return Next();
}

// convenience method to format the whole html
Vec<HtmlPage*>* HtmlFormatter::FormatAllPages(bool skipEmptyPages) {
    Vec<HtmlPage*>* pages = new Vec<HtmlPage*>();
    for (HtmlPage* pd = Next(skipEmptyPages); pd; pd = Next(skipEmptyPages)) {
        pages->Append(pd);
    }
    return pages;
}

// TODO: draw link in the appropriate format (blue text, underlined, should show hand cursor when
// mouse is over a link. There's a slight complication here: we only get explicit information about
// strings, not about the whitespace and we should underline the whitespace as well. Also the text
// should be underlined at a baseline
static bool DrawInstrHasCharRelX(const DrawInstr& di, int strLen) {
    if (!di.charRelX || di.charRelXLen <= 0 || di.charRelXLen != strLen) {
        return false;
    }
    if (di.charRelX[strLen] <= di.charRelX[0]) {
        return false;
    }
    for (int k = 0; k < strLen; k++) {
        if (di.charRelX[k + 1] <= di.charRelX[k]) {
            return false;
        }
    }
    return true;
}

// Per-glyph drawing (DrawWithCharRelX) is needed for CJK cell alignment only.
// Latin text must use whole-run Draw(); per-glyph GenericTypographic breaks narrow letters.
static bool RunNeedsPerGlyphDraw(const WCHAR* s, size_t len) {
    for (size_t k = 0; k < len; k++) {
        if (IsCjkChar(s[k])) {
            return true;
        }
    }
    return false;
}

void DrawHtmlPage(Graphics* g, mui::ITextRender* textDraw, Vec<DrawInstr>* drawInstructions, float offX, float offY,
                  bool showBbox, Color textColor, bool* abortCookie, Color linkColor, bool processDarkImages) {
    if (linkColor.GetValue() == 0) {
        linkColor = textColor;
    }
    Pen debugPen(Color(255, 0, 0), 1);
    // Pen linePen(Color(0, 0, 0), 2.f);
    Pen linePen(Color(0x5F, 0x4B, 0x32), 2.f);

    // GDI text rendering suffers terribly if we call GetHDC()/ReleaseHDC() around every
    // draw, so first draw text and then paint everything else
    textDraw->SetTextColor(textColor);
#if 0
    auto t = TimeGet();
#endif
    textDraw->Lock();
    size_t linkDepth = 0;
    for (DrawInstr& i : *drawInstructions) {
        RectF bbox = i.bbox;
        bbox.x += offX;
        bbox.y += offY;
        if (DrawInstrType::LinkStart == i.type) {
            linkDepth++;
        } else if (DrawInstrType::LinkEnd == i.type) {
            if (linkDepth > 0) {
                linkDepth--;
            }
        } else if (DrawInstrType::String == i.type || DrawInstrType::RtlString == i.type) {
            WCHAR* buf = ToWStrTemp(i.str.s, i.str.len);
            size_t strLen = str::Len(buf);
            // soft hyphens should not be displayed
            strLen -= str::RemoveCharsInPlace(buf, L"\xad");
            textDraw->SetTextColor(linkDepth > 0 ? linkColor : textColor);
            bool isRtl = DrawInstrType::RtlString == i.type;
            mui::TextRenderMethod m = textDraw->method;
            bool useRelDraw = DrawInstrHasCharRelX(i, (int)strLen) && RunNeedsPerGlyphDraw(buf, strLen);
            if (m == mui::TextRenderMethod::Gdi && useRelDraw) {
                static_cast<mui::TextRenderGdi*>(textDraw)->DrawWithCharRelX(buf, (int)strLen, ToGdipRectF(bbox),
                                                                             i.charRelX, isRtl);
            } else if ((m == mui::TextRenderMethod::Gdiplus || m == mui::TextRenderMethod::GdiplusQuick) &&
                       useRelDraw) {
                static_cast<mui::TextRenderGdiplus*>(textDraw)->DrawWithCharRelX(buf, (int)strLen, ToGdipRectF(bbox),
                                                                                 i.charRelX, i.charRelXLen, isRtl);
            } else {
                textDraw->Draw(buf, strLen, ToGdipRectF(bbox), isRtl);
            }
        } else if (DrawInstrType::SetFont == i.type) {
            mui::CachedFont* font = i.font;
            if (font && font->GetName()) {
                font = font->ForCurrentThread();
            }
            textDraw->SetFont(font);
        }
        if (abortCookie && *abortCookie) {
            break;
        }
    }
    textDraw->Unlock();
#if 0
        double dur = TimeSinceInMs(t);
        logf("DrawHtmlPage: textDraw %.2f ms\n", dur);
#endif

    Status status;
    auto imageStrategy = processDarkImages ? GetPdfImageDarkStrategy() : PdfImageDarkStrategy::Original;
    DarkModePalette imagePalette{};
    if (imageStrategy != PdfImageDarkStrategy::Original) {
        imagePalette = PdfDarkModeThemePalette();
    }
    for (DrawInstr& i : *drawInstructions) {
        RectF bbox = i.bbox;
        bbox.x += offX;
        bbox.y += offY;
        if (DrawInstrType::Line == i.type) {
            // hr is a line drawn in the middle of bounding box
            float y = floorf(bbox.y + bbox.dy / 2.f + 0.5f);
            Gdiplus::PointF p1(bbox.x, y);
            Gdiplus::PointF p2(bbox.x + bbox.dx, y);
            if (showBbox) {
                status = g->DrawRectangle(&debugPen, ToGdipRectF(bbox));
                ReportIf(status != Ok);
            }
            if (i.border.width > 0) {
                Pen borderPen(Color(i.border.color), i.border.width);
                if (i.border.dashed) borderPen.SetDashStyle(Gdiplus::DashStyleDash);
                status = g->DrawLine(&borderPen, p1, p2);
            } else
                status = g->DrawLine(&linePen, p1, p2);
            ReportIf(status != Ok);
        } else if (DrawInstrType::Image == i.type) {
            // TODO: cache the bitmap somewhere (?)
            Bitmap* bmp = BitmapFromDataForDarkEbook(i.GetImage(), imageStrategy, imagePalette);
            if (!bmp) {
                bmp = BitmapFromData(i.GetImage());
            }
            if (bmp) {
                status = g->DrawImage(bmp, ToGdipRectF(bbox), 0, 0, (float)bmp->GetWidth(), (float)bmp->GetHeight(),
                                      UnitPixel);
                // GDI+ sometimes seems to succeed in loading an image because it lazily decodes it
                ReportIf(status != Ok && status != Win32Error);
            }
            delete bmp;
        } else if (DrawInstrType::LinkStart == i.type) {
            // links are clickable; no underline (match common Chinese ebook readers)
        } else if (DrawInstrType::String == i.type || DrawInstrType::RtlString == i.type) {
            if (showBbox) {
                status = g->DrawRectangle(&debugPen, ToGdipRectF(bbox));
                ReportIf(status != Ok);
            }
        } else if (DrawInstrType::LinkEnd == i.type) {
            // TODO: set text color back again
        } else if ((DrawInstrType::ElasticSpace == i.type) || (DrawInstrType::FixedSpace == i.type) ||
                   (DrawInstrType::SetFont == i.type) || (DrawInstrType::Anchor == i.type)) {
            // ignore
        } else {
            ReportIf(true);
        }
        if (abortCookie && *abortCookie) {
            break;
        }
    }
}

static mui::TextRenderMethod gTextRenderMethod = mui::TextRenderMethod::Gdi;
// static mui::TextRenderMethod gTextRenderMethod = mui::TextRenderMethodGdiplus;

mui::TextRenderMethod GetTextRenderMethod() {
    return gTextRenderMethod;
}

void SetTextRenderMethod(mui::TextRenderMethod method) {
    gTextRenderMethod = method;
}

HtmlFormatterArgs* CreateFormatterDefaultArgs(int dx, int dy, Arena* textAllocator) {
    HtmlFormatterArgs* args = new HtmlFormatterArgs();
    args->SetFontName(L"Georgia");
    args->fontSize = 12.5f;
    args->pageDx = (float)dx;
    args->pageDy = (float)dy;
    args->textAllocator = textAllocator;
    args->textRenderMethod = GetTextRenderMethod();
    return args;
}
