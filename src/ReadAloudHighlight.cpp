/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/Dpi.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"

#include "wingui/UIModels.h"

#include "Settings.h"
#include "GlobalPrefs.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "DisplayModel.h"
#include "DisplayMode.h"
#include "TextSelection.h"

#include "utils/Log.h"
#include "TextToSpeech.h"
#include "WindowTab.h"
#include "MainWindow.h"
#include "Canvas.h"
#include "Selection.h"
#include "SumatraPDF.h"
#include "ReadAloudHighlight.h"
#include "MediaOverlayPlayer.h"
#include "PdfPageAudio.h"
#include "ReadAloudFollow.h"
#include "ReadAloudBar.h"
#include "Theme.h"

struct ReadAloudRawByte {
    char c = 0;
    ReadAloudByteLoc loc{};
};

static bool IsReadAloudLowerAscii(char c) {
    return c >= 'a' && c <= 'z';
}

static bool IsReadAloudLineBreak(char c) {
    return c == '\r' || c == '\n';
}

static bool IsReadAloudHorizontalSpace(char c) {
    return c == ' ' || c == '\t';
}

static bool ReadAloudIsCjkForLineJoin(char32_t cp) {
    return (cp >= 0x2E80 && cp <= 0xA4CF) || (cp >= 0xAC00 && cp <= 0xD7AF) || (cp >= 0xF900 && cp <= 0xFAFF);
}

