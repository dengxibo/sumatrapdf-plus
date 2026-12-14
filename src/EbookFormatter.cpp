/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/ByteOrderDecoder.h"
#include <zlib.h>
#include "utils/ScopedWin.h"
#include "utils/GdiPlusUtil.h"
#include "utils/WinUtil.h"
#include "utils/Archive.h"
#include "utils/HtmlParserLookup.h"
#include "utils/HtmlPullParser.h"
#include "utils/CssParser.h"
#include "mui/Mui.h"

#include "wingui/UIModels.h"

#include "DocProperties.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EbookBase.h"
#include "EbookTypography.h"
#include "EbookDoc.h"
#include "PalmDbReader.h"
#include "MobiDoc.h"
#include "HtmlFormatter.h"
#include "EbookFormatter.h"
#include "utils/Log.h"

/* Mobi-specific formatting methods */

static bool TextContainsUtf8(const char* s, size_t sLen, const char* needle) {
    char* buf = str::DupTemp(s, sLen);
    return buf && strstr(buf, needle);
}

// kindle:embed:000H?mime=image/jpeg (KF8/AZW3)
bool ParseKindleResourceIndex(const char* s, size_t sLen, const char* prefix, size_t* indexOut) {
    size_t prefixLen = str::Len(prefix);
    if (sLen < prefixLen + 1 || !str::EqN(s, prefix, prefixLen)) {
        return false;
    }
    const char* p = s + prefixLen;
    size_t rem = sLen - prefixLen;
    size_t n = 0;
    while (n < rem) {
        char c = p[n];
        if (c == '?' || c == '"' || c == '\'' || c == ' ' || c == '\t') {
            break;
        }
        bool isDigit = c >= '0' && c <= '9';
        bool isUpper = c >= 'A' && c <= 'V';
        bool isLower = c >= 'a' && c <= 'v';
        if (!isDigit && !isUpper && !isLower) {
            break;
        }
        n++;
    }
    if (0 == n) {
        return false;
    }
    u64 val = 0;
    for (size_t i = 0; i < n; i++) {
        char c = p[i];
        int d = -1;
        if (c >= '0' && c <= '9') {
            d = c - '0';
        } else if (c >= 'A' && c <= 'V') {
            d = c - 'A' + 10;
        } else if (c >= 'a' && c <= 'v') {
            d = c - 'a' + 10;
        } else {
            return false;
        }
        if (val > (SIZE_MAX - d) / 32) return false;
        val = val * 32 + (u64)d;
    }
    *indexOut = (size_t)val;
    return true;
}

static bool MobiHtmlHasEarlyCoverImage(MobiDoc* doc, ByteSlice* cover);

MobiFormatter::MobiFormatter(HtmlFormatterArgs* args, MobiDoc* doc, EbookTypographyKind typographyKind,
                             bool readerStyle, EpubParagraphLayout layout)
    : HtmlFormatter(args), doc(doc), typographyKind(typographyKind), readerStyle(readerStyle), paragraphLayout(layout) {
    kf8Layout = doc && doc->IsKf8();
    documentFonts = args->documentFonts;
    // MOBI/AZW3 reads better left-aligned; justify widens CJK lines awkwardly
    styleStack.Last().align = AlignAttr::Left;
    nextPageStyle.align = AlignAttr::Left;
    if (readerStyle && paragraphLayout.HasAdjustments()) {
        bodyParagraphLayout = &paragraphLayout;
        if (paragraphLayout.alignment == 1) {
            styleStack.Last().align = AlignAttr::Left;
            nextPageStyle.align = AlignAttr::Left;
        } else if (paragraphLayout.alignment == 2) {
            styleStack.Last().align = AlignAttr::Justify;
            nextPageStyle.align = AlignAttr::Justify;
        }
        pendingBodyParagraph = paragraphLayout.firstLineIndent != 0;
    }
    if (readerStyle) {
        // Match the EPUB reader CSS for the same script mix.
        if (typographyKind == EbookTypographyKind::Cjk) {
            readerLineHeightEm = 1.68f;
        } else if (typographyKind == EbookTypographyKind::Bilingual) {
            readerLineHeightEm = 1.62f;
        } else {
            readerLineHeightEm = 1.52f;
        }
    }

    if (doc && doc->kf8Flows.size()) {
        // A resumed layout can start after the chapter's stylesheet links.
        if (args->reparseIdx > 0 && (size_t)args->reparseIdx < args->htmlStr.size()) {
            const char* start = (const char*)args->htmlStr.data();
            const char* p = start + args->reparseIdx;
            while (p > start && !(*p == '<' && str::StartsWithI(p, "<html"))) --p;
            HtmlPullParser head(p, start + args->reparseIdx - p);
            while (HtmlToken* token = head.Next()) {
                if (token->tag == Tag_Body) break;
                if (token->tag == Tag_Link) HandleTagLink(token);
            }
        }
    } else {
        LoadEmbeddedKf8Css(args->htmlStr);
    }

    bool fromBeginning = (0 == args->reparseIdx);
    if (!doc || !fromBeginning) {
        return;
    }

    ByteSlice* img = doc->GetCoverImage();
    if (!img) {
        return;
    }
    if (MobiHtmlHasEarlyCoverImage(doc, img)) {
        return;
    }

    // Scale metadata cover to fill most of the page (EXTH cover is often a low-res thumbnail).
    SizeF coverMax{pageDx * 0.7f, pageDy * 0.7f};
    EmitImage(img, &coverMax, true, true);
    // only add a new page if the image isn't broken
    if (currLineInstr.size() > 0) {
        injectedExthCover = true;
        ForceNewPage();
    }
}

void MobiFormatter::UpdateTocState() {
    if (!doc) {
        return;
    }
    if (tocStartIdx == (size_t)-1) {
        if (doc->HasToc()) {
            tocStartIdx = doc->GetTocFilePos();
        } else {
            tocStartIdx = (size_t)-2;
        }
    }
    if (tocStartIdx != (size_t)-1 && tocStartIdx != (size_t)-2 && currReparseIdx >= (ptrdiff_t)tocStartIdx) {
        inTocRegion = true;
    }
}

static bool IsTrimmedUtf8(const char* s, size_t sLen, const char* utf8) {
    char* buf = str::DupTemp(s, sLen);
    str::TrimWSInPlace(buf, str::TrimOpt::Both);
    return str::Eq(buf, utf8);
}

static bool IsTocTitleText(const char* s, size_t sLen) {
    if (IsTrimmedUtf8(s, sLen, "\xe7\x9b\xae\xe5\xbd\x95")) {
        return true;
    }
    char* buf = str::DupTemp(s, sLen);
    str::TrimWSInPlace(buf, str::TrimOpt::Both);
    WCHAR* w = ToWStrTemp(buf);
    return w && str::Eq(w, L"目录");
}

static bool IsDecorativeLineText(const char* s, size_t sLen) {
    if (sLen < 3) {
        return false;
    }
    WCHAR* w = ToWStrTemp(s, sLen);
    if (!w) {
        return false;
    }
    size_t n = 0;
    for (const WCHAR* p = w; *p; p++) {
        WCHAR c = *p;
        if (c == L'-' || c == L'_' || c == L'=' || c == L'~' || c == L'·' || c == L'—' || c == L'─' || c == L'━' ||
            c == L' ' || c == L'\t') {
            n++;
            continue;
        }
        return false;
    }
    return n >= 3;
}

void MobiFormatter::StartTocPage() {
    if (tocPageBreakDone) {
        return;
    }
    // Reconstructed XHTML already starts a new page at the chapter boundary.
    if (!doc || !doc->kf8Rebuilt) Kf8PageBreak();
    tocPageBreakDone = true;
    inToc = true;
    blockquoteDepth = 0;
    listDepth = 0;
}

bool MobiFormatter::InBodyBrParagraph() const {
    if (!readerStyle || !paragraphLayout.HasAdjustments()) {
        return false;
    }
    if (!paragraphLayout.paragraphSpacing && !paragraphLayout.firstLineIndent) {
        return false;
    }
    if (InTocLikeRegion() || preFormatted) {
        return false;
    }
    for (HtmlTag tag : tagNesting) {
        if (tag == Tag_P || tag == Tag_Li || tag == Tag_Pre || tag == Tag_Table || tag == Tag_H1 || tag == Tag_H2 ||
            tag == Tag_H3 || tag == Tag_H4 || tag == Tag_H5 || tag == Tag_H6 || tag == Tag_Blockquote ||
            tag == Tag_Center) {
            return false;
        }
    }
    return true;
}

