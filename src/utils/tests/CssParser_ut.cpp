/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

#include "utils/BaseUtil.h"
#include "utils/HtmlParserLookup.h"
#include "utils/CssParser.h"

// must be last due to assert() over-write
#include "utils/UtAssert.h"

static inline bool IsPropVal(const CssProperty* prop, const char* val) {
    return str::EqNIx(prop->s, prop->sLen, val);
}
static inline bool IsSelector(const CssSelector* sel, const char* val) {
    return str::EqNIx(sel->s, sel->sLen, val);
}

static void Test01() {
    const char* inlineCss = "color: red; text-indent: 20px; /* comment */ line-height : 1.2em;";
    CssPullParser parser(inlineCss, str::Len(inlineCss));
    const CssProperty* prop = parser.NextProperty();
    utassert(prop && Css_Color == prop->type && IsPropVal(prop, "red"));
    prop = parser.NextProperty();
    utassert(prop && Css_Text_Indent == prop->type && IsPropVal(prop, "20px"));
    prop = parser.NextProperty();
    utassert(prop && Css_Line_Height == prop->type && IsPropVal(prop, "1.2em"));
    utassert(!parser.NextProperty());
}

static void Test02() {
    const char* inlineCss = "font-family: 'Courier New', \"Times New Roman\", Arial ; font: 12pt Georgia bold";
    CssPullParser parser(inlineCss, str::Len(inlineCss));
    const CssProperty* prop = parser.NextProperty();
    utassert(prop && Css_Font_Family == prop->type && IsPropVal(prop, "'Courier New', \"Times New Roman\", Arial"));
    prop = parser.NextProperty();
    utassert(prop && Css_Font == prop->type && IsPropVal(prop, "12pt Georgia bold"));
    prop = parser.NextProperty();
    utassert(!prop);
}

static void Test03() {
    const char* simpleCss =
        "* { color: red }\np { color: blue }\n.green { color: green }\np.green { color: rgb(0,128,0) }\n";
    CssPullParser parser(simpleCss, str::Len(simpleCss));
    const CssSelector* sel = parser.NextSelector();
    utassert(!sel);
    const CssProperty* prop;

    bool ok = parser.NextRule();
    utassert(ok);
    sel = parser.NextSelector();
    utassert(sel && Tag_Any == sel->tag && !sel->clazz && IsSelector(sel, "*"));
    sel = parser.NextSelector();
    utassert(!sel);
    prop = parser.NextProperty();
    utassert(prop && Css_Color == prop->type && IsPropVal(prop, "red"));
    prop = parser.NextProperty();
    utassert(!prop);

    ok = parser.NextRule();
    utassert(ok);
    sel = parser.NextSelector();
    utassert(sel && Tag_P == sel->tag && !sel->clazz && IsSelector(sel, "p"));
    prop = parser.NextProperty();
    utassert(prop && Css_Color == prop->type && IsPropVal(prop, "blue"));
    prop = parser.NextProperty();
    utassert(!prop);

    ok = parser.NextRule();
    utassert(ok);
    sel = parser.NextSelector();
    utassert(sel && Tag_Any == sel->tag && IsSelector(sel, ".green") && str::EqNIx(sel->clazz, sel->clazzLen, "green"));
    prop = parser.NextProperty();
    utassert(prop && Css_Color == prop->type && IsPropVal(prop, "green"));
    prop = parser.NextProperty();
    utassert(!prop);

    ok = parser.NextRule();
    utassert(ok);
    sel = parser.NextSelector();
    utassert(sel && Tag_P == sel->tag && IsSelector(sel, "p.green") && str::EqNIx(sel->clazz, sel->clazzLen, "green"));
    prop = parser.NextProperty();
    utassert(prop && Css_Color == prop->type && IsPropVal(prop, "rgb(0,128,0)"));
    prop = parser.NextProperty();
    utassert(!prop);

    ok = parser.NextRule();
    utassert(!ok);
}

static void Test04() {
    const char* simpleCss = " span\n{ color: red }\n\tp /* plain paragraph */ , p#id { }";
    CssPullParser parser(simpleCss, str::Len(simpleCss));
    const CssSelector* sel;
    const CssProperty* prop;

    bool ok = parser.NextRule();
    utassert(ok);
    prop = parser.NextProperty();
    utassert(prop && Css_Color == prop->type && IsPropVal(prop, "red"));
    prop = parser.NextProperty();
    utassert(!prop);
    sel = parser.NextSelector();
    utassert(sel && Tag_Span == sel->tag && !sel->clazz && IsSelector(sel, "span"));
    sel = parser.NextSelector();
    utassert(!sel);

    ok = parser.NextRule();
    utassert(ok);
    prop = parser.NextProperty();
    utassert(!prop);
    sel = parser.NextSelector();
    utassert(sel && Tag_P == sel->tag && !sel->clazz && IsSelector(sel, "p"));
    sel = parser.NextSelector();
    utassert(sel && Tag_NotFound == sel->tag && !sel->clazz && IsSelector(sel, "p#id"));
    sel = parser.NextSelector();
    utassert(!sel);

    ok = parser.NextRule();
    utassert(!ok);
}