bool ReadAloudDecodeUtf8One(const char*& s, char32_t* cpOut) {
    if (!s || !*s || !cpOut) {
        return false;
    }
    unsigned char c0 = (unsigned char)s[0];
    if (c0 < 0x80) {
        *cpOut = c0;
        s += 1;
        return true;
    }
    if ((c0 & 0xE0) == 0xC0 && s[1]) {
        *cpOut = ((c0 & 0x1F) << 6) | ((unsigned char)s[1] & 0x3F);
        s += 2;
        return true;
    }
    if ((c0 & 0xF0) == 0xE0 && s[1] && s[2]) {
        *cpOut = ((c0 & 0x0F) << 12) | (((unsigned char)s[1] & 0x3F) << 6) | ((unsigned char)s[2] & 0x3F);
        s += 3;
        return true;
    }
    if ((c0 & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) {
        *cpOut = ((c0 & 0x07) << 18) | (((unsigned char)s[1] & 0x3F) << 12) | (((unsigned char)s[2] & 0x3F) << 6) |
                 ((unsigned char)s[3] & 0x3F);
        s += 4;
        return true;
    }
    *cpOut = c0;
    s += 1;
    return true;
}

static char32_t ReadAloudLastCodepointUtf8(const char* s, int len) {
    if (!s || len <= 0) {
        return 0;
    }
    const char* p = s;
    const char* end = s + len;
    const char* lastStart = p;
    char32_t cp = 0;
    while (p < end) {
        lastStart = p;
        ReadAloudDecodeUtf8One(p, &cp);
    }
    if (lastStart < end) {
        p = lastStart;
        ReadAloudDecodeUtf8One(p, &cp);
    }
    return cp;
}

static char32_t ReadAloudPeekRawCp(const Vec<ReadAloudRawByte>& raw, size_t i) {
    if (i >= raw.size()) {
        return 0;
    }
    unsigned char c0 = (unsigned char)raw[i].c;
    int nbytes = 1;
    if (c0 < 0x80) {
        nbytes = 1;
    } else if ((c0 & 0xE0) == 0xC0) {
        nbytes = 2;
    } else if ((c0 & 0xF0) == 0xE0) {
        nbytes = 3;
    } else if ((c0 & 0xF8) == 0xF0) {
        nbytes = 4;
    }
    char buf[5] = {0};
    for (int b = 0; b < nbytes && i + (size_t)b < raw.size(); b++) {
        char c = raw[i + (size_t)b].c;
        if (IsReadAloudLineBreak(c) || IsReadAloudHorizontalSpace(c)) {
            break;
        }
        buf[b] = c;
    }
    const char* p = buf;
    char32_t cp = 0;
    ReadAloudDecodeUtf8One(p, &cp);
    return cp;
}

static bool ReadAloudShouldJoinCpAtLineBreak(char32_t prevCp, char32_t nextCp) {
    if (prevCp == 0 || nextCp == 0) {
        return false;
    }
    if (ReadAloudIsCjkForLineJoin(prevCp) || ReadAloudIsCjkForLineJoin(nextCp)) {
        return true;
    }
    if (prevCp >= 'a' && prevCp <= 'z' && nextCp >= 'a' && nextCp <= 'z') {
        return true;
    }
    return false;
}

bool ReadAloudShouldJoinAtWrappedLine(const char* beforeEnd, int beforeLen, const char* afterStart) {
    char32_t prevCp = ReadAloudLastCodepointUtf8(beforeEnd, beforeLen);
    if (!afterStart || !*afterStart) {
        return false;
    }
    const char* p = afterStart;
    char32_t nextCp = 0;
    ReadAloudDecodeUtf8One(p, &nextCp);
    return ReadAloudShouldJoinCpAtLineBreak(prevCp, nextCp);
}

static bool ReadAloudHighlightGrow(ReadAloudHighlightMap* map) {
    if (map->len + 1 < map->cap) {
        return true;
    }
    int newCap = map->cap == 0 ? 256 : map->cap * 2;
    ReadAloudByteLoc* newLocs = (ReadAloudByteLoc*)realloc(map->locs, sizeof(ReadAloudByteLoc) * (size_t)newCap);
    if (!newLocs) {
        return false;
    }
    map->locs = newLocs;
    map->cap = newCap;
    return true;
}

static bool ReadAloudHighlightAppend(ReadAloudHighlightMap* map, const ReadAloudByteLoc& loc) {
    if (!ReadAloudHighlightGrow(map)) {
        return false;
    }
    map->locs[map->len] = loc;
    map->len++;
    return true;
}

static bool ReadAloudHighlightAppendRaw(Vec<ReadAloudRawByte>& raw, char c, const ReadAloudByteLoc& loc) {
    ReadAloudRawByte rb;
    rb.c = c;
    rb.loc = loc;
    raw.Append(rb);
    return true;
}

static void ReadAloudByteLocSetFromRect(ReadAloudByteLoc& loc, int pageNo, const Rect& r) {
    loc.pageNo = pageNo;
    loc.x = r.x;
    loc.y = r.y;
    loc.dx = r.dx;
    loc.dy = r.dy;
}

static void ReadAloudByteLocSetChapter(ReadAloudByteLoc& loc, EngineBase* engine, int pageNo, int byteOff) {
    loc.chapter = -1;
    loc.byteOff = byteOff;
    if (engine && engine->kind == kindEngineMupdf && str::EqI(engine->defaultExt, ".epub")) {
        int ch = 0;
        int startPage = 0;
        if (EngineMupdfGetReflowPageChapter(engine, pageNo, &ch, &startPage)) {
            loc.chapter = ch;
        }
    }
}

static bool ReadAloudByteLocHasRect(const ReadAloudByteLoc& loc) {
    return loc.pageNo > 0 && (loc.x || loc.dx);
}

static Rect ReadAloudByteLocToRect(const ReadAloudByteLoc& loc) {
    return Rect(loc.x, loc.y, loc.dx, loc.dy);
}

static bool IsLineBreakGlyph(const WCHAR* text, const Rect* coords, int idx, int textLen) {
    return idx >= 0 && idx < textLen && text[idx] == '\n' && !coords[idx].x && !coords[idx].dx;
}

static bool ReadAloudIsAsciiWordCp(char32_t cp) {
    return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9');
}

// EPUB pages are loaded on demand. TryGet only sees pages that are already in
// memory, so a later page looks empty and read-aloud stops at the page end.
static bool ReadAloudLoadPageTextUtf8(EngineBase* engine, int pageNo, int* textLenOut, Rect** coordsOut,
                                      const char** textOut) {
    if (!engine || pageNo < 1) {
        return false;
    }
    int textLen = 0;
    Rect* coords = nullptr;
    const char* text = nullptr;
    if (engine->TryGetTextForPageUtf8(pageNo, &textLen, &coords, &text) && text) {
        if (textLenOut) {
            *textLenOut = textLen;
        }
        if (coordsOut) {
            *coordsOut = coords;
        }
        if (textOut) {
            *textOut = text;
        }
        return true;
    }
    text = engine->GetTextForPageUtf8(pageNo, &textLen, &coords);
    if (textLenOut) {
        *textLenOut = textLen;
    }
    if (coordsOut) {
        *coordsOut = coords;
    }
    if (textOut) {
        *textOut = text;
    }
    return text != nullptr;
}

static void ReadAloudAppendPageUtf8(Vec<ReadAloudRawByte>& raw, EngineBase* engine, int pageNo) {
    int textLen = 0;
    Rect* coords = nullptr;
    const char* text = nullptr;
    if (!ReadAloudLoadPageTextUtf8(engine, pageNo, &textLen, &coords, &text) || !text || textLen <= 0) {
        return;
    }

    for (int i = 0; i < textLen; i++) {
        ReadAloudByteLoc loc;
        Rect r = coords ? coords[i] : Rect{};
        if (r.x || r.dx) {
            ReadAloudByteLocSetFromRect(loc, pageNo, r);
        }
        ReadAloudByteLocSetChapter(loc, engine, pageNo, i);
        ReadAloudHighlightAppendRaw(raw, text[i], loc);
    }
}

static char32_t ReadAloudFirstCodepointUtf8(const char* s) {
    char32_t cp = 0;
    if (s && *s) {
        ReadAloudDecodeUtf8One(s, &cp);
    }
    return cp;
}

static bool ReadAloudShouldJoinPageBoundary(const char* before, int beforeLen, const char* after) {
    if (!before || beforeLen <= 0 || !after || !*after) {
        return true;
    }
    char32_t prevCp = ReadAloudLastCodepointUtf8(before, beforeLen);
    char32_t nextCp = ReadAloudFirstCodepointUtf8(after);
    if (prevCp == '-' && beforeLen >= 2) {
        char32_t beforeHyphen = ReadAloudLastCodepointUtf8(before, beforeLen - 1);
        if (beforeHyphen >= 'a' && beforeHyphen <= 'z' && nextCp >= 'a' && nextCp <= 'z') {
            return true;
        }
    }
    if (ReadAloudIsCjkForLineJoin(prevCp) || ReadAloudIsCjkForLineJoin(nextCp)) {
        return true;
    }
    if (ReadAloudIsAsciiWordCp(prevCp) && ReadAloudIsAsciiWordCp(nextCp)) {
        return false;
    }
    return true;
}

static void ReadAloudJoinRawPages(Vec<ReadAloudRawByte>& raw, Vec<ReadAloudRawByte>& next) {
    if (next.size() == 0) {
        return;
    }
    if (raw.size() == 0) {
        for (size_t i = 0; i < next.size(); i++) {
            raw.Append(next[i]);
        }
        return;
    }

    StrBuilder before;
    for (size_t i = 0; i < raw.size(); i++) {
        before.AppendChar(raw[i].c);
    }
    StrBuilder after;
    for (size_t i = 0; i < next.size(); i++) {
        after.AppendChar(next[i].c);
    }

    bool dropHyphen = false;
    if (raw.Last().c == '-' && raw.size() >= 2 && IsReadAloudLowerAscii(raw[raw.size() - 2].c) && next.size() > 0 &&
        IsReadAloudLowerAscii(next[0].c)) {
        dropHyphen = true;
        raw.RemoveAt(raw.size() - 1);
        before.RemoveLast();
    }
    if (!dropHyphen && !ReadAloudShouldJoinPageBoundary(before.Get(), before.Size(), after.Get())) {
        ReadAloudByteLoc spaceLoc;
        ReadAloudHighlightAppendRaw(raw, ' ', spaceLoc);
    }
    for (size_t i = 0; i < next.size(); i++) {
        raw.Append(next[i]);
    }
}

static bool ReadAloudAppendRawToHighlight(Vec<ReadAloudRawByte>& raw, ReadAloudHighlightMap* map,
                                          StrBuilder& cleanedOut, bool append) {
    if (!map) {
        return false;
    }

    if (!append) {
        cleanedOut.Reset();
        map->len = 0;
    }

    bool lastWasSpace = false;
    if (append && cleanedOut.len > 0) {
        lastWasSpace = IsReadAloudHorizontalSpace(cleanedOut.Last());
    }

    for (size_t i = 0; i < raw.size();) {
        char c = raw[i].c;
        ReadAloudByteLoc loc = raw[i].loc;

        if (c == '-' && i + 1 < raw.size() && IsReadAloudLineBreak(raw[i + 1].c)) {
            size_t after = i + 1;
            while (after < raw.size() && IsReadAloudLineBreak(raw[after].c)) {
                after++;
            }
            while (after < raw.size() && IsReadAloudHorizontalSpace(raw[after].c)) {
                after++;
            }

            bool prevIsLower = i > 0 && IsReadAloudLowerAscii(raw[i - 1].c);
            bool nextIsLower = after < raw.size() && IsReadAloudLowerAscii(raw[after].c);
            if (prevIsLower && nextIsLower) {
                i = after;
                lastWasSpace = false;
                continue;
            }
        }

        if (IsReadAloudLineBreak(c)) {
            int lineBreaks = 0;
            while (i < raw.size() && IsReadAloudLineBreak(raw[i].c)) {
                if (raw[i].c == '\n') {
                    lineBreaks++;
                }
                i++;
            }
            while (i < raw.size() && IsReadAloudHorizontalSpace(raw[i].c)) {
                i++;
            }

            bool joinLine = false;
            if (lineBreaks == 1 && map->len > 0) {
                char32_t prevCp = ReadAloudLastCodepointUtf8(cleanedOut.Get(), cleanedOut.len);
                char32_t nextCp = ReadAloudPeekRawCp(raw, i);
                joinLine = ReadAloudShouldJoinCpAtLineBreak(prevCp, nextCp);
            }

            if (!joinLine && !lastWasSpace && map->len > 0) {
                ReadAloudByteLoc spaceLoc;
                if (!ReadAloudHighlightAppend(map, spaceLoc) || !cleanedOut.AppendChar(' ')) {
                    return false;
                }
                lastWasSpace = true;
            } else if (joinLine) {
                lastWasSpace = false;
            }
            if (lineBreaks >= 2) {
                ReadAloudByteLoc spaceLoc;
                if (!ReadAloudHighlightAppend(map, spaceLoc) || !cleanedOut.AppendChar(' ')) {
                    return false;
                }
            }
            continue;
        }

        if (IsReadAloudHorizontalSpace(c)) {
            if (!lastWasSpace && map->len > 0) {
                ReadAloudByteLoc spaceLoc;
                if (!ReadAloudHighlightAppend(map, spaceLoc) || !cleanedOut.AppendChar(' ')) {
                    return false;
                }
                lastWasSpace = true;
            }
            i++;
            continue;
        }

        if (!ReadAloudHighlightAppend(map, loc) || !cleanedOut.AppendChar(c)) {
            return false;
        }
        lastWasSpace = false;
        i++;
    }

    return true;
}

static bool CleanRawBytes(Vec<ReadAloudRawByte>& raw, ReadAloudHighlightMap* map, StrBuilder& cleanedOut) {
    return ReadAloudAppendRawToHighlight(raw, map, cleanedOut, false);
}

static void ReadAloudAppendPageGlyphs(Vec<ReadAloudRawByte>& raw, EngineBase* engine, int pageNo, int startGlyph,
                                      int endGlyph);

static bool ReadAloudCollectDocumentRaw(Vec<ReadAloudRawByte>& raw, EngineBase* engine, int startPage, int startGlyph,
                                        int endPage) {
    for (int page = startPage; page <= endPage; page++) {
        Vec<ReadAloudRawByte> pageRaw;
        if (page == startPage && startGlyph > 0) {
            ReadAloudAppendPageGlyphs(pageRaw, engine, page, startGlyph, -1);
        } else {
            ReadAloudAppendPageUtf8(pageRaw, engine, page);
        }
        ReadAloudJoinRawPages(raw, pageRaw);
        // Keep SAPI/WinRT event queues drained while extracting many pages so that
        // a mid-read restart can purge and start speaking again without hanging.
        TtsProcessEvents();
    }
    return raw.size() > 0;
}

void ReadAloudHighlightFree(ReadAloudHighlightMap* map) {
    if (!map) {
        return;
    }
    free(map->locs);
    map->locs = nullptr;
    map->len = 0;
    map->cap = 0;
}

bool ReadAloudHighlightBuildFromPage(EngineBase* engine, int pageNo, ReadAloudHighlightMap* map,
                                     StrBuilder& cleanedOut) {
    if (!engine || !map) {
        return false;
    }

    int textLen = 0;
    Rect* coords = nullptr;
    const char* text = nullptr;
    if (!ReadAloudLoadPageTextUtf8(engine, pageNo, &textLen, &coords, &text) || !text || textLen <= 0) {
        return false;
    }

    Vec<ReadAloudRawByte> raw;
    for (int i = 0; i < textLen; i++) {
        ReadAloudByteLoc loc;
        Rect r = coords[i];
        if (r.x || r.dx) {
            ReadAloudByteLocSetFromRect(loc, pageNo, r);
        }
        ReadAloudHighlightAppendRaw(raw, text[i], loc);
    }

    return CleanRawBytes(raw, map, cleanedOut);
}

static void ReadAloudAppendPageGlyphs(Vec<ReadAloudRawByte>& raw, EngineBase* engine, int pageNo, int startGlyph,
                                      int endGlyph) {
    int textLen = 0;
    Rect* coords = nullptr;
    const WCHAR* text = engine->GetTextForPage(pageNo, &textLen, &coords);
    if (!text || textLen <= 0) {
        return;
    }

    if (startGlyph < 0) {
        startGlyph = 0;
    }
    if (endGlyph < 0 || endGlyph > textLen) {
        endGlyph = textLen;
    }

    ReadAloudByteLoc noLoc;
    for (int g = startGlyph; g < endGlyph; g++) {
        if (IsLineBreakGlyph(text, coords, g, textLen)) {
            ReadAloudHighlightAppendRaw(raw, '\r', noLoc);
            ReadAloudHighlightAppendRaw(raw, '\n', noLoc);
            continue;
        }

        ReadAloudByteLoc loc;
        Rect r = coords[g];
        if (r.x || r.dx) {
            ReadAloudByteLocSetFromRect(loc, pageNo, r);
        }

        WCHAR wc[2] = {text[g], 0};
        TempStr utf8 = ToUtf8Temp(wc);
        if (str::IsEmpty(utf8)) {
            continue;
        }
        for (const char* p = utf8; *p; p++) {
            ReadAloudHighlightAppendRaw(raw, *p, loc);
        }
    }
}

bool ReadAloudHighlightBuildFromTextSelection(TextSelection* ts, ReadAloudHighlightMap* map, StrBuilder& cleanedOut) {
    if (!ts || !ts->engine || !map) {
        return false;
    }

    int fromPage = 0, fromGlyph = 0, toPage = 0, toGlyph = 0;
    ts->GetGlyphRange(&fromPage, &fromGlyph, &toPage, &toGlyph);

    Vec<ReadAloudRawByte> raw;
    for (int page = fromPage; page <= toPage; page++) {
        int glyph = page == fromPage ? fromGlyph : 0;
        int endGlyph = page == toPage ? toGlyph : -1;
        ReadAloudAppendPageGlyphs(raw, ts->engine, page, glyph, endGlyph);
    }

    return CleanRawBytes(raw, map, cleanedOut);
}

bool ReadAloudGetViewportStart(DisplayModel* dm, int* startPageOut, int* startGlyphOut) {
    if (!dm || !startPageOut || !startGlyphOut) {
        return false;
    }

    *startPageOut = 0;
    *startGlyphOut = 0;

    int pageCount = dm->PageCount();
    Rect viewArea = dm->GetViewPort();
    viewArea.x = 0;
    viewArea.y = 0;

    int firstVisiblePage = 0;
    for (int pageNo = 1; pageNo <= pageCount; pageNo++) {
        PageInfo* pageInfo = dm->GetPageInfo(pageNo);
        if (pageInfo && pageInfo->visibleRatio > 0.0) {
            firstVisiblePage = pageNo;
            break;
        }
    }

    if (firstVisiblePage == 0) {
        return false;
    }

    EngineBase* engine = dm->GetEngine();
    int scanEnd = firstVisiblePage + 8;
    if (scanEnd > pageCount) {
        scanEnd = pageCount;
    }

    for (int pageNo = firstVisiblePage; pageNo <= scanEnd; pageNo++) {
        PageInfo* pageInfo = dm->GetPageInfo(pageNo);
        if (!pageInfo || pageInfo->visibleRatio <= 0.0) {
            continue;
        }

        int textLen = 0;
        Rect* coords = nullptr;
        const WCHAR* text = engine->GetTextForPage(pageNo, &textLen, &coords);
        if (!text || textLen <= 0) {
            continue;
        }

        int g = 0;
        while (g < textLen) {
            while (g < textLen && IsLineBreakGlyph(text, coords, g, textLen)) {
                g++;
            }
            if (g >= textLen) {
                break;
            }

            int lineStart = g;
            while (g < textLen && !IsLineBreakGlyph(text, coords, g, textLen)) {
                g++;
            }

            Rect lineBbox;
            for (int i = lineStart; i < g; i++) {
                Rect r = coords[i];
                if (r.x || r.dx) {
                    lineBbox = lineBbox.IsEmpty() ? r : lineBbox.Union(r);
                }
            }
            if (lineBbox.IsEmpty()) {
                continue;
            }

            Rect screenLine = dm->CvtToScreen(pageNo, ToRectF(lineBbox));
            if (!screenLine.Intersect(viewArea).IsEmpty()) {
                *startPageOut = pageNo;
                *startGlyphOut = lineStart;
                return true;
            }
        }
    }

    *startPageOut = firstVisiblePage;
    *startGlyphOut = 0;
    return true;
}

// find the first text line at or below screenPt in reading order, so that
// read-aloud can start from a click on an empty spot of the page
bool ReadAloudGetStartBelowPoint(DisplayModel* dm, Point screenPt, int* startPageOut, int* startGlyphOut) {
    if (!dm || !startPageOut || !startGlyphOut) {
        return false;
    }

    *startPageOut = 0;
    *startGlyphOut = 0;

    EngineBase* engine = dm->GetEngine();
    if (!engine) {
        return false;
    }

    int pageCount = dm->PageCount();
    int firstPage = dm->GetPageNoByPoint(screenPt);
    if (!dm->ValidPageNo(firstPage)) {
        // clicked between/outside pages: fall back to the first visible page
        firstPage = 0;
        for (int pageNo = 1; pageNo <= pageCount; pageNo++) {
            PageInfo* pageInfo = dm->GetPageInfo(pageNo);
            if (pageInfo && pageInfo->visibleRatio > 0.0) {
                firstPage = pageNo;
                break;
            }
        }
        if (firstPage == 0) {
            return false;
        }
    }

    int scanEnd = firstPage + 8;
    if (scanEnd > pageCount) {
        scanEnd = pageCount;
    }

    for (int pageNo = firstPage; pageNo <= scanEnd; pageNo++) {
        int textLen = 0;
        Rect* coords = nullptr;
        const WCHAR* text = engine->GetTextForPage(pageNo, &textLen, &coords);
        if (!text || textLen <= 0) {
            continue;
        }

        int g = 0;
        while (g < textLen) {
            while (g < textLen && IsLineBreakGlyph(text, coords, g, textLen)) {
                g++;
            }
            if (g >= textLen) {
                break;
            }

            int lineStart = g;
            while (g < textLen && !IsLineBreakGlyph(text, coords, g, textLen)) {
                g++;
            }

            Rect lineBbox;
            for (int i = lineStart; i < g; i++) {
                Rect r = coords[i];
                if (r.x || r.dx) {
                    lineBbox = lineBbox.IsEmpty() ? r : lineBbox.Union(r);
                }
            }
            if (lineBbox.IsEmpty()) {
                continue;
            }

            Rect screenLine = dm->CvtToScreen(pageNo, ToRectF(lineBbox));
            // on the clicked page take the first line whose bottom edge is at or
            // below the click; on later pages take the first line
            if (pageNo > firstPage || screenLine.y + screenLine.dy >= screenPt.y) {
                *startPageOut = pageNo;
                *startGlyphOut = lineStart;
                return true;
            }
        }
    }

    return false;
}

static bool ReadAloudGetGlyphAtCursor(DisplayModel* dm, Point screenPt, int* pageOut, int* glyphOut) {
    if (!dm || !pageOut || !glyphOut || !dm->textSelection) {
        return false;
    }
    // This is only called for an explicit cursor-reading action (context menu
    // or command), so load text on demand. Hover hit-testing remains cache-only
    // to avoid repeatedly extracting a large reflow chapter on mouse moves.
    if (!dm->IsOverText(screenPt, true)) {
        return false;
    }

    int pageNo = dm->GetPageNoByPoint(screenPt);
    if (!dm->ValidPageNo(pageNo)) {
        return false;
    }

    EngineBase* engine = dm->GetEngine();
    if (!engine) {
        return false;
    }

    PointF pt = dm->CvtFromScreen(screenPt, pageNo);
    int glyph = dm->textSelection->GlyphIndexAt(pageNo, pt.x, pt.y);

    int textLen = 0;
    Rect* coords = nullptr;
    engine->GetTextForPage(pageNo, &textLen, &coords);
    if (textLen <= 0) {
        return false;
    }

    // Same adjustment as TextSelection::IsOverGlyph: FindClosestGlyph can return
    // the index after the glyph under the cursor when clicking its right half.
    Point pti = ToPoint(pt);
    if (glyph == textLen || (glyph >= 0 && glyph < textLen && !coords[glyph].Contains(pti))) {
        glyph--;
    }
    if (glyph < 0 || glyph >= textLen) {
        return false;
    }

    *pageOut = pageNo;
    *glyphOut = glyph;
    return true;
}

bool ReadAloudCanReadFromCursor(DisplayModel* dm, Point screenPt) {
    int pageNo = 0;
    int glyph = 0;
    return ReadAloudGetGlyphAtCursor(dm, screenPt, &pageNo, &glyph);
}

bool ReadAloudGetCursorStart(DisplayModel* dm, Point screenPt, int* startPageOut, int* startGlyphOut) {
    if (!startPageOut || !startGlyphOut) {
        return false;
    }

    *startPageOut = 0;
    *startGlyphOut = 0;

    int pageNo = 0;
    int glyph = 0;
    if (!ReadAloudGetGlyphAtCursor(dm, screenPt, &pageNo, &glyph)) {
        return false;
    }

    // A Latin word is several letters. A click on "h" in "the" still starts at
    // "the". One Han character is already the unit, so CJK stays on that glyph.
    EngineBase* engine = dm->GetEngine();
    int textLen = 0;
    const WCHAR* text = engine ? engine->GetTextForPage(pageNo, &textLen) : nullptr;
    if (text && glyph >= 0 && glyph < textLen && isWordChar(text[glyph]) && !isCjkWordChar(text[glyph]) &&
        (unsigned short)text[glyph] < 0x2E80) {
        while (glyph > 0 && isWordChar(text[glyph - 1]) && !isCjkWordChar(text[glyph - 1]) &&
               (unsigned short)text[glyph - 1] < 0x2E80) {
            glyph--;
        }
    }

    *startPageOut = pageNo;
    *startGlyphOut = glyph;
    return true;
}

bool ReadAloudHighlightBuildFromDocument(DisplayModel* dm, int startPage, int startGlyph, int endPageInclusive,
                                         ReadAloudHighlightMap* map, StrBuilder& cleanedOut) {
    if (!dm || !map || !dm->ValidPageNo(startPage)) {
        return false;
    }

    EngineBase* engine = dm->GetEngine();
    if (!engine) {
        return false;
    }

    int pageCount = dm->PageCount();
    int endPage = endPageInclusive > 0 ? endPageInclusive : pageCount;
    if (endPage > pageCount) {
        endPage = pageCount;
    }
    if (endPage < startPage) {
        return false;
    }

    Vec<ReadAloudRawByte> raw;
    if (!ReadAloudCollectDocumentRaw(raw, engine, startPage, startGlyph, endPage)) {
        return false;
    }

    if (!CleanRawBytes(raw, map, cleanedOut)) {
        return false;
    }

    return true;
}

bool ReadAloudHighlightAppendDocumentPages(DisplayModel* dm, int startPage, int endPageInclusive,
                                           ReadAloudHighlightMap* map, char** textInOut) {
    if (!dm || !map || !textInOut || !*textInOut || !dm->ValidPageNo(startPage) || startPage > endPageInclusive) {
        return false;
    }

    EngineBase* engine = dm->GetEngine();
    if (!engine) {
        return false;
    }

    Vec<ReadAloudRawByte> raw;
    if (!ReadAloudCollectDocumentRaw(raw, engine, startPage, 0, endPageInclusive)) {
        // Blank pages still count as appended so reading can continue after them.
        return true;
    }

    ReadAloudHighlightMap appendMap{};
    StrBuilder cleanedAppend;
    if (!ReadAloudAppendRawToHighlight(raw, &appendMap, cleanedAppend, false)) {
        ReadAloudHighlightFree(&appendMap);
        return false;
    }

    if (cleanedAppend.len <= 0) {
        ReadAloudHighlightFree(&appendMap);
        return true;
    }

    int oldLen = str::Leni(*textInOut);
    bool dropHyphen = false;
    if (oldLen >= 2 && (*textInOut)[oldLen - 1] == '-' && IsReadAloudLowerAscii((*textInOut)[oldLen - 2]) &&
        IsReadAloudLowerAscii(cleanedAppend.Get()[0])) {
        dropHyphen = true;
    }
    bool insertSpace = !dropHyphen && oldLen > 0 &&
                       !ReadAloudShouldJoinPageBoundary(*textInOut, oldLen, cleanedAppend.Get()) &&
                       !IsReadAloudHorizontalSpace((*textInOut)[oldLen - 1]);

    if (dropHyphen) {
        (*textInOut)[oldLen - 1] = 0;
        if (map->len > 0) {
            map->len--;
        }
        oldLen--;
    } else if (insertSpace) {
        char* withSpace = str::Join(*textInOut, " ");
        str::ReplaceWithCopy(textInOut, withSpace);
        str::Free(withSpace);
        ReadAloudByteLoc spaceLoc;
        if (!ReadAloudHighlightAppend(map, spaceLoc)) {
            ReadAloudHighlightFree(&appendMap);
            return false;
        }
    }

    for (int i = 0; i < appendMap.len; i++) {
        if (!ReadAloudHighlightAppend(map, appendMap.locs[i])) {
            ReadAloudHighlightFree(&appendMap);
            return false;
        }
    }
    ReadAloudHighlightFree(&appendMap);

    char* combined = str::Join(*textInOut, cleanedAppend.Get());
    str::ReplaceWithCopy(textInOut, combined);
    str::Free(combined);

    return true;
}

void ReadAloudHighlightTimerStart(MainWindow* win) {
    if (!win || !win->hwndCanvas) {
        return;
    }
    SetTimer(win->hwndCanvas, READ_ALOUD_HIGHLIGHT_TIMER_ID, READ_ALOUD_HIGHLIGHT_DELAY_IN_MS, nullptr);
}

void ReadAloudHighlightTimerStop(MainWindow* win) {
    if (!win || !win->hwndCanvas) {
        return;
    }
    KillTimer(win->hwndCanvas, READ_ALOUD_HIGHLIGHT_TIMER_ID);
}

static int ReadAloudUtf8Next(const char* text, int pos) {
    if (!text || text[pos] == 0) {
        return pos;
    }
    unsigned char c = (unsigned char)text[pos];
    int n = 1;
    if ((c & 0x80) == 0) {
        n = 1;
    } else if ((c & 0xE0) == 0xC0) {
        n = 2;
    } else if ((c & 0xF0) == 0xE0) {
        n = 3;
    } else if ((c & 0xF8) == 0xF0) {
        n = 4;
    }
    if (text[pos + n - 1] == 0) {
        return pos + 1;
    }
    return pos + n;
}

static bool ReadAloudIsCjkIdeograph(char32_t cp) {
    return (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0x3400 && cp <= 0x4DBF) || (cp >= 0xF900 && cp <= 0xFAFF);
}

static bool ReadAloudTokenHasCjk(const char* text, int start, int end) {
    const char* p = text + start;
    const char* limit = text + end;
    while (p < limit) {
        char32_t cp = 0;
        if (!ReadAloudDecodeUtf8One(p, &cp)) {
            break;
        }
        if (ReadAloudIsCjkIdeograph(cp)) {
            return true;
        }
    }
    return false;
}

static int ReadAloudWordEndUtf8(const char* text, int pos) {
    if (!text || pos < 0) {
        return pos;
    }
    int len = str::Leni(text);
    if (pos >= len) {
        return len;
    }
    while (pos < len && (IsReadAloudHorizontalSpace(text[pos]) || IsReadAloudLineBreak(text[pos]))) {
        pos++;
    }
    int start = pos;
    int end = pos;
    while (end < len && !IsReadAloudHorizontalSpace(text[end]) && !IsReadAloudLineBreak(text[end])) {
        end++;
    }
    if (end <= start) {
        return end;
    }

    if (ReadAloudTokenHasCjk(text, start, end)) {
        int cappedEnd = start;
        for (int chars = 0; chars < 4 && cappedEnd < end; chars++) {
            cappedEnd = ReadAloudUtf8Next(text, cappedEnd);
        }
        return cappedEnd;
    }
    return end;
}

static bool ReadAloudSameTextLine(const RectF& a, const RectF& b) {
    if (a.IsEmpty() || b.IsEmpty()) {
        return false;
    }
    float lineH = std::min(a.dy, b.dy);
    if (lineH <= 0) {
        lineH = 1;
    }
    float centerA = a.y + a.dy / 2;
    float centerB = b.y + b.dy / 2;
    return std::abs(centerA - centerB) < lineH * 0.45f;
}

struct ReadAloudLineMetrics {
    RectF sample;
    float centerY = 0;
    float dy = 0;
    float sumDx = 0;
    int glyphCount = 0;
};

static void ReadAloudUpdateLineMetrics(ReadAloudLineMetrics& m, int* glyphCount, const RectF& g) {
    float cy = g.y + g.dy * 0.5f;
    if (*glyphCount <= 0) {
        m.sample = g;
        m.centerY = cy;
        m.dy = g.dy;
        m.sumDx = g.dx;
        m.glyphCount = 1;
        *glyphCount = 1;
        return;
    }
    (*glyphCount)++;
    m.centerY += (cy - m.centerY) / *glyphCount;
    m.dy = std::max(m.dy, g.dy);
    m.sumDx += g.dx;
    m.glyphCount++;
}

static void ReadAloudBuildPageLineMetrics(ReadAloudHighlightMap* map, int pageNo, Vec<ReadAloudLineMetrics>& lines) {
    lines.Reset();
    if (!map || !map->locs || map->len <= 0) {
        return;
    }

    Vec<int> lineGlyphCounts;
    for (int i = 0; i < map->len; i++) {
        ReadAloudByteLoc& loc = map->locs[i];
        if (loc.pageNo != pageNo || !ReadAloudByteLocHasRect(loc)) {
            continue;
        }
        RectF g = ToRectF(ReadAloudByteLocToRect(loc));
        if (g.dx <= 0) {
            continue;
        }

        ptrdiff_t lineIdx = -1;
        for (size_t li = 0; li < lines.size(); li++) {
            if (ReadAloudSameTextLine(lines[li].sample, g)) {
                lineIdx = (ptrdiff_t)li;
                break;
            }
        }

        if (lineIdx < 0) {
            ReadAloudLineMetrics m;
            m.sample = g;
            m.centerY = g.y + g.dy * 0.5f;
            m.dy = g.dy;
            m.sumDx = g.dx;
            m.glyphCount = 1;
            lines.Append(m);
            lineGlyphCounts.Append(1);
        } else {
            ReadAloudUpdateLineMetrics(lines[(size_t)lineIdx], &lineGlyphCounts[(size_t)lineIdx], g);
        }
    }
}

static const ReadAloudLineMetrics* ReadAloudFindLineMetrics(const Vec<ReadAloudLineMetrics>& lines, const RectF& rf) {
    for (const ReadAloudLineMetrics& m : lines) {
        if (ReadAloudSameTextLine(m.sample, rf)) {
            return &m;
        }
    }
    return nullptr;
}

static RectF ReadAloudSnapRectToLineMetrics(const RectF& horizontal, const ReadAloudLineMetrics& line, bool cachedOcr,
                                            float bandRatio) {
    if (horizontal.dx <= 0 || line.dy <= 0) {
        return RectF();
    }
    RectF rf = horizontal;
    rf.y = line.centerY - line.dy * 0.5f;
    rf.dy = line.dy;
    if (cachedOcr && line.glyphCount > 0) {
        float capDy = line.sumDx / (float)line.glyphCount * 1.1f;
        if (capDy >= 2.f && capDy < rf.dy) {
            rf.y = line.centerY - capDy * 0.5f;
            rf.dy = capDy;
        }
    }
    return ScaleHighlightBandRect(rf, bandRatio);
}

static void ReadAloudAppendWordLineRects(Vec<RectF>& lineRects, const Vec<RectF>& wordGlyphs,
                                         const Vec<ReadAloudLineMetrics>& pageLines, bool cachedOcr, float bandRatio) {
    Vec<RectF> groupHorizontal;
    Vec<RectF> groupSample;
    Vec<ReadAloudLineMetrics> groupMetrics;
    Vec<int> groupGlyphCounts;

    for (size_t i = 0; i < wordGlyphs.size(); i++) {
        const RectF& g = wordGlyphs[i];
        if (g.dx <= 0) {
            continue;
        }

        ptrdiff_t groupIdx = -1;
        for (size_t gi = 0; gi < groupSample.size(); gi++) {
            if (ReadAloudSameTextLine(groupSample[gi], g)) {
                groupIdx = (ptrdiff_t)gi;
                break;
            }
        }

        if (groupIdx < 0) {
            groupSample.Append(g);
            groupHorizontal.Append(RectF(g.x, 0, g.dx, 0));
            ReadAloudLineMetrics m;
            m.sample = g;
            m.centerY = g.y + g.dy * 0.5f;
            m.dy = g.dy;
            m.sumDx = g.dx;
            m.glyphCount = 1;
            groupMetrics.Append(m);
            groupGlyphCounts.Append(1);
            continue;
        }

        RectF& horizontal = groupHorizontal[(size_t)groupIdx];
        float x0 = std::min(horizontal.x, g.x);
        float x1 = std::max(horizontal.x + horizontal.dx, g.x + g.dx);
        horizontal.x = x0;
        horizontal.dx = x1 - x0;
        ReadAloudUpdateLineMetrics(groupMetrics[(size_t)groupIdx], &groupGlyphCounts[(size_t)groupIdx], g);
    }

    for (size_t gi = 0; gi < groupHorizontal.size(); gi++) {
        const RectF& horizontal = groupHorizontal[gi];
        if (horizontal.dx <= 0) {
            continue;
        }
        ReadAloudLineMetrics lineMetrics;
        const ReadAloudLineMetrics* line = ReadAloudFindLineMetrics(pageLines, groupSample[gi]);
        if (line) {
            lineMetrics = *line;
        } else {
            lineMetrics = groupMetrics[gi];
        }
        if (lineMetrics.dy <= 0) {
            continue;
        }
        RectF rf = ReadAloudSnapRectToLineMetrics(horizontal, lineMetrics, cachedOcr, bandRatio);
        if (rf.IsEmpty()) {
            continue;
        }
        bool merged = false;
        for (size_t i = 0; i < lineRects.size(); i++) {
            if (ReadAloudSameTextLine(lineRects[i], rf)) {
                lineRects[i] = MergeHighlightLineRect(lineRects[i], rf);
                merged = true;
                break;
            }
        }
        if (!merged) {
            lineRects.Append(rf);
        }
    }
}

static bool ReadAloudCollectWordHighlightScreenRects(MainWindow* win, WindowTab* tab, DisplayModel* dm,
                                                     int wordStartAbs, int wordEndAbs, Vec<Rect>& screenRects) {
    if (!win || !tab || !dm || !tab->readAloudHighlight) {
        return false;
    }

    ReadAloudHighlightMap* map = tab->readAloudHighlight;
    int wordPageMin = 0;
    int wordPageMax = 0;
    for (int i = wordStartAbs; i < wordEndAbs; i++) {
        int pageNo = map->locs[i].pageNo;
        if (pageNo <= 0 || !ReadAloudByteLocHasRect(map->locs[i])) {
            continue;
        }
        if (wordPageMin <= 0) {
            wordPageMin = pageNo;
            wordPageMax = pageNo;
        } else {
            wordPageMin = std::min(wordPageMin, pageNo);
            wordPageMax = std::max(wordPageMax, pageNo);
        }
    }
    if (wordPageMin <= 0) {
        return false;
    }

    for (int pageNo = wordPageMin; pageNo <= wordPageMax; pageNo++) {
        Vec<RectF> wordGlyphs;
        for (int i = wordStartAbs; i < wordEndAbs; i++) {
            ReadAloudByteLoc& loc = map->locs[i];
            if (loc.pageNo != pageNo || !ReadAloudByteLocHasRect(loc)) {
                continue;
            }
            PageInfo* pi = dm->GetPageInfo(loc.pageNo);
            if (!pi || pi->visibleRatio <= 0.0) {
                continue;
            }
            wordGlyphs.Append(ToRectF(ReadAloudByteLocToRect(loc)));
        }
        if (wordGlyphs.empty()) {
            continue;
        }

        Vec<ReadAloudLineMetrics> pageLines;
        ReadAloudBuildPageLineMetrics(map, pageNo, pageLines);

        Vec<RectF> lineRects;
        ReadAloudAppendWordLineRects(lineRects, wordGlyphs, pageLines, dm->GetEngine()->HasCachedOcrText(pageNo),
                                     ReadAloudHighlightBandRatio(dm->GetEngine(), pageNo));

        for (RectF& u : lineRects) {
            Rect sr = dm->CvtToScreen(pageNo, u);
            sr = sr.Intersect(win->canvasRc);
            if (!sr.IsEmpty()) {
                screenRects.Append(sr);
            }
        }
    }

    return screenRects.size() > 0;
}

bool ReadAloudGetProgressPage(WindowTab* tab, int* pageOut, int* pageCountOut) {
    if (!tab || !pageOut || !pageCountOut) {
        return false;
    }

    *pageOut = 0;
    *pageCountOut = 0;

    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return false;
    }
    *pageCountOut = dm->PageCount();

    ReadAloudHighlightMap* map = tab->readAloudHighlight;
    if (!map || !map->locs || map->len <= 0) {
        return false;
    }

    int absPos = -1;
    WindowTab* sourceTab = GetReadAloudSourceTab();
    if (sourceTab == tab && TtsIsSpeaking()) {
        int spokenPos = TtsGetSpokenPosUtf8();
        if (spokenPos >= 0) {
            absPos = tab->readAloudHighlightBase + tab->readAloudChunkStart + spokenPos;
        }
    } else if (tab->readAloudResumePos > 0) {
        absPos = tab->readAloudResumePos;
    } else if (tab->readAloudChunkEnd > 0) {
        absPos = tab->readAloudHighlightBase + tab->readAloudChunkStart;
    }

    if (absPos < 0 || absPos >= map->len) {
        return false;
    }

    int pageNo = map->locs[absPos].pageNo;
    if (pageNo <= 0) {
        return false;
    }

    *pageOut = pageNo;
    return true;
}

