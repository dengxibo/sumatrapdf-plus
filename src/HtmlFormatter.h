/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

#ifndef HtmlFormatter_h
#define HtmlFormatter_h

#include "utils/BaseUtil.h"

struct EpubParagraphLayout;
enum class EbookTypographyKind;

using Gdiplus::ARGB;
using Gdiplus::Bitmap;
using Gdiplus::Color;
using Gdiplus::FontFamily;
using Gdiplus::FontStyleBold;
using Gdiplus::FontStyleItalic;
using Gdiplus::FontStyleRegular;
using Gdiplus::FontStyleStrikeout;
using Gdiplus::FontStyleUnderline;
using Gdiplus::Graphics;
using Gdiplus::Matrix;
using Gdiplus::MatrixOrderAppend;
using Gdiplus::Ok;
using Gdiplus::Pen;
using Gdiplus::SolidBrush;
using Gdiplus::Status;
using Gdiplus::UnitPixel;
using Gdiplus::Win32Error;

// Layout information for a given page is a list of
// draw instructions that define what to draw and where.
enum class DrawInstrType {
    Unknown = 0,
    // a piece of text
    String = 1,
    // elastic space takes at least spaceDx pixels but can take more
    // if a line is justified
    ElasticSpace,
    // a fixed space takes a fixed amount of pixels. It's used e.g.
    // to implement paragraph indentation
    FixedSpace,
    // a horizontal line
    Line,
    // change current font
    SetFont,
    // an image (raw data for e.g. BitmapFromData)
    Image,
    // marks the beginning of a link (<a> tag)
    LinkStart,
    // marks end of the link (must have matching InstrLinkStart)
    LinkEnd,
    // marks an anchor an internal link might refer to
    Anchor,
    // same as InstrString but for RTL text
    RtlString,
};

struct HeadingBorder {
    float width;
    u32 color;
    bool dashed;
};

struct DrawInstr {
    DrawInstrType type{DrawInstrType::Unknown};
    bool alignToTextMiddle = false;
    float scriptOffset = 0;
    union {
        // info specific to a given instruction
        // InstrString, InstrLinkStart, InstrAnchor, InstrRtlString, InstrImage
        struct {
            const char* s;
            size_t len;
        } str{nullptr, 0};
        HeadingBorder border;
        mui::CachedFont* font; // InstrSetFont
    };
    RectF bbox{}; // common to most instructions

    // Per-character cumulative x within bbox.dx for String/RtlString (layout-time
    // measurement on the formatter thread). charRelX[k] is the x offset of wchar k;
    // charRelX[charRelXLen] == bbox.dx. Allocated from the formatter arena.
    float* charRelX = nullptr;
    int charRelXLen = 0;

    // Stable range in the formatter's visible UTF-16 text stream. Unlike page
    // and instruction indexes, this survives typography and viewport changes.
    int textOffset = -1;
    int textLen = 0;

    DrawInstr() = default;

    explicit DrawInstr(DrawInstrType t, RectF bbox = {}) : type(t), bbox(bbox) {}
    ByteSlice GetImage() {
        ReportIf(type != DrawInstrType::Image);
        return {(u8*)str.s, str.len};
    }

    // helper constructors for instructions that need additional arguments
    static DrawInstr Str(const char* s, size_t len, RectF bbox, bool rtl = false);
    static DrawInstr Image(const ByteSlice&, RectF bbox);
    static DrawInstr SetFont(mui::CachedFont* font);
    static DrawInstr FixedSpace(float dx);
    static DrawInstr LinkStart(const char* s, size_t len);
    static DrawInstr Anchor(const char* s, size_t len, RectF bbox);
};

class CssPullParser;

struct StyleRule {
    HtmlTag tag = Tag_NotFound;
    u32 classHash = 0;

    enum Unit {
        px,
        pt,
        em,
        inherit,
        rem
    };

    float lineHeightEm = 0;
    float textIndent = 0;
    Unit textIndentUnit = inherit;
    AlignAttr textAlign = AlignAttr::NotFound;