static void Test05() {
    const char* simpleCss = "<!-- html { ignore } @ignore this; p { } -->";
    CssPullParser parser(simpleCss, str::Len(simpleCss));
    const CssSelector* sel;
    const CssProperty* prop;

    bool ok = parser.NextRule();
    utassert(ok);
    sel = parser.NextSelector();
    utassert(sel && Tag_Html == sel->tag && !sel->clazz && IsSelector(sel, "html"));
    sel = parser.NextSelector();
    utassert(!sel);
    prop = parser.NextProperty();
    utassert(!prop);

    ok = parser.NextRule();
    utassert(ok);
    sel = parser.NextSelector();
    utassert(sel && Tag_P == sel->tag && !sel->clazz && IsSelector(sel, "p"));
    sel = parser.NextSelector();
    utassert(!sel);
    prop = parser.NextProperty();
    utassert(!prop);

    ok = parser.NextRule();
    utassert(!ok);
}

static void Test06() {
    const char* inlineCss = "block: {{ ignore this }} ; color: red; } color: blue";
    CssPullParser parser(inlineCss, str::Len(inlineCss));
    const CssProperty* prop = parser.NextProperty();
    utassert(prop && Css_Unknown == prop->type && IsPropVal(prop, "{{ ignore this }}"));
    prop = parser.NextProperty();
    utassert(prop && Css_Color == prop->type && IsPropVal(prop, "red"));
    prop = parser.NextProperty();
    utassert(!prop);
    bool ok = parser.NextRule();
    utassert(!ok);
}

static void Test07() {
    const char* simpleCss = " span\n{ color: red }\n\tp /* plain paragraph */ , p#id { }";
    CssPullParser parser(simpleCss, str::Len(simpleCss));
    bool ok = parser.NextRule();
    utassert(ok);
    ok = parser.NextRule();
    utassert(ok);
    ok = parser.NextRule();
    utassert(!ok);
}

static void Test08() {
    const char* simpleCss = "broken { brace: \"doesn't close\"; { ignore { color: red; }";
    CssPullParser parser(simpleCss, str::Len(simpleCss));
    bool ok = parser.NextRule();
    utassert(ok);
    const CssProperty* prop = parser.NextProperty();
    utassert(Css_Unknown == prop->type && IsPropVal(prop, "\"doesn't close\""));
    prop = parser.NextProperty();
    utassert(!prop);
    ok = parser.NextRule();
    utassert(!ok);
}

static void TestPublisherStyles() {
    const char* centered = "p.bodycontent-text_center-xb, .chapter_subtitle { text-align: center; }";
    CssPullParser subtitles(centered, str::Len(centered));
    utassert(subtitles.NextRule());
    auto p = subtitles.NextSelector();
    utassert(p && p->tag == Tag_P && p->clazz && str::EqNIx(p->clazz, p->clazzLen, "bodycontent-text_center-xb"));
    p = subtitles.NextSelector();
    utassert(p && p->tag == Tag_Any && p->clazz && str::EqNIx(p->clazz, p->clazzLen, "chapter_subtitle"));
    auto align = subtitles.NextProperty();
    utassert(align && align->type == Css_Text_Align && IsPropVal(align, "center"));

    const char* css =
        "@font-face {font-family: Local; src: url(kindle:embed:0001)} h1, h2 {border-top: 2px dashed #c7c7c7; "
        "border-bottom: 1px solid #aaaaaa}";
    CssPullParser parser(css, str::Len(css));
    utassert(parser.NextRule());
    auto sel = parser.NextSelector();
    utassert(sel && IsSelector(sel, "@font-face"));
    auto prop = parser.NextProperty();
    utassert(prop && prop->type == Css_Font_Family);
    prop = parser.NextProperty();
    utassert(prop && prop->type == Css_Src && IsPropVal(prop, "url(kindle:embed:0001)"));
    utassert(parser.NextRule());
    sel = parser.NextSelector();
    utassert(sel && sel->tag == Tag_H1);
    prop = parser.NextProperty();
    utassert(prop && prop->type == Css_Border_Top);
    prop = parser.NextProperty();
    utassert(prop && prop->type == Css_Border_Bottom);
    sel = parser.NextSelector();
    utassert(sel && sel->tag == Tag_H2);
}

void CssParser_UnitTests() {
    const char* breaks = "page-break-before: always; page-break-after: always";
    CssPullParser parser(breaks, str::Len(breaks));
    auto prop = parser.NextProperty();
    utassert(prop && prop->type == Css_Page_Break_Before && IsPropVal(prop, "always"));
    prop = parser.NextProperty();
    utassert(prop && prop->type == Css_Page_Break_After && IsPropVal(prop, "always"));
    TestPublisherStyles();
    Test01();
    Test02();
    Test03();
    Test04();
    Test05();
    Test06();
    Test07();
    Test08();
}