static bool ReadAloudGetCurrentWordAbsRange(WindowTab* tab, int* startAbsOut, int* endAbsOut) {
    if (!tab || !startAbsOut || !endAbsOut) {
        return false;
    }

    *startAbsOut = 0;
    *endAbsOut = 0;

    ReadAloudHighlightMap* map = tab->readAloudHighlight;
    if (!map || !map->locs || map->len <= 0 || str::IsEmpty(tab->readAloudText)) {
        return false;
    }

    int spokenPos = TtsGetSpokenPosUtf8();
    // Windows can take a timer tick to report the first word boundary of a
    // newly queued utterance. Keep following the start of that chunk in the
    // meantime; otherwise a short page can finish before auto-scroll ever
    // gets a valid anchor for the next page.
    if (spokenPos < 0) {
        if (!TtsIsSpeaking() || tab->readAloudChunkStart < 0 || tab->readAloudChunkStart >= tab->readAloudChunkEnd) {
            return false;
        }
        spokenPos = 0;
    }

    const char* chunkText = tab->readAloudText + tab->readAloudChunkStart;
    int wordStartAbs = tab->readAloudHighlightBase + tab->readAloudChunkStart + spokenPos;
    int wordEndInChunk = TtsGetSpokenWordEndUtf8();
    if (wordEndInChunk <= spokenPos) {
        wordEndInChunk = ReadAloudWordEndUtf8(chunkText, spokenPos);
    }
    int wordEndAbs = tab->readAloudHighlightBase + tab->readAloudChunkStart + wordEndInChunk;
    if (wordStartAbs < 0 || wordStartAbs >= map->len) {
        return false;
    }
    if (wordEndAbs > map->len) {
        wordEndAbs = map->len;
    }
    if (wordEndAbs <= wordStartAbs) {
        return false;
    }

    *startAbsOut = wordStartAbs;
    *endAbsOut = wordEndAbs;
    return true;
}