void MobiFormatter::HandleBodyBr() {
    if (!InBodyBrParagraph()) {
        HtmlFormatter::HandleTagBr();
        return;
    }
    bool hadContent = !IsCurrLineEmpty();
    if (hadContent) {
        FlushCurrLine(true);
    }
    if (hadContent && paragraphLayout.paragraphSpacing >= 1 && paragraphLayout.paragraphSpacing <= 3) {
        const float margins[] = {0.15f, 0.6f, 1.f};
        float emPx = CurrFont()->GetSize() * gfx->GetDpiY() / 72.f;
        EmitEmptyLine(emPx * margins[paragraphLayout.paragraphSpacing - 1]);
    } else if (!hadContent && !paragraphLayout.paragraphSpacing) {
        EmitEmptyLine(lineSpacing);
    }
    pendingBodyParagraph = paragraphLayout.firstLineIndent != 0;
    paragraphIndentEmitted = false;
    paragraphHasContent = false;
}

static int ListNumber(HtmlToken* t, const char* name, int fallback) {
    auto attr = t->GetAttrByName(name);
    int n;
    if (attr && attr->valLen <= 9 && str::Parse(attr->val, attr->valLen, "%d%$", &n)) return n;
    return fallback;
}

void MobiFormatter::HandleLegacyList(HtmlToken* t) {
    UpdateTagNesting(t);
    pendingMarker = nullptr;
    DiscardUnusedIndent();
    FlushCurrLine(true);
    if (t->tag == Tag_Li) {
        if (t->IsStartTag() && lists.size() && textAllocator) {
            auto& level = lists.Last();
            if (level.ordered) {
                int value = ListNumber(t, "value", level.next);
                pendingMarker = str::Dup(textAllocator, str::FormatTemp("%d.", value));
                if (value < INT_MAX) level.next = value + 1;
            } else {
                pendingMarker = "•";
            }
        }
    } else if (t->IsStartTag()) {
        lists.Append(ListLevel{t->tag == Tag_Ol, ListNumber(t, "start", 1)});
    } else if (t->IsEndTag() && lists.size()) {
        lists.Pop();
    }
    currX = NewLineX();
}

// Wait for the first text, since a list item can start with a paragraph.
// Reserve the gutter on continuation lines without editing source filepos offsets.
void MobiFormatter::EmitListMarker() {
    const char* marker = pendingMarker;
    pendingMarker = nullptr;
    DiscardUnusedIndent();
    auto w = ToWStrTemp(marker);
    textMeasure->SetFont(CurrFont());
    auto box = textMeasure->Measure(w, str::Len(w));
    float gap = defaultFontSize * 0.45f;
    float back = std::min(NewLineX(), box.dx + gap);
    AppendInstr(DrawInstr::FixedSpace(-back));
    // Generated labels have no corresponding characters in saved annotations.
    AppendInstr(DrawInstr::Str(marker, str::Len(marker), box, false));
    AppendInstr(DrawInstr::FixedSpace(gap));
    currX += box.dx + gap - back;
}

bool MobiFormatter::BeforeTextRun(const char* s, size_t sLen) {
    UpdateTocState();
    if (pendingMarker && SkipEbookLeadingIndent(s, s + sLen) != s + sLen) EmitListMarker();
    if (pendingBodyParagraph && InBodyBrParagraph()) {
        const char* end = s + sLen;
        const char* stripped = SkipEbookLeadingIndent(s, end);
        if (stripped == end) {
            // Publisher indent (&nbsp; / ideographic space) is the whole run.
            // Drop it and keep waiting for the paragraph text.
            replaceLeadingParagraphWhitespace = true;
        } else {
            float indent = 0.f;
            if (paragraphLayout.firstLineIndent == 2) {
                indent = 2.f * CurrFont()->GetSize() * gfx->GetDpiY() / 72.f;
            }
            replaceLeadingParagraphWhitespace = true;
            if (indent > 0.f && IsCurrLineEmpty()) {
                EmitParagraph(indent);
            }
            pendingBodyParagraph = false;
        }
    }
    if (InTocLikeRegion() && IsDecorativeLineText(s, sLen)) {
        return false;
    }
    if (!tocPageBreakDone) {
        bool isPhone = TextContainsUtf8(s, sLen, "\xe5\xae\xa2\xe6\x9c\x8d"); // 客服
        bool isTocTitle = IsTocTitleText(s, sLen);
        if (isPhone || TextContainsUtf8(s, sLen, "\xe5\xae\xa2\xe6\x9c\x8d\xe7\x94\xb5\xe8\xae\xb1")) {
            sawColophonPhone = true;
        }
        if (IsTrimmedUtf8(s, sLen, "\xe7\x9b\xae")) { // 目
            if (sawColophonPhone || inTocRegion) {
                StartTocPage();
            }
            pendingMu = true;
        } else if (pendingMu && IsTrimmedUtf8(s, sLen, "\xe5\xbd\x95")) { // 录
            pendingMu = false;
            if (!tocPageBreakDone) {
                StartTocPage();
            }
        } else {
            pendingMu = false;
        }
        if (isTocTitle) {
            StartTocPage();
        }
    }
    return true;
}

void MobiFormatter::OnParserProgress() {
    UpdateTocState();
}

float MobiFormatter::ListIndentDx() const {
    float em = defaultFontSize > 0 ? defaultFontSize : 12.f;
    if (readerStyle && !kf8Layout && gfx) {
        float px = em * gfx->GetDpiX() / 72.f;
        return std::min(pageDx * 0.45f, px * (blockquoteDepth + 2.5f * lists.size() + 0.75f * listDepth));
    }
    if (inToc) {
        return (float)blockquoteDepth * em * 1.25f;
    }
    return (float)listDepth * em * 0.75f + (float)blockquoteDepth * em * 0.5f;
}

float MobiFormatter::ExtraParagraphDy() {
    float em = defaultFontSize > 0 ? defaultFontSize : 12.f;
    if (inToc) {
        return 0.08f * em;
    }
    if (readerStyle) {
        float emPx = em * gfx->GetDpiY() / 72.f;
        if (typographyKind == EbookTypographyKind::Cjk) {
            return 0.24f * emPx;
        }
        if (typographyKind == EbookTypographyKind::Bilingual) {
            return 0.32f * emPx;
        }
        return 0.42f * emPx;
    }
    // metadata/colophon pages use many short <p> tags; keep gaps tight
    return 0.15f * em;
}

void MobiFormatter::HandleTagBlockquote(HtmlToken* t) {
    if (t->IsStartTag()) {
        FlushCurrLine(true);
        blockquoteDepth++;
        BeginParagraphScope(Tag_Blockquote);
    } else if (t->IsEndTag() && blockquoteDepth > 0) {
        FlushCurrLine(true);
        blockquoteDepth--;
    }
    currX = NewLineX();
}

// A missing length allows reader defaults. An explicit zero suppresses them.
static float MobiLength(AttrInfo* attr, float em, float dpi, float percentBase = 0) {
    if (!attr) return -1;
    auto s = attr->val;
    auto n = attr->valLen;
    float v = 0;
    if (str::Parse(s, n, "%fem%$", &v))
        v *= em * dpi / 72.f;
    else if (str::Parse(s, n, "%fin%$", &v))
        v *= dpi;
    else if (str::Parse(s, n, "%fpt%$", &v))
        v *= dpi / 72.f;
    else if (percentBase > 0 && str::Parse(s, n, "%f%%%$", &v))
        v *= percentBase / 100.f;
    else if (!str::Parse(s, n, "%fpx%$", &v) && !str::Parse(s, n, "%f%$", &v))
        return -1;
    return v >= 0 && v < 100000 ? v : -1;
}

float MobiFormatter::ParagraphIndentHint(HtmlToken* t) {
    if (kf8Layout || inToc) return -1;
    float dx = MobiLength(t->GetAttrByName("width"), CurrFont()->GetSize(), gfx->GetDpiX(), pageDx);
    return dx <= pageDx / 2 ? dx : -1;
}

void MobiFormatter::LoadEmbeddedKf8Css(const ByteSlice& html) {
    if (!readerStyle || html.empty()) {
        return;
    }
    const char* s = (const char*)html.data();
    int len = (int)html.size();
    int idx = str::BufFind(s, len, "/* Global setting */");
    if (idx < 0) {
        idx = str::BufFind(s, len, "p.bodycontent-text {");
    }
    if (idx < 0) {
        return;
    }
    embeddedCssStart = idx;
    ParseStyleSheet(s + idx, len - idx);
}

static bool ClassAttrContains(const char* val, size_t valLen, const char* needle) {
    char* buf = str::DupTemp(val, valLen);
    return buf && strstr(buf, needle);
}

