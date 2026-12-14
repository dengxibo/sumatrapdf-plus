/* License: GPLv3 */

// Reconstruct KF8 as an in-memory EPUB while keeping the original AZW3 path.
#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/GdiPlusUtil.h"
#include "utils/WinUtil.h"
#include "mui/Mui.h"
#include "utils/GuessFileType.h"
#include "utils/HtmlParserLookup.h"
#include "utils/CssParser.h"
#include "utils/HtmlPullParser.h"
#include "utils/ZipUtil.h"
#include "utils/Archive.h"
#include "wingui/UIModels.h"
#include "DocProperties.h"
#include "DocController.h"
#include "FzImgReader.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "EbookBase.h"
#include "PalmDbReader.h"
#include "MobiDoc.h"

namespace {
static void XmlText(StrBuilder& out, const char* s) {
    for (; s && *s; s++) {
        switch (*s) {
            case '&':
                out.Append("&amp;");
                break;
            case '<':
                out.Append("&lt;");
                break;
            case '>':
                out.Append("&gt;");
                break;
            case '"':
                out.Append("&quot;");
                break;
            default:
                out.AppendChar(*s);
        }
    }
}

struct Kf8Package : EbookTocVisitor {
    MobiDoc& book;
    ZipCreator zip;
    StrBuilder manifest, spine, nav;
    Vec<const char*> extensions;
    Vec<const char*> flowExtensions;
    StrVec noteKeys, notes;
    size_t cover = 0;
    bool coverReferenced = false;
    int depth = 0, entries = 0, images = 0, fonts = 0, unresolved = 0;
    Kf8Package(MobiDoc& doc, IStream* stream) : book(doc), zip(stream) {}

    bool Add(const char* name, const StrBuilder& text) { return zip.AddFileData(name, text.Get(), text.size()); }

    size_t ChapterEnd(size_t i) {
        auto& starts = book.kf8ChapterStarts;
        return i + 1 < starts.size() ? starts[i + 1] : book.GetHtmlData().size();
    }

    // Point at the first anchored element at the KF8 byte position. During
    // serialization we promote Kindle aid attributes to ids where needed.
    bool Link(StrBuilder& out, int pos) {
        auto html = book.GetHtmlData();
        if (pos < 0 || (size_t)pos >= html.size()) return false;
        size_t ch = 0, hi = book.kf8ChapterStarts.size();
        while (hi - ch > 1) {
            size_t mid = ch + (hi - ch) / 2;
            if (book.kf8ChapterStarts[mid] <= (size_t)pos)
                ch = mid;
            else
                hi = mid;
        }
        out.AppendFmt("c%d.xhtml", (int)ch);
        const char* s = (const char*)html.data();
        HtmlPullParser parser(s + pos, s + ChapterEnd(ch));
        while (auto t = parser.Next()) {
            if (t->IsError()) break;
            if (!t->IsStartTag() && !t->IsEmptyElementEndTag()) continue;
            auto id = t->GetAttrByName("id");
            if (!id) id = t->GetAttrByName("aid");
            if (id && id->valLen) {
                out.AppendChar('#');
                out.Append(id->val, id->valLen);
                break;
            }
            if (t->tag == Tag_Body) break;
        }
        return true;
    }

    void Visit(const char* name, const char* url, int level) override {
        if (!url || !name) return;
        int pos = str::StartsWith(url, "kindle:pos:") ? book.ResolveKindlePos(url) : atoi(url);
        StrBuilder target;
        if (!Link(target, pos)) {
            unresolved++;
            return;
        }
        level = std::max(1, std::min(level, depth + 1));
        while (depth >= level) {
            nav.Append("</navPoint>");
            depth--;
        }
        depth++;
        entries++;
        nav.AppendFmt("<navPoint id=\"n%d\" playOrder=\"%d\"><navLabel><text>", entries, entries);
        XmlText(nav, name);
        nav.Append("</text></navLabel><content src=\"");
        nav.Append(target);
        nav.Append("\"/>");
    }

