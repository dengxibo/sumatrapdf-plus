#pragma once

// Reading notes for review: marked passages in reading order, quote then the
// reader's note, kept close together. The source file is a short link.
// Covered passages stay in a recall list. Coordinates are not notes.

enum class ReadingNoteRole {
    Passage,
    Writing,
    Strike,
    Cover,
    Mark,
};

struct ReadingNoteCard {
    ReadingNoteRole role = ReadingNoteRole::Passage;
    AnnotationType type = AnnotationType::Unknown;
    char* typeName = nullptr;
    char* excerpt = nullptr;
    char* note = nullptr;
    char* author = nullptr;
    char* section = nullptr;
    time_t date = 0;
    int pageNo = 0;
    int reviewId = 0;
    int index = 0;
    bool headingIsPage = false;
};

inline bool ReadingNoteBlank(const char* s) {
    return str::IsEmptyOrWhiteSpace(s);
}

inline char* ReadingNoteDup(const char* s) {
    if (ReadingNoteBlank(s)) {
        return nullptr;
    }
    return str::Dup(s);
}

// Deepest cached heading at or before this page. Does not rebuild the outline.
inline const char* ReadingNoteTocTitle(EngineBase* engine, int pageNo) {
    if (!engine || pageNo <= 0) {
        return nullptr;
    }
    TocTree* tree = engine->PeekCachedToc();
    if (!tree || !tree->root) {
        return nullptr;
    }
    const char* bestTitle = nullptr;
    int bestPage = -1;
    struct Walk {
        static void Rec(TocItem* item, int pageNo, const char** title, int* bestPage) {
            for (TocItem* t = item; t; t = t->next) {
                if (t->pageNo > 0 && t->pageNo <= pageNo && t->pageNo >= *bestPage && !ReadingNoteBlank(t->title)) {
                    *title = t->title;
                    *bestPage = t->pageNo;
                }
                if (t->child) {
                    Rec(t->child, pageNo, title, bestPage);
                }
            }
        }
    };
    TocItem* start = tree->root->child ? tree->root->child : tree->root;
    Walk::Rec(start, pageNo, &bestTitle, &bestPage);
    return bestTitle;
}

inline void ReadingNoteFree(Vec<ReadingNoteCard>& cards) {
    for (ReadingNoteCard& card : cards) {
        str::Free(card.typeName);
        str::Free(card.excerpt);
        str::Free(card.note);
        str::Free(card.author);
        str::Free(card.section);
        card.typeName = card.excerpt = card.note = card.author = card.section = nullptr;
    }
    cards.Reset();
}

inline void ReadingNoteAdd(Vec<ReadingNoteCard>& cards, ReadingNoteRole role, AnnotationType type, const char* typeName,
                           const char* excerpt, const char* note, const char* author, EngineBase* engine, int chapter,
                           time_t date, int pageNo) {
    bool same = !ReadingNoteBlank(excerpt) && !ReadingNoteBlank(note) && str::Eq(excerpt, note);
    if (same) {
        if (role == ReadingNoteRole::Writing) {
            excerpt = nullptr;
        } else {
            note = nullptr;
        }
    }
    bool hasExcerpt = !ReadingNoteBlank(excerpt);
    bool hasNote = !ReadingNoteBlank(note);
    if (role == ReadingNoteRole::Cover && !hasExcerpt) {
        return;
    }
    if (role == ReadingNoteRole::Mark && hasNote) {
        role = ReadingNoteRole::Writing;
    }
    if (role == ReadingNoteRole::Mark && pageNo <= 0) {
        return;
    }
    if (role != ReadingNoteRole::Mark && role != ReadingNoteRole::Cover && !hasExcerpt && !hasNote) {
        return;
    }
    if ((role == ReadingNoteRole::Passage || role == ReadingNoteRole::Strike) && !hasExcerpt && hasNote) {
        role = ReadingNoteRole::Writing;
    }

    ReadingNoteCard card;
    card.role = role;
    card.type = type;
    card.typeName = ReadingNoteDup(typeName);
    card.excerpt = ReadingNoteDup(excerpt);
    card.note = ReadingNoteDup(note);
    card.author = ReadingNoteDup(author);
    card.date = date;
    card.pageNo = pageNo;
    bool headingIsPage = false;
    const char* toc = ReadingNoteTocTitle(engine, pageNo);
    if (!ReadingNoteBlank(toc)) {
        StrBuilder heading;
        bool spaced = false;
        bool any = false;
        for (const char* p = toc; *p; p++) {
            unsigned char c = (unsigned char)*p;
            if (c == '\r') {
                continue;
            }
            if (c == '\n' || c == '\t' || c == ' ') {
                spaced = any;
                continue;
            }
            if (spaced) {
                heading.AppendChar(' ');
                spaced = false;
            }
            heading.AppendChar((char)c);
            any = true;
        }
        card.section = heading.size() > 0 ? str::Dup(heading.Get()) : nullptr;
    } else if (chapter >= 0) {
        card.section = str::Dup(str::FormatTemp(_TRA("Chapter %d"), chapter + 1));
    } else if (pageNo > 0) {
        card.section = str::Dup(str::FormatTemp(_TRA("p. %d"), pageNo));
        headingIsPage = true;
    }
    card.headingIsPage = headingIsPage;
    cards.Append(card);
}