// Whole class tokens only, so "grap" does not match "grap-1".
static bool ClassHasToken(const char* val, size_t len, const char* token) {
    size_t n = str::Len(token);
    size_t i = 0;
    while (i < len) {
        while (i < len && (val[i] == ' ' || val[i] == '\t')) {
            i++;
        }
        size_t start = i;
        while (i < len && val[i] != ' ' && val[i] != '\t') {
            i++;
        }
        if (i > start && (i - start) == n && str::EqNI(val + start, token, n)) {
            return true;
        }
    }
    return false;
}

static bool IsMobiFigureCaptionClass(HtmlToken* t) {
    if (!t || !t->IsStartTag()) {
        return false;
    }
    AttrInfo* attr = t->GetAttrByName("class");
    if (!attr) {
        return false;
    }
    // .grap / .note_pic / .title_pic are the figure captions in these AZW stylesheets.
    return ClassHasToken(attr->val, attr->valLen, "grap") || ClassHasToken(attr->val, attr->valLen, "note_pic") ||
           ClassHasToken(attr->val, attr->valLen, "title_pic");
}

bool MobiFormatter::IsFigureCaption(HtmlToken* t) {
    return IsMobiFigureCaptionClass(t);
}

bool MobiFormatter::IgnoreText() {
    if (embeddedCssStart >= 0 && currReparseIdx >= embeddedCssStart) {
        return true;
    }
    return HtmlFormatter::IgnoreText();
}

ByteSlice DecodeKf8Font(ByteSlice record, size_t remaining) {
    if (record.size() < 24 || memcmp(record.data(), "FONT", 4)) return {};
    const u8* p = record.data();
    u32 size = UInt32BE(p + 4), flags = UInt32BE(p + 8), start = UInt32BE(p + 12);
    u32 keyLen = UInt32BE(p + 16), key = UInt32BE(p + 20);
    if (!size || size > remaining || start < 24 || start >= record.size() || record.size() - start > remaining)
        return {};
    if ((flags & 2) && (!keyLen || key > start || keyLen > start - key)) return {};
    ByteSlice data = ByteSlice(p + start, record.size() - start).Clone();
    if (flags & 2) {
        size_t n = std::min(data.size(), size_t(keyLen == 16 ? 1024 : 1040));
        for (size_t i = 0; i < n; i++) data.data()[i] ^= p[key + i % keyLen];
    }
    if (flags & 1) {
        z_stream stream{};
        stream.next_in = data.data();
        stream.avail_in = (uInt)data.size();
        if (inflateInit(&stream) != Z_OK) {
            data.Free();
            return {};
        }
        auto output = AllocArray<u8>(size);
        stream.next_out = output;
        stream.avail_out = size;
        int status = inflate(&stream, Z_FINISH);
        inflateEnd(&stream);
        data.Free();
        if (status != Z_STREAM_END || stream.total_out != size) {
            free(output);
            return {};
        }
        return {output, size};
    }
    if (size != data.size()) data.Free();
    return data;
}

void MobiFormatter::HandleFontFace(CssPullParser& parser) {
    if (!documentFonts || !doc || !doc->IsKf8() || !doc->imageFirstRec) return;
    FontBinding binding;
    size_t index = 0;
    while (auto prop = parser.NextProperty()) {
        if (prop->type == Css_Font_Family) {
            const char* name = prop->s;
            size_t n = prop->sLen;
            if (n >= 2 && (*name == '"' || *name == '\'') && name[n - 1] == *name) {
                name++;
                n -= 2;
            }
            str::BufSet(binding.alias, dimof(binding.alias), ToWStrTemp(name, n));
        } else if (prop->type == Css_Src) {
            int pos = str::BufFind(prop->s, (int)prop->sLen, "kindle:embed:");
            if (pos >= 0) ParseKindleResourceIndex(prop->s + pos, prop->sLen - pos, "kindle:embed:", &index);
        }
    }
    if (!binding.alias[0] || !index || index > doc->imagesCount) return;
    size_t remaining = 64 * 1024 * 1024;
    for (auto font : *documentFonts) {
        if (font->resource == index) binding.source = font;
        remaining -= font->bytes.size();
    }
    if (!binding.source && documentFonts->size() < 64) {
        auto record = doc->pdbReader->GetRecord(doc->imageFirstRec + index - 1);
        auto data = DecodeKf8Font(record, remaining);
        if (data.empty()) return;
        auto font = new mui::DocumentFont();
        if (!font->Load(data)) {
            delete font;
            return;
        }
        font->resource = index;
        documentFonts->Append(font);
        binding.source = font;
    }
    if (binding.source) fontBindings.Append(binding);
}

void MobiFormatter::HandleTagLink(HtmlToken* t) {
    if (!doc || t->IsEndTag() || !doc->kf8Flows.size()) return;
    AttrInfo* rel = t->GetAttrByName("rel");
    if (!rel || !rel->ValIs("stylesheet")) return;
    AttrInfo* href = t->GetAttrByName("href");
    size_t index = 0;
    if (!href || !ParseKindleResourceIndex(href->val, href->valLen, "kindle:flow:", &index) || !index ||
        index >= doc->kf8Flows.size())
        return;
    auto& css = doc->kf8Flows[index];
    ParseStyleSheet((const char*)css.data(), css.size());
}

static bool MobiParagraphAlignAllowsIndent(AlignAttr align) {
    return align == AlignAttr::Left || align == AlignAttr::Justify || align == AlignAttr::NotFound;
}

static bool MobiParagraphExplicitNoIndent(HtmlToken* t) {
    AttrInfo* classAttr = t->GetAttrByName("class");
    if (classAttr && ClassAttrContains(classAttr->val, classAttr->valLen, "noindent")) {
        return true;
    }
    AttrInfo* alignAttr = t->GetAttrByName("align");
    if (alignAttr) {
        AlignAttr a = FindAlignAttr(alignAttr->val, alignAttr->valLen);
        if (a == AlignAttr::Center || a == AlignAttr::Right) {
            return true;
        }
    }
    return false;
}

const EpubParagraphLayout* MobiFormatter::GetParagraphLayoutOverride(HtmlToken* t, AlignAttr align) {
    // KF8 may omit the page-break tag that ends the legacy TOC heuristic.
    if ((!paragraphLayout.paragraphSpacing && !paragraphLayout.lineSpacing && !paragraphLayout.firstLineIndent &&
         !paragraphLayout.alignment) ||
        (InTocLikeRegion() && (!doc || !doc->IsKf8()))) {
        return nullptr;
    }
    if (align == AlignAttr::Center || align == AlignAttr::Right) {
        return nullptr;
    }
    for (HtmlTag tag : tagNesting) {
        if (tag == Tag_Blockquote || tag == Tag_Center || tag == Tag_Dl || tag == Tag_Li || tag == Tag_Table ||
            tag == Tag_Pre || tag == Tag_Nav) {
            return nullptr;
        }
    }
    AttrInfo* classes = t->GetAttrByName("class");
    if (classes) {
        const char* excluded[] = {"caption", "title", "subtitle", "poem", "verse", "footnote", "toc"};
        for (const char* name : excluded) {
            if (ClassAttrContains(classes->val, classes->valLen, name)) {
                return nullptr;
            }
        }
    }
    return &paragraphLayout;
}

void MobiFormatter::EnsureCjkParagraphIndent(HtmlToken* t) {
    if (!readerStyle || typographyKind == EbookTypographyKind::Latin || !t->IsStartTag()) {
        return;
    }
    if (IsMobiFigureCaptionClass(t)) {
        return;
    }
    if (InTocLikeRegion() || MobiParagraphExplicitNoIndent(t) || (t->tag == Tag_P && ParagraphIndentHint(t) >= 0)) {
        return;
    }
    StyleRule rule = ComputeStyleRule(t);
    if (doc && doc->kf8Flows.size() && rule.textIndentUnit != StyleRule::inherit) return;
    if (rule.textIndentUnit != StyleRule::inherit && rule.textIndent == 0) {
        AttrInfo* classAttr = t->GetAttrByName("class");
        if (classAttr && ClassAttrContains(classAttr->val, classAttr->valLen, "noindent")) {
            return;
        }
    }
    AlignAttr align = CurrStyle()->align;
    if (rule.textAlign != AlignAttr::NotFound) {
        align = rule.textAlign;
    }
    if (!MobiParagraphAlignAllowsIndent(align)) {
        return;
    }
    float want = CjkMobiIndentForChars(CurrFont()->GetSize());
    float cssIndent = (rule.textIndentUnit != StyleRule::inherit && rule.textIndent > 0) ? rule.textIndent : 0;
    for (DrawInstr& i : currLineInstr) {
        if (DrawInstrType::FixedSpace == i.type) {
            if (i.bbox.dx < want - 0.5f) {
                currX += want - i.bbox.dx;
                i.bbox.dx = want;
            }
            paragraphIndentEmitted = true;
            return;
        }
    }
    if (!paragraphIndentEmitted) {
        EmitParagraph(want);
    }
}