    // Rules are copied by value for grouped selectors and the style cascade.
    WCHAR fontFamily[LF_FACESIZE]{};
    WCHAR cssFamily[LF_FACESIZE]{};
    HeadingBorder borderTop{}, borderBottom{};
    float paddingTopEm = -1, paddingBottomEm = -1;
    int breakBefore = -1;
    int breakAfter = -1;
    float marginTopEm = -1;
    float marginBottomEm = -1;
    float fontSize = -1;
    Unit fontSizeUnit = inherit;
    int fontBold = -1;
    int fontItalic = -1;

    StyleRule() = default;

    void Merge(StyleRule& source);

    static StyleRule Parse(CssPullParser* parser, EbookTypographyKind kind, bool mobiReaderStyle);
    static StyleRule Parse(const char* s, size_t len, EbookTypographyKind kind, bool mobiReaderStyle);
};

struct DrawStyle {
    float scriptOffset = 0;
    float scriptSize = 0;
    bool kindleBreakMarker = false;
    bool breakAfter = false;
    float headingLimit = 0;
    HeadingBorder headingBorder{};
    float headingPaddingEm = 0;
    float headingBottomEm = -1;
    float lineHeightEm = 0;
    mui::CachedFont* font = nullptr;
    AlignAttr align{AlignAttr::NotFound};
    bool dirRtl = false;
    bool emphasisBold = false;
};

struct IPageElement;

struct HtmlPage {
    bool startsMobiSection = false;
    explicit HtmlPage(int reparseIdx = 0) : reparseIdx(reparseIdx) {}

    Vec<DrawInstr> instructions;
    // if we start parsing html again from reparseIdx, we should
    // get the same instructions. reparseIdx is an offset within
    // html data
    // TODO: reparsing from reparseIdx can lead to different styling
    // due to internal state of HtmlFormatter not being properly set
    int reparseIdx;

    Vec<IPageElement*> elements;
    bool gotElements = false;
};

// just to pack args to HtmlFormatter
struct HtmlFormatterArgs {
    HtmlFormatterArgs() = default;
    Vec<mui::DocumentFont*>* documentFonts = nullptr;

    float pageDx = 0;
    float pageDy = 0;

    void SetFontName(const WCHAR* s) { fontName.SetCopy(s); }

    const WCHAR* GetFontName() const { return fontName; }

    float fontSize = 0;

    /* Most of the time string DrawInstr point to original html text
       that is read-only and outlives us. Sometimes (e.g. when resolving
       html entities) we need a modified text. This allocator is
       used to allocate this text. */
    Arena* textAllocator = nullptr;

    mui::TextRenderMethod textRenderMethod = mui::TextRenderMethod::Gdiplus;

    ByteSlice htmlStr;

    // we start parsing from htmlStr + reparseIdx
    int reparseIdx = 0;

    AutoFreeWStr fontName;
};

class HtmlPullParser;
struct HtmlToken;
struct CssSelector;

class HtmlFormatter {
  protected:
    void HandleTagBr();
    void HandleTagP(HtmlToken* t, bool isDiv = false);
    virtual float ParagraphIndentHint(HtmlToken*) { return -1.f; }
    virtual const EpubParagraphLayout* GetParagraphLayoutOverride(HtmlToken*, AlignAttr) { return nullptr; }
    // 图注 sits under a centered illustration. Body indent would pin it to the left margin.
    virtual bool IsFigureCaption(HtmlToken*) { return false; }
    const EpubParagraphLayout* paragraphLayoutOverride = nullptr;
    // Document-wide layout for MOBI. <p> still uses paragraphLayoutOverride;
    // books whose paragraphs are only <br> never open a <p>, so line spacing
    // and justification read this instead.
    const EpubParagraphLayout* bodyParagraphLayout = nullptr;
    bool replaceLeadingParagraphWhitespace = false;
    bool paragraphHasContent = false;
    bool firstBodyLine = false;
    int bodyLinesOnPage = 0;
    size_t lastLineIndex = 0;
    float lastLineTop = 0;
    ptrdiff_t lastLineSource = -1;
    mui::CachedFont* lastLineFont = nullptr;
    void HandleTagFont(HtmlToken* t);
    bool HandleTagA(HtmlToken* t, const char* linkAttr = "href", const char* attrNS = nullptr);
    void HandleTagHx(HtmlToken* t);
    void HandleTagList(HtmlToken* t);
    void HandleTagPre(HtmlToken* t);
    void HandleTagStyle(HtmlToken* t);