    bool Resources() {
        size_t remaining = 64 * 1024 * 1024;
        extensions.Append(nullptr);
        for (size_t i = 1; i <= book.imagesCount; i++) {
            auto data = book.pdbReader->GetRecord(book.imageFirstRec + i - 1);
            const char* ext = nullptr;
            const char* mime = nullptr;
            bool font = data.size() >= 4 && !memcmp(data.data(), "FONT", 4);
            if (font) {
                data = DecodeKf8Font(data, remaining);
                if (data.size() >= 4) {
                    remaining -= data.size();
                    bool otf = !memcmp(data.data(), "OTTO", 4);
                    ext = otf ? "otf" : "ttf";
                    mime = otf ? "font/otf" : "font/ttf";
                    fonts++;
                }
            } else if (book.images && !book.images[i - 1].empty()) {
                auto kind = GuessFileTypeFromContent(data);
                if (kind == kindFileJpeg) {
                    ext = "jpg";
                    mime = "image/jpeg";
                } else if (kind == kindFilePng) {
                    ext = "png";
                    mime = "image/png";
                } else if (kind == kindFileGif) {
                    ext = "gif";
                    mime = "image/gif";
                } else if (kind == kindFileWebp) {
                    ext = "webp";
                    mime = "image/webp";
                }
                if (ext) images++;
            }
            extensions.Append(ext);
            if (ext) {
                char path[48];
                snprintf(path, sizeof(path), "r%d.%s", (int)i, ext);
                manifest.AppendFmt("<item id=\"r%d\" href=\"%s\" media-type=\"%s\"/>", (int)i, path, mime);
                bool ok = zip.AddFileData(path, data.data(), data.size(), 0, !font);
                if (font) data.Free();
                if (!ok) return false;
            } else if (font)
                data.Free();
        }
        return true;
    }

    // Rewrite URI tokens in attributes and CSS url() without touching the source buffer.
    void Rewrite(StrBuilder& out, const char* start, const char* end) {
        const char* p = start;
        while (end - p >= 7) {
            if (memcmp(p, "kindle:", 7)) {
                p++;
                continue;
            }
            const char* q = p + 7;
            while (q < end && *q != '\'' && *q != '"' && *q != ')' && *q != '>' && *q != '<' && !str::IsWs(*q)) q++;
            out.Append(start, p - start);
            size_t n = 0;
            bool ok = true;
            if (ParseKindleResourceIndex(p, q - p, "kindle:flow:", &n) && n && n < flowExtensions.size() &&
                flowExtensions[n]) {
                out.AppendFmt("f%d.%s", (int)n, flowExtensions[n]);
            } else if (ParseKindleResourceIndex(p, q - p, "kindle:embed:", &n) && n < extensions.size() &&
                       extensions[n]) {
                out.AppendFmt("r%d.%s", (int)n, extensions[n]);
                if (n == cover) coverReferenced = true;
            } else if (q - p >= 15 && !memcmp(p, "kindle:pos:fid:", 15)) {
                ok = Link(out, book.ResolveKindlePos(str::DupTemp(p, q - p)));
            } else
                ok = false;
            if (!ok) {
                unresolved++;
                out.Append(p, q - p);
            }
            start = p = q;
        }
        out.Append(start, end - start);
    }

    // Index short previews while reading the XHTML. Hovering a link must
    // never load another chapter or disturb the current navigation history.
    static bool HasNoteToken(AttrInfo* attr) {
        if (!attr) return false;
        const char* p = attr->val;
        const char* end = p + attr->valLen;
        while (p < end) {
            if (str::IsWs(*p)) {
                p++;
                continue;
            }
            auto start = p;
            while (p < end && !str::IsWs(*p)) p++;
            if (str::EqNIx(start, p - start, "fnote") || str::EqNIx(start, p - start, "footnote") ||
                str::EqNIx(start, p - start, "endnote") || str::EqNIx(start, p - start, "doc-footnote") ||
                str::EqNIx(start, p - start, "doc-endnote"))
                return true;
        }
        return false;
    }