static bool ReadAloudCollectAnchorPageRect(WindowTab* tab, int wordStartAbs, int wordEndAbs, int* pageNoOut,
                                           RectF* pageRectOut) {
    if (!tab || !pageNoOut || !pageRectOut || !tab->readAloudHighlight) {
        return false;
    }

    ReadAloudHighlightMap* map = tab->readAloudHighlight;
    if (wordStartAbs < 0 || wordStartAbs >= map->len) {
        return false;
    }

    int pageNo = map->locs[wordStartAbs].pageNo;
    if (pageNo <= 0) {
        return false;
    }

    Vec<RectF> wordGlyphs;
    for (int i = wordStartAbs; i < wordEndAbs; i++) {
        ReadAloudByteLoc& loc = map->locs[i];
        if (loc.pageNo != pageNo || !ReadAloudByteLocHasRect(loc)) {
            continue;
        }
        wordGlyphs.Append(ToRectF(ReadAloudByteLocToRect(loc)));
    }

    if (wordGlyphs.size() == 0) {
        return false;
    }

    Vec<ReadAloudLineMetrics> pageLines;
    ReadAloudBuildPageLineMetrics(map, pageNo, pageLines);

    Vec<RectF> lineRects;
    DisplayModel* dm = tab->AsFixed();
    bool cachedOcr = dm && dm->GetEngine()->HasCachedOcrText(pageNo);
    ReadAloudAppendWordLineRects(lineRects, wordGlyphs, pageLines, cachedOcr,
                                 ReadAloudHighlightBandRatio(dm ? dm->GetEngine() : nullptr, pageNo));

    if (lineRects.size() == 0) {
        return false;
    }

    RectF anchor = lineRects[0];
    for (size_t i = 1; i < lineRects.size(); i++) {
        anchor = anchor.Union(lineRects[i]);
    }

    *pageNoOut = pageNo;
    *pageRectOut = anchor;
    return true;
}