    void HandleAnchorAttr(HtmlToken* t, bool idsOnly = false);
    void HandleDirAttr(HtmlToken* t);

    void AutoCloseTags(size_t count);
    void UpdateTagNesting(HtmlToken* t);
    virtual void HandleHtmlTag(HtmlToken* t);
    void HandleText(HtmlToken* t);
    void HandleText(const char* s, size_t sLen);
    // blank convenience methods to override
    virtual void HandleTagImg(HtmlToken* t) {}
    virtual void HandleTagPagebreak(HtmlToken*) {}
    virtual void HandleTagLink(HtmlToken*) {}

    float CurrLineDx();
    float CurrLineDy();
    float NewLineX() const;
    virtual float ListIndentDx() const { return 15.f * listDepth; }
    virtual float ExtraParagraphDy();
    void LayoutLeftStartingAt(float offX);
    void JustifyLineBoth();
    void JustifyCurrLine(AlignAttr align);
    bool FlushCurrLine(bool isParagraphBreak);
    // A centered paragraph is one block. After two or more lines, shorter lines
    // share the left edge of the longest line instead of each sitting in the middle.
    void RealignCenteredParagraph();
    Vec<size_t> centerLineStarts;
    void UpdateLinkBboxes(HtmlPage* page);

    // maxSize is a ceiling. allowEnlarge is only for a low-resolution cover thumbnail.
    bool EmitImage(const ByteSlice* img, const SizeF* maxSize = nullptr, bool center = false,
                   bool allowEnlarge = false);
    void EmitHr();
    void EmitTextRun(const char* s, const char* end, bool allowScriptSplit = true, bool trackSourcePos = true);
    void EmitMixedScriptTextRun(const char* s, const char* end);
    void EmitElasticSpace();
    void EmitParagraph(float indent);
    void EmitEmptyLine(float lineDy);
    void EmitNewPage();
    void ForceNewPage();
    bool EnsureDx(float dx);

    DrawStyle* CurrStyle() { return &styleStack.Last(); }
    mui::CachedFont* CurrFont() { return CurrStyle()->font; }
    struct FontBinding {
        WCHAR alias[LF_FACESIZE]{};
        mui::DocumentFont* source = nullptr;
    };
    Vec<FontBinding> fontBindings;
    void SetFont(const WCHAR* fontName, FontStyle fs, float fontSize = -1, mui::DocumentFont* source = nullptr);
    void SetFontBasedOn(mui::CachedFont* origFont, FontStyle fs, float fontSize = -1);
    void ChangeFontStyle(FontStyle fs, bool addStyle);
    void SetAlignment(AlignAttr align);
    void RevertStyleChange();

    virtual void HandleFontFace(CssPullParser&) {}
    void ParseStyleSheet(const char* data, size_t len);
    StyleRule* FindStyleRule(HtmlTag tag, const char* clazz, size_t clazzLen);
    StyleRule ComputeStyleRule(HtmlToken* t);
    void ApplyStyleRule(const StyleRule& rule);

    void AppendInstr(const DrawInstr& di);
    void AppendStringInstr(const char* s, size_t utf8Len, RectF bbox, bool rtl, const WCHAR* wbuf, size_t wlen);
    bool IsCurrLineEmpty();
    void DiscardUnusedIndent();
    static size_t AdjustCjkLineBreak(const WCHAR* buf, size_t len, size_t fit);
    static bool IsEmptyPage(HtmlPage* p);
    virtual bool IgnoreText();
    virtual void OnParserProgress() {}
    virtual bool BeforeTextRun(const char* s, size_t sLen) {
        (void)s;
        (void)sLen;
        return true;
    }

    void DumpLineDebugInfo();