void MobiFormatter::HandleSpacing_Mobi(HtmlToken* t) {
    if (!t->IsStartTag()) {
        return;
    }

    // best I can tell, in mobi <p width="1em" height="3pt> means that
    // the first line of the paragrap is indented by 1em and there's
    // 3pt top padding (the same seems to apply for <blockquote>)
    AttrInfo* attr = t->GetAttrByName("width");
    if (attr && (!readerStyle || kf8Layout || t->tag != Tag_P) && !inToc &&
        (kf8Layout || MobiParagraphAlignAllowsIndent(CurrStyle()->align)) &&
        (!paragraphLayoutOverride || !paragraphLayoutOverride->firstLineIndent)) {
        float lineIndent = MobiLength(attr, CurrFont()->GetSize(), 72.f);
        // there are files with negative width which produces partially invisible
        // text, so don't allow that
        if (lineIndent > 0 && !paragraphIndentEmitted) {
            if (readerStyle && typographyKind == EbookTypographyKind::Cjk) {
                float em = CurrFont()->GetSize();
                float twoChars = CjkMobiIndentForChars(em);
                if (lineIndent < twoChars - 0.5f) {
                    lineIndent = twoChars;
                }
            }
            // this should replace the previously emitted paragraph/quote block
            EmitParagraph(lineIndent);
        }
    }
    attr = t->GetAttrByName("height");
    if (attr && (!paragraphLayoutOverride || !paragraphLayoutOverride->paragraphSpacing)) {
        // for use it in FlushCurrLine()
        bool legacy = readerStyle && !kf8Layout;
        float dy = MobiLength(attr, CurrFont()->GetSize(), legacy ? gfx->GetDpiY() : 72.f);
        // Adjacent paragraphs already have the reader's minimum gap.
        if (legacy && t->tag == Tag_P && currY > 0) dy -= ExtraParagraphDy();
        currLineTopPadding = limitValue(dy, 0.f, pageDy * 0.5f);
    }
}

static ByteSlice* MobiImageFromToken(MobiDoc* doc, HtmlToken* t) {
    if (!doc || !t) {
        return nullptr;
    }
    AttrInfo* attr = t->GetAttrByName("recindex");
    if (attr) {
        int n;
        if (str::Parse(attr->val, attr->valLen, "%d", &n) && n > 0) {
            ByteSlice* img = doc->GetImage((size_t)n);
            if (img) {
                return img;
            }
            return doc->GetPdbRecordImage((size_t)n);
        }
    }
    attr = t->GetAttrByName("src");
    if (attr) {
        size_t resourceIndex = 0;
        if (ParseKindleResourceIndex(attr->val, attr->valLen, "kindle:embed:", &resourceIndex)) {
            // KF8 embed IDs, like recindex, count all resource slots starting at one.
            return doc->GetImage(resourceIndex);
        }
    }
    return nullptr;
}

// A logo or an illustration on the opening page isn't necessarily the cover.
static bool MobiHtmlHasEarlyCoverImage(MobiDoc* doc, ByteSlice* cover) {
    auto html = doc->GetHtmlData();
    if (html.empty()) return false;
    HtmlPullParser parser((const char*)html.data(), std::min<size_t>(html.size(), 8192));
    while (auto t = parser.Next()) {
        if (t->IsError()) break;
        if (!t->IsTag() || t->IsEndTag()) continue;
        if (t->tag == Tag_Mbp_Pagebreak) break;
        if ((t->tag == Tag_Img || t->tag == Tag_Image) && MobiImageFromToken(doc, t) == cover) return true;
    }
    return false;
}

static bool IsInlineMobiImage(HtmlToken* t, MobiDoc* doc) {
    AttrInfo* attr = t->GetAttrByName("class");
    if (attr && ClassAttrContains(attr->val, attr->valLen, "inline")) {
        return true;
    }
    // Classic MOBI embeds small in-text images via recindex; KF8 chapter art uses kindle:embed
    if (t->GetAttrByName("recindex") == nullptr) {
        return false;
    }
    // Some MOBI books use recindex for full-size illustrations with explicit dimensions
    int w = 0, h = 0;
    attr = t->GetAttrByName("width");
    if (attr) {
        str::Parse(attr->val, attr->valLen, "%d", &w);
    }
    attr = t->GetAttrByName("height");
    if (attr) {
        str::Parse(attr->val, attr->valLen, "%d", &h);
    }
    if (w > 64 || h > 64) {
        return false;
    }
    ByteSlice* img = MobiImageFromToken(doc, t);
    if (img) {
        Size imgSize = ImageSizeFromData(*img);
        if (imgSize.dx > 64 || imgSize.dy > 64) {
            return false;
        }
    }
    return true;
}

static bool IsOpenHtmlTag(HtmlToken* t) {
    return t && (t->IsStartTag() || t->IsEmptyElementEndTag());
}

static bool IsEarlyMobiCoverImage(HtmlToken* t, MobiDoc* doc, ptrdiff_t reparseIdx) {
    if (!IsOpenHtmlTag(t) || reparseIdx < 0 || reparseIdx > 4096) {
        return false;
    }
    if (IsInlineMobiImage(t, doc)) {
        return false;
    }
    return MobiImageFromToken(doc, t) != nullptr;
}

SizeF MobiFormatter::MaxImageSize(HtmlToken* t) {
    if (IsInlineMobiImage(t, doc)) {
        // class="inline_pic" is also used for formula strips (often ~30px tall and much wider).
        // A 2.5em box crushed those to a few pixels. Keep the bitmap; only the page caps it.
        return {pageDx * 0.92f, pageDy * 0.45f};
    }
    if (t && t->GetAttrByName("recindex") && doc) {
        ByteSlice* img = MobiImageFromToken(doc, t);
        if (img) {
            Size imgSize = ImageSizeFromData(*img);
            if (imgSize.dx >= 200 && imgSize.dy >= 200) {
                return {pageDx * 0.92f, pageDy * 0.88f};
            }
        }
    }
    if (IsEarlyMobiCoverImage(t, doc, currReparseIdx)) {
        return {pageDx * 0.7f, pageDy * 0.7f};
    }
    if (readerStyle) {
        return {pageDx * 0.84f, pageDy * 0.55f};
    }
    // Block illustrations (e.g. 700x1027 chapter art): well below full page
    return {pageDx * 0.38f, pageDy * 0.22f};
}

