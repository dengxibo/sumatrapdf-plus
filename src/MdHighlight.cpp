/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"

#include "MdHighlight.h"

enum MdHlLang {
    MdHlGeneric = 0,
    MdHlPython,
    MdHlC,
    MdHlJs,
    MdHlRust,
    MdHlJava,
    MdHlGo,
    MdHlJson,
    MdHlCss,
    MdHlHtml,
    MdHlShell,
    MdHlSql,
    MdHlCSharp,
};

static MdHlLang MdHlLangFromName(const char* lang) {
    if (str::IsEmpty(lang)) {
        return MdHlGeneric;
    }
    if (str::EqI(lang, "py") || str::EqI(lang, "python")) {
        return MdHlPython;
    }
    if (str::EqI(lang, "c") || str::EqI(lang, "h") || str::EqI(lang, "cpp") || str::EqI(lang, "c++") ||
        str::EqI(lang, "cc") || str::EqI(lang, "cxx") || str::EqI(lang, "hpp") || str::EqI(lang, "hxx")) {
        return MdHlC;
    }
    if (str::EqI(lang, "js") || str::EqI(lang, "javascript") || str::EqI(lang, "ts") || str::EqI(lang, "typescript") ||
        str::EqI(lang, "jsx") || str::EqI(lang, "tsx")) {
        return MdHlJs;
    }
    if (str::EqI(lang, "rs") || str::EqI(lang, "rust")) {
        return MdHlRust;
    }
    if (str::EqI(lang, "java")) {
        return MdHlJava;
    }
    if (str::EqI(lang, "go") || str::EqI(lang, "golang")) {
        return MdHlGo;
    }
    if (str::EqI(lang, "json")) {
        return MdHlJson;
    }
    if (str::EqI(lang, "css")) {
        return MdHlCss;
    }
    if (str::EqI(lang, "html") || str::EqI(lang, "htm") || str::EqI(lang, "xml") || str::EqI(lang, "svg")) {
        return MdHlHtml;
    }
    if (str::EqI(lang, "sh") || str::EqI(lang, "bash") || str::EqI(lang, "shell") || str::EqI(lang, "zsh") ||
        str::EqI(lang, "ps1") || str::EqI(lang, "powershell")) {
        return MdHlShell;
    }
    if (str::EqI(lang, "sql")) {
        return MdHlSql;
    }
    if (str::EqI(lang, "cs") || str::EqI(lang, "csharp")) {
        return MdHlCSharp;
    }
    return MdHlGeneric;
}

static bool MdHlIsIdentStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool MdHlIsIdent(char c) {
    return MdHlIsIdentStart(c) || (c >= '0' && c <= '9');
}

static bool MdHlWordIn(const char* word, int n, const char* const* list) {
    for (int i = 0; list[i]; i++) {
        if ((int)str::Len(list[i]) == n && str::EqN(word, list[i], (size_t)n)) {
            return true;
        }
    }
    return false;
}