    // constant during layout process
    float pageDx = 0;
    float pageDy = 0;
    float lineSpacing = 0;
    float readerLineHeightEm = 0;
    EbookTypographyKind readerTypographyKind;
    bool cjkTypography = false;
    bool mobiReaderStyle = false;
    bool kf8Layout = false;
    bool headingContinuation = false;
    void Kf8PageBreak();
    float spaceDx = 0;
    Graphics* gfx = nullptr; // for measuring text
    AutoFreeWStr defaultFontName;
    float defaultFontSize = 0;
    Arena* textAllocator = nullptr;
    mui::ITextRender* textMeasure = nullptr;
    mui::TextRenderMethod textRenderMethod = mui::TextRenderMethod::GdiplusQuick;

    // Re-create GDI Graphics and textMeasure on the current thread.
    // Call this when the formatter is transferred to a different thread
    // (GDI+ Graphics objects must be created/destroyed on the same thread).
  public:
    void RecreateGfxForCurrentThread();

  protected:
    // style stack of the current line
    Vec<DrawStyle> styleStack;
    // style for the start of the next page
    DrawStyle nextPageStyle;
    // current position in a page
    float currX = 0;
    float currY = 0;
    float floatBottom = 0;
    float floatLeft = 0;
    float floatFullWidth = 0;
    float pageDxFull = 0;
    struct SideFloat {
        float top = 0;
        float bottom = 0;
        float edge = 0;
        bool right = false;
        bool used = false;
    };
    SideFloat sideFloats[6]{};
    void EndFloat(bool clear);
    // remembered when we start a new line, used when we actually
    // layout a line
    float currLineTopPadding = 0;
    // number of nested lists for indenting whole paragraphs
    int listDepth = 0;
    // set if newlines are not to be ignored
    bool preFormatted = false;
    // set if the reading direction is RTL
    bool dirRtl = false;
    // list of currently opened tags for auto-closing when needed
    Vec<HtmlTag> tagNesting;
    bool keepTagNesting = false;
    // set from CSS and to be checked by the individual tag handlers
    Vec<StyleRule> styleRules;

    // isntructions for the current line
    Vec<DrawInstr> currLineInstr;
    // reparse point of the first instructions in a current line
    ptrdiff_t currLineReparseIdx = 0;
    HtmlPage* currPage = nullptr;

    // for tracking whether we're currently inside <a> tag
    size_t currLinkIdx = 0;

    // reparse point for the current HtmlToken
    ptrdiff_t currReparseIdx = 0;

    // first-line indent already emitted for the current paragraph (MOBI width attr)
    bool paragraphIndentEmitted = false;

    HtmlPullParser* htmlParser = nullptr;

    // list of pages that we've created but haven't yet sent to client
    Vec<HtmlPage*> pagesToSend;

    bool finishedParsing = false;
    // number of pages generated so far, approximate. Only used
    // for detection of cover image duplicates in mobi formatting
    int pageCount = 0;

    // Position in the formatter's visible UTF-16 text stream.
    int textOffset = 0;

    // Paragraph-level mixed-script font policy (CJK typography): scan the current
    // paragraph HTML once to decide whether inline Latin uses the CJK or Latin font.
    ptrdiff_t paragraphStartReparseIdx = -1;
    bool paragraphScanned = false;
    bool paragraphHasCjk = false;
    HtmlTag paragraphCloseTag = Tag_NotFound;

    void BeginParagraphScope(HtmlTag closeTag);
    void EnsureParagraphCjkScanned();
    bool InlineLatinUsesCjkFont();

  public:
    explicit HtmlFormatter(HtmlFormatterArgs* args);
    HtmlFormatter(HtmlFormatter const&) = delete;
    HtmlFormatter& operator=(HtmlFormatter const&) = delete;
    virtual ~HtmlFormatter();

    HtmlPage* Next(bool skipEmptyPages = true);
    Vec<HtmlPage*>* FormatAllPages(bool skipEmptyPages = true);
};

void DrawHtmlPage(Graphics* g, mui::ITextRender* textDraw, Vec<DrawInstr>* drawInstructions, float offX, float offY,
                  bool showBbox, Color textColor, bool* abortCookie = nullptr, Color linkColor = Color((ARGB)0),
                  bool processDarkImages = false);

mui::TextRenderMethod GetTextRenderMethod();
void SetTextRenderMethod(mui::TextRenderMethod method);
HtmlFormatterArgs* CreateFormatterDefaultArgs(int dx, int dy, Arena* textAllocator = nullptr);

#endif // HtmlFormatter_h