    void CollectNote(int chapter, HtmlToken* t, const char* end) {
        if (!t->IsStartTag() || (t->tag != Tag_P && t->tag != Tag_Li && t->tag != Tag_Div && !t->NameIs("aside")))
            return;
        auto cls = t->GetAttrByName("class");
        if (!HasNoteToken(cls) && !HasNoteToken(t->GetAttrByName("epub:type")) &&
            !HasNoteToken(t->GetAttrByName("role")))
            return;
        auto begin = t->GetReparsePoint();
        HtmlPullParser parser(begin, begin + std::min<size_t>(end - begin, 4096));
        StrBuilder text;
        StrVec ids;
        while (auto token = parser.Next()) {
            if (token->IsError() || (token->IsEndTag() && token->tag == t->tag && token->nLen == t->nLen &&
                                     str::EqNI(token->s, t->s, t->nLen)))
                break;
            if (token->IsStartTag() && (token->GetReparsePoint() == begin || token->tag == Tag_A)) {
                auto id = token->GetAttrByName("id");
                if (!id) id = token->GetAttrByName("aid");
                if (id && id->valLen && ids.Size() < 4) ids.Append(id->val, (int)id->valLen);
            }
            if (!token->IsText()) continue;
            const char* s = ResolveHtmlEntitiesTemp(token->s, token->sLen);
            if (!s) continue;
            for (; *s; s++) {
                if (text.size() >= 600 && (*s & 0xc0) != 0x80) break;
                text.AppendChar(str::IsWs(*s) ? ' ' : *s);
            }
            if (text.size() >= 600) {
                text.Append("…");
                break;
            }
        }
        if (text.IsEmpty()) return;
        for (auto id : ids) {
            noteKeys.Append(str::FormatTemp("c%d.xhtml#%s", chapter, id));
            notes.Append(text.Get());
        }
    }

    bool Chapter(int i) {
        const char* raw = (const char*)book.GetHtmlData().data();
        const char* begin = raw + book.kf8ChapterStarts[i];
        const char* end = raw + ChapterEnd(i);
        HtmlPullParser parser(begin, end);
        StrBuilder text;
        const char* cursor = begin;
        bool leading = false;
        bool styleBlock = false;
        while (auto t = parser.Next()) {
            if (t->IsError()) return false;
            if (t->IsTag() && t->tag == Tag_Style) styleBlock = t->IsStartTag();
            if (styleBlock && t->IsText()) {
                text.Append(cursor, t->s - cursor);
                Stylesheet(text, t->s, t->sLen);
                cursor = t->s + t->sLen;
                continue;
            }
            if (leading && t->IsText()) {
                for (size_t j = 0; j < t->sLen; j++)
                    if (!str::IsWs(t->s[j])) leading = false;
            }
            if (!t->IsStartTag() && !t->IsEmptyElementEndTag()) continue;
            const char* tag = t->GetReparsePoint();
            CollectNote(i, t, end);
            text.Append(cursor, tag - cursor);
            cursor = t->s + t->sLen;
            if (t->tag == Tag_Body) {
                text.Append(tag, 5);
                text.Append(" data-sumatra-kf8=\"1\"");
                tag += 5;
            }
            // A spine item already starts on a fresh page. Ignore a redundant
            // forced break on its first heading, even after a Kindle marker.
            int heading = t->tag >= Tag_H1 && t->tag <= Tag_H6 ? t->tag - Tag_H1 + 1 : 0;
            auto style = t->GetAttrByName("style");
            const char* value = style ? style->val : nullptr;
            size_t valueLen = style ? style->valLen : 0;
            bool initial = leading && heading;
            if (initial && !value) {
                text.Append(tag, 3);
                text.Append(" style=\"page-break-before:auto !important\"");
                tag += 3;
            }
            if (t->tag != Tag_Div) leading = t->tag == Tag_Body;
            // Attribute lookups reuse a single AttrInfo. Process the saved
            // style span in source order relative to any aid rename.
            auto emitStyle = [&]() {
                Rewrite(text, tag, value);
                Stylesheet(text, value, valueLen, heading);
                if (initial) text.Append(";page-break-before:auto !important");
                tag = value + valueLen;
                value = nullptr;
            };
            if (!t->GetAttrByName("id")) {
                auto aid = t->GetAttrByName("aid");
                if (aid) {
                    if (value && value < aid->name) emitStyle();
                    Rewrite(text, tag, aid->name);
                    text.Append("id");
                    tag = aid->name + aid->nameLen;
                }
            }
            if (value) emitStyle();
            Rewrite(text, tag, cursor);
        }
        text.Append(cursor, end - cursor);
        char path[48];
        snprintf(path, sizeof(path), "c%d.xhtml", i);
        if (i == 0 && cover && !coverReferenced && cover < extensions.size() && extensions[cover]) {
            StrBuilder page;
            page.AppendFmt(
                "<html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>Cover</title></head>"
                "<body style=\"margin:0;text-align:center\"><img src=\"r%d.%s\" alt=\"Cover\" "
                "style=\"max-width:100%%;max-height:100%%\"/></body></html>",
                (int)cover, extensions[cover]);
            if (!Add("cover.xhtml", page)) return false;
            manifest.Append("<item id=\"cover\" href=\"cover.xhtml\" media-type=\"application/xhtml+xml\"/>");
            spine.Append("<itemref idref=\"cover\"/>");
        }
        manifest.AppendFmt("<item id=\"c%d\" href=\"%s\" media-type=\"application/xhtml+xml\"/>", i, path);
        spine.AppendFmt("<itemref idref=\"c%d\"/>", i);
        return Add(path, text);
    }

