/* License: GPLv3 */

// Reconstruct KF8 as an in-memory EPUB while keeping the original AZW3 path.
#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/GdiPlusUtil.h"
#include "utils/WinUtil.h"
#include "mui/Mui.h"
#include "utils/GuessFileType.h"
#include "utils/Dict.h"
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

// Footnote text that lives on the reference itself (title / data-note) or is
// only identifiable because the link's epub:type, role, or class says noteref.
struct EbookNoteRefs {
    StrVec keys;
    StrVec titles;
};

using EbookNoteHrefResolve = bool (*)(void* ctx, const char* href, size_t hrefLen, StrBuilder& out);

struct NoteKeyIndex {
    dict::MapStrToInt map;
    explicit NoteKeyIndex(size_t initialSize = 1024) : map(initialSize) {}
    int Find(const char* key) const {
        int at = -1;
        if (!key || !map.Get(key, &at)) {
            return -1;
        }
        return at;
    }
    void Add(const char* key, int at) {
        if (key) {
            map.Insert(key, at);
        }
    }
};

static void CollectHtmlNoteBodies(const char* html, size_t len, const char* docPath, StrVec& keys, StrVec& notes,
                                  NoteKeyIndex& noteIndex);
static void CollectHtmlNoteRefs(const char* html, size_t len, const char* docPath, EbookNoteRefs& refs,
                                NoteKeyIndex& refIndex, EbookNoteHrefResolve resolve, void* ctx);
struct NoteRefDocIndex;
static void CollectHtmlNoteRefBodies(const char* html, size_t len, const char* docPath, const EbookNoteRefs& refs,
                                     StrVec& keys, StrVec& notes, NoteKeyIndex& noteIndex, NoteRefDocIndex& docIndex);
static void ApplyHtmlNoteTitles(const EbookNoteRefs& refs, StrVec& keys, StrVec& notes, NoteKeyIndex& noteIndex);
static bool NoteSameDoc(const char* key, const char* docPath);
static bool NoteKeyFragmentIs(const char* key, const char* id, size_t idLen);