// mobi format has image tags in the form:
// <img recindex="0000n" alt=""/>
// where recindex is the record number of pdb record
// that holds the image (within image record array, not a
// global record)
void MobiFormatter::HandleTagImg(HtmlToken* t) {
    // we allow formatting raw html which can't require doc
    if (!doc || t->IsEndTag()) {
        return;
    }
    ByteSlice* img = MobiImageFromToken(doc, t);
    if (injectedExthCover && img && img == doc->GetCoverImage() && IsEarlyMobiCoverImage(t, doc, currReparseIdx)) {
        injectedExthCover = false;
        return;
    }
    bool needAlt = true;
    if (img) {
        SizeF maxSize = MaxImageSize(t);
        bool center = !IsInlineMobiImage(t, doc);
        float dx = -1, dy = -1;
        if (readerStyle && !kf8Layout) {
            float em = CurrFont()->GetSize();
            dx = MobiLength(t->GetAttrByName("width"), em, gfx->GetDpiX(), pageDx);
            dy = MobiLength(t->GetAttrByName("height"), em, gfx->GetDpiY(), pageDy);
            // A high-resolution icon can be declared as a one-em glyph.
            float inlineLimit = 1.5f * em * gfx->GetDpiY() / 72.f;
            if ((dx > 0 || dy > 0) && dx <= inlineLimit && dy <= inlineLimit) center = false;
            if (center) DiscardUnusedIndent();
        }
        // A KF8 chapter title may be a full illustration even when styled inline.
        bool chapterArt = false;
        float ornamentEm = 0;
        bool title = tagNesting.Contains(Tag_H1);
        bool subtitle = tagNesting.Contains(Tag_H2) || tagNesting.Contains(Tag_H3) || tagNesting.Contains(Tag_H4) ||
                        tagNesting.Contains(Tag_H5) || tagNesting.Contains(Tag_H6);
        if ((title || subtitle) && (!t->GetAttrByName("recindex") || (!kf8Layout && !center))) {
            Size size = ImageSizeFromData(*img);
            chapterArt = title && size.dx >= 200 && size.dy >= 200;
            if (chapterArt) {
                maxSize = {pageDx * 0.92f, pageDy * 0.8f};
            } else if (!center && size.dx < 200 && size.dy < 200 && size.dx <= 2 * size.dy && size.dy <= 2 * size.dx) {
                // Keep small inline heading ornaments on the scale of the adjacent text.
                ornamentEm = CurrFont()->GetSize() * gfx->GetDpiY() / 72.f;
                maxSize = {0.9f * ornamentEm, 0.9f * ornamentEm};
            }
        }
        bool sized = dx > 0 || dy > 0;
        if (dx > 0) maxSize.dx = std::min(dx, maxSize.dx);
        if (dy > 0) maxSize.dy = std::min(dy, maxSize.dy);
        // Legacy HTML align=left/right puts the image beside the following text.
        // Keep large plates, linked images and title art in the normal flow.
        if (readerStyle && !kf8Layout && !currLinkIdx && !title && !subtitle && !dirRtl) {
            auto a = t->GetAttrByName("align");
            if (a && (a->ValIs("left") || a->ValIs("right"))) {
                bool left = a->ValIs("left");
                auto size = ImageSizeFromData(*img);
                SideFloat* slot = nullptr;
                for (auto& candidate : sideFloats) {
                    if (!candidate.used) {
                        slot = &candidate;
                        break;
                    }
                }
                if (slot && !size.IsEmpty()) {
                    float full = pageDxFull > 0 ? pageDxFull : pageDx;
                    float scale = std::min(maxSize.dx / size.dx, maxSize.dy / size.dy);
                    if (!sized) scale = std::min(1.f, scale);
                    float w = size.dx * scale, h = size.dy * scale;
                    float gap = CurrFont()->GetSize() * gfx->GetDpiX() / 72.f;
                    if (w <= full * 0.48f && full - w > 8 * gap && h <= pageDy * 0.75f) {
                        DiscardUnusedIndent();
                        FlushCurrLine(true);
                        float imgY = currY;
                        for (auto& older : sideFloats) {
                            if (older.used && older.right != left && older.bottom > imgY && older.top <= imgY + 0.5f)
                                imgY = older.bottom;
                        }
                        float leftEdge = 0, rightEdge = full;
                        for (auto& older : sideFloats) {
                            if (!older.used || imgY + 0.5f < older.top || imgY >= older.bottom - 0.5f) continue;
                            if (older.right)
                                rightEdge = std::min(rightEdge, older.edge);
                            else
                                leftEdge = std::max(leftEdge, older.edge);
                        }
                        if (rightEdge - leftEdge < w + gap) {
                            for (auto& older : sideFloats)
                                if (older.used && older.bottom > imgY) imgY = older.bottom;
                        }
                        if (imgY + h > pageDy) {
                            if (currY > 0) Kf8PageBreak();
                            imgY = currY;
                        }
                        if (imgY + h <= pageDy) {
                            float x = left ? ListIndentDx() : full - w;
                            currPage->instructions.Append(DrawInstr::Image(*img, RectF(x, imgY, w, h)));
                            slot->used = true;
                            slot->right = !left;
                            slot->top = imgY;
                            slot->bottom = imgY + h + gap * 0.25f;
                            slot->edge = left ? x + w + gap : x - gap;
                            if (pageDxFull <= 0) pageDxFull = pageDx;
                            floatFullWidth = pageDxFull;
                            EndFloat(false);
                            return;
                        }
                    }
                }
            }
        }
        needAlt = !EmitImage(img, &maxSize, center || chapterArt, chapterArt || ornamentEm > 0 || sized);
        if (!needAlt && readerStyle && !kf8Layout && !center) {
            auto a = t->GetAttrByName("align");
            if (!a || a->ValIs("middle") || a->ValIs("center")) currLineInstr.Last().alignToTextMiddle = true;
        }
        if (!needAlt && ornamentEm > 0) {
            currLineInstr.Last().alignToTextMiddle = true;
            float gap = 0.5f * ornamentEm;
            AppendInstr(DrawInstr::FixedSpace(gap));
            currX += gap;
        }
    }
    AttrInfo* attr = t->GetAttrByName("alt");
    if (needAlt && attr != nullptr) {
        HandleText(attr->val, attr->valLen);
    }
}

// Legacy converters sometimes flatten a chapter number into an ordinary paragraph.
// Only promote a complete, unstyled label. Keep the original stream for filepos links.
static const char* ChapterParagraphEnd(HtmlToken* t, HtmlPullParser* parser, bool pageStart, bool& section) {
    const char* s = t->s + t->sLen;
    const char* end = parser->Start() + parser->Len();
    if (s >= end || *s++ != '>') return nullptr;
    while (s < end && str::IsWs(*s)) s++;
    if (end - s < 11) return nullptr;
    section = str::EqN(s, "※", 3);
    if (!section && !str::EqN(s, "第", 3)) return nullptr;
    const char* close = (const char*)memchr(s, '<', std::min<size_t>(128, end - s));
    if (!close || end - close < 4 || !str::EqNI(close, "</p>", 4) || t->GetAttrByName("class") ||
        t->GetAttrByName("style"))
        return nullptr;
    auto align = t->GetAttrByName("align");
    if (align && FindAlignAttr(align->val, align->valLen) != AlignAttr::Justify) return nullptr;
    const WCHAR* p = ToWStrTemp(s + 3, close - s - 3);
    if (!p) return nullptr;
    auto space = [](WCHAR c) { return str::IsWs(c) || c == 0x3000 || c == 0xa0; };
    auto shortTitle = [&](const WCHAR* title) {
        if (!space(*title)) return false;
        while (*title && space(*title)) title++;
        return *title && str::Len(title) <= 28 && !wcspbrk(title, L"。；，：！;.,!&");
    };
    if (section) return shortTitle(p) ? close + 2 : nullptr;
    bool number = false;
    for (; *p; p++) {
        if (space(*p)) continue;
        if (!wcschr(L"0123456789０１２３４５６７８９零〇一二三四五六七八九十百千万", *p)) break;
        number = true;
    }
    if (!number || !*p || !wcschr(L"章回卷篇節节", *p)) return nullptr;
    section = *p == L'节' || *p == L'節';
    p++;
    if (pageStart && shortTitle(p)) return close + 2;
    while (*p && space(*p)) p++;
    return *p ? nullptr : close + 2;
}