    static const char* FontAlias(const CssProperty* prop) {
        auto s = prop->s;
        auto end = s + prop->sLen;
        if (s < end && (*s == '"' || *s == '\'')) s++;
        auto p = s;
        while (p < end && *p != '"' && *p != '\'' && *p != ',') p++;
        while (p > s && str::IsWs(p[-1])) p--;
        auto matches = [&](const char* name) { return (size_t)(p - s) == str::Len(name) && str::EqNI(s, name, p - s); };
        if (matches("STKai") || matches("MKai PRC") || matches("Kai") || matches("KaiTi_GB2312") ||
            matches("Kaiti SC") || matches("楷体") || matches("华文楷体"))
            return "KaiTi, ";
        if (matches("MYing Hei S") || matches("Hei") || matches("STHeiti") || matches("黑体")) return "SimHei, ";
        if (matches("STSong") || matches("Song") || matches("宋体")) return "SimSun, ";
        if (matches("STFangsong") || matches("FangSong_GB2312") || matches("仿宋") || matches("华文仿宋"))
            return "FangSong, ";
        return nullptr;
    }

    // Center relative to the column, without the body paragraph's first-line
    // indent. Preserve an explicit indent in the same rule.
    void Stylesheet(StrBuilder& css, const char* s, size_t len, int inlineHeading = -1) {
        if (!len) return;
        CssPullParser parser(s, len);
        const char* cursor = s;
        while (inlineHeading >= 0 || parser.NextRule()) {
            int heading = std::max(0, inlineHeading);
            while (auto sel = parser.NextSelector()) {
                if (sel->tag >= Tag_H1 && sel->tag <= Tag_H6)
                    heading = sel->tag - Tag_H1 + 1;
                else if (sel->clazz && sel->clazzLen == 19 && str::EqNI(sel->clazz, "kindle-cn-heading-", 18) &&
                         sel->clazz[18] >= '1' && sel->clazz[18] <= '6')
                    heading = sel->clazz[18] - '0';
                else {
                    heading = 0;
                    break;
                }
            }
            bool centered = false;
            const char* last = nullptr;
            bool indent = false;
            while (auto prop = parser.NextProperty()) {
                last = prop->s + prop->sLen;
                if (prop->type == Css_Font_Family && !fonts) {
                    if (auto alias = FontAlias(prop)) {
                        Rewrite(css, cursor, prop->s);
                        css.Append(alias);
                        cursor = prop->s;
                    }
                }
                if (heading && prop->type == Css_Font_Size && prop->sLen >= 3 && prop->sLen < 16 &&
                    (last[-1] == '%' || str::EqNI(last - 2, "em", 2))) {
                    bool percent = last[-1] == '%';
                    char number[16] = {};
                    memcpy(number, prop->s, prop->sLen - (percent ? 1 : 2));
                    char* end = nullptr;
                    double size = strtod(number, &end);
                    if (percent) size /= 100;
                    double limit = heading == 1 ? 1.75 : heading == 2 ? 1.4 : 1.2;
                    if (!*end && size > limit) {
                        Rewrite(css, cursor, prop->s);
                        css.Append(heading == 1 ? "1.75em" : heading == 2 ? "1.4em" : "1.2em");
                        cursor = last;
                    }
                }
                if (prop->type == Css_Text_Indent) indent = true;
                if (prop->type == Css_Text_Align) centered = prop->sLen == 6 && str::EqNI(prop->s, "center", 6);
            }
            if (centered && !indent) {
                Rewrite(css, cursor, last);
                css.Append(";text-indent:0 !important");
                cursor = last;
            }
            if (inlineHeading >= 0) break;
        }
        Rewrite(css, cursor, s + len);
    }