inline void ReadingNoteAppendEscaped(StrBuilder& out, const char* text, bool collapse) {
    bool pendingSpace = false;
    bool any = false;
    for (const char* p = text; p && *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '\r') {
            continue;
        }
        if (collapse && (c == '\n' || c == '\t' || c == ' ')) {
            pendingSpace = any;
            continue;
        }
        if (!collapse && c == '\n') {
            out.AppendChar('\n');
            any = false;
            pendingSpace = false;
            continue;
        }
        if (pendingSpace) {
            out.AppendChar(' ');
            pendingSpace = false;
        }
        if (c == '\\' || c == '`' || c == '*' || c == '_' || c == '[' || c == ']' || c == '<' || c == '>') {
            out.AppendChar('\\');
        }
        out.AppendChar((char)c);
        any = true;
    }
}

inline void ReadingNoteAppendQuote(StrBuilder& out, const char* text) {
    if (ReadingNoteBlank(text)) {
        return;
    }
    out.Append("> ");
    ReadingNoteAppendEscaped(out, text, true);
    out.Append("\n\n");
}

inline void ReadingNoteAppendDate(StrBuilder& out, time_t secs) {
    if (secs <= 0) {
        return;
    }
    struct tm local{};
    localtime_s(&local, &secs);
    char buf[32]{};
    strftime(buf, sizeof(buf), "%Y-%m-%d", &local);
    out.Append(buf);
}

// A 文号 such as 宜数函〔2026〕94号 is an outline bookmark, not a chapter of the notes.
inline bool ReadingNoteLooksLikeDocNumber(const char* title) {
    if (ReadingNoteBlank(title)) {
        return false;
    }
    bool bracket = str::Contains(title, "〔") || str::Contains(title, "［") || str::Contains(title, "【") ||
                   str::Contains(title, "[");
    bool hao = str::Contains(title, "号");
    if (bracket && hao) {
        return true;
    }
    return str::Contains(title, "函") && hao && str::Len(title) <= 48;
}

inline void ReadingNoteAppendLabeled(StrBuilder& out, const char* label, const char* value) {
    if (ReadingNoteBlank(label) || ReadingNoteBlank(value)) {
        return;
    }
    out.Append("**");
    out.Append(label);
    out.Append("**");
    if (str::Find(value, "\n")) {
        out.Append("\n\n");
        out.Append(value);
        if (!str::EndsWith(value, "\n")) {
            out.AppendChar('\n');
        }
        out.AppendChar('\n');
        return;
    }
    out.AppendChar(' ');
    out.Append(value);
    out.Append("\n\n");
}

inline const char* ReadingNoteReviewText(const ReadingNoteCard& card) {
    if (card.role == ReadingNoteRole::Cover || card.role == ReadingNoteRole::Mark) {
        return nullptr;
    }
    if (!ReadingNoteBlank(card.note)) {
        return card.note;
    }
    if (card.role == ReadingNoteRole::Writing) {
        return card.excerpt;
    }
    return nullptr;
}