static bool ReadAloudGetCurrentAnchor(WindowTab* tab, DisplayModel* dm, int* pageNoOut, RectF* pageRectOut,
                                      Rect* screenRectOut) {
    if (!tab || !dm || !pageNoOut || !pageRectOut || !screenRectOut || tab->readAloudLayoutStale) {
        return false;
    }

    int wordStartAbs = 0;
    int wordEndAbs = 0;
    if (!ReadAloudGetCurrentWordAbsRange(tab, &wordStartAbs, &wordEndAbs)) {
        return false;
    }

    int pageNo = 0;
    RectF pageRect;
    if (!ReadAloudCollectAnchorPageRect(tab, wordStartAbs, wordEndAbs, &pageNo, &pageRect)) {
        return false;
    }

    if (!dm->ValidPageNo(pageNo)) {
        return false;
    }

    dm->EnsurePagesInfoForPage(pageNo);
    dm->PreparePageNavigation(pageNo);
    Rect screenRect = dm->CvtToScreen(pageNo, pageRect);
    *pageNoOut = pageNo;
    *pageRectOut = pageRect;
    *screenRectOut = screenRect;
    return true;
}

// Glyphs around an absolute text offset. Used when speech is paused and only the saved
// position remains. The rect is the text itself, not the whole page.
static bool ReadAloudGlyphSpanAt(ReadAloudHighlightMap* map, int absPos, int* pageNoOut, RectF* rectOut) {
    if (!map || !map->locs || !pageNoOut || !rectOut || absPos < 0 || absPos >= map->len) {
        return false;
    }
    int from = absPos - 8;
    if (from < 0) {
        from = 0;
    }
    int to = absPos + 32;
    if (to > map->len) {
        to = map->len;
    }
    int pageNo = 0;
    RectF rect;
    bool have = false;
    for (int i = from; i < to; i++) {
        ReadAloudByteLoc& loc = map->locs[i];
        if (!ReadAloudByteLocHasRect(loc)) {
            if (have && i > absPos) {
                break;
            }
            continue;
        }
        RectF g = ToRectF(ReadAloudByteLocToRect(loc));
        if (!have) {
            pageNo = loc.pageNo;
            rect = g;
            have = true;
            continue;
        }
        if (loc.pageNo != pageNo) {
            if (i >= absPos) {
                break;
            }
            pageNo = loc.pageNo;
            rect = g;
            continue;
        }
        rect = rect.Union(g);
    }
    if (!have || pageNo <= 0) {
        return false;
    }
    *pageNoOut = pageNo;
    *rectOut = rect;
    return true;
}

static int ReadAloudSavedAbsPos(WindowTab* tab) {
    if (!tab) {
        return -1;
    }
    if (tab->readAloudResumePos > 0) {
        return tab->readAloudResumePos;
    }
    if (tab->readAloudChunkEnd > tab->readAloudChunkStart && tab->readAloudChunkStart >= 0) {
        return tab->readAloudHighlightBase + tab->readAloudChunkStart;
    }
    return -1;
}

static bool ReadAloudCurrentOrSavedAnchor(WindowTab* tab, DisplayModel* dm, int* pageNoOut, RectF* rectOut) {
    if (!tab || !dm || !pageNoOut || !rectOut || tab->readAloudLayoutStale) {
        return false;
    }
    Rect screen;
    if (ReadAloudGetCurrentAnchor(tab, dm, pageNoOut, rectOut, &screen)) {
        return true;
    }
    return ReadAloudGlyphSpanAt(tab->readAloudHighlight, ReadAloudSavedAbsPos(tab), pageNoOut, rectOut);
}

bool ReadAloudHighlightFullyVisible(WindowTab* tab) {
    if (!tab) {
        return true;
    }
    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return true;
    }
    // The old boxes are not the spoken word. Do not report them as already on
    // screen, or the follow eye stays disabled while the page is somewhere else.
    if (tab->readAloudLayoutStale) {
        return false;
    }
    int pageNo = 0;
    RectF pageRect;
    if (!ReadAloudCurrentOrSavedAnchor(tab, dm, &pageNo, &pageRect)) {
        return true;
    }
    return ReadAloudFollowFullyVisible(dm, pageNo, pageRect);
}