// Probe a bounded text grid before consuming any input. Rich cells and grids
// too wide for the viewport retain the streaming formatter (links, images).
bool MobiFormatter::LayoutTextTable(HtmlToken* table, Vec<TableRun>* parent, float width, float* measured, int depth) {
    if (!htmlParser || !textAllocator || currLinkIdx || tagNesting.Contains(Tag_Table)) return false;
    constexpr int maxCols = 16;
    struct Cell {
        int row, col, rows, cols;
        AlignAttr align;
        const char* text;
        size_t len;
        int first, count;
        float width;
        const char* nested = nullptr;
        float valign = 0;
        float contentHeight = 0;
        const char* href = nullptr;
        size_t hrefLen = 0;
        const char* image = nullptr;
        size_t imageLen = 0;
        float imageW = 0;
        float imageH = 0;
    };
    struct Row {
        ptrdiff_t pos;
        int first, end;
        float height;
    };
    Vec<Cell> cells;
    Vec<Row> rows;
    Vec<TableRun> lines;
    const char* start = htmlParser->Start();
    const char* body = table->s + table->sLen + 1;
    HtmlPullParser scan(body, std::min<size_t>(start + htmlParser->Len() - body, 256 * 1024));
    const char* after = nullptr;
    int occupied[maxCols]{};
    int col = 0, columns = 0;
    bool inRow = false, inCell = false;
    float em = CurrFont()->GetSize() * gfx->GetDpiY() / 72.f;
    float line = std::max(CurrLineDy(), 1.25f * em);
    float pad = 0.35f * em;
    float left = parent ? 0.f : NewLineX(), available = parent ? width : pageDx - left;
    while (auto t = scan.Next()) {
        if (t->IsError()) return false;
        if (t->IsText()) {
            if (IsSpaceOnly(t->s, t->s + t->sLen)) continue;
            if (!inCell || cells.Last().text || cells.Last().nested || t->sLen > 4096) return false;
            auto& c = cells.Last();
            c.text = ResolveHtmlEntities(t->s, t->s + t->sLen, textAllocator);
            c.len = c.text == t->s ? t->sLen : str::Len(c.text);
            continue;
        }
        if (t->tag == Tag_Table) {
            if (t->IsStartTag() && inCell && !cells.Last().text && !cells.Last().nested && depth < 3) {
                auto& c = cells.Last();
                c.nested = t->s - 1;
                int nesting = 1;
                while (auto inner = scan.Next()) {
                    if (inner->IsError()) return false;
                    if (!inner->IsTag() || inner->tag != Tag_Table) continue;
                    if (inner->IsStartTag()) nesting++;
                    if (inner->IsEndTag() && --nesting == 0) {
                        c.len = inner->s + inner->sLen + 1 - c.nested;
                        break;
                    }
                }
                if (nesting) return false;
                continue;
            }
            if (!t->IsEndTag() || inRow) return false;
            after = t->s + t->sLen + 1;
            break;
        }
        if (t->tag == Tag_Tr) {
            if (inCell || inRow == t->IsStartTag() || t->IsEmptyElementEndTag()) return false;
            inRow = t->IsStartTag();
            if (inRow) {
                if (rows.size() >= 512) return false;
                rows.Append(Row{t->s - start - 1, cells.Size(), 0, line + pad});
                col = 0;
            } else
                rows.Last().end = cells.Size();
        } else if (t->tag == Tag_Td || t->tag == Tag_Th) {
            if (!inRow) return false;
            if (t->IsEndTag()) {
                if (!inCell) return false;
                inCell = false;
                continue;
            }
            if (inCell) return false;
            inCell = t->IsStartTag();
            int r = rows.Size() - 1;
            while (col < maxCols && occupied[col] > r) col++;
            int nr = ListNumber(t, "rowspan", 1), nc = ListNumber(t, "colspan", 1);
            if (nr < 1 || nr > 512 || nc < 1 || nc > maxCols - col) return false;
            for (int i = col; i < col + nc; i++) {
                if (occupied[i] > r) return false;
                occupied[i] = r + nr;
            }
            auto a = t->GetAttrByName("align");
            AlignAttr align =
                a ? FindAlignAttr(a->val, a->valLen) : (t->tag == Tag_Th ? AlignAttr::Center : AlignAttr::Left);
            float hint = MobiLength(t->GetAttrByName("width"), CurrFont()->GetSize(), gfx->GetDpiX(), available);
            cells.Append(Cell{r, col, nr, nc, align, nullptr, 0, 0, 0, hint});
            if (auto v = t->GetAttrByName("valign"))
                cells.Last().valign = v->ValIs("bottom") ? 1.f : v->ValIs("middle") ? 0.5f : 0.f;
            col += nc;
            columns = std::max(columns, col);
        } else if (inCell && t->tag == Tag_A) {
            auto href = t->GetAttrByName("href");
            if (t->IsStartTag() && href && !cells.Last().href) {
                cells.Last().href = href->val;
                cells.Last().hrefLen = href->valLen;
            }
        } else if (inCell && (t->tag == Tag_Img || t->tag == Tag_Image) && !t->IsEndTag()) {
            if (cells.Last().image) return false;
            ByteSlice* picture = MobiImageFromToken(doc, t);
            if (!picture) return false;
            Size pictureSize = ImageSizeFromData(*picture);
            if (pictureSize.IsEmpty()) return false;
            float maxW = std::max(available * 0.9f, 1.f);
            float maxH = pageDy * 0.45f;
            float scale = std::min(maxW / pictureSize.dx, maxH / pictureSize.dy);
            if (scale > 1.f) scale = 1.f;
            cells.Last().image = (const char*)picture->data();
            cells.Last().imageLen = picture->size();
            cells.Last().imageW = pictureSize.dx * scale;
            cells.Last().imageH = pictureSize.dy * scale;
        } else if (!inCell || (t->tag != Tag_Font && t->tag != Tag_B && t->tag != Tag_Strong && t->tag != Tag_Span &&
                               t->tag != Tag_P && t->tag != Tag_I && t->tag != Tag_Em && t->tag != Tag_U &&
                               t->tag != Tag_Br && t->tag != Tag_A && t->tag != Tag_Img && t->tag != Tag_Image))
            return false;
    }
    if (!after || !columns || available < columns * 2.8f * em) return false;
    textMeasure->SetFont(CurrFont());
    float weight[maxCols]{}, x[maxCols + 1]{};
    for (auto& c : cells) {
        if (c.row + c.rows > rows.Size()) return false;
        float w = c.width;
        if (c.nested && w <= 0) w = available;
        if (c.imageW > w) w = c.imageW;
        if (w <= 0 && c.len) {
            auto s = ToWStrTemp(c.text, c.len);
            if (!s) return false;
            w = textMeasure->Measure(s, str::Len(s)).dx + 2 * pad;
        }
        for (int j = c.col; j < c.col + c.cols; j++) weight[j] = std::max(weight[j], std::min(w / c.cols, available));
    }
    float total = 0, base = 2.8f * em;
    for (int j = 0; j < columns; j++) total += std::max(weight[j], base);
    x[0] = left;
    for (int j = 0; j < columns; j++)
        x[j + 1] = x[j] + base + (available - columns * base) * std::max(weight[j], base) / total;
    for (auto& c : cells) {
        if (!c.len && !c.image) continue;
        float inner = x[c.col + c.cols] - x[c.col] - 2 * pad;
        c.first = lines.Size();
        if (c.image && c.imageW > 0) {
            float iw = std::min(c.imageW, inner);
            float ih = c.imageH * iw / c.imageW;
            RectF box(x[c.col] + pad, c.contentHeight, iw, ih);
            if (c.align == AlignAttr::Right) box.x += inner - iw;
            if (c.align == AlignAttr::Center) box.x += (inner - iw) / 2;
            lines.Append(TableRun{nullptr, 0, box, c.href, c.hrefLen, c.image, c.imageLen});
            c.contentHeight += ih + pad * 0.35f;
        }
        if (!c.len) {
            c.count = lines.Size() - c.first;
            float need = c.contentHeight + pad;
            for (int r = c.row; r < c.row + c.rows - 1; r++) need -= rows[r].height;
            auto& last = rows[c.row + c.rows - 1];
            last.height = std::max(last.height, need);
            continue;
        }
        if (c.nested) {
            HtmlPullParser child(c.nested, c.len);
            auto open = child.Next();
            float before = c.contentHeight;
            float nestedH = 0;
            int from = lines.Size();
            if (!open || !open->IsStartTag() || !LayoutTextTable(open, &lines, inner, &nestedH, depth + 1))
                return false;
            for (int i = from; i < lines.Size(); i++) {
                lines[i].box.x += x[c.col] + pad;
                lines[i].box.y += before;
            }
            c.contentHeight = before + nestedH;
        } else {
            auto s = ToWStrTemp(c.text, c.len);
            if (!s) return false;
            size_t n = str::Len(s);
            const char* raw = c.text;
            while (n) {
                size_t k = mui::StringLenForWidth(textMeasure, s, n, inner);
                if (!k || k > n || lines.size() >= 8192) return false;
                if (k >= 6 && k + 1 == n && s[k] >= 0x4e00 && s[k] <= 0x9fff) k--;
                k = AdjustCjkLineBreak(s, n, k);
                if (k < n && s[k - 1] >= 0xd800 && s[k - 1] <= 0xdbff) k--;
                if (!k) return false;
                RectF box = textMeasure->Measure(s, k);
                if (box.dx > inner + 1) return false;
                box.x = x[c.col] + pad;
                if (c.align == AlignAttr::Right) box.x += inner - box.dx;
                if (c.align == AlignAttr::Center) box.x += (inner - box.dx) / 2;
                int bytes = WideCharToMultiByte(CP_UTF8, 0, s, (int)k, nullptr, 0, nullptr, nullptr);
                if (bytes <= 0 || (size_t)(raw - c.text) + bytes > c.len) return false;
                box.y = c.contentHeight;
                lines.Append(TableRun{raw, (size_t)bytes, box, c.href, c.hrefLen});
                c.contentHeight += line;
                s += k;
                n -= k;
                raw += bytes;
            }
        }
        c.count = lines.Size() - c.first;
        float need = c.contentHeight + pad;
        for (int r = c.row; r < c.row + c.rows - 1; r++) need -= rows[r].height;
        auto& last = rows[c.row + c.rows - 1];
        last.height = std::max(last.height, need);
    }
    if (!lines.size()) return false;
    for (auto& c : cells) {
        float room = -pad - c.contentHeight;
        for (int r = c.row; r < c.row + c.rows; r++) room += rows[r].height;
        for (int l = 0; l < c.count; l++) lines[c.first + l].box.y += pad / 2 + c.valign * std::max(0.f, room);
    }
    // A nested grid contributes runs to its parent, never pages or parser state.
    if (parent) {
        if (parent->size() + lines.size() > 8192) return false;
        float y = 0;
        for (auto& row : rows) {
            for (int j = row.first; j < row.end; j++) {
                auto& c = cells[j];
                for (int l = 0; l < c.count; l++) {
                    auto run = lines[c.first + l];
                    run.box.y += y;
                    parent->Append(run);
                }
            }
            y += row.height;
        }
        *measured = y;
        return true;
    }
    // A row span joins the rows it covers into one pagination unit.
    Vec<int> ends;
    for (int r = 0; r < rows.Size();) {
        float height = 0;
        int end = r + 1;
        for (; r < end; r++) {
            height += rows[r].height;
            for (int j = rows[r].first; j < rows[r].end; j++) end = std::max(end, r + cells[j].rows);
        }
        if (height > pageDy) return false;
        ends.Append(end);
    }
    DiscardUnusedIndent();
    FlushCurrLine(true);
    int r = 0;
    for (int end : ends) {
        float height = 0;
        for (int i = r; i < end; i++) height += rows[i].height;
        currReparseIdx = rows[r].pos;
        if (currY + height > pageDy) Kf8PageBreak();
        for (; r < end; r++) {
            for (int j = rows[r].first; j < rows[r].end; j++) {
                auto& c = cells[j];
                for (int l = 0; l < c.count; l++) {
                    auto& run = lines[c.first + l];
                    run.box.y += currY;
                    if (run.href) AppendInstr(DrawInstr::LinkStart(run.href, run.hrefLen));
                    if (run.image) {
                        AppendInstr(DrawInstr::Image(ByteSlice((const u8*)run.image, run.imageLen), run.box));
                    } else {
                        auto w = ToWStrTemp(run.text, run.len);
                        AppendStringInstr(run.text, run.len, run.box, false, w, str::Len(w));
                    }
                    if (run.href) AppendInstr(DrawInstr(DrawInstrType::LinkEnd));
                }
            }
            currY += rows[r].height;
        }
        currPage->instructions.Append(currLineInstr.LendData(), currLineInstr.size());
        currLineInstr.Reset();
        currLineReparseIdx = -1;
        DrawInstr rule(DrawInstrType::Line, RectF(left, currY - 1, available, 1));
        rule.border = {1.f, 0x60808080, false};
        currPage->instructions.Append(rule);
    }
    htmlParser->SetCurrPosOff(after - start);
    currX = NewLineX();
    currY += pad;
    return true;
}