inline void ReadingNoteAppendHtml(StrBuilder& out, const char* text) {
    bool pendingSpace = false;
    bool any = false;
    for (const char* p = text; p && *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '\r') {
            continue;
        }
        if (c == '\n' || c == '\t' || c == ' ') {
            pendingSpace = any;
            continue;
        }
        if (pendingSpace) {
            out.AppendChar(' ');
            pendingSpace = false;
        }
        if (c == '&') {
            out.Append("&amp;");
        } else if (c == '<') {
            out.Append("&lt;");
        } else if (c == '>') {
            out.Append("&gt;");
        } else {
            out.AppendChar((char)c);
        }
        any = true;
    }
}

inline void ReadingNoteAppendHtmlAttr(StrBuilder& out, const char* text) {
    for (const char* p = text; p && *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '&') {
            out.Append("&amp;");
        } else if (c == '"') {
            out.Append("&quot;");
        } else if (c == '<') {
            out.Append("&lt;");
        } else if (c == '>') {
            out.Append("&gt;");
        } else {
            out.AppendChar((char)c);
        }
    }
}

inline bool ReadingNoteUrlPlain(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
           c == '.' || c == '~' || c == '/' || c == ':';
}

// file:///C:/... or file://server/share/... so a click opens the document.
inline void ReadingNoteAppendFileHref(StrBuilder& out, const char* path) {
    bool unc = path[0] == '\\' && path[1] == '\\';
    out.Append(unc ? "file:" : "file:///");
    for (const unsigned char* p = (const unsigned char*)path; *p; p++) {
        unsigned char c = *p;
        if (c == '\\') {
            out.AppendChar('/');
            continue;
        }
        if (ReadingNoteUrlPlain(c)) {
            out.AppendChar((char)c);
            continue;
        }
        out.AppendFmt("%%%02X", (int)c);
    }
}

inline void ReadingNoteAppendFileLink(StrBuilder& out, const char* path) {
    if (ReadingNoteBlank(path)) {
        return;
    }
    out.Append("<a href=\"");
    ReadingNoteAppendFileHref(out, path);
    out.Append("\" title=\"");
    ReadingNoteAppendHtmlAttr(out, path);
    out.Append("\">");
    out.Append(_TRA("Original file"));
    out.Append("</a>");
}

inline void ReadingNoteAppendCount(StrBuilder& out, bool& any, const char* fmt, int n) {
    if (n <= 0) {
        return;
    }
    if (any) {
        out.Append(" · ");
    }
    any = true;
    out.Append("<b>");
    out.AppendFmt(fmt, n);
    out.Append("</b>");
}