static void ReadAloudSyncViewToAnchor(MainWindow* win, DisplayModel* dm, int pageNo, const RectF& pageRect) {
    ReadAloudFollowScrollTo(win, dm, pageNo, pageRect);
}

void ReadAloudOnUserViewChanged(MainWindow* win) {
    MediaOverlayOnUserViewChanged(win);
    PdfPageAudioOnUserViewChanged(win);
    // follow scrolls set this and do not notify. A notification with it set is our own scroll.
    if (!win || win->readAloudScrollFromCode) {
        return;
    }

    WindowTab* tab = GetReadAloudSourceTab();
    if (!tab || tab->win != win || win->CurrentTab() != tab) {
        return;
    }
    // Font reload scrolls to the new line itself. That is not the reader leaving the highlight.
    if (tab->readAloudLayoutStale) {
        return;
    }
    // Scrolled away, or not speaking: refresh Follow. It enables only once the highlight leaves the view.
    if (!TtsIsSpeaking() || !tab->readAloudAutoScroll) {
        ReadAloudBarUpdate(win);
        return;
    }

    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return;
    }

    int pageNo = 0;
    RectF pageRect;
    Rect anchorScreen;
    // Outside the safe zone, including on another page: stop. The Follow icon enables once the
    // highlight leaves the viewport. Leaving this until the text is fully off screen lets the
    // follow timer pull the page back.
    if (!ReadAloudGetCurrentAnchor(tab, dm, &pageNo, &pageRect, &anchorScreen) ||
        !ReadAloudFollowInSafeZone(dm, pageNo, pageRect)) {
        tab->readAloudAutoScroll = false;
        ReadAloudBarUpdate(win);
    }
}

void ReadAloudUserTookTheView(MainWindow* win) {
    if (!win) {
        return;
    }
    // drop an in-progress follow scroll so it cannot pull the page back
    win->readAloudScrollFromCode = false;
    if (DisplayModel* dm = win->AsFixed()) {
        win->scrollTargetY = dm->yOffset();
    }
    ReadAloudOnUserViewChanged(win);
}

void ReadAloudFollowNow(MainWindow* win) {
    WindowTab* tab = GetReadAloudSourceTab();
    if (!tab || tab->win != win) {
        tab = win ? win->CurrentTab() : nullptr;
    }
    DisplayModel* dm = tab ? tab->AsFixed() : nullptr;
    if (!dm) {
        return;
    }
    if (tab->readAloudLayoutStale) {
        RefreshReadAloudHighlightAfterLayoutChange(tab, win);
    }
    int pageNo = 0;
    RectF pageRect;
    tab->readAloudAutoScroll = true;
    tab->readAloudAutoScrollHold = false;
    if (ReadAloudCurrentOrSavedAnchor(tab, dm, &pageNo, &pageRect)) {
        ReadAloudSyncViewToAnchor(win, dm, pageNo, pageRect);
    }
    ReadAloudBarUpdate(win);
}

void ReadAloudUpdateAutoScroll(MainWindow* win) {
    if (!win || !TtsIsSpeaking()) {
        return;
    }

    WindowTab* tab = GetReadAloudSourceTab();
    if (!tab || tab->win != win || win->CurrentTab() != tab || !ReadAloudFollowEnabled()) {
        return;
    }

    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return;
    }

    int pageNo = 0;
    RectF pageRect;
    Rect anchorScreen;
    if (!ReadAloudGetCurrentAnchor(tab, dm, &pageNo, &pageRect, &anchorScreen)) {
        return;
    }

    if (!tab->readAloudAutoScroll) {
        // the reader brought the spoken text back into the safe zone: resume following
        if (!win->readAloudScrollFromCode && ReadAloudFollowInSafeZone(dm, pageNo, pageRect)) {
            tab->readAloudAutoScroll = true;
            tab->readAloudAutoScrollHold = false;
        }
        ReadAloudBarUpdate(win);
        return;
    }

    // smooth scroll we started is still animating
    if (win->readAloudScrollFromCode) {
        return;
    }

    // Playback moved the word out of the safe zone, or onto a page that is not shown.
    // A reader scroll already cleared readAloudAutoScroll above, so this does not undo it.
    if (ReadAloudFollowInSafeZone(dm, pageNo, pageRect)) {
        return;
    }

    tab->readAloudAutoScrollHold = false;
    ReadAloudSyncViewToAnchor(win, dm, pageNo, pageRect);
}

static bool ReadAloudSourceTabIsCurrentTab(MainWindow* win) {
    if (!win) {
        return false;
    }
    WindowTab* tab = GetReadAloudSourceTab();
    return tab && tab->win == win && win->CurrentTab() == tab;
}

void PaintReadAloudHighlight(MainWindow* win, HDC hdc) {
    if (!TtsIsSpeaking()) {
        return;
    }
    if (!win) {
        return;
    }

    WindowTab* tab = GetReadAloudSourceTab();
    if (!ReadAloudSourceTabIsCurrentTab(win)) {
        return;
    }

    ReadAloudHighlightMap* map = tab->readAloudHighlight;
    if (!map || !map->locs || map->len <= 0 || tab->readAloudLayoutStale) {
        return;
    }

    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return;
    }

    int wordStartAbs = 0;
    int wordEndAbs = 0;
    if (!ReadAloudGetCurrentWordAbsRange(tab, &wordStartAbs, &wordEndAbs)) {
        return;
    }

    if (wordStartAbs < 0 || wordStartAbs >= map->len) {
        return;
    }
    if (wordEndAbs > map->len) {
        wordEndAbs = map->len;
    }
    if (wordEndAbs <= wordStartAbs) {
        return;
    }

    Vec<Rect> screenRects;
    if (!ReadAloudCollectWordHighlightScreenRects(win, tab, dm, wordStartAbs, wordEndAbs, screenRects)) {
        return;
    }

    PaintFindMatchHighlightRectangles(hdc, win->canvasRc, screenRects, ReadAloudResolveHighlightColor(false, 0),
                                      kSelectionHighlightAlpha);
}

static float ReadAloudColorLum(COLORREF c) {
    return 0.2126f * GetRValue(c) / 255.f + 0.7152f * GetGValue(c) / 255.f + 0.0722f * GetBValue(c) / 255.f;
}

// mixes in white until the luminance reaches minLum, keeping the hue
static COLORREF ReadAloudLightenColor(COLORREF c, float minLum) {
    float lum = ReadAloudColorLum(c);
    if (lum >= minLum) {
        return c;
    }
    float t = (minLum - lum) / (1.f - lum);
    auto mix = [t](BYTE v) {
        float f = v / 255.f;
        return (BYTE)std::clamp((int)((f + (1.f - f) * t) * 255.f + 0.5f), 0, 255);
    };
    return RGB(mix(GetRValue(c)), mix(GetGValue(c)), mix(GetBValue(c)));
}

COLORREF ReadAloudResolveHighlightColor(bool hasBookColor, COLORREF bookColor) {
    constexpr float kNearWhiteLum = 0.9f;
    constexpr float kDarkThemeMinLum = 0.6f;
    COLORREF col = RGB(255, 255, 0);
    if (gGlobalPrefs) {
        if (ParsedColor* parsed = GetPrefsColor(gGlobalPrefs->readAloudHighlightColor); parsed && parsed->parsedOk) {
            col = parsed->col;
        }
    }
    bool useBook = hasBookColor && (!gGlobalPrefs || gGlobalPrefs->narrationUseBookHighlightColor);
    // a near-white band is invisible on light pages and only greys the text
    if (useBook && ReadAloudColorLum(bookColor) <= kNearWhiteLum) {
        col = bookColor;
    }
    // dark themes draw the band as a marker under dark text: a dark colour would hide it
    if (ThemePageUsesDarkPaper()) {
        col = ReadAloudLightenColor(col, kDarkThemeMinLum);
    }
    return col;
}

static void ReadAloudEnsureLayoutSynced(WindowTab* tab, MainWindow* win) {
    DisplayModel* dm = tab ? tab->AsFixed() : nullptr;
    if (!dm) {
        return;
    }
    bool isCurrent = win && win->CurrentTab() == tab;
    if (isCurrent) {
        win->UpdateCanvasSize();
    }
    dm->OnMorePagesAvailablePreservingScroll(isCurrent, true);
}

static int ReadAloudWordStartUtf8(const char* text, int pos) {
    if (!text || pos < 0) {
        return pos;
    }
    int len = str::Leni(text);
    if (pos >= len) {
        return len;
    }
    while (pos > 0 && !IsReadAloudHorizontalSpace(text[pos - 1]) && !IsReadAloudLineBreak(text[pos - 1])) {
        pos--;
    }
    return pos;
}

static int ReadAloudFindContextInNewText(const char* oldText, int oldAbs, const char* newText) {
    if (!oldText || !newText || oldAbs < 0) {
        return -1;
    }
    int oldLen = str::Leni(oldText);
    if (oldAbs >= oldLen) {
        return -1;
    }

    // Page and line breaks introduce different amounts of whitespace at each
    // font size. Match the text without it and keep the new UTF-8 byte offsets.
    StrBuilder normalizedNew;
    Vec<int> newOffsets;
    for (int i = 0; newText[i]; i++) {
        char c = newText[i];
        if (!IsReadAloudHorizontalSpace(c) && !IsReadAloudLineBreak(c)) {
            normalizedNew.AppendChar(c);
            newOffsets.Append(i);
        }
    }
    if (normalizedNew.len == 0) {
        return -1;
    }

    while (oldAbs < oldLen && (IsReadAloudHorizontalSpace(oldText[oldAbs]) || IsReadAloudLineBreak(oldText[oldAbs]))) {
        oldAbs++;
    }
    if (oldAbs == oldLen) {
        return -1;
    }
    while (oldAbs > 0 && (oldText[oldAbs] & 0xc0) == 0x80) {
        oldAbs--;
    }

    static const int contextRadii[] = {96, 48, 24};
    for (int radius : contextRadii) {
        // A one-sided match also covers an anchor at the edge of a read batch.
        int contextPrefixes[] = {radius / 2, 0, radius};
        for (int prefix : contextPrefixes) {
            int contextStart = std::max(0, oldAbs - prefix);
            int contextEnd = std::min(oldLen, oldAbs + radius - prefix + 4);
            while (contextStart < oldAbs && (oldText[contextStart] & 0xc0) == 0x80) {
                contextStart++;
            }
            while (contextEnd < oldLen && (oldText[contextEnd] & 0xc0) == 0x80) {
                contextEnd++;
            }
            StrBuilder context;
            int anchorInContext = 0;
            for (int i = contextStart; i < contextEnd; i++) {
                char c = oldText[i];
                if (!IsReadAloudHorizontalSpace(c) && !IsReadAloudLineBreak(c)) {
                    context.AppendChar(c);
                    anchorInContext += i < oldAbs;
                }
            }
            if (context.len < 16) {
                continue;
            }
            const char* hit = str::Find(normalizedNew.Get(), context.Get());
            if (hit && !str::Find(hit + 1, context.Get())) {
                return newOffsets.at((int)(hit - normalizedNew.Get()) + anchorInContext);
            }
        }
    }
    return -1;
}