void MobiFormatter::HandleHtmlTag(HtmlToken* t) {
    ReportIf(!t->IsTag());
    UpdateTocState();
    if (floatFullWidth && !t->IsEndTag() &&
        (t->tag == Tag_Table || t->tag == Tag_Hr || t->tag == Tag_Img || t->tag == Tag_Image ||
         (t->tag >= Tag_H1 && t->tag <= Tag_H6) || (t->tag == Tag_Br && t->GetAttrByName("clear")))) {
        FlushCurrLine(true);
        EndFloat(true);
        if (t->tag == Tag_Br) return;
    }

    if (readerStyle && !kf8Layout && t->tag == Tag_Table && t->IsStartTag() && LayoutTextTable(t)) return;
    if (readerStyle && !kf8Layout && t->IsStartTag() && tagNesting.Contains(Tag_Div) &&
        (t->tag == Tag_P || (t->tag >= Tag_H1 && t->tag <= Tag_H6)))
        DiscardUnusedIndent();

    if (readerStyle && !kf8Layout && (t->tag == Tag_Ol || t->tag == Tag_Ul || t->tag == Tag_Li)) {
        HandleLegacyList(t);
    } else if (readerStyle && !kf8Layout && (t->tag == Tag_Sup || t->tag == Tag_Sub || t->tag == Tag_Small)) {
        bool opened = tagNesting.Contains(t->tag) || keepTagNesting;
        UpdateTagNesting(t);
        if (t->IsStartTag()) {
            float size = CurrFont()->GetSize();
            bool isSmall = t->tag == Tag_Small;
            size_t depth = styleStack.size();
            SetFontBasedOn(CurrFont(), (FontStyle)CurrFont()->GetStyle(), size * (isSmall ? 0.83f : 0.72f));
            if (!isSmall && styleStack.size() > depth) {
                // Common MOBI nesting: sup > small > a > font. Scale once.
                CurrStyle()->scriptSize = CurrFont()->GetSize();
                CurrStyle()->scriptOffset = size * gfx->GetDpiY() / 72.f * (t->tag == Tag_Sup ? -0.14f : 0.38f);
            }
        } else if (t->IsEndTag() && opened)
            RevertStyleChange();
    } else if (doc && doc->kf8Rebuilt && t->tag == Tag_Html && t->IsStartTag()) {
        Kf8PageBreak();
        styleRules.Reset();
        fontBindings.Reset();
        inToc = inTocRegion = sawColophonPhone = pendingMu = false;
        HtmlFormatter::HandleHtmlTag(t);
    } else if (Tag_Blockquote == t->tag) {
        UpdateTagNesting(t);
        HandleTagBlockquote(t);
        HandleSpacing_Mobi(t);
    } else if (Tag_P == t->tag) {
        if (readerStyle && !kf8Layout && htmlParser && t->IsStartTag() && !InTocLikeRegion())
            chapterParagraphEnd =
                ChapterParagraphEnd(t, htmlParser, IsCurrLineEmpty() && IsEmptyPage(currPage), sectionHeading);
        if (chapterParagraphEnd && (t->IsStartTag() || (t->IsEndTag() && t->s == chapterParagraphEnd))) {
            HtmlToken heading{};
            const char* name = sectionHeading ? "h3" : "h2";
            heading.SetTag(t->type, name, name + 2);
            if (t->IsEndTag()) chapterParagraphEnd = nullptr;
            UpdateTagNesting(&heading);
            HandleTagHx(&heading);
            return;
        }
        if (!tocPageBreakDone && t->IsStartTag()) {
            AttrInfo* attr = t->GetAttrByName("align");
            if (attr && FindAlignAttr(attr->val, attr->valLen) == AlignAttr::Center) {
                if (sawColophonPhone || inTocRegion) {
                    StartTocPage();
                }
            }
        }
        HtmlFormatter::HandleHtmlTag(t);
        HandleSpacing_Mobi(t);
        if (t->IsStartTag() && (!paragraphLayoutOverride || !paragraphLayoutOverride->firstLineIndent)) {
            EnsureCjkParagraphIndent(t);
        }
    } else if (Tag_Div == t->tag) {
        HtmlFormatter::HandleHtmlTag(t);
        // An explicit indent already replaced the default. EnsureCjk would
        // put the two-character indent back.
        if (t->IsStartTag() && !CurrStyle()->kindleBreakMarker && paragraphLayout.firstLineIndent == 0) {
            EnsureCjkParagraphIndent(t);
        }
    } else if (Tag_Br == t->tag) {
        HandleBodyBr();
        if (CurrStyle()->headingLimit > 0) headingContinuation = true;
    } else if (Tag_Center == t->tag) {
        if (!tocPageBreakDone && t->IsStartTag() && (sawColophonPhone || inTocRegion)) {
            StartTocPage();
        }
        HtmlFormatter::HandleHtmlTag(t);
    } else if (Tag_H1 == t->tag || Tag_H2 == t->tag || Tag_H3 == t->tag) {
        UpdateTagNesting(t);
        HandleTagHx(t);
        if (inToc && t->IsStartTag()) {
            CurrStyle()->align = AlignAttr::Center;
        }
    } else if (Tag_Mbp_Pagebreak == t->tag) {
        inToc = false;
        inTocRegion = false;
        sawColophonPhone = false;
        pendingMu = false;
        Kf8PageBreak();
        currPage->startsMobiSection = true;
    } else if (Tag_A == t->tag) {
        HandleAnchorAttr(t);
        // handle internal and external links (prefer internal ones)
        if (!HandleTagA(t, "filepos")) {
            HandleTagA(t);
        }
    } else if (Tag_Hr == t->tag) {
        if (!InTocLikeRegion()) {
            // imitating Kindle: hr is proceeded by an empty line
            FlushCurrLine(false);
            EmitEmptyLine(lineSpacing);
            EmitHr();
        }
    } else if (Tag_Image == t->tag) {
        HandleTagImg(t);
    } else {
        HtmlFormatter::HandleHtmlTag(t);
    }
}

/* EPUB-specific formatting methods */