static void NoteLowerCopy(char* dst, size_t cap, const char* src, size_t n) {
    if (!dst || cap == 0) {
        return;
    }
    size_t m = n;
    if (m >= cap) {
        m = cap - 1;
    }
    for (size_t i = 0; i < m; i++) {
        char c = src ? src[i] : 0;
        dst[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
    dst[m] = 0;
}

static void NotePathBase(const char* path, size_t n, const char** baseOut, size_t* baseLenOut) {
    size_t start = 0;
    for (size_t i = 0; i < n; i++) {
        if (path[i] == '/') {
            start = i + 1;
        }
    }
    *baseOut = path + start;
    *baseLenOut = n - start;
}

// NoteSameDoc accepts a relative path, an OEBPS/OPS prefix, and case differences.
// Those forms cannot share one DocId, but every match shares the final path
// segment. Basename buckets keep the candidate set small. Target paths are
// grouped only by case-insensitive exact string, then NoteSameDoc is cached
// per distinct path. Suffix-equivalent spellings stay separate.
struct NoteRefDocIndex {
    StrVec targetPaths;
    Vec<int> refPathId;
    Vec<int> pathRefNext;
    dict::MapStrToInt basePathHead;
    dict::MapStrToInt baseRefHead;
    Vec<int> basePathNext;
    Vec<int> baseRefNext;
    dict::MapStrToInt* fragHead = nullptr;
    Vec<int> fragNext;
    Vec<int> pathMatch;
    int hashLookups = 0;
    int pathCompares = 0;
    int fragCompares = 0;
    int docsSelected = 0;
    int docsSkipped = 0;

    explicit NoteRefDocIndex(int refCount) : basePathHead(1024), baseRefHead(1024) {
        for (int i = 0; i < refCount; i++) {
            refPathId.Append(-1);
            pathRefNext.Append(-1);
            baseRefNext.Append(-1);
            fragNext.Append(-1);
        }
    }
    NoteRefDocIndex(const NoteRefDocIndex&) = delete;
    NoteRefDocIndex& operator=(const NoteRefDocIndex&) = delete;
    ~NoteRefDocIndex() { delete fragHead; }

    void AddChain(dict::MapStrToInt& head, Vec<int>& next, const char* key, int index) {
        int first = -1;
        if (!head.Get(key, &first)) {
            head.Insert(key, index);
            next[index] = -1;
            return;
        }
        int cur = first;
        while (next[cur] >= 0) {
            cur = next[cur];
        }
        next[cur] = index;
        next[index] = -1;
    }

    int FindTargetPath(const char* path, size_t pathLen, const char* baseLower) {
        int pathId = -1;
        if (!basePathHead.Get(baseLower, &pathId)) {
            return -1;
        }
        for (; pathId >= 0; pathId = basePathNext[pathId]) {
            pathCompares++;
            const char* existing = targetPaths[pathId];
            if (existing && str::Len(existing) == pathLen && str::EqNI(existing, path, pathLen)) {
                return pathId;
            }
        }
        return -1;
    }

    void Build(const EbookNoteRefs& refs) {
        for (int i = 0; i < refs.keys.Size(); i++) {
            const char* key = refs.keys[i];
            const char* hash = key ? str::FindChar(key, '#') : nullptr;
            if (!hash || hash == key) {
                continue;
            }
            size_t pathLen = (size_t)(hash - key);
            const char* base = nullptr;
            size_t baseLen = 0;
            NotePathBase(key, pathLen, &base, &baseLen);
            char lower[512];
            NoteLowerCopy(lower, sizeof(lower), base, baseLen);
            AddChain(baseRefHead, baseRefNext, lower, i);

            TempStr path = str::DupTemp(key, pathLen);
            int pathId = FindTargetPath(path, pathLen, lower);
            if (pathId < 0) {
                pathId = targetPaths.Size();
                targetPaths.Append(path);
                basePathNext.Append(-1);
                pathMatch.Append(-1);
                AddChain(basePathHead, basePathNext, lower, pathId);
            }
            refPathId[i] = pathId;
        }
    }

    bool SelectDoc(const EbookNoteRefs& refs, const char* docPath) {
        delete fragHead;
        fragHead = new dict::MapStrToInt(1024);
        for (int i = 0; i < fragNext.Size(); i++) {
            fragNext[i] = -1;
        }
        for (int i = 0; i < pathMatch.Size(); i++) {
            pathMatch[i] = -1;
        }
        if (!docPath) {
            docsSkipped++;
            return false;
        }
        const char* base = nullptr;
        size_t baseLen = 0;
        NotePathBase(docPath, str::Len(docPath), &base, &baseLen);
        char lower[512];
        NoteLowerCopy(lower, sizeof(lower), base, baseLen);
        int refIndex = -1;
        if (!baseRefHead.Get(lower, &refIndex)) {
            docsSkipped++;
            return false;
        }
        bool any = false;
        for (; refIndex >= 0; refIndex = baseRefNext[refIndex]) {
            int pathId = refPathId[refIndex];
            if (pathId < 0) {
                continue;
            }
            if (pathMatch[pathId] < 0) {
                pathCompares++;
                pathMatch[pathId] = NoteSameDoc(refs.keys[refIndex], docPath) ? 1 : 0;
            }
            if (!pathMatch[pathId]) {
                continue;
            }
            const char* hash = str::FindChar(refs.keys[refIndex], '#');
            if (!hash || !hash[1]) {
                continue;
            }
            char frag[512];
            NoteLowerCopy(frag, sizeof(frag), hash + 1, str::Len(hash + 1));
            AddChain(*fragHead, fragNext, frag, refIndex);
            any = true;
        }
        if (any) {
            docsSelected++;
        } else {
            docsSkipped++;
        }
        return any;
    }

    int FragHead(const char* id, size_t idLen) {
        hashLookups++;
        if (!fragHead) {
            return -1;
        }
        char frag[512];
        NoteLowerCopy(frag, sizeof(frag), id, idLen);
        int head = -1;
        if (!fragHead->Get(frag, &head)) {
            return -1;
        }
        return head;
    }
};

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

    // kindle:pos: and numeric filepos become cN.xhtml#id, matching the rebuilt link.
    // Ordinary #fragment and relative hrefs stay with the default resolver.
    bool ResolveNoteHref(const char* href, size_t n, StrBuilder& out) {
        if (!href || !n) {
            return false;
        }
        const char* s = href;
        const char* end = href + n;
        while (s < end && str::IsWs(*s)) {
            s++;
        }
        while (end > s && str::IsWs(end[-1])) {
            end--;
        }
        if (s >= end || *s == '#') {
            return false;
        }
        TempStr tmp = str::DupTemp(s, (size_t)(end - s));
        int pos = -1;
        if (str::StartsWith(tmp, "kindle:pos:")) {
            pos = book.ResolveKindlePos(tmp);
        } else if (tmp[0] >= '0' && tmp[0] <= '9') {
            pos = atoi(tmp);
        } else {
            return false;
        }
        if (pos < 0) {
            return false;
        }
        return Link(out, pos) && str::FindChar(out.Get(), '#');
    }

    void CollectAllNotes() {
        EbookNoteRefs refs;
        NoteKeyIndex noteIndex;
        NoteKeyIndex refIndex;
        auto resolve = [](void* ctx, const char* href, size_t n, StrBuilder& out) -> bool {
            return static_cast<Kf8Package*>(ctx)->ResolveNoteHref(href, n, out);
        };
        const char* raw = (const char*)book.GetHtmlData().data();
        int nCh = book.kf8ChapterStarts.Size();
        for (int i = 0; i < nCh; i++) {
            const char* begin = raw + book.kf8ChapterStarts[i];
            size_t n = ChapterEnd((size_t)i) - book.kf8ChapterStarts[i];
            char path[48];
            snprintf(path, sizeof(path), "c%d.xhtml", i);
            CollectHtmlNoteBodies(begin, n, path, noteKeys, notes, noteIndex);
            CollectHtmlNoteRefs(begin, n, path, refs, refIndex, resolve, this);
        }
        NoteRefDocIndex docIndex(refs.keys.Size());
        docIndex.Build(refs);
        for (int i = 0; i < nCh; i++) {
            const char* begin = raw + book.kf8ChapterStarts[i];
            size_t n = ChapterEnd((size_t)i) - book.kf8ChapterStarts[i];
            char path[48];
            snprintf(path, sizeof(path), "c%d.xhtml", i);
            CollectHtmlNoteRefBodies(begin, n, path, refs, noteKeys, notes, noteIndex, docIndex);
        }
        ApplyHtmlNoteTitles(refs, noteKeys, notes, noteIndex);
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
        CollectAllNotes();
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

static int NoteIdRole(const char* val, size_t valLen) {
    if (!val || !valLen) {
        return 0;
    }
    if (NoteTextHas(val, valLen, "footnotes") || NoteTextHas(val, valLen, "endnotes") ||
        NoteTextHas(val, valLen, "rearnotes")) {
        return 1;
    }
    if (NoteTextHas(val, valLen, "footnote") || NoteTextHas(val, valLen, "endnote") ||
        NoteTextHas(val, valLen, "rearnote")) {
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

static bool NoteBlockTag(HtmlToken* t) {
    if (NoteHostTag(t) || t->tag == Tag_Blockquote) {
        return true;
    }
    return t->NameIs("article") || t->NameIs("footer") || t->NameIs("header") || t->NameIs("figcaption");
}

static bool NoteVoidTag(HtmlToken* t) {
    return t->tag == Tag_Br || t->tag == Tag_Img || t->tag == Tag_Hr || t->tag == Tag_Meta || t->tag == Tag_Link ||
           t->tag == Tag_Image || t->tag == Tag_Area || t->tag == Tag_Base || t->tag == Tag_Col || t->tag == Tag_Input;
}

static void AppendEpubNote(StrVec& keys, StrVec& notes, NoteKeyIndex& noteIndex, const char* path, HtmlToken* t,
                           const char* fileEnd) {
    auto begin = t->GetReparsePoint();
    if (!begin || begin >= fileEnd) {
        return;
    }
    HtmlPullParser parser(begin, begin + std::min<size_t>(fileEnd - begin, 8192));
    StrBuilder text;
    StrVec ids;
    // GetAttrByName reuses one AttrInfo. Copy each value before the next lookup.
    char idBuf[512];
    char nameBuf[512];
    char aidBuf[512];
    size_t idLen = 0, nameLen = 0, aidLen = 0;
    auto id = t->GetAttrByName("id");
    if (id && id->valLen && id->valLen < sizeof(idBuf)) {
        memcpy(idBuf, id->val, id->valLen);
        idLen = id->valLen;
    }
    auto name = t->GetAttrByName("name");
    if (name && name->valLen && name->valLen < sizeof(nameBuf)) {
        memcpy(nameBuf, name->val, name->valLen);
        nameLen = name->valLen;
    }
    auto aid = t->GetAttrByName("aid");
    if (aid && aid->valLen && aid->valLen < sizeof(aidBuf)) {
        memcpy(aidBuf, aid->val, aid->valLen);
        aidLen = aid->valLen;
    }
    if (idLen) {
        ids.Append(idBuf, (int)idLen);
    }
    if (nameLen && ids.Size() < 4) {
        ids.Append(nameBuf, (int)nameLen);
    }
    if (aidLen && ids.Size() < 4) {
        ids.Append(aidBuf, (int)aidLen);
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
            char innerBuf[512];
            size_t innerLen = 0;
            auto inner = token->GetAttrByName("id");
            if (inner && inner->valLen && inner->valLen < sizeof(innerBuf)) {
                memcpy(innerBuf, inner->val, inner->valLen);
                innerLen = inner->valLen;
            }
            if (!innerLen) {
                inner = token->GetAttrByName("name");
                if (inner && inner->valLen && inner->valLen < sizeof(innerBuf)) {
                    memcpy(innerBuf, inner->val, inner->valLen);
                    innerLen = inner->valLen;
                }
            }
            if (!innerLen) {
                inner = token->GetAttrByName("aid");
                if (inner && inner->valLen && inner->valLen < sizeof(innerBuf)) {
                    memcpy(innerBuf, inner->val, inner->valLen);
                    innerLen = inner->valLen;
                }
            }
            if (innerLen) {
                ids.Append(innerBuf, (int)innerLen);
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
        if (noteIndex.Find(key) >= 0) {
            continue;
        }
        keys.Append(key);
        notes.Append(text.Get());
        noteIndex.Add(key, keys.Size() - 1);
    }
}

static bool CopyAttrVal(AttrInfo* a, char* buf, size_t cap, size_t* outLen) {
    *outLen = 0;
    if (!a || !a->val || !a->valLen || a->valLen >= cap) {
        return false;
    }
    memcpy(buf, a->val, a->valLen);
    buf[a->valLen] = 0;
    *outLen = a->valLen;
    return true;
}

static void AppendNotePlain(StrBuilder& text, const char* s) {
    if (!s) {
        return;
    }
    bool sp = text.size() > 0 && text.Get()[text.size() - 1] == ' ';
    for (; *s; s++) {
        if (text.size() >= 600 && ((unsigned char)*s & 0xc0) != 0x80) {
            text.Append("…");
            return;
        }
        if (str::IsWs(*s)) {
            if (!sp && text.size()) {
                text.AppendChar(' ');
                sp = true;
            }
            continue;
        }
        sp = false;
        text.AppendChar(*s);
    }
}

static void TrimNoteText(StrBuilder& text) {
    while (text.size() && text.Get()[text.size() - 1] == ' ') {
        text.RemoveLast();
    }
}

static bool NoteTitleIsContent(const char* s, size_t n) {
    if (!s || !n) {
        return false;
    }
    size_t b = 0;
    size_t e = n;
    while (b < e && str::IsWs(s[b])) {
        b++;
    }
    while (e > b && str::IsWs(s[e - 1])) {
        e--;
    }
    if (e <= b) {
        return false;
    }
    bool word = false;
    for (size_t i = b; i < e; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 0x80 || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
            word = true;
            break;
        }
    }
    if (!word) {
        return false;
    }
    size_t len = e - b;
    if ((len == 4 && str::EqNI(s + b, "note", 4)) || (len == 8 && str::EqNI(s + b, "footnote", 8)) ||
        (len == 7 && str::EqNI(s + b, "endnote", 7))) {
        return false;
    }
    if (len == 6 && (str::EqNI(s + b, "脚注", 6) || str::EqNI(s + b, "注释", 6) || str::EqNI(s + b, "尾注", 6))) {
        return false;
    }
    return true;
}

static bool NoteTextIsOnlyMarker(const char* s) {
    if (!s || !*s) {
        return true;
    }
    int n = 0;
    for (; *s; s++) {
        if (str::IsWs(*s)) {
            continue;
        }
        unsigned char c = (unsigned char)*s;
        if (c >= 0x80 || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
            return false;
        }
        if (c < '0' || (c > '9' && c != '[' && c != ']' && c != '(' && c != ')' && c != '{' && c != '}' && c != '<' &&
                        c != '>' && c != '.' && c != '*' && c != '#')) {
            return false;
        }
        n++;
    }
    return n < 16;
}

static bool NoteRefToken(const char* start, size_t n) {
    if (!start || !n) {
        return false;
    }
    if (NoteTextHas(start, n, "noteref") || NoteTextHas(start, n, "note-ref") ||
        NoteTextHas(start, n, "footnote-ref") || NoteTextHas(start, n, "endnote-ref") ||
        NoteTextHas(start, n, "footnote-link")) {
        return true;
    }
    return str::EqNIx(start, n, "note") || str::EqNIx(start, n, "footnote") || str::EqNIx(start, n, "endnote") ||
           str::EqNIx(start, n, "fnote") || str::EqNIx(start, n, "rearnote");
}

static bool AttrIsNoteRef(AttrInfo* attr) {
    if (!attr || !attr->val || !attr->valLen) {
        return false;
    }
    const char* p = attr->val;
    const char* end = p + attr->valLen;
    while (p < end) {
        while (p < end && str::IsWs(*p)) {
            p++;
        }
        const char* start = p;
        while (p < end && !str::IsWs(*p)) {
            p++;
        }
        if (start < p && NoteRefToken(start, (size_t)(p - start))) {
            return true;
        }
    }
    return false;
}

static bool AnchorIsNoteRef(HtmlToken* t) {
    if (AttrIsNoteRef(t->GetAttrByName("epub:type")) || AttrIsNoteRef(t->GetAttrByName("role")) ||
        AttrIsNoteRef(t->GetAttrByName("class"))) {
        return true;
    }
    return t->tag == Tag_A && AttrIsNoteRef(t->GetAttrByName("type"));
}

// class="math-super" raises a note mark with CSS. math-super1 is a different class.
static bool ClassHasExactToken(const char* cls, size_t n, const char* token) {
    if (!cls || !n || !token || !*token) {
        return false;
    }
    size_t tokenLen = str::Len(token);
    size_t i = 0;
    while (i < n) {
        while (i < n && str::IsWs(cls[i])) {
            i++;
        }
        size_t start = i;
        while (i < n && !str::IsWs(cls[i])) {
            i++;
        }
        if (i - start == tokenLen && str::EqNIx(cls + start, tokenLen, token)) {
            return true;
        }
    }
    return false;
}

static bool TakeDataNote(HtmlToken* t, StrBuilder& text) {
    const char* names[] = {"data-note", "data-footnote", "data-endnote", "data-fn"};
    for (auto name : names) {
        auto a = t->GetAttrByName(name);
        if (!a || !NoteTitleIsContent(a->val, a->valLen)) {
            continue;
        }
        const char* plain = ResolveHtmlEntitiesTemp(a->val, a->valLen);
        text.Reset();
        AppendNotePlain(text, plain);
        TrimNoteText(text);
        if (!text.IsEmpty()) {
            return true;
        }
    }
    return false;
}

static int NoteHexVal(char c) {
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

static void AppendUrlDecoded(StrBuilder& out, const char* s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '%' && i + 2 < n) {
            int hi = NoteHexVal(s[i + 1]);
            int lo = NoteHexVal(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.AppendChar((char)((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.AppendChar(s[i]);
    }
}

static void NotePushPath(StrVec& parts, const char* s, size_t n) {
    size_t i = 0;
    while (i < n) {
        while (i < n && s[i] == '/') {
            i++;
        }
        size_t b = i;
        while (i < n && s[i] != '/') {
            i++;
        }
        size_t len = i - b;
        if (!len || (len == 1 && s[b] == '.')) {
            continue;
        }
        if (len == 2 && s[b] == '.' && s[b + 1] == '.') {
            if (parts.Size()) {
                parts.RemoveAt(parts.Size() - 1);
            }
            continue;
        }
        parts.Append(s + b, (int)len);
    }
}

// Match MuPDF's link URI: directory of the content document, then the href, then cleanname.
static TempStr NoteHrefKey(const char* docPath, const char* href, size_t hrefLen) {
    const char* s = href;
    const char* end = href + hrefLen;
    while (s < end && str::IsWs(*s)) {
        s++;
    }
    while (end > s && str::IsWs(end[-1])) {
        end--;
    }
    if (s >= end) {
        return nullptr;
    }
    for (const char* p = s; p < end && p < s + 24; p++) {
        if (*p == '#' || *p == '/' || *p == '?' || *p == '.') {
            break;
        }
        if (*p == ':') {
            return nullptr;
        }
    }
    const char* hash = nullptr;
    for (const char* p = s; p < end; p++) {
        if (*p == '#') {
            hash = p;
            break;
        }
    }
    if (!hash || hash + 1 >= end) {
        return nullptr;
    }
    const char* pathEnd = hash;
    for (const char* p = s; p < hash; p++) {
        if (*p == '?') {
            pathEnd = p;
            break;
        }
    }
    StrBuilder pathDec;
    AppendUrlDecoded(pathDec, s, (size_t)(pathEnd - s));
    StrBuilder fragDec;
    AppendUrlDecoded(fragDec, hash + 1, (size_t)(end - (hash + 1)));
    TrimNoteText(fragDec);
    if (fragDec.IsEmpty()) {
        return nullptr;
    }
    StrBuilder joined;
    if (pathDec.IsEmpty()) {
        if (docPath) {
            joined.Append(docPath);
        }
    } else {
        if (docPath) {
            const char* slash = str::FindCharLast(docPath, '/');
            if (slash) {
                joined.Append(docPath, (size_t)(slash - docPath + 1));
            }
        }
        joined.Append(pathDec.Get());
    }
    StrVec parts;
    NotePushPath(parts, joined.Get(), joined.size());
    StrBuilder key;
    for (int i = 0; i < parts.Size(); i++) {
        if (i) {
            key.AppendChar('/');
        }
        key.Append(parts[i]);
    }
    key.AppendChar('#');
    key.Append(fragDec.Get());
    return str::DupTemp(key.Get());
}

static bool NoteSameDoc(const char* key, const char* docPath) {
    const char* hash = str::FindChar(key, '#');
    if (!hash || !docPath) {
        return false;
    }
    size_t kn = (size_t)(hash - key);
    size_t dn = str::Len(docPath);
    if (kn == dn && str::EqNI(key, docPath, kn)) {
        return true;
    }
    if (kn > dn && key[kn - dn - 1] == '/' && str::EqNI(key + (kn - dn), docPath, dn)) {
        return true;
    }
    if (dn > kn && docPath[dn - kn - 1] == '/' && str::EqNI(docPath + (dn - kn), key, kn)) {
        return true;
    }
    return false;
}

static bool NoteKeyFragmentIs(const char* key, const char* id, size_t idLen) {
    const char* hash = str::FindChar(key, '#');
    if (!hash) {
        return false;
    }
    return str::Len(hash + 1) == idLen && str::EqNI(hash + 1, id, idLen);
}

static bool ExtractNoteText(const char* begin, const char* fileEnd, StrBuilder& text) {
    if (!begin || begin >= fileEnd) {
        return false;
    }
    HtmlPullParser parser(begin, begin + std::min<size_t>(fileEnd - begin, 8192));
    auto first = parser.Next();
    if (!first || !first->IsStartTag()) {
        return false;
    }
    HtmlTag tag = first->tag;
    size_t nLen = first->nLen;
    char name[64];
    size_t nameLen = std::min(nLen, sizeof(name) - 1);
    memcpy(name, first->s, nameLen);
    name[nameLen] = 0;
    int skipStyle = 0;
    while (auto token = parser.Next()) {
        if (token->IsError()) {
            break;
        }
        if (token->IsEndTag() && token->tag == tag && token->nLen == nLen && str::EqNI(token->s, name, nameLen)) {
            break;
        }
        if (token->IsTag() && (token->tag == Tag_Style || token->tag == Tag_Script)) {
            if (token->IsStartTag()) {
                skipStyle++;
            } else if (token->IsEndTag() && skipStyle) {
                skipStyle--;
            }
            continue;
        }
        if (skipStyle || !token->IsText()) {
            continue;
        }
        AppendNotePlain(text, ResolveHtmlEntitiesTemp(token->s, token->sLen));
        if (text.size() >= 600) {
            break;
        }
    }
    TrimNoteText(text);
    return !text.IsEmpty() && !NoteTextIsOnlyMarker(text.Get());
}

static void AddNoteOnce(StrVec& keys, StrVec& notes, NoteKeyIndex& noteIndex, const char* key, const char* text) {
    if (!key || !text || !*text || noteIndex.Find(key) >= 0) {
        return;
    }
    keys.Append(key);
    notes.Append(text);
    noteIndex.Add(key, keys.Size() - 1);
}

static void CollectHtmlNoteBodies(const char* html, size_t len, const char* docPath, StrVec& keys, StrVec& notes,
                                  NoteKeyIndex& noteIndex) {
    if (!html || len < 32 || !docPath) {
        return;
    }
    const char* fileEnd = html + len;
    HtmlPullParser parser(html, fileEnd);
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
        char idBuf[512];
        size_t idLen = 0;
        auto id = t->GetAttrByName("id");
        if (!id) {
            id = t->GetAttrByName("name");
        }
        if (!id) {
            id = t->GetAttrByName("aid");
        }
        if (id && id->valLen && id->valLen < sizeof(idBuf)) {
            memcpy(idBuf, id->val, id->valLen);
            idLen = id->valLen;
        }
        role = std::max(role, NoteAttrRole(t->GetAttrByName("class"), false));
        role = std::max(role, NoteAttrRole(t->GetAttrByName("epub:type"), true));
        role = std::max(role, NoteAttrRole(t->GetAttrByName("role"), true));
        role = std::max(role, NoteIdRole(idBuf, idLen));
        if (NoteHostTag(t) && (role == 2 || (parent && item && idLen))) {
            AppendEpubNote(keys, notes, noteIndex, docPath, t, fileEnd);
        }
        if (sp < 64) {
            noteStack[sp++] = parent || role > 0;
        } else {
            overflow++;
        }
    }
}

static void RememberNoteRef(EbookNoteRefs& refs, NoteKeyIndex& refIndex, const char* key, const StrBuilder& text) {
    if (!key || !str::FindChar(key, '#')) {
        return;
    }
    int at = refIndex.Find(key);
    if (at >= 0) {
        if ((!refs.titles[at] || !refs.titles[at][0]) && !text.IsEmpty()) {
            refs.titles.SetAt(at, text.Get());
        }
        return;
    }
    refs.keys.Append(key);
    refs.titles.Append(text.IsEmpty() ? "" : text.Get());
    refIndex.Add(key, refs.keys.Size() - 1);
}

static bool NoteFragmentLooksLikeNote(const char* frag, size_t n) {
    if (!frag || n < 2) {
        return false;
    }
    if (NoteTextHas(frag, n, "footnote") || NoteTextHas(frag, n, "endnote") || NoteTextHas(frag, n, "rearnote") ||
        NoteTextHas(frag, n, "noteref")) {
        return true;
    }
    if (n >= 3 && (frag[0] == 'f' || frag[0] == 'F') && (frag[1] == 'n' || frag[1] == 'N') &&
        (frag[2] < 'A' || (frag[2] > 'Z' && frag[2] < 'a') || frag[2] > 'z')) {
        return true;
    }
    if (n > 4 && str::StartsWithI(frag, "note")) {
        unsigned char c = (unsigned char)frag[4];
        if (c < 0x80 && (c < 'A' || (c > 'Z' && c < 'a') || c > 'z')) {
            return true;
        }
    }
    return false;
}

// "注12", optionally with spaces. Not a bare "12" and not "注" without a number.
static bool SuperscriptTextIsZhuNote(const char* s) {
    if (!s) {
        return false;
    }
    while (*s == ' ') {
        s++;
    }
    if (!str::StartsWith(s, "注")) {
        return false;
    }
    s += str::Len("注");
    while (*s == ' ') {
        s++;
    }
    if (!str::IsDigit(*s)) {
        return false;
    }
    while (str::IsDigit(*s)) {
        s++;
    }
    while (*s == ' ') {
        s++;
    }
    return !*s;
}

static bool TakeNoteClose(const char*& s, char asciiOpen) {
    if (asciiOpen == '(' && *s == ')') {
        s++;
        return true;
    }
    if (asciiOpen == '[' && *s == ']') {
        s++;
        return true;
    }
    if (asciiOpen == '(' && str::StartsWith(s, "）")) {
        s += str::Len("）");
        return true;
    }
    if (asciiOpen == '[' && str::StartsWith(s, "〕")) {
        s += str::Len("〕");
        return true;
    }
    return false;
}

// "(22)", "（22）", "[22]", or "〔22〕". A bare superscript number is not enough.
static bool SuperscriptTextIsParenNote(const char* s) {
    if (!s) {
        return false;
    }
    while (*s == ' ') {
        s++;
    }
    char open = 0;
    if (*s == '(' || *s == '[') {
        open = *s;
        s++;
    } else if (str::StartsWith(s, "（")) {
        open = '(';
        s += str::Len("（");
    } else if (str::StartsWith(s, "〔")) {
        open = '[';
        s += str::Len("〔");
    } else {
        return false;
    }
    while (*s == ' ') {
        s++;
    }
    if (!str::IsDigit(*s)) {
        return false;
    }
    while (str::IsDigit(*s)) {
        s++;
    }
    while (*s == ' ') {
        s++;
    }
    if (!TakeNoteClose(s, open)) {
        return false;
    }
    while (*s == ' ') {
        s++;
    }
    return !*s;
}

// <a><sup>注3</sup></a>, <a><sup>(22)</sup></a>, or the same marker already inside a superscript.
// A plain <a>注3</a> or <a>(22)</a> is the note page's link back to the citation, so it stays a jump.
static bool AnchorIsSuperscriptZhuNote(const char* tagStart, const char* fileEnd, bool outerSup) {
    if (!tagStart || !fileEnd || tagStart >= fileEnd) {
        return false;
    }
    size_t remain = (size_t)(fileEnd - tagStart);
    if (remain > 2048) {
        remain = 2048;
    }
    HtmlPullParser parser(tagStart, tagStart + remain);
    auto open = parser.Next();
    if (!open || !open->IsStartTag() || open->tag != Tag_A) {
        return false;
    }
    int sup = outerSup ? 1 : 0;
    int depth = 1;
    bool outside = false;
    StrBuilder inside;
    int steps = 0;
    while (auto tok = parser.Next()) {
        if (tok->IsError() || ++steps > 24) {
            break;
        }
        if (tok->IsStartTag() && tok->tag == Tag_A) {
            depth++;
        } else if (tok->IsEndTag() && tok->tag == Tag_A) {
            if (--depth == 0) {
                break;
            }
        }
        if (tok->IsTag() && tok->tag == Tag_Sup) {
            if (tok->IsStartTag()) {
                sup++;
            } else if (tok->IsEndTag() && sup) {
                sup--;
            }
            continue;
        }
        if (!tok->IsText()) {
            continue;
        }
        const char* plain = ResolveHtmlEntitiesTemp(tok->s, tok->sLen);
        if (!plain) {
            continue;
        }
        bool any = false;
        for (const char* p = plain; *p; p++) {
            if (!str::IsWs(*p)) {
                any = true;
                break;
            }
        }
        if (!any) {
            continue;
        }
        if (sup <= 0) {
            outside = true;
            break;
        }
        AppendNotePlain(inside, plain);
    }
    TrimNoteText(inside);
    return !outside && (SuperscriptTextIsZhuNote(inside.Get()) || SuperscriptTextIsParenNote(inside.Get()));
}

static bool HrefFragmentLooksLikeNote(const char* href, size_t n) {
    const char* hash = nullptr;
    for (size_t i = 0; i < n; i++) {
        if (href[i] == '#') {
            hash = href + i;
            break;
        }
    }
    if (!hash || hash + 1 >= href + n) {
        return false;
    }
    return NoteFragmentLooksLikeNote(hash + 1, (size_t)((href + n) - (hash + 1)));
}

static void CollectHtmlNoteRefs(const char* html, size_t len, const char* docPath, EbookNoteRefs& refs,
                                NoteKeyIndex& refIndex, EbookNoteHrefResolve resolve, void* ctx) {
    if (!html || !len || !docPath) {
        return;
    }
    HtmlPullParser parser(html, html + len);
    int skipRaw = 0;
    int sup = 0;
    int spanDepth = 0;
    int mathSuperOpen[32];
    int mathSuperSp = 0;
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
        if (t->IsTag() && t->tag == Tag_Sup) {
            if (t->IsStartTag()) {
                sup++;
            } else if (t->IsEndTag() && sup) {
                sup--;
            }
            continue;
        }
        if (t->IsEndTag() && t->tag == Tag_Span) {
            if (mathSuperSp && mathSuperOpen[mathSuperSp - 1] == spanDepth) {
                mathSuperSp--;
            }
            if (spanDepth) {
                spanDepth--;
            }
            continue;
        }
        if (t->IsStartTag() && t->tag == Tag_Span) {
            // GetAttrByName reuses one AttrInfo slot, so copy each value before the next lookup.
            char cls[160];
            char co[20];
            size_t clsLen = 0;
            size_t coLen = 0;
            CopyAttrVal(t->GetAttrByName("class"), cls, sizeof(cls), &clsLen);
            spanDepth++;
            if (ClassHasExactToken(cls, clsLen, "math-super") && mathSuperSp < 32) {
                mathSuperOpen[mathSuperSp++] = spanDepth;
            }
            auto noteAttr = t->GetAttrByName("data-wr-footernote");
            const char* noteVal = noteAttr ? noteAttr->val : nullptr;
            size_t noteLen = noteAttr ? noteAttr->valLen : 0;
            CopyAttrVal(t->GetAttrByName("data-wr-co"), co, sizeof(co), &coLen);
            if (clsLen && noteVal && coLen && coLen < 16 && NoteTextHas(cls, clsLen, "reader_footer_note") &&
                NoteTitleIsContent(noteVal, noteLen)) {
                bool digits = true;
                for (size_t i = 0; i < coLen; i++) {
                    if (co[i] < '0' || co[i] > '9') {
                        digits = false;
                        break;
                    }
                }
                if (digits) {
                    StrBuilder text;
                    const char* plain = ResolveHtmlEntitiesTemp(noteVal, noteLen);
                    AppendNotePlain(text, plain);
                    TrimNoteText(text);
                    char href[32];
                    href[0] = '#';
                    memcpy(href + 1, "wrfn-", 5);
                    memcpy(href + 6, co, coLen);
                    size_t hrefLen = 6 + coLen;
                    href[hrefLen] = 0;
                    TempStr key = NoteHrefKey(docPath, href, hrefLen);
                    RememberNoteRef(refs, refIndex, key, text);
                }
            }
            continue;
        }
        if (!t->IsStartTag() || t->tag != Tag_A) {
            continue;
        }
        char href[2048];
        char filepos[64];
        size_t hrefLen = 0;
        size_t fileposLen = 0;
        CopyAttrVal(t->GetAttrByName("href"), href, sizeof(href), &hrefLen);
        CopyAttrVal(t->GetAttrByName("filepos"), filepos, sizeof(filepos), &fileposLen);
        StrBuilder inlineText;
        bool hasData = TakeDataNote(t, inlineText);
        bool isRef = AnchorIsNoteRef(t);
        bool fragNote = hrefLen && HrefFragmentLooksLikeNote(href, hrefLen);
        // A plain tooltip is not a footnote. A noteref, a superscript, or a note-shaped
        // fragment plus a real title is the note text living on the link itself.
        if (!hasData && (isRef || sup > 0 || fragNote)) {
            auto title = t->GetAttrByName("title");
            if (title && NoteTitleIsContent(title->val, title->valLen)) {
                const char* plain = ResolveHtmlEntitiesTemp(title->val, title->valLen);
                AppendNotePlain(inlineText, plain);
                TrimNoteText(inlineText);
            }
        }
        // Superscript 注N or (N) points at the note. A plain link with the same text is the way back.
        bool zhuSup = false;
        if (!isRef && inlineText.IsEmpty()) {
            zhuSup = AnchorIsSuperscriptZhuNote(t->GetReparsePoint(), html + len, sup > 0 || mathSuperSp > 0);
        }
        if (!isRef && !zhuSup && inlineText.IsEmpty()) {
            continue;
        }
        StrBuilder resolved;
        TempStr key = nullptr;
        if (hrefLen && resolve && resolve(ctx, href, hrefLen, resolved) && str::FindChar(resolved.Get(), '#')) {
            key = str::DupTemp(resolved.Get());
        } else if (hrefLen) {
            key = NoteHrefKey(docPath, href, hrefLen);
        }
        if (!key && fileposLen) {
            resolved.Reset();
            if (resolve && resolve(ctx, filepos, fileposLen, resolved) && str::FindChar(resolved.Get(), '#')) {
                key = str::DupTemp(resolved.Get());
            }
        }
        RememberNoteRef(refs, refIndex, key, inlineText);
    }
}

struct NoteOpenBlock {
    const char* begin = nullptr;
    HtmlTag tag = Tag_NotFound;
    size_t nLen = 0;
    char name[48] = {};
    bool list = false;
};

static void CollectHtmlNoteRefBodies(const char* html, size_t len, const char* docPath, const EbookNoteRefs& refs,
                                     StrVec& keys, StrVec& notes, NoteKeyIndex& noteIndex, NoteRefDocIndex& docIndex) {
    if (!html || !len || !docPath) {
        return;
    }
    if (refs.keys.IsEmpty() || !docIndex.SelectDoc(refs, docPath)) {
        if (refs.keys.IsEmpty()) {
            docIndex.docsSkipped++;
        }
        return;
    }
    const char* fileEnd = html + len;
    HtmlPullParser parser(html, fileEnd);
    NoteOpenBlock blocks[64];
    int sp = 0;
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
            for (int i = sp - 1; i >= 0; i--) {
                size_t cmp = std::min(t->nLen, sizeof(blocks[i].name) - 1);
                if (blocks[i].tag == t->tag && blocks[i].nLen == t->nLen && str::EqNI(blocks[i].name, t->s, cmp)) {
                    sp = i;
                    break;
                }
            }
            continue;
        }
        if (!t->IsStartTag() || NoteVoidTag(t) || t->tag == Tag_Body || t->tag == Tag_Html || t->tag == Tag_Head) {
            continue;
        }
        char idBuf[512];
        char nameBuf[512];
        char aidBuf[512];
        size_t idLen = 0;
        size_t nameLen = 0;
        size_t aidLen = 0;
        CopyAttrVal(t->GetAttrByName("id"), idBuf, sizeof(idBuf), &idLen);
        CopyAttrVal(t->GetAttrByName("name"), nameBuf, sizeof(nameBuf), &nameLen);
        CopyAttrVal(t->GetAttrByName("aid"), aidBuf, sizeof(aidBuf), &aidLen);
        int role = 0;
        role = std::max(role, NoteAttrRole(t->GetAttrByName("class"), false));
        role = std::max(role, NoteAttrRole(t->GetAttrByName("epub:type"), true));
        role = std::max(role, NoteAttrRole(t->GetAttrByName("role"), true));
        role = std::max(role, NoteIdRole(idBuf, idLen));
        const char* ids[3] = {idBuf, nameBuf, aidBuf};
        size_t idLens[3] = {idLen, nameLen, aidLen};
        for (int n = 0; n < 3; n++) {
            if (!idLens[n]) {
                continue;
            }
            for (int i = docIndex.FragHead(ids[n], idLens[n]); i >= 0; i = docIndex.fragNext[i]) {
                docIndex.fragCompares++;
                if (!NoteKeyFragmentIs(refs.keys[i], ids[n], idLens[n])) {
                    continue;
                }
                // The link already carries the note text. Don't replace it with the target element.
                if ((refs.titles[i] && refs.titles[i][0]) || noteIndex.Find(refs.keys[i]) >= 0) {
                    continue;
                }
                const char* from = nullptr;
                if (NoteBlockTag(t) && role != 1) {
                    from = t->GetReparsePoint();
                } else {
                    for (int b = sp - 1; b >= 0; b--) {
                        if (!blocks[b].list) {
                            from = blocks[b].begin;
                            break;
                        }
                    }
                }
                if (!from && role != 1) {
                    from = t->GetReparsePoint();
                }
                StrBuilder text;
                if (from && ExtractNoteText(from, fileEnd, text)) {
                    AddNoteOnce(keys, notes, noteIndex, refs.keys[i], text.Get());
                }
            }
        }
        if (NoteBlockTag(t) && sp < 64) {
            NoteOpenBlock& blk = blocks[sp++];
            blk.begin = t->GetReparsePoint();
            blk.tag = t->tag;
            blk.nLen = t->nLen;
            size_t copy = std::min(t->nLen, sizeof(blk.name) - 1);
            memcpy(blk.name, t->s, copy);
            blk.name[copy] = 0;
            blk.list = role == 1;
        }
    }
}

static void ApplyHtmlNoteTitles(const EbookNoteRefs& refs, StrVec& keys, StrVec& notes, NoteKeyIndex& noteIndex) {
    for (int i = 0; i < refs.keys.Size(); i++) {
        if (!refs.titles[i] || !refs.titles[i][0]) {
            continue;
        }
        AddNoteOnce(keys, notes, noteIndex, refs.keys[i], refs.titles[i]);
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
    EbookNoteRefs refs;
    NoteKeyIndex noteIndex;
    NoteKeyIndex refIndex;
    StrVec archNames;
    StrVec docPaths;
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
        archNames.Append(fi->name);
        docPaths.Append(docPath);
        CollectHtmlNoteBodies(html->data, html->fileSizeUncompressed, docPath, keys, notes, noteIndex);
        CollectHtmlNoteRefs(html->data, html->fileSizeUncompressed, docPath, refs, refIndex, nullptr, nullptr);
    }
    NoteRefDocIndex docIndex(refs.keys.Size());
    docIndex.Build(refs);
    for (int i = 0; i < archNames.Size(); i++) {
        auto* html = arch->GetFileDataByName(archNames[i]);
        if (!html || !html->data) {
            continue;
        }
        CollectHtmlNoteRefBodies(html->data, html->fileSizeUncompressed, docPaths[i], refs, keys, notes, noteIndex,
                                 docIndex);
    }
    ApplyHtmlNoteTitles(refs, keys, notes, noteIndex);
    if (!notes.IsEmpty()) {
        EngineMupdfSetNotePreviews(engine, keys, notes);
    }
}

void NotifyEngineDisplayReady(EngineBase* engine);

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
    // Load() holds the first paint until the note index is attached.
    if (engine) NotifyEngineDisplayReady(engine);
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