static int ReadAloudFindAnchorInNewText(const char* oldText, int oldAbs, const char* newText) {
    if (!oldText || !newText || oldAbs < 0) {
        return -1;
    }
    int oldLen = str::Leni(oldText);
    if (oldAbs >= oldLen) {
        return -1;
    }

    // Prefer some surrounding text over the current word. Short words (and CJK
    // characters in particular) often occur many times in a chapter, so a word-only
    // search can resume at the wrong occurrence after pagination changes.
    int contextAnchor = ReadAloudFindContextInNewText(oldText, oldAbs, newText);
    if (contextAnchor >= 0) {
        return contextAnchor;
    }

    int wordStart = ReadAloudWordStartUtf8(oldText, oldAbs);
    int wordEnd = ReadAloudWordEndUtf8(oldText, oldAbs);
    if (wordEnd <= wordStart) {
        return -1;
    }

    TempStr needle = str::DupTemp(oldText + wordStart, (size_t)(wordEnd - wordStart));
    if (str::IsEmpty(needle)) {
        return -1;
    }

    int newLen = str::Leni(newText);
    int searchFrom = std::max(0, std::min(oldAbs, newLen - 1) - 80);
    const char* hit = str::FindI(newText + searchFrom, needle);
    if (!hit) {
        hit = str::FindI(newText, needle);
    }
    if (!hit) {
        return -1;
    }
    return (int)(hit - newText);
}

static int ReadAloudChapterAtAnchor(const ReadAloudHighlightMap* map, int anchorAbs) {
    if (!map || !map->locs || map->len <= 0 || anchorAbs < 0) {
        return -1;
    }
    anchorAbs = std::min(anchorAbs, map->len - 1);
    for (int distance = 0; distance < map->len; distance++) {
        int after = anchorAbs + distance;
        if (after < map->len && map->locs[after].chapter >= 0) {
            return map->locs[after].chapter;
        }
        int before = anchorAbs - distance;
        if (before >= 0 && map->locs[before].chapter >= 0) {
            return map->locs[before].chapter;
        }
    }
    return -1;
}

static int ReadAloudPageAtAnchor(const ReadAloudHighlightMap* map, int anchorAbs) {
    if (!map || !map->locs || map->len <= 0 || anchorAbs < 0) {
        return -1;
    }
    anchorAbs = std::min(anchorAbs, map->len - 1);
    for (int distance = 0; distance < map->len; distance++) {
        int after = anchorAbs + distance;
        if (after < map->len && map->locs[after].pageNo > 0) {
            return map->locs[after].pageNo;
        }
        int before = anchorAbs - distance;
        if (before >= 0 && map->locs[before].pageNo > 0) {
            return map->locs[before].pageNo;
        }
    }
    return -1;
}

static int ReadAloudFindAnchorPageAfterReflow(EngineBase* engine, const char* oldText, int anchorAbs, int oldPageNo) {
    if (!engine || !oldText || anchorAbs < 0) {
        return -1;
    }
    int pageCount = engine->PageCount();
    oldPageNo = limitValue(oldPageNo, 1, pageCount);
    for (int distance = 0; distance < pageCount; distance++) {
        int candidates[] = {oldPageNo + distance, oldPageNo - distance};
        int candidateCount = distance == 0 ? 1 : 2;
        for (int i = 0; i < candidateCount; i++) {
            int pageNo = candidates[i];
            if (pageNo < 1 || pageNo > pageCount) {
                continue;
            }
            StrBuilder pageText;
            ReadAloudHighlightMap pageMap{};
            bool built = ReadAloudHighlightBuildFromPage(engine, pageNo, &pageMap, pageText);
            ReadAloudHighlightFree(&pageMap);
            if (built && ReadAloudFindContextInNewText(oldText, anchorAbs, pageText.Get()) >= 0) {
                return pageNo;
            }
        }
    }
    return -1;
}

static bool ReadAloudStealHighlightMap(WindowTab* tab, ReadAloudHighlightMap* newMap) {
    if (!tab || !tab->readAloudHighlight || !newMap || !newMap->locs || newMap->len <= 0) {
        return false;
    }
    ReadAloudHighlightFree(tab->readAloudHighlight);
    *tab->readAloudHighlight = *newMap;
    newMap->locs = nullptr;
    newMap->len = 0;
    newMap->cap = 0;
    return true;
}

static bool ReadAloudReplaceHighlightMap(WindowTab* tab, ReadAloudHighlightMap* newMap, const char* rebuiltText) {
    if (!tab || !tab->readAloudHighlight || str::IsEmpty(tab->readAloudText) || !newMap || !rebuiltText) {
        return false;
    }
    int textLen = str::Leni(tab->readAloudText);
    if (newMap->len != textLen || newMap->len != str::Leni(rebuiltText)) {
        return false;
    }
    // Equal byte lengths do not mean equal text. Reflow can produce another
    // page batch of exactly the same length; attaching its coordinates to the
    // old TTS buffer makes the highlight land on unrelated text or images.
    if (!str::Eq(tab->readAloudText, rebuiltText)) {
        return false;
    }
    return ReadAloudStealHighlightMap(tab, newMap);
}

static bool ReadAloudRemapPlayingText(WindowTab* tab, ReadAloudHighlightMap* newMap, const char* rebuiltText,
                                      int anchor) {
    const char* text = tab->readAloudText;
    int textLen = str::Leni(text);
    int rebuiltAnchor = ReadAloudFindContextInNewText(text, anchor, rebuiltText);
    if (rebuiltAnchor < 0) {
        return false;
    }
    auto isSpace = [](char c) { return IsReadAloudHorizontalSpace(c) || IsReadAloudLineBreak(c); };
    while (anchor < textLen && isSpace(text[anchor])) {
        anchor++;
    }
    while (anchor > 0 && (text[anchor] & 0xc0) == 0x80) {
        anchor--;
    }
    ReadAloudHighlightMap aligned{};
    defer {
        ReadAloudHighlightFree(&aligned);
    };
    int base = tab->readAloudHighlightBase;
    for (int i = 0; i < base + textLen; i++) {
        if (!ReadAloudHighlightAppend(&aligned, ReadAloudByteLoc{})) {
            return false;
        }
    }
    int oldByte = anchor;
    int newByte = rebuiltAnchor;
    while (oldByte < textLen) {
        if (isSpace(text[oldByte])) {
            oldByte++;
            continue;
        }
        while (newByte < newMap->len && isSpace(rebuiltText[newByte])) {
            newByte++;
        }
        if (newByte == newMap->len || text[oldByte] != rebuiltText[newByte]) {
            // Some layouts change a discretionary hyphen or another glyph.
            // Re-align the next run without shifting any spoken offsets.
            int nextOld = oldByte + 1;
            while (nextOld < textLen && (text[nextOld] & 0xc0) == 0x80) {
                nextOld++;
            }
            int nextNew = ReadAloudFindContextInNewText(text, nextOld, rebuiltText);
            if (nextNew < newByte || nextNew - newByte > 96) {
                break;
            }
            while (nextOld < textLen && isSpace(text[nextOld])) {
                nextOld++;
            }
            oldByte = nextOld;
            newByte = nextNew;
            continue;
        }
        aligned.locs[base + oldByte++] = newMap->locs[newByte++];
    }
    for (int i = anchor - 1, j = rebuiltAnchor - 1; i >= 0 && j >= 0; i--) {
        if (isSpace(text[i])) {
            continue;
        }
        while (j >= 0 && isSpace(rebuiltText[j])) {
            j--;
        }
        if (j < 0 || text[i] != rebuiltText[j]) {
            break;
        }
        aligned.locs[base + i] = newMap->locs[j--];
    }

    if (oldByte < textLen) {
        // The available text still supplies valid coordinates around the
        // spoken anchor. Only append a tail when its boundary is known.
        return ReadAloudStealHighlightMap(tab, &aligned);
    }

    // The bytes already handed to the synthesizer stay at their original
    // offsets. Append the rest of the rebuilt pages for the next utterance.
    for (int i = newByte; i < newMap->len; i++) {
        if (!ReadAloudHighlightAppend(&aligned, newMap->locs[i])) {
            return false;
        }
    }
    StrBuilder continued;
    continued.Append(text);
    continued.Append(rebuiltText + newByte);
    if (!ReadAloudStealHighlightMap(tab, &aligned)) {
        return false;
    }
    str::ReplaceWithCopy(&tab->readAloudText, continued.Get());
    return true;
}

// Exercise the playing branch with a frozen synthesis offset and real reflowed glyphs.
bool TestReadAloudPlayingAnchor(WindowTab* rebuilt, const char* original, int offset) {
    WindowTab playing(nullptr);
    playing.readAloudText = str::Dup(original);
    playing.readAloudHighlight = new ReadAloudHighlightMap{};
    if (!ReadAloudRemapPlayingText(&playing, rebuilt->readAloudHighlight, rebuilt->readAloudText, offset) ||
        offset >= playing.readAloudHighlight->len)
        return false;
    auto loc = playing.readAloudHighlight->locs[offset];
    auto expected = rebuilt->readAloudHighlight->locs[rebuilt->readAloudResumePos];
    return loc.pageNo == expected.pageNo && loc.x == expected.x && loc.y == expected.y && loc.dx == expected.dx &&
           loc.dy == expected.dy;
}