void EpubFormatter::HandleTagImg(HtmlToken* t) {
    ReportIf(!epubDoc);
    if (t->IsEndTag()) {
        return;
    }
    bool needAlt = true;
    AttrInfo* attr = t->GetAttrByName("src");
    if (attr) {
        TempStr src = str::DupTemp(attr->val, attr->valLen);
        url::DecodeInPlace(src);
        ByteSlice* img = epubDoc->GetImageData(src, pagePath);
        needAlt = !img || !EmitImage(img, nullptr, true);
    }
    if (needAlt && (attr = t->GetAttrByName("alt")) != nullptr) {
        HandleText(attr->val, attr->valLen);
    }
}

void EpubFormatter::HandleTagPagebreak(HtmlToken* t) {
    AttrInfo* attr = t->GetAttrByName("page_path");
    if (!attr || pagePath) {
        ForceNewPage();
    }
    if (attr) {
        Gdiplus::RectF bbox(0, currY, pageDx, 0);
        currPage->instructions.Append(DrawInstr::Anchor(attr->val, attr->valLen, bbox));
        pagePath.Set(str::Dup(attr->val, attr->valLen));
        // reset CSS style rules for the new document
        styleRules.Reset();
    }
}

void EpubFormatter::HandleTagLink(HtmlToken* t) {
    ReportIf(!epubDoc);
    if (t->IsEndTag()) {
        return;
    }
    AttrInfo* attr = t->GetAttrByName("rel");
    if (!attr || !attr->ValIs("stylesheet")) {
        return;
    }
    attr = t->GetAttrByName("type");
    if (attr && !attr->ValIs("text/css")) {
        return;
    }
    attr = t->GetAttrByName("href");
    if (!attr) {
        return;
    }

    char* src = str::DupTemp(attr->val, attr->valLen);
    url::DecodeInPlace(src);
    ByteSlice data = epubDoc->GetFileData(src, pagePath);
    if (data) {
        ParseStyleSheet(data, data.size());
        data.Free();
    }
}

void EpubFormatter::HandleTagSvgImage(HtmlToken* t) {
    ReportIf(!epubDoc);
    if (t->IsEndTag()) {
        return;
    }
    if (!tagNesting.Contains(Tag_Svg) && Tag_Svg_Image != t->tag) {
        return;
    }
    AttrInfo* attr = t->GetAttrByNameNS("href", "http://www.w3.org/1999/xlink");
    if (!attr) {
        return;
    }
    TempStr src = str::DupTemp(attr->val, attr->valLen);
    url::DecodeInPlace(src);
    ByteSlice* img = epubDoc->GetImageData(src, pagePath);
    if (img) {
        EmitImage(img, nullptr, true);
    }
}

void EpubFormatter::HandleHtmlTag(HtmlToken* t) {
    ReportIf(!t->IsTag());
    if (hiddenDepth && t->IsEndTag() && tagNesting.size() == hiddenDepth && t->tag == tagNesting.Last()) {
        hiddenDepth = 0;
        UpdateTagNesting(t);
        return;
    }
    if (0 == hiddenDepth && t->IsStartTag() && t->GetAttrByName("hidden")) {
        hiddenDepth = tagNesting.size() + 1;
    }
    if (hiddenDepth > 0) {
        UpdateTagNesting(t);
    } else if (Tag_Image == t->tag || Tag_Svg_Image == t->tag) {
        HandleTagSvgImage(t);
    } else {
        HtmlFormatter::HandleHtmlTag(t);
    }
}

bool EpubFormatter::IgnoreText() {
    return hiddenDepth > 0 || HtmlFormatter::IgnoreText();
}

/* FictionBook-specific formatting methods */

Fb2Formatter::Fb2Formatter(HtmlFormatterArgs* args, Fb2Doc* doc)
    : HtmlFormatter(args), section(1), fb2Doc(doc), titleCount(0) {
    if (args->reparseIdx != 0) {
        return;
    }
    ByteSlice* cover = doc->GetCoverImage();
    if (!cover) {
        return;
    }
    EmitImage(cover);
    // render larger images alone on the cover page,
    // smaller images just separated by a horizontal line
    if (0 == currLineInstr.size()) {
        /* the image was broken */;
    } else if (currLineInstr.Last().bbox.dy > args->pageDy / 2) {
        ForceNewPage();
    } else {
        EmitHr();
    }
}

void Fb2Formatter::HandleTagImg(HtmlToken* t) {
    ReportIf(!fb2Doc);
    if (t->IsEndTag()) {
        return;
    }
    ByteSlice* img = nullptr;
    AttrInfo* attr = t->GetAttrByNameNS("href", "http://www.w3.org/1999/xlink");
    if (attr) {
        TempStr src = str::DupTemp(attr->val, attr->valLen);
        url::DecodeInPlace(src);
        img = fb2Doc->GetImageData(src);
    }
    if (img) {
        EmitImage(img);
    }
}

void Fb2Formatter::HandleTagAsHtml(HtmlToken* t, const char* name) {
    HtmlToken tok;
    tok.SetTag(t->type, name, name + str::Len(name));
    HtmlFormatter::HandleHtmlTag(&tok);
}

// the name doesn't quite fit: this handles FB2 tags
void Fb2Formatter::HandleHtmlTag(HtmlToken* t) {
    if (Tag_Title == t->tag || Tag_Subtitle == t->tag) {
        bool isSubtitle = Tag_Subtitle == t->tag;
        TempStr name = str::FormatTemp("h%d", section + (isSubtitle ? 1 : 0));
        HtmlToken tok;
        tok.SetTag(t->type, name, name + str::Len(name));
        HandleTagHx(&tok);
        HandleAnchorAttr(t);
        if (!isSubtitle && t->IsStartTag()) {
            char* link = (char*)Alloc(textAllocator, 24);
            sprintf_s(link, 24, FB2_TOC_ENTRY_MARK "%d", ++titleCount);
            currPage->instructions.Append(DrawInstr::Anchor(link, str::Len(link), Gdiplus::RectF(0, currY, pageDx, 0)));
        }
    } else if (Tag_Section == t->tag) {
        if (t->IsStartTag()) {
            section++;
        } else if (t->IsEndTag() && section > 1) {
            section--;
        }
        FlushCurrLine(true);
        HandleAnchorAttr(t);
    } else if (Tag_P == t->tag) {
        if (!tagNesting.Contains(Tag_Title)) {
            HtmlFormatter::HandleHtmlTag(t);
        }
    } else if (Tag_Image == t->tag) {
        HandleTagImg(t);
        HandleAnchorAttr(t);
    } else if (Tag_A == t->tag) {
        HandleTagA(t, "href", "http://www.w3.org/1999/xlink");
        HandleAnchorAttr(t, true);
    } else if (Tag_Pagebreak == t->tag) {
        ForceNewPage();
    } else if (Tag_Strong == t->tag) {
        HandleTagAsHtml(t, "b");
    } else if (t->NameIs("emphasis")) {
        HandleTagAsHtml(t, "i");
    } else if (t->NameIs("epigraph")) {
        HandleTagAsHtml(t, "blockquote");
    } else if (t->NameIs("empty-line")) {
        if (!t->IsEndTag()) {
            EmitParagraph(0);
        }
    } else if (t->NameIs("stylesheet")) {
        HandleTagAsHtml(t, "style");
    }
}

/* standalone HTML-specific formatting methods */

void HtmlFileFormatter::HandleTagImg(HtmlToken* t) {
    ReportIf(!htmlDoc);
    if (t->IsEndTag()) {
        return;
    }
    bool needAlt = true;
    AttrInfo* attr = t->GetAttrByName("src");
    if (attr) {
        TempStr src = str::DupTemp(attr->val, attr->valLen);
        url::DecodeInPlace(src);
        ByteSlice* img = htmlDoc->GetImageData(src);
        needAlt = !img || !EmitImage(img);
    }
    if (needAlt && (attr = t->GetAttrByName("alt")) != nullptr) {
        HandleText(attr->val, attr->valLen);
    }
}

void HtmlFileFormatter::HandleTagLink(HtmlToken* t) {
    ReportIf(!htmlDoc);
    if (t->IsEndTag()) {
        return;
    }
    AttrInfo* attr = t->GetAttrByName("rel");
    if (!attr || !attr->ValIs("stylesheet")) {
        return;
    }
    attr = t->GetAttrByName("type");
    if (attr && !attr->ValIs("text/css")) {
        return;
    }
    attr = t->GetAttrByName("href");
    if (!attr) {
        return;
    }

    char* src = str::DupTemp(attr->val, attr->valLen);
    url::DecodeInPlace(src);
    ByteSlice data = htmlDoc->GetFileData(src);
    if (data) {
        ParseStyleSheet(data, data.size());
    }
    data.Free();
}