    bool Build() {
        if (book.images && book.GetCoverImage()) cover = book.coverImageRec - book.imageFirstRec + 1;
        const char* container =
            "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\"><rootfiles>"
            "<rootfile full-path=\"book.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>";
        if (!zip.AddFileData("mimetype", "application/epub+zip", 20) ||
            !zip.AddFileData("META-INF/container.xml", container, str::Len(container)) || !Resources())
            return false;
        // Classify all flows before resolving forward references from CSS.
        flowExtensions.Append(nullptr);
        for (size_t i = 1; i < book.kf8Flows.size(); i++) {
            auto& flow = book.kf8Flows[i];
            if (flow.empty()) {
                flowExtensions.Append(nullptr);
                continue;
            }
            const char* s = (const char*)flow.data();
            size_t pos = flow.size() >= 3 && !memcmp(s, "\xef\xbb\xbf", 3) ? 3 : 0;
            while (pos < flow.size() && str::IsWs(s[pos])) pos++;
            bool xml = pos < flow.size() && s[pos] == '<';
            if (xml) {
                HtmlPullParser parser(s + pos, s + flow.size());
                auto root = parser.Next();
                while (root && root->IsText()) root = parser.Next();
                if (!root || !root->IsTag() || root->tag != Tag_Svg) return false;
            }
            flowExtensions.Append(xml ? "svg" : "css");
        }
        for (size_t i = 1; i < flowExtensions.size(); i++) {
            const char* ext = flowExtensions[i];
            if (!ext) continue;
            auto& flow = book.kf8Flows[i];
            const char* s = (const char*)flow.data();
            StrBuilder data;
            bool svg = str::Eq(ext, "svg");
            if (svg)
                Rewrite(data, s, s + flow.size());
            else
                Stylesheet(data, s, flow.size());
            auto name = str::FormatTemp("f%d.%s", (int)i, ext);
            manifest.AppendFmt("<item id=\"f%d\" href=\"%s\" media-type=\"%s\"/>", (int)i, name,
                               svg ? "image/svg+xml" : "text/css");
            if (!Add(name, data)) return false;
        }
        for (int i = 0; i < book.kf8ChapterStarts.Size(); i++)
            if (!Chapter(i)) return false;
        StrBuilder title;
        XmlText(title, book.GetPropertyTemp(kPropTitle));
        if (title.IsEmpty()) title.Append("KF8");
        nav.Append(
            "<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\"><head><meta name=\"dtb:uid\" "
            "content=\"kf8\"/></head><docTitle><text>");
        nav.Append(title);
        nav.Append("</text></docTitle><navMap>");
        book.ParseNcxToc(this);
        while (depth > 0) {
            nav.Append("</navPoint>");
            depth--;
        }
        nav.Append("</navMap></ncx>");
        StrBuilder opf;
        opf.Append(
            "<package xmlns=\"http://www.idpf.org/2007/opf\" unique-identifier=\"uid\" version=\"2.0\"><metadata "
            "xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:identifier id=\"uid\">kf8</dc:identifier><dc:title>");
        opf.Append(title);
        opf.Append("</dc:title><dc:creator>");
        XmlText(opf, book.GetPropertyTemp(kPropAuthor));
        opf.Append(
            "</dc:creator><dc:language>und</dc:language></metadata><manifest><item id=\"ncx\" href=\"toc.ncx\" "
            "media-type=\"application/x-dtbncx+xml\"/>");
        opf.Append(manifest);
        opf.Append("</manifest><spine toc=\"ncx\">");
        opf.Append(spine);
        opf.Append("</spine></package>");
        return Add("toc.ncx", nav) && Add("book.opf", opf) && zip.Finish();
    }
};
static void CheckTargets(EngineBase* engine, TocItem* item, FILE* report, int& count, int& invalid) {
    for (; item; item = item->next) {
        int page = EngineMupdfResolveLinkPageNo(engine, item->GetPageDestination());
        fprintf(report, "target %d %s\n", page, item->title ? item->title : "");
        count++;
        if (page < 1 || page > engine->PageCount()) invalid++;
        if (item->child) CheckTargets(engine, item->child, report, count, invalid);
    }
}
} // namespace

static bool NoteTextHas(const char* s, size_t n, const char* needle) {
    size_t m = str::Len(needle);
    if (!s || n < m) {
        return false;
    }
    for (size_t i = 0; i + m <= n; i++) {
        if (str::EqNI(s + i, needle, m)) {
            return true;
        }
    }
    return false;
}