static bool ReadAloudRelocateTextAndMap(WindowTab* tab, ReadAloudHighlightMap* newMap, const char* rebuiltText,
                                        int anchorAbs) {
    if (!tab || !newMap || str::IsEmpty(rebuiltText) || newMap->len != str::Leni(rebuiltText)) {
        return false;
    }
    int newLen = newMap->len;
    if (anchorAbs >= 0) {
        int relocated = ReadAloudFindAnchorInNewText(tab->readAloudText, anchorAbs, rebuiltText);
        if (relocated >= 0) {
            anchorAbs = relocated;
        }
    }
    if (anchorAbs < 0 || anchorAbs >= newLen) {
        int oldLen = str::Leni(tab->readAloudText);
        if (oldLen > 0 && anchorAbs >= 0) {
            anchorAbs = (int)((int64_t)anchorAbs * newLen / oldLen);
        } else {
            anchorAbs = 0;
        }
        anchorAbs = limitValue(anchorAbs, 0, newLen - 1);
    }

    str::ReplaceWithCopy(&tab->readAloudText, rebuiltText);
    if (!ReadAloudStealHighlightMap(tab, newMap)) {
        return false;
    }

    tab->readAloudHighlightBase = 0;
    tab->readAloudChunkStart = anchorAbs;
    tab->readAloudChunkEnd = anchorAbs;
    if (tab->readAloudResumePos > 0) {
        tab->readAloudResumePos = anchorAbs;
    }
    return true;
}

bool RefreshReadAloudHighlightAfterLayoutChange(WindowTab* tab, MainWindow* win) {
    if (!tab || str::IsEmpty(tab->readAloudText) || !tab->readAloudHighlight) {
        return false;
    }
    // Layout sync can publish pages and re-enter through the font-reload progress path.
    static int refreshDepth = 0;
    if (refreshDepth > 0) {
        return false;
    }
    refreshDepth++;
    defer {
        refreshDepth--;
    };
    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return false;
    }

    ReadAloudEnsureLayoutSynced(tab, win);

    EngineBase* engine = dm->GetEngine();
    if (engine) {
        engine->ClearTextCache();
    }

    int anchorAbs = -1;
    bool playing = GetReadAloudSourceTab() == tab;
    if (playing) {
        // Synthesis can be between word callbacks when the layout is replaced.
        // Keep the current chunk as the fallback instead of restarting at zero.
        anchorAbs =
            std::min(str::Leni(tab->readAloudText) - 1, tab->readAloudChunkStart + std::max(0, TtsGetSpokenPosUtf8()));
    } else if (tab->readAloudResumePos > 0) {
        anchorAbs = tab->readAloudResumePos - tab->readAloudHighlightBase;
    }

    StrBuilder cleaned;
    ReadAloudHighlightMap newMap{};
    bool ok = false;

    // Reflow invalidates global page and glyph numbers. For EPUB, rebuild from
    // the stable chapter containing the spoken byte instead of reusing the old
    // page interval, then relocate the spoken text within that chapter.
    int anchorInMap = anchorAbs < 0 ? -1 : anchorAbs + tab->readAloudHighlightBase;
    int anchorChapter = ReadAloudChapterAtAnchor(tab->readAloudHighlight, anchorInMap);
    int rebuiltStartPage = 0;
    int rebuiltEndPage = 0;
    if (anchorChapter >= 0) {
        int chapterStartPage = 0;
        int chapterEndPage = 0;
        if (EngineMupdfGetReflowChapterPageRange(engine, anchorChapter, &chapterStartPage, &chapterEndPage)) {
            int tailChapter = ReadAloudChapterAtAnchor(tab->readAloudHighlight, tab->readAloudHighlight->len - 1);
            int tailStart = 0;
            int tailEnd = 0;
            // While the font-size map is stale, stay inside the spoken chapter.
            // Pulling in every later chapter makes the same phrase match twice
            // and the highlight is left on the old pagination.
            if (playing && !tab->readAloudLayoutStale && tailChapter > anchorChapter &&
                EngineMupdfGetReflowChapterPageRange(engine, tailChapter, &tailStart, &tailEnd)) {
                chapterEndPage = tailEnd;
            }
            ok = ReadAloudHighlightBuildFromDocument(dm, chapterStartPage, 0, chapterEndPage, &newMap, cleaned);
            if (ok) {
                rebuiltStartPage = chapterStartPage;
                rebuiltEndPage = chapterEndPage;
            }
        } else if (tab->readAloudLayoutStale && EngineIsProgressiveEbookLoading(engine)) {
            // The spoken chapter is not in the new pagination yet. Keeping the
            // old page number would follow a different part of the book.
            // Once counting has finished, fall through and search the new text.
            ReadAloudHighlightFree(&newMap);
            return false;
        }
    }

    // Legacy MOBI/EPUB engines are recreated for a font-size change and don't
    // expose chapter locations. Find the same surrounding text in the new page
    // stream, then rebuild the normal lazy read-aloud batch around that page.
    // A chapter rebuild that cannot be aligned with the spoken text is not
    // kept: the page search below is the next place the words can be found.
    bool chapterBuilt = ok;
    bool skipStalePageScan = false;
    if (tab->readAloudLayoutStale) {
        int pages = dm->PageCount();
        bool stillCounting = engine && EngineIsProgressiveEbookLoading(engine);
        if (!stillCounting && pages > 0 && pages == tab->readAloudStaleScanPages) {
            skipStalePageScan = true;
        } else if (!stillCounting) {
            tab->readAloudStaleScanPages = pages;
        }
    }
    if (!ok && !skipStalePageScan && anchorAbs >= 0 && tab->readAloudBuiltEndPage > 0) {
        int oldAnchorPage = ReadAloudPageAtAnchor(tab->readAloudHighlight, anchorInMap);
        int anchorPage = ReadAloudFindAnchorPageAfterReflow(engine, tab->readAloudText, anchorAbs, oldAnchorPage);
        if (anchorPage > 0) {
            int endPage = std::min(dm->PageCount(), anchorPage + kReadAloudBuildPagesPerBatch - 1);
            ok = ReadAloudHighlightBuildFromDocument(dm, anchorPage, 0, endPage, &newMap, cleaned);
            if (ok) {
                rebuiltStartPage = anchorPage;
                rebuiltEndPage = endPage;
            }
        }
    }

    // A font-size reflow must not reuse the previous page interval. Those
    // numbers now point at different text, so the highlight and follow jump.
    if (!ok && tab->readAloudLayoutStale) {
        ReadAloudHighlightFree(&newMap);
        return false;
    }

    if (!ok && tab->readAloudScope == WindowTab::ReadAloudScopeSelection) {
        if (dm->textSelection && dm->textSelection->result.len > 0) {
            ok = ReadAloudHighlightBuildFromTextSelection(dm->textSelection, &newMap, cleaned);
        }
    } else if (!ok && tab->readAloudBuiltEndPage > 0) {
        int startPage = tab->readAloudStartPage;
        int startGlyph = tab->readAloudStartGlyph;
        if (startPage <= 0) {
            for (int i = 0; i < tab->readAloudHighlight->len; i++) {
                if (tab->readAloudHighlight->locs[i].pageNo > 0) {
                    startPage = tab->readAloudHighlight->locs[i].pageNo;
                    break;
                }
            }
        }
        if (startPage > 0) {
            ok = ReadAloudHighlightBuildFromDocument(dm, startPage, startGlyph, tab->readAloudBuiltEndPage, &newMap,
                                                     cleaned);
        }
    } else if (!ok && dm->textSelection && dm->textSelection->result.len > 0) {
        ok = ReadAloudHighlightBuildFromTextSelection(dm->textSelection, &newMap, cleaned);
    }

    if (!ok) {
        ReadAloudHighlightFree(&newMap);
        return false;
    }

    bool sameText = ReadAloudReplaceHighlightMap(tab, &newMap, cleaned.Get());
    bool updated = sameText;
    if (!sameText) {
        updated = playing ? ReadAloudRemapPlayingText(tab, &newMap, cleaned.Get(), anchorAbs)
                          : ReadAloudRelocateTextAndMap(tab, &newMap, cleaned.Get(), anchorAbs);
        ReadAloudHighlightFree(&newMap);
    }
    // The spoken chapter was rebuilt, but its text did not line up with what
    // is being read. Search the new pages before leaving the highlight hidden.
    if (!updated && chapterBuilt && tab->readAloudLayoutStale && !skipStalePageScan && anchorAbs >= 0 &&
        tab->readAloudBuiltEndPage > 0) {
        cleaned.Reset();
        int oldAnchorPage = ReadAloudPageAtAnchor(tab->readAloudHighlight, anchorInMap);
        int anchorPage = ReadAloudFindAnchorPageAfterReflow(engine, tab->readAloudText, anchorAbs, oldAnchorPage);
        if (anchorPage > 0) {
            int endPage = std::min(dm->PageCount(), anchorPage + kReadAloudBuildPagesPerBatch - 1);
            ReadAloudHighlightMap retry{};
            StrBuilder retryText;
            if (ReadAloudHighlightBuildFromDocument(dm, anchorPage, 0, endPage, &retry, retryText)) {
                sameText = ReadAloudReplaceHighlightMap(tab, &retry, retryText.Get());
                updated = sameText;
                if (!sameText) {
                    updated = playing ? ReadAloudRemapPlayingText(tab, &retry, retryText.Get(), anchorAbs)
                                      : ReadAloudRelocateTextAndMap(tab, &retry, retryText.Get(), anchorAbs);
                    ReadAloudHighlightFree(&retry);
                }
                if (updated) {
                    rebuiltStartPage = anchorPage;
                    rebuiltEndPage = endPage;
                }
            }
        }
    }
    if (!updated) {
        return false;
    }
    tab->readAloudLayoutStale = false;
    tab->readAloudStaleScanPages = -1;
    if (rebuiltStartPage > 0) {
        tab->readAloudStartPage = rebuiltStartPage;
        tab->readAloudStartGlyph = 0;
        tab->readAloudBuiltEndPage = rebuiltEndPage;
    }

    // re-anchor auto-scroll after layout shift so the view doesn't drift on its own
    tab->readAloudAutoScrollHold = true;
    tab->readAloudAutoScrollHoldPageNo = -1;
    tab->readAloudAutoScrollHoldLineY = -1.f;

    if (win && win->CurrentTab() == tab && TtsIsSpeaking() && GetReadAloudSourceTab() == tab) {
        tab->readAloudAutoScroll = true;
        int pageNo = 0;
        RectF pageRect;
        Rect anchorScreen;
        if (ReadAloudGetCurrentAnchor(tab, dm, &pageNo, &pageRect, &anchorScreen)) {
            tab->readAloudAutoScrollHold = false;
            if (ReadAloudFollowEnabled()) {
                ReadAloudSyncViewToAnchor(win, dm, pageNo, pageRect);
            }
        }
    }

    if (win && win->CurrentTab() == tab) {
        ScheduleRepaint(win, 0);
        ReadAloudBarUpdate(win);
    }
    return true;
}