static bool MdHlIsKeyword(MdHlLang lang, const char* word, int n) {
    static const char* kPy[] = {"and",      "as",     "assert", "async",  "await",  "break",  "class",   "continue",
                                "def",      "del",    "elif",   "else",   "except", "False",  "finally", "for",
                                "from",     "global", "if",     "import", "in",     "is",     "lambda",  "None",
                                "nonlocal", "not",    "or",     "pass",   "raise",  "return", "True",    "try",
                                "while",    "with",   "yield",  nullptr};
    static const char* kC[] = {
        "auto",      "break",    "case",     "char",      "const",    "continue", "default", "do",      "double",
        "else",      "enum",     "extern",   "float",     "for",      "goto",     "if",      "inline",  "int",
        "long",      "register", "restrict", "return",    "short",    "signed",   "sizeof",  "static",  "struct",
        "switch",    "typedef",  "union",    "unsigned",  "void",     "volatile", "while",   "bool",    "true",
        "false",     "nullptr",  "class",    "namespace", "template", "typename", "public",  "private", "protected",
        "virtual",   "override", "using",    "new",       "delete",   "this",     "try",     "catch",   "throw",
        "constexpr", "nullptr",  nullptr};
    static const char* kJs[] = {"async",     "await",    "break",      "case",       "catch", "class",    "const",
                                "continue",  "debugger", "default",    "delete",     "do",    "else",     "export",
                                "extends",   "false",    "finally",    "for",        "from",  "function", "if",
                                "import",    "in",       "instanceof", "let",        "new",   "null",     "of",
                                "return",    "static",   "super",      "switch",     "this",  "throw",    "true",
                                "try",       "typeof",   "var",        "void",       "while", "with",     "yield",
                                "interface", "type",     "enum",       "implements", nullptr};
    static const char* kRust[] = {"as",   "async",  "await",  "break", "const",  "continue", "crate", "dyn",
                                  "else", "enum",   "extern", "false", "fn",     "for",      "if",    "impl",
                                  "in",   "let",    "loop",   "match", "mod",    "move",     "mut",   "pub",
                                  "ref",  "return", "self",   "Self",  "static", "struct",   "super", "trait",
                                  "true", "type",   "unsafe", "use",   "where",  "while",    nullptr};
    static const char* kJava[] = {
        "abstract",  "assert",   "boolean",  "break",    "byte",    "case",         "catch",     "char",       "class",
        "const",     "continue", "default",  "do",       "double",  "else",         "enum",      "extends",    "final",
        "finally",   "float",    "for",      "goto",     "if",      "implements",   "import",    "instanceof", "int",
        "interface", "long",     "native",   "new",      "package", "private",      "protected", "public",     "return",
        "short",     "static",   "strictfp", "super",    "switch",  "synchronized", "this",      "throw",      "throws",
        "transient", "try",      "void",     "volatile", "while",   "true",         "false",     "null",       nullptr};
    static const char* kGo[] = {
        "break",  "case",   "chan",   "const", "continue", "default",   "defer", "else",    "fallthrough", "for",
        "func",   "go",     "goto",   "if",    "import",   "interface", "map",   "package", "range",       "return",
        "select", "struct", "switch", "type",  "var",      "true",      "false", "nil",     nullptr};
    static const char* kJson[] = {"true", "false", "null", nullptr};
    static const char* kShell[] = {"if",     "then",  "else", "elif", "fi",   "for",      "while",
                                   "do",     "done",  "case", "esac", "in",   "function", "return",
                                   "export", "local", "echo", "exit", nullptr};
    static const char* kSql[] = {"select", "from",   "where", "and",    "or",     "not",      "insert", "into",
                                 "values", "update", "set",   "delete", "create", "table",    "drop",   "join",
                                 "left",   "right",  "inner", "outer",  "on",     "group",    "by",     "order",
                                 "limit",  "as",     "null",  "true",   "false",  "distinct", nullptr};
    static const char* kCs[] = {
        "abstract", "as",      "base",    "bool",       "break",    "byte",     "case",      "catch",     "char",
        "checked",  "class",   "const",   "continue",   "decimal",  "default",  "delegate",  "do",        "double",
        "else",     "enum",    "event",   "explicit",   "extern",   "false",    "finally",   "fixed",     "float",
        "for",      "foreach", "goto",    "if",         "implicit", "in",       "int",       "interface", "internal",
        "is",       "lock",    "long",    "namespace",  "new",      "null",     "object",    "operator",  "out",
        "override", "params",  "private", "protected",  "public",   "readonly", "ref",       "return",    "sbyte",
        "sealed",   "short",   "sizeof",  "stackalloc", "static",   "string",   "struct",    "switch",    "this",
        "throw",    "true",    "try",     "typeof",     "uint",     "ulong",    "unchecked", "unsafe",    "ushort",
        "using",    "virtual", "void",    "volatile",   "while",    "var",      "async",     "await",     nullptr};
    static const char* kGeneric[] = {"if",       "else", "for",   "while", "return", "class",  "def",
                                     "function", "true", "false", "null",  "None",   "import", "from",
                                     "const",    "let",  "var",   "new",   "try",    "catch",  nullptr};

    switch (lang) {
        case MdHlPython:
            return MdHlWordIn(word, n, kPy);
        case MdHlC:
            return MdHlWordIn(word, n, kC);
        case MdHlJs:
            return MdHlWordIn(word, n, kJs);
        case MdHlRust:
            return MdHlWordIn(word, n, kRust);
        case MdHlJava:
            return MdHlWordIn(word, n, kJava);
        case MdHlGo:
            return MdHlWordIn(word, n, kGo);
        case MdHlJson:
            return MdHlWordIn(word, n, kJson);
        case MdHlShell:
            return MdHlWordIn(word, n, kShell);
        case MdHlSql: {
            char lower[64];
            int m = n < 63 ? n : 63;
            for (int i = 0; i < m; i++) {
                char c = word[i];
                lower[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
            }
            lower[m] = 0;
            return MdHlWordIn(lower, m, kSql);
        }
        case MdHlCSharp:
            return MdHlWordIn(word, n, kCs);
        default:
            return MdHlWordIn(word, n, kGeneric);
    }
}

static void MdHlAppendEscaped(StrBuilder& out, const char* s, int n) {
    for (int i = 0; i < n; i++) {
        char c = s[i];
        if (c == '&') {
            out.Append("&amp;");
        } else if (c == '<') {
            out.Append("&lt;");
        } else if (c == '>') {
            out.Append("&gt;");
        } else {
            out.AppendChar(c);
        }
    }
}

static void MdHlSpan(StrBuilder& out, const char* cls, const char* s, int n) {
    out.Append("<span class=\"");
    out.Append(cls);
    out.Append("\">");
    MdHlAppendEscaped(out, s, n);
    out.Append("</span>");
}

static int MdHlReadString(const char* s, int n, int i, char quote) {
    i++;
    while (i < n) {
        if (s[i] == '\\' && i + 1 < n) {
            i += 2;
            continue;
        }
        if (s[i] == quote) {
            return i + 1;
        }
        if (s[i] == '\n' && quote != '`') {
            return i;
        }
        i++;
    }
    return n;
}

char* MdHighlightToHtml(const char* lang, const char* source) {
    if (!source) {
        return nullptr;
    }
    MdHlLang kind = MdHlLangFromName(lang);
    int n = str::Leni(source);
    StrBuilder out;
    int i = 0;
    while (i < n) {
        char c = source[i];
        // comments
        if (kind == MdHlPython || kind == MdHlShell || kind == MdHlGeneric) {
            if (c == '#') {
                int start = i;
                while (i < n && source[i] != '\n') {
                    i++;
                }
                MdHlSpan(out, "md-hl-cmt", source + start, i - start);
                continue;
            }
        }
        if (kind != MdHlPython && kind != MdHlJson && kind != MdHlHtml && kind != MdHlCss) {
            if (c == '/' && i + 1 < n && source[i + 1] == '/') {
                int start = i;
                while (i < n && source[i] != '\n') {
                    i++;
                }
                MdHlSpan(out, "md-hl-cmt", source + start, i - start);
                continue;
            }
        }
        if (kind == MdHlSql && c == '-' && i + 1 < n && source[i + 1] == '-') {
            int start = i;
            while (i < n && source[i] != '\n') {
                i++;
            }
            MdHlSpan(out, "md-hl-cmt", source + start, i - start);
            continue;
        }
        if ((kind == MdHlC || kind == MdHlJs || kind == MdHlRust || kind == MdHlJava || kind == MdHlGo ||
             kind == MdHlCss || kind == MdHlCSharp || kind == MdHlGeneric) &&
            c == '/' && i + 1 < n && source[i + 1] == '*') {
            int start = i;
            i += 2;
            while (i + 1 < n && !(source[i] == '*' && source[i + 1] == '/')) {
                i++;
            }
            if (i + 1 < n) {
                i += 2;
            } else {
                i = n;
            }
            MdHlSpan(out, "md-hl-cmt", source + start, i - start);
            continue;
        }
        if (kind == MdHlHtml && c == '<' && i + 3 < n && source[i + 1] == '!' && source[i + 2] == '-' &&
            source[i + 3] == '-') {
            int start = i;
            i += 4;
            while (i + 2 < n && !(source[i] == '-' && source[i + 1] == '-' && source[i + 2] == '>')) {
                i++;
            }
            if (i + 2 < n) {
                i += 3;
            } else {
                i = n;
            }
            MdHlSpan(out, "md-hl-cmt", source + start, i - start);
            continue;
        }
        if (c == '"' || c == '\'' || (c == '`' && (kind == MdHlJs || kind == MdHlGo || kind == MdHlShell))) {
            int start = i;
            i = MdHlReadString(source, n, i, c);
            MdHlSpan(out, "md-hl-str", source + start, i - start);
            continue;
        }
        if ((c >= '0' && c <= '9') || (c == '.' && i + 1 < n && source[i + 1] >= '0' && source[i + 1] <= '9')) {
            int start = i;
            i++;
            while (i < n && ((source[i] >= '0' && source[i] <= '9') || source[i] == '.' || source[i] == 'x' ||
                             source[i] == 'X' || (source[i] >= 'a' && source[i] <= 'f') ||
                             (source[i] >= 'A' && source[i] <= 'F'))) {
                i++;
            }
            MdHlSpan(out, "md-hl-num", source + start, i - start);
            continue;
        }
        if (MdHlIsIdentStart(c)) {
            int start = i;
            i++;
            while (i < n && MdHlIsIdent(source[i])) {
                i++;
            }
            int len = i - start;
            if (MdHlIsKeyword(kind, source + start, len)) {
                MdHlSpan(out, "md-hl-kw", source + start, len);
            } else if (i < n && source[i] == '(') {
                MdHlSpan(out, "md-hl-fn", source + start, len);
            } else {
                MdHlAppendEscaped(out, source + start, len);
            }
            continue;
        }
        MdHlAppendEscaped(out, source + i, 1);
        i++;
    }
    return out.StealData();
}

void MdHighlightFree(char* html) {
    str::Free(html);
}