// 2 = one note, 1 = a list that contains notes, 0 = neither.
// "footnotes" must stay a list so the whole section is not one preview.
static int NoteTokenRole(const char* start, size_t n, bool allowBareNote) {
    if (!start || !n) {
        return 0;
    }
    if (str::EqNIx(start, n, "footnotes") || str::EqNIx(start, n, "endnotes") || str::EqNIx(start, n, "rearnotes") ||
        str::EqNIx(start, n, "doc-footnotes") || str::EqNIx(start, n, "doc-endnotes")) {
        return 1;
    }
    if (NoteTextHas(start, n, "footnote") || NoteTextHas(start, n, "endnote") || NoteTextHas(start, n, "rearnote") ||
        NoteTextHas(start, n, "fnote")) {
        return 2;
    }
    if (allowBareNote && n == 4 && str::EqNI(start, "note", 4)) {
        return 2;
    }
    return 0;
}

static int NoteAttrRole(AttrInfo* attr, bool allowBareNote) {
    if (!attr || !attr->val || !attr->valLen) {
        return 0;
    }
    int role = 0;
    const char* p = attr->val;
    const char* end = p + attr->valLen;
    while (p < end) {
        while (p < end && str::IsWs(*p)) {
            p++;
        }
        auto start = p;
        while (p < end && !str::IsWs(*p)) {
            p++;
        }
        role = std::max(role, NoteTokenRole(start, (size_t)(p - start), allowBareNote));
    }
    return role;
}

static int NoteIdRole(AttrInfo* id) {
    if (!id || !id->val || !id->valLen) {
        return 0;
    }
    if (NoteTextHas(id->val, id->valLen, "footnotes") || NoteTextHas(id->val, id->valLen, "endnotes") ||
        NoteTextHas(id->val, id->valLen, "rearnotes")) {
        return 1;
    }
    if (NoteTextHas(id->val, id->valLen, "footnote") || NoteTextHas(id->val, id->valLen, "endnote") ||
        NoteTextHas(id->val, id->valLen, "rearnote")) {
        return 2;
    }
    return 0;
}

static bool NoteHostTag(HtmlToken* t) {
    if (t->tag == Tag_P || t->tag == Tag_Li || t->tag == Tag_Div || t->tag == Tag_Dd || t->tag == Tag_Section) {
        return true;
    }
    return t->NameIs("aside");
}

static bool NoteVoidTag(HtmlToken* t) {
    return t->tag == Tag_Br || t->tag == Tag_Img || t->tag == Tag_Hr || t->tag == Tag_Meta || t->tag == Tag_Link ||
           t->tag == Tag_Image || t->tag == Tag_Area || t->tag == Tag_Base || t->tag == Tag_Col || t->tag == Tag_Input;
}

static void AppendEpubNote(StrVec& keys, StrVec& notes, const char* path, HtmlToken* t, const char* fileEnd) {
    auto begin = t->GetReparsePoint();
    if (!begin || begin >= fileEnd) {
        return;
    }
    HtmlPullParser parser(begin, begin + std::min<size_t>(fileEnd - begin, 8192));
    StrBuilder text;
    StrVec ids;
    auto id = t->GetAttrByName("id");
    if (!id) {
        id = t->GetAttrByName("name");
    }
    if (id && id->valLen) {
        ids.Append(id->val, (int)id->valLen);
    }
    int skipStyle = 0;
    bool first = true;
    while (auto token = parser.Next()) {
        if (token->IsError() || (!first && token->IsEndTag() && token->tag == t->tag && token->nLen == t->nLen &&
                                 str::EqNI(token->s, t->s, t->nLen))) {
            break;
        }
        first = false;
        if (token->IsTag() && (token->tag == Tag_Style || token->tag == Tag_Script)) {
            if (token->IsStartTag()) {
                skipStyle++;
            } else if (token->IsEndTag() && skipStyle) {
                skipStyle--;
            }
            continue;
        }
        if (skipStyle) {
            continue;
        }
        if (token->IsStartTag() && token->tag == Tag_A && ids.Size() < 4) {
            auto inner = token->GetAttrByName("id");
            if (!inner) {
                inner = token->GetAttrByName("name");
            }
            if (inner && inner->valLen) {
                ids.Append(inner->val, (int)inner->valLen);
            }
        }
        if (!token->IsText()) {
            continue;
        }
        const char* s = ResolveHtmlEntitiesTemp(token->s, token->sLen);
        if (!s) {
            continue;
        }
        for (; *s; s++) {
            if (text.size() >= 600 && (*s & 0xc0) != 0x80) {
                break;
            }
            text.AppendChar(str::IsWs(*s) ? ' ' : *s);
        }
        if (text.size() >= 600) {
            text.Append("…");
            break;
        }
    }
    if (text.IsEmpty() || ids.IsEmpty()) {
        return;
    }
    for (auto noteId : ids) {
        TempStr key = str::FormatTemp("%s#%s", path, noteId);
        if (keys.Find(key) >= 0) {
            continue;
        }
        keys.Append(key);
        notes.Append(text.Get());
    }
}

