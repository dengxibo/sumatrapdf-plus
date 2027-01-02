/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/FileUtil.h"
#include "utils/WinUtil.h"
#include "utils/HtmlParserLookup.h"
#include "utils/TrivialHtmlParser.h"

#include "MdConvert.h"
#include "Md4cHtml.h"
#include "MdHighlight.h"
#include "MdMath.h"

#include "utils/Log.h"

// Document CSS is parsed with the HTML. MuPDF requires explicit border colors
// (not currentColor) and user CSS must be set before fz_open_document_with_stream.
static const char* kMdDocumentCss = R"(
body {
  margin: 0;
  padding: 1.4em 2em 2.4em;
  line-height: 1.65;
  word-wrap: break-word;
  font-family: sans-serif !important;
  background-color: #ffffff;
  color: #24292f;
}
h1, h2, h3, h4, h5, h6 {
  line-height: 1.25;
  margin: 1.35em 0 0.55em;
  font-weight: 600;
}
h1 { font-size: 2em; margin-top: 0; padding-bottom: 0.25em; border-bottom: 1px solid #d0d7de; }
h2 { font-size: 1.55em; padding-bottom: 0.2em; border-bottom: 1px solid #d0d7de; }
h3 { font-size: 1.25em; }
h4 { font-size: 1.05em; }
p, ul, ol, dl, blockquote, pre, table, hr { margin: 0.85em 0; }
ul, ol { padding-left: 1.6em; }
li { margin: 0.25em 0; }
li > ul, li > ol { margin: 0.2em 0; }
blockquote {
  margin-left: 0;
  padding: 0.2em 0 0.2em 1em;
  border-left: 4px solid #d0d7de;
}
code, kbd, samp, pre {
  font-family: monospace !important;
  font-size: 0.92em;
  font-style: normal !important;
}
p code, li code, td code, th code, h1 code, h2 code, h3 code, h4 code, h5 code, h6 code, dt code, dd code, blockquote code {
  padding: 0.15em 0.35em;
  border-radius: 4px;
  background-color: #eff1f3;
}
pre {
  display: block;
  padding: 0.85em 1em;
  border-radius: 6px;
  overflow-x: auto;
  line-height: 1.45;
  white-space: pre-wrap;
  background-color: #f6f8fa;
  color: #24292f;
  border: none;
}
pre, pre code {
  white-space: pre-wrap;
  overflow-wrap: break-word;
}
pre code {
  padding: 0;
  background-color: transparent;
  color: inherit;
}
table {
  border-collapse: collapse;
  width: 100%;
}
th, td {
  border: 1px solid #808080;
  padding: 0.45em 0.65em;
  text-align: left;
  vertical-align: top;
  overflow-wrap: break-word;
}
.md-math { font-style: normal; }
.md-math i, .md-math-display i { font-style: italic; }
.md-math .md-op, .md-math .md-num, .md-math .md-text,
.md-math-display .md-op, .md-math-display .md-num, .md-math-display .md-text { font-style: normal; }
.md-math-display { display: block; text-align: center; margin: 1em 0; font-size: 1.15em; }
.md-frac { margin: 0.2em auto; border-collapse: collapse; }
.md-frac td { border: none; text-align: center; padding: 0 0.25em; }
.md-frac .md-den { border-top: 1px solid #24292f; }
.md-sqrt { border-top: 1px solid #24292f; }
.md-hl-kw { color: #cf222e; }
.md-hl-str { color: #0a3069; }
.md-hl-cmt { color: #6e7781; }
.md-hl-num { color: #0550ae; }
.md-hl-fn { color: #8250df; }
thead th {
  font-weight: 600;
  background-color: #f6f8fa;
}
tbody td {
  background-color: transparent;
}
img { max-width: 100%; height: auto; }
hr {
  border: none;
  border-top: 1px solid #808080;
  height: 0;
  margin: 2em 0;
}
a { color: #0969da; text-decoration: underline; }
del { opacity: 0.75; }
input[type="checkbox"] { margin-right: 0.35em; vertical-align: middle; }
)";

static TempStr EscapeHtmlTextTemp(const char* s) {
    TempStr t = str::ReplaceTemp(s, "&", "&amp;");
    if (!t) {
        return (TempStr) "";
    }
    t = str::ReplaceTemp(t, "<", "&lt;");
    if (!t) {
        return (TempStr) "";
    }
    t = str::ReplaceTemp(t, ">", "&gt;");
    return t;
}

// Statically linked Rust C ABI. Returned strings belong to the Rust allocator.
extern "C" char* __cdecl sumatra_mermaid_render(const char* source, size_t len);
extern "C" void __cdecl sumatra_mermaid_free(char* svg);

static void AppendMarkdownMath(StrBuilder& out, const char* body) {
    const char* cursor = body;
    while (const char* start = strstr(cursor, "<x-equation")) {
        out.Append(cursor, start - cursor);
        const char* tagEnd = strchr(start, '>');
        if (!tagEnd) {
            out.Append(start);
            return;
        }
        bool display = strstr(start, "type=\"display\"") && strstr(start, "type=\"display\"") < tagEnd;
        const char* source = tagEnd + 1;
        const char* end = strstr(source, "</x-equation>");
        if (!end) {
            out.Append(start);
            return;
        }
        TempStr escaped = str::DupTemp(source, end - source);
        TempStr decoded = DecodeHtmlEntititesTemp(escaped, CP_UTF8);
        char* html = decoded ? MdMathToHtml(decoded, display) : nullptr;
        if (html) {
            out.Append(html);
            MdMathFree(html);
        } else {
            out.Append(start, end + str::Len("</x-equation>") - start);
        }
        cursor = end + str::Len("</x-equation>");
    }
    out.Append(cursor);
}

static const char* MarkdownFenceLang(const char* openTag, const char* tagEnd, TempStr* langOut) {
    *langOut = nullptr;
    const char* cls = strstr(openTag, "class=\"");
    if (!cls || cls > tagEnd) {
        return nullptr;
    }
    cls += 7;
    const char* clsEnd = strchr(cls, '"');
    if (!clsEnd || clsEnd > tagEnd) {
        return nullptr;
    }
    if (str::StartsWith(cls, "language-")) {
        cls += 9;
    }
    *langOut = str::DupTemp(cls, clsEnd - cls);
    return *langOut;
}

static void AppendMarkdownHighlight(StrBuilder& out, const char* body) {
    const char* cursor = body;
    while (const char* start = strstr(cursor, "<pre><code")) {
        out.Append(cursor, start - cursor);
        const char* codeTag = strstr(start, "<code");
        const char* tagEnd = codeTag ? strchr(codeTag, '>') : nullptr;
        if (!tagEnd) {
            out.Append(start);
            return;
        }
        const char* source = tagEnd + 1;
        const char* end = strstr(source, "</code></pre>");
        if (!end) {
            out.Append(start);
            return;
        }
        TempStr lang = nullptr;
        MarkdownFenceLang(start, tagEnd, &lang);
        if (lang && str::EqI(lang, "mermaid")) {
            out.Append(start, end + str::Len("</code></pre>") - start);
            cursor = end + str::Len("</code></pre>");
            continue;
        }
        TempStr escaped = str::DupTemp(source, end - source);
        TempStr decoded = DecodeHtmlEntititesTemp(escaped, CP_UTF8);
        char* html = decoded ? MdHighlightToHtml(lang, decoded) : nullptr;
        out.Append(start, tagEnd + 1 - start);
        if (html) {
            out.Append(html);
            MdHighlightFree(html);
        } else {
            out.Append(source, end - source);
        }
        out.Append("</code></pre>");
        cursor = end + str::Len("</code></pre>");
    }
    out.Append(cursor);
}

static bool MarkdownImageMime(const char* path, const char** mimeOut) {
    TempStr ext = path::GetExtTemp(path);
    if (str::EqI(ext, ".png")) {
        *mimeOut = "image/png";
        return true;
    }
    if (str::EqI(ext, ".jpg") || str::EqI(ext, ".jpeg")) {
        *mimeOut = "image/jpeg";
        return true;
    }
    if (str::EqI(ext, ".gif")) {
        *mimeOut = "image/gif";
        return true;
    }
    return false;
}

static void MarkdownAppendBase64(StrBuilder& out, const u8* data, size_t n) {
    static const char* kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i = 0;
    while (i + 2 < n) {
        u32 v = ((u32)data[i] << 16) | ((u32)data[i + 1] << 8) | (u32)data[i + 2];
        out.AppendChar(kB64[(v >> 18) & 63]);
        out.AppendChar(kB64[(v >> 12) & 63]);
        out.AppendChar(kB64[(v >> 6) & 63]);
        out.AppendChar(kB64[v & 63]);
        i += 3;
    }
    if (i < n) {
        u32 v = (u32)data[i] << 16;
        if (i + 1 < n) {
            v |= (u32)data[i + 1] << 8;
        }
        out.AppendChar(kB64[(v >> 18) & 63]);
        out.AppendChar(kB64[(v >> 12) & 63]);
        out.AppendChar(i + 1 < n ? kB64[(v >> 6) & 63] : '=');
        out.AppendChar('=');
    }
}

static TempStr MarkdownUrlDecodeTemp(const char* src) {
    StrBuilder out;
    for (int i = 0; src[i]; i++) {
        if (src[i] == '%' && src[i + 1] && src[i + 2]) {
            auto hex = [](char c) -> int {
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
            };
            int hi = hex(src[i + 1]);
            int lo = hex(src[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.AppendChar((char)((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.AppendChar(src[i] == '/' ? '\\' : src[i]);
    }
    return str::DupTemp(out.LendData() ? out.LendData() : "");
}

static void AppendMarkdownImages(StrBuilder& out, const char* body, const char* mdPath) {
    TempStr dir = path::GetDirTemp(mdPath);
    const char* cursor = body;
    while (const char* start = strstr(cursor, "<img ")) {
        out.Append(cursor, start - cursor);
        const char* tagEnd = strchr(start, '>');
        if (!tagEnd) {
            out.Append(start);
            return;
        }
        const char* srcAttr = strstr(start, "src=\"");
        if (!srcAttr || srcAttr > tagEnd) {
            out.Append(start, tagEnd + 1 - start);
            cursor = tagEnd + 1;
            continue;
        }
        const char* src = srcAttr + 5;
        const char* srcEnd = strchr(src, '"');
        if (!srcEnd || srcEnd > tagEnd) {
            out.Append(start, tagEnd + 1 - start);
            cursor = tagEnd + 1;
            continue;
        }
        TempStr srcText = str::DupTemp(src, srcEnd - src);
        bool rewritten = false;
        if (dir && srcText && !str::StartsWithI(srcText, "http:") && !str::StartsWithI(srcText, "https:") &&
            !str::StartsWithI(srcText, "data:") && !str::StartsWithI(srcText, "file:")) {
            TempStr decoded = MarkdownUrlDecodeTemp(srcText);
            TempStr full = path::IsAbsolute(decoded) ? decoded : path::JoinTemp(dir, decoded);
            full = path::NormalizeTemp(full);
            const char* mime = nullptr;
            if (full && file::Exists(full) && MarkdownImageMime(full, &mime)) {
                ByteSlice fd = file::ReadFile(full);
                if (!fd.empty() && fd.size() <= 12 * 1024 * 1024) {
                    out.Append(start, src - start);
                    out.Append("data:");
                    out.Append(mime);
                    out.Append(";base64,");
                    MarkdownAppendBase64(out, fd.data(), fd.size());
                    out.Append(srcEnd, tagEnd + 1 - srcEnd);
                    rewritten = true;
                }
                fd.Free();
            }
        }
        if (!rewritten) {
            out.Append(start, tagEnd + 1 - start);
        }
        cursor = tagEnd + 1;
    }
    out.Append(cursor);
}

static void AppendMarkdownBody(StrBuilder& out, const char* body, const char* mdPath) {
    StrBuilder math;
    AppendMarkdownMath(math, body);
    StrBuilder mermaid;
    const char* marker = "<pre><code class=\"language-mermaid\">";
    const char* closing = "</code></pre>";
    const char* cursor = math.LendData() ? math.LendData() : "";
    while (const char* start = strstr(cursor, marker)) {
        mermaid.Append(cursor, start - cursor);
        const char* source = start + str::Len(marker);
        const char* end = strstr(source, closing);
        if (!end) {
            mermaid.Append(start);
            cursor = nullptr;
            break;
        }
        bool rendered = false;
        if (end - source <= 256 * 1024) {
            TempStr escaped = str::DupTemp(source, end - source);
            TempStr decoded = DecodeHtmlEntititesTemp(escaped, CP_UTF8);
            char* svg = decoded ? sumatra_mermaid_render(decoded, str::Len(decoded)) : nullptr;
            if (svg) {
                // Strip the XML declaration: the SVG is part of an HTML document.
                const char* root = strstr(svg, "<svg");
                const char* tail = root ? strstr(root, "</svg>") : nullptr;
                if (tail) {
                    mermaid.Append("<div class=\"mermaid\">");
                    mermaid.Append(root, tail + 6 - root);
                    mermaid.Append("</div>");
                    rendered = true;
                }
                sumatra_mermaid_free(svg);
            }
        }
        cursor = end + str::Len(closing);
        if (!rendered) {
            mermaid.Append(start, cursor - start);
            logf("Markdown: Mermaid rendering failed; keeping source\n");
        }
    }
    if (cursor) {
        mermaid.Append(cursor);
    }
    StrBuilder highlighted;
    AppendMarkdownHighlight(highlighted, mermaid.LendData() ? mermaid.LendData() : "");
    AppendMarkdownImages(out, highlighted.LendData() ? highlighted.LendData() : "", mdPath);
}

ByteSlice MdFileToHTML(const char* path) {
    if (str::IsEmpty(path)) {
        return {};
    }

    ByteSlice fd = file::ReadFile(path);
    if (fd.empty()) {
        logf("MdFileToHTML: failed to read '%s'\n", path);
        return {};
    }

    TempStr utf8 = strconv::UnknownToUtf8Temp((const char*)fd.data(), fd.size());
    fd.Free();
    if (!utf8) {
        return {};
    }

    char* bodyHtml = nullptr;
    size_t bodyLen = 0;
    int ok = Md4cMarkdownToHtmlBody(utf8, str::Len(utf8), &bodyHtml, &bodyLen);
    if (ok != 0 || !bodyHtml) {
        logf("MdFileToHTML: md_html failed for '%s'\n", path);
        Md4cFree(bodyHtml);
        return {};
    }
    defer {
        Md4cFree(bodyHtml);
    };

    TempStr title = path::GetBaseNameTemp(path::GetPathNoExtTemp(path));
    TempStr titleEsc = EscapeHtmlTextTemp(title);
    if (!titleEsc) {
        titleEsc = (TempStr) "Markdown";
    }

    StrBuilder d;
    d.Append("<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n");
    d.Append("<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>");
    if (!d.Append(titleEsc)) {
        return {};
    }
    d.Append("</title>\n<style>\n");
    if (!d.Append(kMdDocumentCss)) {
        return {};
    }
    d.Append("\n</style>\n</head>\n<body>\n");
    AppendMarkdownBody(d, bodyHtml, path);
    d.Append("\n</body>\n</html>\n");

    size_t sz = d.size();
    return {(u8*)d.StealData(), sz};
}