inline void WriteReadingNotesMarkdown(StrBuilder& out, const char* title, const char* sourcePath,
                                      Vec<ReadingNoteCard>& cards) {
    int notes = 0, covers = 0, marks = 0;
    int pageMin = 0, pageMax = 0;
    int passageCount = 0;
    bool hasPassage = false;
    for (ReadingNoteCard& card : cards) {
        bool passage = card.role == ReadingNoteRole::Passage || card.role == ReadingNoteRole::Strike ||
                       card.role == ReadingNoteRole::Writing;
        if (passage) {
            passageCount++;
        }
        if (ReadingNoteReviewText(card)) {
            notes++;
        }
        if (card.role == ReadingNoteRole::Cover) {
            covers++;
        } else if (card.role == ReadingNoteRole::Mark) {
            marks++;
        } else {
            hasPassage = true;
        }
        if (card.pageNo > 0) {
            if (pageMin == 0 || card.pageNo < pageMin) {
                pageMin = card.pageNo;
            }
            if (card.pageNo > pageMax) {
                pageMax = card.pageNo;
            }
        }
    }

    out.Append(UTF8_BOM);
    out.Append("# ");
    if (ReadingNoteBlank(title)) {
        out.Append(_TRA("Reading notes"));
    } else {
        ReadingNoteAppendEscaped(out, title, true);
    }
    out.Append("\n\n");

    out.Append("<p style=\"margin:0.15em 0 0.75em;line-height:1.65\">");
    bool anyCount = false;
    ReadingNoteAppendCount(out, anyCount, _TRA("%d excerpts"), passageCount);
    ReadingNoteAppendCount(out, anyCount, _TRA("%d notes"), notes);
    ReadingNoteAppendCount(out, anyCount, _TRA("%d to recall"), covers);
    ReadingNoteAppendCount(out, anyCount, _TRA("%d marks"), marks);
    if (pageMin > 0) {
        if (anyCount) {
            out.Append(" · ");
        }
        anyCount = true;
        out.Append("<b>");
        if (pageMin == pageMax) {
            out.AppendFmt(_TRA("p. %d"), pageMin);
        } else {
            out.AppendFmt(_TRA("pp. %d-%d"), pageMin, pageMax);
        }
        out.Append("</b>");
    }
    if (anyCount) {
        out.Append("<br>");
    }
    size_t dateAt = out.size();
    ReadingNoteAppendDate(out, time(nullptr));
    bool hasDate = out.size() > dateAt;
    if (!ReadingNoteBlank(sourcePath)) {
        if (hasDate) {
            out.Append(" · ");
        }
        ReadingNoteAppendFileLink(out, sourcePath);
    }
    out.Append("</p>\n\n");

    bool anyCover = false;
    for (const ReadingNoteCard& card : cards) {
        if (card.role == ReadingNoteRole::Cover) {
            anyCover = true;
            break;
        }
    }
    if (anyCover) {
        out.AppendFmt("## %s\n\n", _TRA("To recall"));
        out.Append(_TRA("These passages are covered. Recall them, then open the text."));
        out.Append("\n\n");
        for (const ReadingNoteCard& card : cards) {
            if (card.role != ReadingNoteRole::Cover) {
                continue;
            }
            if (card.pageNo > 0) {
                out.AppendFmt("**%s**\n\n", str::FormatTemp(_TRA("p. %d"), card.pageNo));
            }
            if (!ReadingNoteBlank(card.note)) {
                out.Append(card.note);
                out.Append("\n\n");
            }
            out.Append("<details>\n");
            out.AppendFmt("<summary>%s</summary>\n\n", _TRA("Show the passage"));
            ReadingNoteAppendQuote(out, card.excerpt);
            out.Append("</details>\n\n");
        }
    }

    if (hasPassage) {
        out.AppendFmt("## %s\n\n", _TRA("Reading notes"));
        bool anyCard = false;
        for (const ReadingNoteCard& card : cards) {
            if (card.role != ReadingNoteRole::Passage && card.role != ReadingNoteRole::Strike &&
                card.role != ReadingNoteRole::Writing) {
                continue;
            }
            anyCard = true;
            bool writing = card.role == ReadingNoteRole::Writing;
            out.Append("<blockquote style=\"margin:0.85em 0\"><p style=\"margin:0\">");
            bool line = false;
            if (writing) {
                const char* body = !ReadingNoteBlank(card.note) ? card.note : card.excerpt;
                if (!ReadingNoteBlank(body)) {
                    ReadingNoteAppendHtml(out, body);
                    line = true;
                }
            } else if (!ReadingNoteBlank(card.excerpt)) {
                ReadingNoteAppendHtml(out, card.excerpt);
                line = true;
            }
            if (!writing && !ReadingNoteBlank(card.note)) {
                if (line) {
                    out.Append("<br>");
                }
                line = true;
                out.Append("<b>");
                out.Append(_TRA("Note:"));
                out.Append("</b> ");
                ReadingNoteAppendHtml(out, card.note);
            }
            if (!ReadingNoteBlank(card.author) || card.date > 0) {
                if (line) {
                    out.Append("<br>");
                }
                if (!ReadingNoteBlank(card.author)) {
                    ReadingNoteAppendHtml(out, card.author);
                    if (card.date > 0) {
                        out.Append(" · ");
                    }
                }
                ReadingNoteAppendDate(out, card.date);
            }
            out.Append("</p></blockquote>\n");
        }
        if (anyCard) {
            out.AppendChar('\n');
        }
    }

    if (marks > 0) {
        out.AppendFmt("## %s\n\n", _TRA("Other marks"));
        for (const ReadingNoteCard& card : cards) {
            if (card.role != ReadingNoteRole::Mark) {
                continue;
            }
            out.Append("- ");
            if (!ReadingNoteBlank(card.typeName)) {
                out.Append(card.typeName);
            }
            if (card.pageNo > 0) {
                if (!ReadingNoteBlank(card.typeName)) {
                    out.Append(" · ");
                }
                out.AppendFmt(_TRA("p. %d"), card.pageNo);
            }
            out.Append("\n");
        }
        out.Append("\n");
    }
}