void EngineMupdfCollectEpubNotes(EngineBase* engine, const char* path) {
    if (!engine || str::IsEmpty(path) || !str::EndsWithI(path, ".epub")) {
        return;
    }
    ArchiveExtractProgressCb emptyCb;
    MultiFormatArchive* arch = OpenArchiveFromFile(path, ArchiveLoadMode::EagerSkipImages, emptyCb);
    if (!arch) {
        return;
    }
    defer {
        delete arch;
    };
    StrVec keys;
    StrVec notes;
    for (auto* fi : arch->GetFileInfos()) {
        if (!fi || !fi->name || fi->isDir) {
            continue;
        }
        if (!str::EndsWithI(fi->name, ".xhtml") && !str::EndsWithI(fi->name, ".html") &&
            !str::EndsWithI(fi->name, ".htm")) {
            continue;
        }
        if (fi->fileSizeUncompressed < 32 || fi->fileSizeUncompressed > 4 * 1024 * 1024) {
            continue;
        }
        auto* html = arch->GetFileDataByName(fi->name);
        if (!html || !html->data) {
            continue;
        }
        TempStr docPath = str::DupTemp(html->name ? html->name : fi->name);
        str::TransCharsInPlace(docPath, "\\", "/");
        while (*docPath == '/') {
            docPath++;
        }
        const char* fileEnd = html->data + html->fileSizeUncompressed;
        HtmlPullParser parser(html->data, fileEnd);
        bool noteStack[64];
        int sp = 0;
        int overflow = 0;
        int skipRaw = 0;
        while (auto t = parser.Next()) {
            if (t->IsError()) {
                break;
            }
            if (skipRaw) {
                if (t->IsEndTag() && (t->tag == Tag_Script || t->tag == Tag_Style)) {
                    skipRaw--;
                }
                continue;
            }
            if (t->IsStartTag() && (t->tag == Tag_Script || t->tag == Tag_Style)) {
                skipRaw++;
                continue;
            }
            if (t->IsEndTag()) {
                if (overflow) {
                    overflow--;
                } else if (sp) {
                    sp--;
                }
                continue;
            }
            if (!t->IsStartTag() || NoteVoidTag(t)) {
                continue;
            }
            bool parent = sp > 0 && noteStack[sp - 1];
            int role = 0;
            bool item = t->tag == Tag_P || t->tag == Tag_Li || t->tag == Tag_Dd || t->NameIs("aside");
            if (NoteHostTag(t)) {
                auto id = t->GetAttrByName("id");
                if (!id) {
                    id = t->GetAttrByName("name");
                }
                role = std::max(role, NoteAttrRole(t->GetAttrByName("class"), false));
                role = std::max(role, NoteAttrRole(t->GetAttrByName("epub:type"), true));
                role = std::max(role, NoteAttrRole(t->GetAttrByName("role"), true));
                role = std::max(role, NoteIdRole(id));
                bool hasId = id && id->valLen;
                // A list such as epub:type="endnotes" only marks the region.
                // The preview is the child that the link actually targets.
                if (role == 2 || (parent && item && hasId)) {
                    AppendEpubNote(keys, notes, docPath, t, fileEnd);
                }
            }
            if (sp < 64) {
                noteStack[sp++] = parent || role > 0;
            } else {
                overflow++;
            }
        }
    }
    if (!notes.IsEmpty()) {
        EngineMupdfSetNotePreviews(engine, keys, notes);
    }
}

static EngineBase* OpenKf8(const char* path, int dpi, FILE* report) {
    auto book = MobiDoc::CreateFromFile(path, true);
    if (!book) return nullptr;
    // Transfer the parsed MOBI edition to the native engine without reopening it.
    if (!book->IsKf8() && !report) return CreateEngineMobiFromFile(path, book);
    defer {
        delete book;
    };
    if (!book->kf8Rebuilt || !book->kf8ChapterStarts.size()) return nullptr;
    ScopedComPtr<IStream> stream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) return nullptr;
    Kf8Package package(*book, stream);
    if (!package.Build()) return nullptr;
    if (report)
        fprintf(report, "KF8 chapters=%d flows=%d images=%d fonts=%d toc=%d unresolved=%d\n",
                book->kf8ChapterStarts.Size(), book->kf8Flows.Size(), package.images, package.fonts, package.entries,
                package.unresolved);
    auto engine = CreateEngineMupdfFromStream(stream, "book.epub", nullptr, path, dpi, CreateEngineKf8FromFile);
    if (engine && !package.notes.IsEmpty()) EngineMupdfSetNotePreviews(engine, package.noteKeys, package.notes);
    return engine;
}

EngineBase* CreateEngineKf8FromFile(const char* path, int dpi) {
    return OpenKf8(path, dpi, nullptr);
}

EngineBase* TestKf8Epub(const char* path, FILE* report) {
    if (!report) report = stderr;
    auto engine = OpenKf8(path, 96, report);
    if (!engine) return nullptr;
    EngineMupdfSetReflowLoadWhenForeground(engine, true);
    auto deadline = GetTickCount64() + 60000;
    while (EngineIsProgressiveEbookLoading(engine) && GetTickCount64() < deadline) Sleep(10);
    fprintf(report, "MuPDF pages=%d loading=%d\n", engine->PageCount(), EngineIsProgressiveEbookLoading(engine));
    if (!EngineIsProgressiveEbookLoading(engine)) {
        auto toc = engine->GetToc();
        int count = 0, invalid = 0;
        CheckTargets(engine, toc && toc->root ? toc->root->child : nullptr, report, count, invalid);
        fprintf(report, "targets=%d invalid=%d\n", count, invalid);
        if (getenv("SUMATRA_TEST_KF8_BREAKS")) {
            auto data = engine->ExtractPageText(1);
            int breaks = 0, violations = 0;
            int prev = -1;
            for (int j = 0; data.coords && j < data.len; j++) {
                WCHAR c = data.text[j];
                if (str::IsWs(c) || data.coords[j].dy <= 0) continue;
                if (prev >= 0 && data.coords[j].y > data.coords[prev].y + data.coords[prev].dy / 2) {
                    WCHAR last = data.text[prev];
                    breaks++;
                    if (wcschr(L"。，、！？：；”’）》】", c) || wcschr(L"“‘（《【", last) ||
                        ((c == L'…' || c == L'—') && c == last))
                        violations++;
                }
                prev = j;
            }
            FreePageText(&data);
            fprintf(report, "linebreaks=%d violations=%d\n", breaks, violations);
        }
        if (getenv("SUMATRA_TEST_KF8_NOTES")) {
            int previews = 0, back = 0;
            for (int p = 1; p <= engine->PageCount() && !previews; p++) {
                auto links = EngineMupdfGetPageElementsForExtraction(engine, p);
                for (auto link : links) {
                    auto dest = link->AsLink();
                    auto preview = EngineMupdfNotePreview(engine, dest);
                    if (!preview || !*preview) continue;
                    int target = EngineMupdfResolveLinkPageNo(engine, dest);
                    if (target <= 0 || target > engine->PageCount()) continue;
                    previews++;
                    auto returns = EngineMupdfGetPageElementsForExtraction(engine, target);
                    for (auto item : returns) {
                        auto d = item->AsLink();
                        if (d && d->GetKind() == kindDestinationMupdf && EngineMupdfResolveLinkPageNo(engine, d) == p) {
                            back++;
                            break;
                        }
                    }
                    break;
                }
            }
            fprintf(report, "previews=%d backlinks=%d\n", previews, back);
        }
        if (auto find = _wgetenv(L"SUMATRA_TEST_KF8_FIND"); find && *find) {
            auto needle = ToUtf8Temp(find);
            for (int page = 1; page <= engine->PageCount(); page++) {
                auto data = engine->ExtractPageTextUtf8(page);
                bool match = data.text && strstr(data.text, needle);
                FreePageTextUtf8(&data);
                if (match) {
                    fprintf(report, "found %d\n", page);
                    int chapter = -1, start = 0, found = 0;
                    RectF rect;
                    if (EngineMupdfGetReflowPageChapter(engine, page, &chapter, &start))
                        EngineMupdfFindReflowAnchor(engine, chapter, needle, &found, &rect);
                    fprintf(report, "chapter=%d anchor=%d\n", chapter, found);
                    break;
                }
            }
        }
    }
    fflush(report);
    return engine;
}
