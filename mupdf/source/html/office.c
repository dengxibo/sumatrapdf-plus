// Copyright (C) 2023-2026 Artifex Software, Inc.
//
// This file is part of MuPDF.
//
// MuPDF is free software: you can redistribute it and/or modify it under the
// terms of the GNU Affero General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version.
//
// MuPDF is distributed in the hope that it will be useful, but WITHOUT ANY
// WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
// FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
// details.
//
// You should have received a copy of the GNU Affero General Public License
// along with MuPDF. If not, see <https://www.gnu.org/licenses/agpl-3.0.en.html>
//
// Alternative licensing terms are available from the licensor.
// For commercial licensing, see <https://www.artifex.com/> or contact
// Artifex Software, Inc., 39 Mesa Street, Suite 108A, San Francisco,
// CA 94129, USA, for further information.

#include "mupdf/fitz.h"
#include "html-imp.h"

#include <string.h>

#define DEBUG_OFFICE_TO_HTML
#undef DEBUG_OFFICE_TO_HTML

/* Strict OOXML permits physical units where transitional OOXML uses twips. */
static float word_measure_twips(const char* value) {
    char* unit;
    float n;
    if (!value) return 0;
    n = fz_strtof(value, &unit);
    if (!strcmp(unit, "pt")) return n * 20.0f;
    if (!strcmp(unit, "in")) return n * 1440.0f;
    if (!strcmp(unit, "cm")) return n * (1440.0f / 2.54f);
    if (!strcmp(unit, "mm")) return n * (1440.0f / 25.4f);
    if (!strcmp(unit, "pc") || !strcmp(unit, "pi")) return n * 240.0f;
    return n;
}
/* Defaults are all 0's. FIXME: Very subject to change. Possibly might be removed entirely. */
typedef struct {
    int output_page_numbers;
    int output_sheet_names;
    int output_cell_markers;
    int output_cell_row_markers;
    int output_cell_names;
    int output_formatting;
    int output_filenames;
    int output_errors;
} fz_office_to_html_opts;

typedef struct {
    const char* id;
    fz_xml* node;
    int heading; /* 0 = not a heading */
    int have_font;
    float font_pt;
    int have_fonts;
    char ea[96];
    char lat[96];
    int have_indent;
    float ind_em, ind_pt, ind_left, ind_hang;
    int have_fact;
    int fact_toc;
    int fact_num;
    int fact_ilvl;
} word_style_slot;

/* numbering.xml indexes. id 0 is valid, so `used` marks an occupied slot. */
typedef struct {
    int used;
    int id;
    fz_xml* lvl[9];
} word_abs_slot;

typedef struct {
    int used;
    int id;
    int abs_id;
} word_nid_slot;

typedef struct {
    fz_office_to_html_opts opts;

    fz_output* out;

    int page;

    /* State for if we are parsing a sheet. */
    /* The last column label we have to send. */
    char* label;
    /* Columns are numbered from 1. */
    /* The column we are at. */
    int col_at;
    /* The column we last signalled. If this is 0, then we haven't
     * even started a row yet. */
    int col_signalled;

    /* If we are currently processing a spreadsheet, store the current
     * sheets name here. */
    const char* sheet_name;

    int shared_string_max;
    int shared_string_len;
    char** shared_strings;

    int footnotes_max;
    char** footnotes;

    char* title;

    /* Word document context for resolving images etc. */
    fz_archive* arch;
    const char* doc_file;
    fz_xml* doc_rels;
    int do_pages;
    /* 0 = none, 1 = <ul>, 2 = <ol> */
    int list_kind;
    /* >0 while emitting a table — skip text-outline inference (cell noise). */
    int in_table;
    /* >0 while emitting a paragraph/heading — do not inject page <div>s mid-flow. */
    int in_paragraph;
    int compress_punctuation;
    /* Strip leading spaces/tabs while emitting a right-aligned 落款 paragraph. */
    int skip_leading_ws;
    /* Current paragraph is a space-padded 落款 — right-align, no nbsp padding. */
    int signoff_emit;
    int centered_signoff_block;
    fz_xml* centered_signoff_date;
    int preserve_roster_spaces;
    /* Extra padding-right (em) so a shorter 落款 line centers under a longer sibling. */
    float signoff_pad_em;

    /* word/styles.xml: styleId -> heading level 1..6 (0 = not a heading). */
    char** style_ids;
    unsigned char* style_levels;
    int style_len;
    int style_cap;
    /* Cached paragraph-style facts: TOC style, and numPr inherited from the style. */
    char** fact_ids;
    unsigned char* fact_toc;
    int* fact_numid;
    int* fact_ilvl;
    int fact_n;
    int fact_cap;
    /* Kept styles.xml root for table border / style lookup (owned). */
    fz_xml* styles_xml;
    /* word/numbering.xml (owned) + per-numId counters for auto markers. */
    fz_xml* numbering_xml;
    int* num_ids;
    int* num_abs_ids;
    int* num_counts; /* length num_n * 9 */
    int num_n;
    int num_cap;

    /* Theme / document default East-Asian + Latin faces (owned). */
    char* theme_minor_ea;
    char* theme_major_ea;
    char* theme_minor_latin;
    char* doc_default_ea;
    /* Default paragraph styleId from styles.xml (owned); used for indent inheritance. */
    char* default_pstyle;
    /* Normal/default body size in pt (from styles.xml); drives body CSS + run fallback. */
    float doc_body_font_pt;
    /* Current paragraph's effective run size when run omits w:sz (style / pPr rPr). */
    float run_default_font_pt;
    /* Paragraph style / pPr eastAsia+latin when a run omits w:rFonts (公文 仿宋/小标宋). */
    char run_default_ea[128];
    char run_default_latin[128];
    /* Printable width (page − margins) for fitting condensed 红头 on one line. */
    float page_content_pt;
    /* docGrid charSpace, in pt added to each character advance (公文 often ~-0.2pt). */
    float grid_track_pt;
    /* docGrid linePitch in pt. Word snaps auto line spacing to this grid. */
    float grid_line_pitch_pt;
    /* Current section paper (pt). A later sectPr may switch to landscape. */
    float sect_pw, sect_ph, sect_mt, sect_mr, sect_mb, sect_ml;
    float next_pw, next_ph, next_mt, next_mr, next_mb, next_ml;
    int next_page_ready;
    /* >0: force run font-size this paragraph (红头 fit after missing true w:w scale). */
    float force_run_font_pt;
    /* Table cell textDirection is vertical — emit one glyph per line. */
    int emit_vertical_breaks;
    /* Next block should start a new page (Word next-page section break). */
    int pending_page_break;
    /* This paragraph has already emitted visible text (second "3." run → break). */
    int para_seen_text;
    /* 0-based row while emitting a table cell; -1 outside tables. */
    int table_row;
    float table_cell_left_pt;
    float table_cell_right_pt;
    /* Word TOC right-tab leader. 0 = ordinary tab (four spaces). '.' / '-' / '_'. */
    int para_leader;
    float para_tab_pt;    /* right edge of the leader, from the left content edge */
    float para_origin_pt; /* this paragraph's first-line indent */
    float para_advance_pt;
    float para_font_pt;
    /* HYPERLINK \l field anchor when the paragraph has no w:hyperlink element. */
    char para_field_anchor[160];
    /* styleId → styles.xml node. Avoids a full DFS per paragraph. */
    word_style_slot* style_tab;
    int style_tab_cap;
    int style_tab_n;
    /* numbering.xml: numId → abstractNumId, abstractNumId → lvl nodes. */
    word_abs_slot* abs_tab;
    int abs_tab_cap;
    word_nid_slot* nid_tab;
    int nid_tab_cap;
    /* TOC bookmark that starts on a blank page-break paragraph; applied to the next real one. */
    const char* pending_ptoc_bm;
    const char* pending_ptoc_extra;
    /* Printed TOC (toc N + HYPERLINK to a bookmark). Sidebar uses this, not inferred headings. */
    char** ptoc_anchor;
    char** ptoc_title;
    int* ptoc_level;
    int ptoc_n;
    int ptoc_cap;
} doc_info;

static word_style_slot* word_style_slot_for(doc_info* info, const char* style_id);
static void word_numbering_build(fz_context* ctx, doc_info* info);

static int ascii_strncasecmp(const char* a, const char* b, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ca == 0 || cb == 0) return (int)ca - (int)cb;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb) return (int)ca - (int)cb;
    }
    return 0;
}

static int ascii_strcasecmp(const char* a, const char* b) {
    while (1) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb) return (int)ca - (int)cb;
        if (ca == 0) return 0;
    }
}

static int word_style_name_heading_level(const char* name) {
    int n;
    const char* p;

    if (!name || !name[0]) return 0;
    /* Do not use fz_strcasecmp here: it asserts equal UTF-8 widths, which
     * fails when comparing ASCII "Title"/"heading" against Chinese style names. */
    /* Skip TOC entry styles (toc 1 / toc 2) — those are the printed TOC, not body headings. */
    if (!ascii_strncasecmp(name, "toc ", 4)) return 0;
    if (!strncmp(name, "目录", 6)) /* UTF-8 目录 = 6 bytes */
        return 0;
    if (!ascii_strcasecmp(name, "Title") || !strcmp(name, "标题")) return 1;
    if (!ascii_strncasecmp(name, "heading ", 8)) {
        n = fz_atoi(name + 8);
        if (n >= 1 && n <= 6) return n;
    }
    /* Chinese Word: "标题 1" / "标题1" — UTF-8 标题 = 6 bytes */
    if (!strncmp(name, "标题", 6)) {
        p = name + 6;
        while (*p == ' ' || *p == '\t') p++;
        n = fz_atoi(p);
        if (n >= 1 && n <= 6) return n;
    }
    return 0;
}

static void word_styles_set(fz_context* ctx, doc_info* info, const char* style_id, int level) {
    int i;

    if (!style_id || !style_id[0] || level < 1 || level > 6) return;
    for (i = 0; i < info->style_len; i++) {
        if (!strcmp(info->style_ids[i], style_id)) {
            /* Prefer the stronger (already set) level; keep first. */
            if (info->style_levels[i] == 0) info->style_levels[i] = (unsigned char)level;
            return;
        }
    }
    if (info->style_len == info->style_cap) {
        int newcap = info->style_cap ? info->style_cap * 2 : 64;
        info->style_ids = fz_realloc(ctx, info->style_ids, sizeof(char*) * newcap);
        info->style_levels = fz_realloc(ctx, info->style_levels, newcap);
        memset(info->style_ids + info->style_cap, 0, sizeof(char*) * (newcap - info->style_cap));
        memset(info->style_levels + info->style_cap, 0, newcap - info->style_cap);
        info->style_cap = newcap;
    }
    info->style_ids[info->style_len] = fz_strdup(ctx, style_id);
    info->style_levels[info->style_len] = (unsigned char)level;
    info->style_len++;
}

static int word_style_heading_level(doc_info* info, const char* style_id) {
    word_style_slot* slot;
    int i;

    if (!style_id || !info) return 0;
    slot = word_style_slot_for(info, style_id);
    if (slot && slot->heading > 0) return slot->heading;
    for (i = 0; i < info->style_len; i++) {
        if (!strcmp(info->style_ids[i], style_id)) return info->style_levels[i];
    }
    /* Fallback when styles.xml was missing: classic English/Chinese names used as styleId. */
    return word_style_name_heading_level(style_id);
}

/* Collect visible paragraph text for outline inference (cap buf). */
static void word_append_xml_text_nodes(fz_xml* node, char* buf, int bufsize, int* len) {
    fz_xml* n;
    for (n = node; n; n = fz_xml_next(n)) {
        const char* s = fz_xml_text(n);
        if (s) {
            while (*s && *len < bufsize - 1) buf[(*len)++] = *s++;
            continue;
        }
        if (fz_xml_down(n)) word_append_xml_text_nodes(fz_xml_down(n), buf, bufsize, len);
    }
}

static void word_paragraph_plain_text(fz_xml* p, char* buf, int bufsize) {
    int len = 0;

    if (!buf || bufsize < 2) return;
    buf[0] = 0;
    if (!p) return;
    /* Text lives in child text nodes under <w:t>, not on the element itself. */
    word_append_xml_text_nodes(fz_xml_down(p), buf, bufsize, &len);
    buf[len] = 0;
}

static int word_utf8_eq(const char* s, const char* u8) {
    size_t n = strlen(u8);
    return n > 0 && !strncmp(s, u8, n);
}

/* Byte length of one 一..十 numeral, or 0. */
static int word_chinese_numeral_bytes(const char* s) {
    static const char* nums[] = {"一", "二", "三", "四", "五", "六", "七", "八", "九", "十", NULL};
    int i;
    for (i = 0; nums[i]; i++) {
        size_t n = strlen(nums[i]);
        if (!strncmp(s, nums[i], n)) return (int)n;
    }
    return 0;
}

static const char* word_skip_leading_space(const char* p) {
    while (p && *p) {
        if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            p++;
            continue;
        }
        /* U+3000 ideographic space */
        if (word_utf8_eq(p, "　")) {
            p += 3;
            continue;
        }
        break;
    }
    return p;
}

/* Width of leading U+0020 / U+3000 that authors use instead of w:ind.
 * Half-width space is half a 汉字; four of them match firstLine=640 twips. */
static float word_leading_space_pt(const char* s, float font_pt) {
    float pt = 0;
    if (!s || font_pt < 1.0f) return 0;
    while (*s) {
        if (*s == ' ') {
            pt += font_pt * 0.5f;
            s++;
            continue;
        }
        if (*s == '\t') {
            pt += font_pt * 2.0f;
            s++;
            continue;
        }
        if (word_utf8_eq(s, "　")) {
            pt += font_pt;
            s += 3;
            continue;
        }
        break;
    }
    return pt;
}

/* True if paragraph has no visible text and no drawing/image (Word often inserts
 * an empty <w:p> at a section break — CSS line-height still paints a blank line).
 * Do not use fz_xml_find_dfs: it walks out of the paragraph into later siblings. */
static int word_xml_has_desc_tag(fz_xml* top, const char* tag) {
    fz_xml* n;
    if (!top || !tag) return 0;
    for (n = fz_xml_down(top); n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, tag)) return 1;
        if (word_xml_has_desc_tag(n, tag)) return 1;
    }
    return 0;
}

/* Stop at the first visible glyph or drawing. Table cells are almost never empty. */
static int word_node_has_visible(fz_xml* n) {
    for (; n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "drawing") || fz_xml_is_tag(n, "pict") || fz_xml_is_tag(n, "object")) return 1;
        if (fz_xml_is_tag(n, "t")) {
            fz_xml* tx = fz_xml_down(n);
            const char* s = tx ? fz_xml_text(tx) : NULL;
            const char* p;
            if (!s) continue;
            p = word_skip_leading_space(s);
            if (p && p[0]) return 1;
            continue;
        }
        if (fz_xml_down(n) && word_node_has_visible(fz_xml_down(n))) return 1;
    }
    return 0;
}

static int word_paragraph_is_visually_empty(fz_xml* p) {
    if (!p) return 1;
    return !word_node_has_visible(fz_xml_down(p));
}

static int word_xml_is_manual_page_break(fz_xml* n) {
    const char* bt;
    if (!n) return 0;
    if (!fz_xml_is_tag(n, "br") && !fz_xml_is_tag(n, "cr")) return 0;
    bt = fz_xml_att_alt(n, "w:type", "type");
    return bt && !strcmp(bt, "page");
}

/* 1 when a manual page break appears before any visible text.
 * lastRenderedPageBreak is Word's last layout, not an author break. */
static int word_tree_leading_page_break(fz_xml* n, int* saw_text) {
    for (; n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "pPr") || fz_xml_is_tag(n, "rPr") || fz_xml_is_tag(n, "bookmarkStart") ||
            fz_xml_is_tag(n, "bookmarkEnd") || fz_xml_is_tag(n, "proofErr") ||
            fz_xml_is_tag(n, "lastRenderedPageBreak"))
            continue;
        if (word_xml_is_manual_page_break(n)) {
            if (!*saw_text) return 1;
            continue;
        }
        if (fz_xml_is_tag(n, "t")) {
            fz_xml* tx = fz_xml_down(n);
            const char* s = tx ? fz_xml_text(tx) : NULL;
            const char* p = s ? word_skip_leading_space(s) : NULL;
            if (p && p[0]) {
                *saw_text = 1;
                return 0;
            }
            continue;
        }
        if (fz_xml_is_tag(n, "drawing") || fz_xml_is_tag(n, "pict") || fz_xml_is_tag(n, "object")) {
            *saw_text = 1;
            return 0;
        }
        if (fz_xml_down(n)) {
            if (word_tree_leading_page_break(fz_xml_down(n), saw_text)) return 1;
            if (*saw_text) return 0;
        }
    }
    return 0;
}

static int word_paragraph_leading_page_break(fz_xml* p) {
    int saw_text = 0;
    if (!p) return 0;
    return word_tree_leading_page_break(fz_xml_down(p), &saw_text);
}

/* OOXML default when w:type is omitted is nextPage. continuous stays on this page. */
static int word_sectpr_starts_new_page(fz_xml* sect) {
    fz_xml* typ;
    const char* v;
    if (!sect) return 0;
    typ = fz_xml_find_down(sect, "type");
    if (!typ) return 1;
    v = fz_xml_att_alt(typ, "w:val", "val");
    if (!v || !v[0] || !strcmp(v, "nextPage") || !strcmp(v, "oddPage") || !strcmp(v, "evenPage")) return 1;
    return 0;
}

static fz_xml* word_paragraph_sectpr(fz_xml* p) {
    fz_xml* ppr;
    if (!p) return NULL;
    ppr = fz_xml_find_down(p, "pPr");
    if (!ppr) return NULL;
    return fz_xml_find_down(ppr, "sectPr");
}

/* Next section's sectPr: a later paragraph's pPr/sectPr, or the body sectPr. */
static fz_xml* word_following_sectpr(fz_xml* p) {
    fz_xml* n;
    if (!p) return NULL;
    for (n = fz_xml_next(p); n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "sectPr")) return n;
        if (fz_xml_is_tag(n, "p")) {
            fz_xml* s = word_paragraph_sectpr(n);
            if (s) return s;
        }
    }
    return NULL;
}

static int word_pt_differ(float a, float b) {
    float d = a - b;
    if (d < 0) d = -d;
    return d > 2.f;
}

/* Paper size of one sectPr. Missing pgMar keeps the caller's margins. */
static int word_sectpr_page_box(fz_xml* sect, float* pw, float* ph, float* mt, float* mr, float* mb, float* ml) {
    fz_xml* n;
    const char* v;
    if (!sect || !pw || !ph) return 0;
    n = fz_xml_find_down(sect, "pgSz");
    if (!n) return 0;
    v = fz_xml_att_alt(n, "w:w", "w");
    if (!v || !v[0]) return 0;
    *pw = word_measure_twips(v) / 20.0f;
    v = fz_xml_att_alt(n, "w:h", "h");
    if (!v || !v[0]) return 0;
    *ph = word_measure_twips(v) / 20.0f;
    n = fz_xml_find_down(sect, "pgMar");
    if (n) {
        v = fz_xml_att_alt(n, "w:top", "top");
        if (v && v[0] && mt) *mt = word_measure_twips(v) / 20.0f;
        v = fz_xml_att_alt(n, "w:right", "right");
        if (v && v[0] && mr) *mr = word_measure_twips(v) / 20.0f;
        v = fz_xml_att_alt(n, "w:bottom", "bottom");
        if (v && v[0] && mb) *mb = word_measure_twips(v) / 20.0f;
        v = fz_xml_att_alt(n, "w:left", "left");
        if (v && v[0] && ml) *ml = word_measure_twips(v) / 20.0f;
    }
    return *pw > 72.f && *ph > 72.f;
}

/* The sectPr on this paragraph describes the section that ENDS here.
 * The following sectPr is the paper for the content after the break. */
static void word_note_following_page_box(fz_xml* p, doc_info* info) {
    fz_xml* next;
    float pw, ph, mt, mr, mb, ml;
    if (!info) return;
    info->next_page_ready = 0;
    next = word_following_sectpr(p);
    if (!next) return;
    mt = info->sect_mt;
    mr = info->sect_mr;
    mb = info->sect_mb;
    ml = info->sect_ml;
    if (!word_sectpr_page_box(next, &pw, &ph, &mt, &mr, &mb, &ml)) return;
    if (!word_pt_differ(pw, info->sect_pw) && !word_pt_differ(ph, info->sect_ph) &&
        !word_pt_differ(mt, info->sect_mt) && !word_pt_differ(mr, info->sect_mr) &&
        !word_pt_differ(mb, info->sect_mb) && !word_pt_differ(ml, info->sect_ml))
        return;
    info->next_pw = pw;
    info->next_ph = ph;
    info->next_mt = mt;
    info->next_mr = mr;
    info->next_mb = mb;
    info->next_ml = ml;
    info->next_page_ready = 1;
}

/* Emit a zero-height marker MuPDF layout turns into a new page size.
 * Returns 1 if pending_page_break was consumed (do not also set page-break on the next tag). */
static void close_word_list(fz_context* ctx, doc_info* info);
static int word_consume_section_page(fz_context* ctx, doc_info* info) {
    float cw, ch;
    if (!info || !info->pending_page_break || !info->next_page_ready) return 0;
    cw = info->next_pw - info->next_ml - info->next_mr;
    ch = info->next_ph - info->next_mt - info->next_mb;
    if (cw < 72.f) cw = 72.f;
    if (ch < 72.f) ch = 72.f;
    close_word_list(ctx, info);
    fz_write_printf(ctx, info->out,
                    "<div id=\"wpage:%.1f:%.1f:%.1f:%.1f:%.1f:%.1f\" "
                    "style=\"page-break-before:always;margin:0;padding:0\"></div>\n",
                    cw, ch, info->next_mt, info->next_mr, info->next_mb, info->next_ml);
    info->page_content_pt = cw;
    info->sect_pw = info->next_pw;
    info->sect_ph = info->next_ph;
    info->sect_mt = info->next_mt;
    info->sect_mr = info->next_mr;
    info->sect_mb = info->next_mb;
    info->sect_ml = info->next_ml;
    info->pending_page_break = 0;
    info->next_page_ready = 0;
    return 1;
}

static int word_infer_text_heading_level(const char* text);

/* "1. 2. 3. 4." is an empty answer list, not an outline heading. */
static int word_plain_is_only_arabic_markers(const char* p) {
    int saw = 0;
    if (!p) return 0;
    while (*p) {
        int d = 0;
        while (*p == ' ' || *p == '\t') p++;
        if (word_utf8_eq(p, "　")) {
            p += 3;
            continue;
        }
        if (!*p) break;
        if (*p < '1' || *p > '9') return 0;
        while (p[d] >= '0' && p[d] <= '9' && d < 3) d++;
        if (d < 1) return 0;
        p += d;
        if (*p == '.' || *p == ')')
            p++;
        else if (word_utf8_eq(p, "、") || word_utf8_eq(p, "．"))
            p += 3;
        else
            return 0;
        saw = 1;
    }
    return saw;
}

/* Consume a run of ASCII digits or 一..十 (including 十二 / 二十). */
static int word_consume_heading_numeral(const char** pp) {
    const char* q = *pp;
    int saw = 0;

    if (!q || !q[0]) return 0;
    if (*q >= '0' && *q <= '9') {
        while (*q >= '0' && *q <= '9') q++;
        *pp = q;
        return 1;
    }
    for (;;) {
        int nlen = word_chinese_numeral_bytes(q);
        if (nlen <= 0) break;
        q += nlen;
        saw = 1;
    }
    if (!saw) return 0;
    *pp = q;
    return 1;
}

/*
 * Structural depth of a heading title, independent of Word's style.
 * 第N章/篇/编 = 1, 第N节 = 2. "1.2" = 2, "1.2.3" = 3.
 * A trailing "1." / "2、" list item is not a section (return 0).
 */
static int word_structural_heading_depth(const char* text) {
    const char* p = word_skip_leading_space(text);
    const char* q;

    if (!p || !p[0]) return 0;
    if (strstr(p, "。") || strstr(p, "；")) return 0;

    if (word_utf8_eq(p, "第")) {
        q = word_skip_leading_space(p + 3);
        if (!word_consume_heading_numeral(&q)) return 0;
        q = word_skip_leading_space(q);
        if (word_utf8_eq(q, "章") || word_utf8_eq(q, "篇") || word_utf8_eq(q, "编") || word_utf8_eq(q, "部") ||
            word_utf8_eq(q, "回"))
            return 1;
        if (word_utf8_eq(q, "节")) return 2;
        return 0;
    }

    if (*p >= '1' && *p <= '9') {
        int comps = 0;
        q = p;
        while (comps < 6 && *q >= '0' && *q <= '9') {
            while (*q >= '0' && *q <= '9') q++;
            comps++;
            if (*q == '.' || word_utf8_eq(q, "．")) {
                const char* r = q + ((*q == '.') ? 1 : 3);
                if (*r >= '0' && *r <= '9') {
                    q = r;
                    continue;
                }
                /* "1.2." / "1.2.1." — the closing dot is part of the section number. */
                if (comps >= 2) q = r;
                break;
            }
            break;
        }
        /* "1.2 标题" / "1.2. 标题" are sections; "1." / "1. 标题" is a list item. */
        if (comps >= 2 &&
            (*q == 0 || *q == ' ' || *q == '\t' || word_utf8_eq(q, "　") || ((unsigned char)*q >= 0x80))) {
            q = word_skip_leading_space(q);
            if (q[0]) return comps;
        }
    }
    return 0;
}

/*
 * Many 公文 Word files never apply Heading 1/标题 1 — outline is plain text:
 * 一、… / （一）… / 1.… / 附件. Map those to h1..h3 for the HTML outline TOC.
 */
static int word_infer_text_heading_level(const char* text) {
    const char* p;
    int nlen;
    int digits;
    int structural;

    p = word_skip_leading_space(text);
    if (!p || !p[0]) return 0;
    if (word_plain_is_only_arabic_markers(p)) return 0;
    structural = word_structural_heading_depth(p);
    if (structural > 0) return structural;

    /* 附件 / 附件： / 附件N */
    if (word_utf8_eq(p, "附件")) {
        const char* r = p + 6;
        if (!r[0] || word_utf8_eq(r, "：") || word_utf8_eq(r, ":") || (*r >= '0' && *r <= '9') ||
            word_chinese_numeral_bytes(r) > 0)
            return 1;
        /* Bare "附件" alone is still a section break. */
        if (word_skip_leading_space(r)[0] == 0) return 1;
        /* "附件xxxx标题" without punctuation — still an attachment heading. */
        return 1;
    }

    /* （一）… fullwidth or halfwidth parens around a Chinese numeral */
    if (word_utf8_eq(p, "（") || *p == '(') {
        const char* q = p + ((*p == '(') ? 1 : 3);
        nlen = word_chinese_numeral_bytes(q);
        if (nlen > 0) {
            q += nlen;
            if (word_utf8_eq(q, "）") || *q == ')') return 2;
        }
        return 0;
    }

    /* 一、二、… or 一. */
    nlen = word_chinese_numeral_bytes(p);
    if (nlen > 0) {
        const char* q = p + nlen;
        if (word_utf8_eq(q, "、") || word_utf8_eq(q, "．") || *q == '.') {
            q += (*q == '.') ? 1 : 3;
            /* Require some title text (avoid stray "一、"). */
            q = word_skip_leading_space(q);
            if (q[0]) return 1;
        }
        return 0;
    }

    /* 1. / 2、 / 10． numbered task lines */
    if (p[0] >= '1' && p[0] <= '9') {
        digits = 0;
        while (p[digits] >= '0' && p[digits] <= '9' && digits < 3) digits++;
        if (digits > 0) {
            const char* q = p + digits;
            if (*q == '.' || word_utf8_eq(q, "、") || word_utf8_eq(q, "．")) {
                q += (*q == '.') ? 1 : 3;
                q = word_skip_leading_space(q);
                /* Skip pure page-ish "1." with no title. */
                if (q[0]) return 3;
            }
        }
    }
    return 0;
}

static int word_utf8_ends_with(const char* s, const char* suffix) {
    size_t sl, su;
    if (!s || !suffix || !suffix[0]) return 0;
    sl = strlen(s);
    su = strlen(suffix);
    return sl >= su && !strcmp(s + sl - su, suffix);
}

static int word_plain_glyph_count(const char* s) {
    int n = 0;
    if (!s) return 0;
    while (*s) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x80) {
            if (c > 32) n++;
            s++;
        } else if ((c & 0xE0) == 0xC0 && s[1]) {
            n++;
            s += 2;
        } else if ((c & 0xF0) == 0xE0 && s[1] && s[2]) {
            n++;
            s += 3;
        } else if ((c & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) {
            n++;
            s += 4;
        } else
            s++;
    }
    return n;
}

static int word_plain_is_blank(const char* plain) {
    const char* p = word_skip_leading_space(plain);
    return !p || !p[0];
}

/*
 * 公文文头 often has no Heading/标题 style — only center + 方正小标宋.
 * Sidebar TOC is HTML outline (h1–h6), not Word's TOC field; promote these
 * to h1 so 关于…的函 / 通知 / 请示 appear as the document root.
 */
static int word_looks_like_official_doc_title(const char* plain, const char* align) {
    const char* p = word_skip_leading_space(plain);
    int glyphs;

    if (!p || !p[0]) return 0;
    /* Require explicit center (公文红头/文件名常见). */
    if (!align || strcmp(align, "center") != 0) return 0;
    glyphs = word_plain_glyph_count(p);
    if (glyphs < 4 || glyphs > 80) return 0;
    /* Body paragraphs that happen to be centered. */
    if (strstr(p, "。") || strstr(p, "；")) return 0;
    if (!(word_utf8_eq(p, "关于") || word_utf8_eq(p, "中共") || word_utf8_eq(p, "印发") || word_utf8_eq(p, "转发") ||
          word_utf8_eq(p, "江西省") || word_utf8_eq(p, "国务院") || word_utf8_eq(p, "人力资源")))
        return 0;
    return word_utf8_ends_with(p, "的函") || word_utf8_ends_with(p, "通知") || word_utf8_ends_with(p, "请示") ||
           word_utf8_ends_with(p, "通报") || word_utf8_ends_with(p, "批复") || word_utf8_ends_with(p, "意见") ||
           word_utf8_ends_with(p, "决定") || word_utf8_ends_with(p, "报告") || word_utf8_ends_with(p, "回复意见") ||
           word_utf8_ends_with(p, "情况说明");
}

/* Word authors often fake-center 红头/文头 with a huge firstLine indent instead of
 * w:jc=center (tuned to Word's page width). That indent is wrong on our HTML
 * page width and reads as "shifted right". Normal 首行缩进 is ~2 汉字
 * (firstLineChars=200 / ~32pt); fake-center is typically ≥3.5 汉字 / ≥48pt.
 * 文号/副标题 also use a large w:ind left (no firstLine) for the same effect. */
static int word_looks_like_roster_line(const char* plain) {
    const char* p = word_skip_leading_space(plain);
    if (!p || !strstr(p, "  ")) return 0;
    if (!strncmp(p, "出席人员：", strlen("出席人员：")) || !strncmp(p, "请假人员：", strlen("请假人员："))) return 1;
    return strstr(p, "处长") || strstr(p, "主任") || strstr(p, "书记") || strstr(p, "委员") || strstr(p, "调研员") ||
           strstr(p, "局长");
}

static int word_looks_like_fake_center_indent(const char* plain, float indent_em, float indent_pt, float left_pt) {
    const char* p = word_skip_leading_space(plain);
    int glyphs;
    int large = (indent_em >= 2.5f) || (indent_pt >= 48.0f) || (left_pt >= 48.0f);

    if (!large || !p || !p[0]) return 0;
    /* Attendee continuations use a real first-line indent. */
    if (strstr(p, "排名不分先后")) return 0;
    if (word_looks_like_roster_line(p)) return 0;
    /* 2. / 4. / 附件 是真左缩进的条目，不是文号那种假居中。 */
    if (word_infer_text_heading_level(p) > 0) return 0;
    /* 2025年  月  日 sits on the right via left indent, not as a centered title. */
    if (strstr(p, "年") && strstr(p, "月")) return 0;
    glyphs = word_plain_glyph_count(p);
    if (glyphs < 2 || glyphs > 40) return 0;
    /* Body sentences — keep real firstLine / left. */
    if (strstr(p, "。") || strstr(p, "；")) return 0;
    /* Salutation 厅各…： is flush-left body, not a fake-centered title. */
    if ((strstr(p, "：") || strstr(p, ":")) && glyphs <= 12) return 0;
    return 1;
}

/* Effective direct run size in points (defined below; used by run metrics). */
static float word_rpr_font_pt(fz_xml* rpr);

/* Scan paragraph runs: max font pt and min character scale (w:w, percent, 100 = none). */
static void word_paragraph_run_metrics(fz_xml* p, float* max_pt_out, int* min_scale_out) {
    fz_xml* n;
    float max_pt = 0;
    int min_scale = 100;

    if (max_pt_out) *max_pt_out = 0;
    if (min_scale_out) *min_scale_out = 100;
    if (!p) return;
    for (n = fz_xml_down(p); n; n = fz_xml_next(n)) {
        fz_xml* rpr;
        float pt;
        fz_xml* w_n;
        const char* wv;
        int scale;
        if (!fz_xml_is_tag(n, "r")) continue;
        rpr = fz_xml_find_down(n, "rPr");
        if (!rpr) continue;
        pt = word_rpr_font_pt(rpr);
        if (pt > max_pt) max_pt = pt;
        w_n = fz_xml_find_down(rpr, "w");
        wv = w_n ? fz_xml_att_alt(w_n, "w:val", "val") : NULL;
        if (wv && wv[0]) {
            scale = fz_atoi(wv);
            if (scale > 0 && scale < min_scale) min_scale = scale;
        }
    }
    if (max_pt_out) *max_pt_out = max_pt;
    if (min_scale_out) *min_scale_out = min_scale;
}

/* One size shared by every text run (including inside w:hyperlink). 0 if mixed or absent.
 * Callers put that size on the paragraph so runs do not each emit a font-size span. */
static float word_paragraph_uniform_run_pt(fz_xml* p) {
    float got = 0;
    fz_xml* n;

    if (!p) return 0;
    for (n = fz_xml_down(p); n; n = fz_xml_next(n)) {
        fz_xml* c;
        if (fz_xml_is_tag(n, "hyperlink") || fz_xml_is_tag(n, "ins") || fz_xml_is_tag(n, "smartTag") ||
            fz_xml_is_tag(n, "sdt") || fz_xml_is_tag(n, "sdtContent")) {
            for (c = fz_xml_down(n); c; c = fz_xml_next(c)) {
                float pt;
                if (!fz_xml_is_tag(c, "r")) continue;
                pt = word_rpr_font_pt(fz_xml_find_down(c, "rPr"));
                if (pt < 0.5f) continue;
                if (got < 0.5f)
                    got = pt;
                else if (pt > got + 0.6f || pt < got - 0.6f)
                    return 0;
            }
            continue;
        }
        if (fz_xml_is_tag(n, "r")) {
            float pt = word_rpr_font_pt(fz_xml_find_down(n, "rPr"));
            if (pt < 0.5f) continue;
            if (got < 0.5f)
                got = pt;
            else if (pt > got + 0.6f || pt < got - 0.6f)
                return 0;
        }
    }
    return got;
}

/* 公文红头: oversized agency line, often jc=right + w:w condensed so one line fills
 * the page. Without character scale we wrap; treat as centered banner and fit size. */
static int word_looks_like_hongtou_banner(const char* plain, const char* align, float max_run_pt, int min_scale) {
    const char* p = word_skip_leading_space(plain);
    int glyphs;
    int right = align && !strcmp(align, "right");
    int condensed = min_scale > 0 && min_scale < 90;

    if (!p || !p[0]) return 0;
    if (max_run_pt < 36.0f) return 0;
    if (!right && !condensed) return 0;
    glyphs = word_plain_glyph_count(p);
    if (glyphs < 4 || glyphs > 24) return 0;
    if (strstr(p, "。") || strstr(p, "；") || strstr(p, "：") || strstr(p, ":")) return 0;
    return word_utf8_ends_with(p, "厅") || word_utf8_ends_with(p, "局") || word_utf8_ends_with(p, "委") ||
           word_utf8_ends_with(p, "办") || word_utf8_ends_with(p, "府") || word_utf8_ends_with(p, "院") ||
           word_utf8_ends_with(p, "部") || strstr(p, "人力资源") != NULL || strstr(p, "人民政府") != NULL;
}

static void drop_word_styles(fz_context* ctx, doc_info* info) {
    int i;

    for (i = 0; i < info->style_len; i++) fz_free(ctx, info->style_ids[i]);
    fz_free(ctx, info->style_ids);
    fz_free(ctx, info->style_levels);
    info->style_ids = NULL;
    info->style_levels = NULL;
    info->style_len = 0;
    info->style_cap = 0;
    for (i = 0; i < info->fact_n; i++) fz_free(ctx, info->fact_ids[i]);
    fz_free(ctx, info->fact_ids);
    fz_free(ctx, info->fact_toc);
    fz_free(ctx, info->fact_numid);
    fz_free(ctx, info->fact_ilvl);
    info->fact_ids = NULL;
    info->fact_toc = NULL;
    info->fact_numid = NULL;
    info->fact_ilvl = NULL;
    info->fact_n = 0;
    info->fact_cap = 0;
    fz_drop_xml(ctx, info->styles_xml);
    info->styles_xml = NULL;
    fz_drop_xml(ctx, info->numbering_xml);
    info->numbering_xml = NULL;
    fz_free(ctx, info->num_ids);
    fz_free(ctx, info->num_abs_ids);
    fz_free(ctx, info->num_counts);
    info->num_ids = NULL;
    info->num_abs_ids = NULL;
    info->num_counts = NULL;
    info->num_n = 0;
    info->num_cap = 0;
    fz_free(ctx, info->style_tab);
    info->style_tab = NULL;
    info->style_tab_cap = 0;
    info->style_tab_n = 0;
    fz_free(ctx, info->abs_tab);
    fz_free(ctx, info->nid_tab);
    info->abs_tab = NULL;
    info->nid_tab = NULL;
    info->abs_tab_cap = 0;
    info->nid_tab_cap = 0;
    info->pending_ptoc_bm = NULL;
    info->pending_ptoc_extra = NULL;
    for (i = 0; i < info->ptoc_n; i++) {
        fz_free(ctx, info->ptoc_anchor[i]);
        fz_free(ctx, info->ptoc_title[i]);
    }
    fz_free(ctx, info->ptoc_anchor);
    fz_free(ctx, info->ptoc_title);
    fz_free(ctx, info->ptoc_level);
    info->ptoc_anchor = NULL;
    info->ptoc_title = NULL;
    info->ptoc_level = NULL;
    info->ptoc_n = 0;
    info->ptoc_cap = 0;
    fz_free(ctx, info->theme_minor_ea);
    fz_free(ctx, info->theme_major_ea);
    fz_free(ctx, info->theme_minor_latin);
    fz_free(ctx, info->doc_default_ea);
    fz_free(ctx, info->default_pstyle);
    info->theme_minor_ea = NULL;
    info->theme_major_ea = NULL;
    info->theme_minor_latin = NULL;
    info->doc_default_ea = NULL;
    info->default_pstyle = NULL;
    info->doc_body_font_pt = 0;
    info->run_default_font_pt = 0;
    info->run_default_ea[0] = 0;
    info->run_default_latin[0] = 0;
}

static char* make_absolute_path(fz_context* ctx, const char* abs, const char* rel);
static fz_xml* try_parse_xml_archive_entry(fz_context* ctx, fz_archive* arch, const char* filename, int preserve_white);

/* Word sectPr page box (twips→pt). Defaults ≈ A4 with 公文 margins (1"/1.25"). */
static void word_default_page_box(float* mt, float* mr, float* mb, float* ml, float* pw, float* ph) {
    *mt = 72.f;
    *mb = 72.f;
    *ml = 90.f;
    *mr = 90.f;
    *pw = 595.3f;
    *ph = 841.9f;
}

static void word_load_page_box(fz_context* ctx, fz_archive* arch, const char* doc_file, float* mt, float* mr, float* mb,
                               float* ml, float* pw, float* ph) {
    fz_xml* xml = NULL;
    fz_xml* n;
    const char* v;

    word_default_page_box(mt, mr, mb, ml, pw, ph);
    if (!arch || !doc_file || !doc_file[0]) return;

    fz_var(xml);
    fz_try(ctx) {
        xml = try_parse_xml_archive_entry(ctx, arch, doc_file, 0);
        if (xml) {
            n = fz_xml_find_dfs(xml, "pgSz", NULL, NULL);
            if (n) {
                v = fz_xml_att_alt(n, "w:w", "w");
                if (v && v[0]) *pw = word_measure_twips(v) / 20.0f;
                v = fz_xml_att_alt(n, "w:h", "h");
                if (v && v[0]) *ph = word_measure_twips(v) / 20.0f;
            }
            n = fz_xml_find_dfs(xml, "pgMar", NULL, NULL);
            if (n) {
                v = fz_xml_att_alt(n, "w:top", "top");
                if (v && v[0]) *mt = word_measure_twips(v) / 20.0f;
                v = fz_xml_att_alt(n, "w:right", "right");
                if (v && v[0]) *mr = word_measure_twips(v) / 20.0f;
                v = fz_xml_att_alt(n, "w:bottom", "bottom");
                if (v && v[0]) *mb = word_measure_twips(v) / 20.0f;
                v = fz_xml_att_alt(n, "w:left", "left");
                if (v && v[0]) *ml = word_measure_twips(v) / 20.0f;
            }
        }
    }
    fz_always(ctx) {
        fz_drop_xml(ctx, xml);
    }
    fz_catch(ctx) {
        /* Keep defaults — margins are best-effort for wrap fidelity. */
        fz_ignore_error(ctx);
    }
}

/* Word stores docGrid/@w:charSpace as (extraTwips * 4096 / 20). 公文 "每行28字"
 * is about -849, i.e. -0.21pt per character, so a 16pt glyph advances ~15.8pt. */
static float word_doc_grid_track_pt(fz_context* ctx, fz_archive* arch, const char* doc_file) {
    fz_xml* xml = NULL;
    fz_xml* n;
    const char* v;
    float track = 0;

    if (!arch || !doc_file || !doc_file[0]) return 0;
    fz_var(xml);
    fz_try(ctx) {
        xml = try_parse_xml_archive_entry(ctx, arch, doc_file, 0);
        n = xml ? fz_xml_find_dfs(xml, "docGrid", NULL, NULL) : NULL;
        v = n ? fz_xml_att_alt(n, "w:charSpace", "charSpace") : NULL;
        if (v && v[0]) track = fz_strtof(v, NULL) / 4096.0f;
    }
    fz_always(ctx) {
        fz_drop_xml(ctx, xml);
    }
    fz_catch(ctx) {
        fz_ignore_error(ctx);
    }
    if (track > 2.0f || track < -2.0f) return 0;
    return track;
}

/* docGrid linePitch is twips. type=lines / linesAndChars is the Word line grid. */
static float word_doc_grid_line_pitch_pt(fz_context* ctx, fz_archive* arch, const char* doc_file) {
    fz_xml* xml = NULL;
    fz_xml* n;
    const char* type;
    const char* v;
    float pitch = 0;

    if (!arch || !doc_file || !doc_file[0]) return 0;
    fz_var(xml);
    fz_try(ctx) {
        xml = try_parse_xml_archive_entry(ctx, arch, doc_file, 0);
        n = xml ? fz_xml_find_dfs(xml, "docGrid", NULL, NULL) : NULL;
        type = n ? fz_xml_att_alt(n, "w:type", "type") : NULL;
        v = n ? fz_xml_att_alt(n, "w:linePitch", "linePitch") : NULL;
        if (v && v[0] && type && (!strcmp(type, "lines") || !strcmp(type, "linesAndChars")))
            pitch = word_measure_twips(v) / 20.0f;
    }
    fz_always(ctx) {
        fz_drop_xml(ctx, xml);
    }
    fz_catch(ctx) {
        fz_ignore_error(ctx);
    }
    if (pitch < 6.0f || pitch > 48.0f) return 0;
    return pitch;
}

/* Word single spacing snaps up to the document line grid, then multiplies.
 * 宋体/仿宋 single spacing is the font line box (~1.14em), so 14pt already
 * exceeds a 15.6pt grid and occupies two lines. */
static float word_grid_line_height_pt(float font_pt, float mult, float pitch_pt, int cjk) {
    float single;
    float natural;
    if (pitch_pt < 0.5f || font_pt < 0.5f) return 0;
    if (mult < 0.05f) mult = 1.0f;
    natural = cjk ? font_pt * (292.0f / 256.0f) : font_pt;
    single = pitch_pt;
    while (single + 0.05f < natural) single += pitch_pt;
    return single * mult;
}

static int word_face_is_cjk(const char* name) {
    const unsigned char* p;
    if (!name || !name[0]) return 0;
    for (p = (const unsigned char*)name; *p; p++) {
        if (*p >= 0x80) return 1;
    }
    if (!strcmp(name, "FangSong") || !strcmp(name, "FangSong_GB2312") || !strcmp(name, "STFangsong")) return 1;
    if (!strcmp(name, "SimSun") || !strcmp(name, "NSimSun") || !strcmp(name, "SimHei") || !strcmp(name, "KaiTi"))
        return 1;
    if (!strcmp(name, "Microsoft YaHei") || !strcmp(name, "DengXian") || !strcmp(name, "STSong") ||
        !strcmp(name, "STKaiti") || !strcmp(name, "STZhongsong"))
        return 1;
    return 0;
}

/* Language placeholders Word writes when the real face comes from the theme. */
static int word_font_is_lang_placeholder(const char* name) {
    if (!name || !name[0]) return 1;
    if (!strcmp(name, "zh-CN") || !strcmp(name, "zh-TW") || !strcmp(name, "zh-HK")) return 1;
    if (!strcmp(name, "ja-JP") || !strcmp(name, "ko-KR")) return 1;
    return 0;
}

/* Extra Windows face names to try when CSS resolves the Word eastAsia name. */
static const char* word_font_win_alias(const char* name) {
    if (!name) return NULL;
    if (!strcmp(name, "仿宋") || !strcmp(name, "仿宋_GB2312")) return "FangSong";
    if (!strcmp(name, "楷体") || !strcmp(name, "楷体_GB2312")) return "KaiTi";
    if (!strcmp(name, "黑体") || !strcmp(name, "黑体_GB2312")) return "SimHei";
    if (!strcmp(name, "宋体") || !strcmp(name, "宋体_GB2312") || !strcmp(name, "新宋体")) return "SimSun";
    if (!strcmp(name, "华文中宋")) return "STZhongsong";
    if (!strcmp(name, "华文仿宋")) return "STFangsong";
    if (!strcmp(name, "华文楷体")) return "STKaiti";
    if (!strcmp(name, "微软雅黑")) return "Microsoft YaHei";
    if (!strcmp(name, "小标宋") || !strcmp(name, "方正小标宋简体") || !strcmp(name, "方正小标宋") ||
        !strcmp(name, "创艺简标宋"))
        return "FZXiaoBiaoSong-B05S";
    if (!strcmp(name, "方正黑体简体")) return "FZHei-B01S";
    if (!strcmp(name, "方正楷体简体")) return "FZKai-Z03S";
    if (!strcmp(name, "方正仿宋简体")) return "FZFangSong-Z02S";
    return NULL;
}

/* Same Windows face, including 宋体/SimSun and 微软雅黑/Microsoft YaHei. */
static int word_face_eq(const char* a, const char* b) {
    const char* aa;
    const char* bb;

    if (word_font_is_lang_placeholder(a)) a = NULL;
    if (word_font_is_lang_placeholder(b)) b = NULL;
    if (!a || !a[0]) return !b || !b[0];
    if (!b || !b[0]) return 0;
    if (!strcmp(a, b)) return 1;
    if ((!strcmp(a, "微软雅黑") && !strcmp(b, "Microsoft YaHei")) ||
        (!strcmp(b, "微软雅黑") && !strcmp(a, "Microsoft YaHei")))
        return 1;
    aa = word_font_win_alias(a);
    bb = word_font_win_alias(b);
    if (aa && bb && !strcmp(aa, bb)) return 1;
    if (aa && !strcmp(aa, b)) return 1;
    if (bb && !strcmp(bb, a)) return 1;
    return 0;
}

/* Body CSS is 宋体 / Times. A paragraph emits its own family only when it differs.
 * After run defaults are filled in, a matching run does not need another span. */
static int word_run_font_matches_para(doc_info* info, const char* east, const char* latin) {
    const char* ie = (info && info->run_default_ea[0]) ? info->run_default_ea : "宋体";
    const char* il = (info && info->run_default_latin[0]) ? info->run_default_latin : "Times New Roman";

    if (east && !word_face_eq(east, ie)) return 0;
    if (latin && !word_face_eq(latin, il) && !word_face_eq(latin, ie)) return 0;
    return 1;
}

static int word_para_font_on_tag(doc_info* info) {
    if (!info) return 0;
    /* East Asia is listed first in font-family, so it paints Latin too.
     * Calibri-vs-Times on an otherwise 宋体 paragraph does not change glyphs
     * and must not stamp a style onto every paragraph. */
    if (info->run_default_ea[0] && !word_face_eq(info->run_default_ea, "宋体")) return 1;
    if ((!info->run_default_ea[0] || word_face_eq(info->run_default_ea, info->run_default_latin)) &&
        info->run_default_latin[0] && !word_face_eq(info->run_default_latin, "Times New Roman") &&
        !word_face_eq(info->run_default_latin, "宋体"))
        return 1;
    return 0;
}

static void word_write_css_font_name(fz_context* ctx, fz_output* out, const char* name) {
    const char* p;
    if (!name || !name[0]) return;
    fz_write_byte(ctx, out, '"');
    for (p = name; *p; p++) {
        if (*p == '"' || *p == '\\') fz_write_byte(ctx, out, '\\');
        fz_write_byte(ctx, out, (unsigned char)*p);
    }
    fz_write_byte(ctx, out, '"');
}

/* Emit font-family list: primary Word face + Windows alias + latin + serif. */
static int word_emit_font_family_css(fz_context* ctx, doc_info* info, fz_output* out, const char* east,
                                     const char* latin) {
    const char* alias;
    int wrote = 0;

    if (word_font_is_lang_placeholder(east)) east = NULL;
    /* Use the canonical family so Windows can resolve its Regular/Bold faces. */
    if (east && !strcmp(east, "微软雅黑")) east = "Microsoft YaHei";
    if (!east && info) east = info->doc_default_ea ? info->doc_default_ea : info->theme_minor_ea;
    if (!latin && info) latin = info->theme_minor_latin;
    if (!east && !latin) return 0;

    fz_write_string(ctx, out, "font-family:");
    if (east) {
        word_write_css_font_name(ctx, out, east);
        wrote = 1;
        alias = word_font_win_alias(east);
        if (alias && strcmp(alias, east) != 0) {
            fz_write_byte(ctx, out, ',');
            word_write_css_font_name(ctx, out, alias);
            /* Founder small-标宋 often installs as …B05 without S. */
            if (!strcmp(alias, "FZXiaoBiaoSong-B05S")) {
                fz_write_byte(ctx, out, ',');
                word_write_css_font_name(ctx, out, "FZXiaoBiaoSong-B05");
                /* Founder 小标宋 is rarely installed; 华文中宋 is the usual Windows stand-in. */
                fz_write_byte(ctx, out, ',');
                word_write_css_font_name(ctx, out, "STZhongsong");
                fz_write_byte(ctx, out, ',');
                word_write_css_font_name(ctx, out, "华文中宋");
            }
            if (!strcmp(alias, "FangSong")) {
                fz_write_byte(ctx, out, ',');
                word_write_css_font_name(ctx, out, "FangSong_GB2312");
                fz_write_byte(ctx, out, ',');
                word_write_css_font_name(ctx, out, "STFangsong");
                fz_write_byte(ctx, out, ',');
                word_write_css_font_name(ctx, out, "华文仿宋");
            }
            if (!strcmp(alias, "KaiTi")) {
                fz_write_byte(ctx, out, ',');
                word_write_css_font_name(ctx, out, "KaiTi_GB2312");
            }
        }
    }
    if (latin && (!east || strcmp(latin, east) != 0)) {
        if (wrote) fz_write_byte(ctx, out, ',');
        word_write_css_font_name(ctx, out, latin);
        wrote = 1;
    }
    if (wrote) fz_write_string(ctx, out, ",serif");
    return wrote;
}

static void word_strdup_att(fz_context* ctx, char** dst, fz_xml* node, const char* a1, const char* a2) {
    const char* v = fz_xml_att_alt(node, a1, a2);
    if (!v || !v[0] || word_font_is_lang_placeholder(v)) return;
    fz_free(ctx, *dst);
    *dst = fz_strdup(ctx, v);
}

static void load_word_theme_fonts(fz_context* ctx, fz_archive* arch, doc_info* info) {
    fz_xml* xml = NULL;
    fz_xml* minor;
    fz_xml* major;
    fz_xml* n;

    fz_var(xml);
    if (!info || info->theme_minor_ea || info->theme_major_ea) return;
    fz_try(ctx) {
        xml = try_parse_xml_archive_entry(ctx, arch, "word/theme/theme1.xml", 0);
        if (!xml) break;

        minor = fz_xml_find_dfs(xml, "minorFont", NULL, NULL);
        if (minor) {
            for (n = fz_xml_down(minor); n; n = fz_xml_next(n)) {
                if (fz_xml_is_tag(n, "ea") && !info->theme_minor_ea)
                    word_strdup_att(ctx, &info->theme_minor_ea, n, "typeface", "typeface");
                else if (fz_xml_is_tag(n, "latin") && !info->theme_minor_latin)
                    word_strdup_att(ctx, &info->theme_minor_latin, n, "typeface", "typeface");
                else if (fz_xml_is_tag(n, "font")) {
                    const char* script = fz_xml_att(n, "script");
                    if (script && !strcmp(script, "Hans") && !info->theme_minor_ea)
                        word_strdup_att(ctx, &info->theme_minor_ea, n, "typeface", "typeface");
                }
            }
        }
        major = fz_xml_find_dfs(xml, "majorFont", NULL, NULL);
        if (major) {
            for (n = fz_xml_down(major); n; n = fz_xml_next(n)) {
                if (fz_xml_is_tag(n, "ea") && !info->theme_major_ea)
                    word_strdup_att(ctx, &info->theme_major_ea, n, "typeface", "typeface");
                else if (fz_xml_is_tag(n, "font")) {
                    const char* script = fz_xml_att(n, "script");
                    if (script && !strcmp(script, "Hans") && !info->theme_major_ea)
                        word_strdup_att(ctx, &info->theme_major_ea, n, "typeface", "typeface");
                }
            }
        }
    }
    fz_always(ctx) fz_drop_xml(ctx, xml);
    fz_catch(ctx) fz_ignore_error(ctx);
}

static unsigned word_style_hash(const char* s) {
    unsigned h = 5381;
    if (!s) return h;
    while (*s) h = ((h << 5) + h) + (unsigned char)*s++;
    return h;
}

/* styleId → style element. ids point into styles.xml, which outlives the table. */
static word_style_slot* word_style_index_add(fz_context* ctx, doc_info* info, const char* sid, fz_xml* node) {
    unsigned mask, h;
    int i;
    if (!info || !sid || !sid[0] || !node) return NULL;
    if (!info->style_tab_cap || info->style_tab_n * 2 >= info->style_tab_cap) {
        int ncap = info->style_tab_cap ? info->style_tab_cap * 2 : 128;
        word_style_slot* neu = fz_calloc(ctx, ncap, sizeof *neu);
        for (i = 0; i < info->style_tab_cap; i++) {
            unsigned hh;
            if (!info->style_tab[i].id) continue;
            hh = word_style_hash(info->style_tab[i].id) & (unsigned)(ncap - 1);
            while (neu[hh].id) hh = (hh + 1) & (unsigned)(ncap - 1);
            neu[hh] = info->style_tab[i];
        }
        fz_free(ctx, info->style_tab);
        info->style_tab = neu;
        info->style_tab_cap = ncap;
    }
    mask = (unsigned)info->style_tab_cap - 1;
    h = word_style_hash(sid) & mask;
    while (info->style_tab[h].id) {
        if (!strcmp(info->style_tab[h].id, sid)) return &info->style_tab[h];
        h = (h + 1) & mask;
    }
    info->style_tab[h].id = sid;
    info->style_tab[h].node = node;
    info->style_tab_n++;
    return &info->style_tab[h];
}

static word_style_slot* word_style_slot_for(doc_info* info, const char* style_id) {
    unsigned mask, h;
    if (!info || !info->style_tab || !style_id || !style_id[0]) return NULL;
    mask = (unsigned)info->style_tab_cap - 1;
    h = word_style_hash(style_id) & mask;
    while (info->style_tab[h].id) {
        if (!strcmp(info->style_tab[h].id, style_id)) return &info->style_tab[h];
        h = (h + 1) & mask;
    }
    return NULL;
}

static fz_xml* word_style_node(doc_info* info, const char* style_id) {
    word_style_slot* slot = word_style_slot_for(info, style_id);
    return slot ? slot->node : NULL;
}

/* Load word/styles.xml so numeric styleIds (2,3,4…) map to heading levels. */
static void load_word_styles(fz_context* ctx, fz_archive* arch, doc_info* info, const char* doc_file) {
    char* styles_path = NULL;
    fz_xml* xml = NULL;
    fz_xml* style;

    fz_var(styles_path);
    fz_var(xml);

    if (!info || info->styles_xml) return; /* already loaded (e.g. CSS pre-pass) */

    fz_try(ctx) {
        styles_path = make_absolute_path(ctx, doc_file ? doc_file : "word/document.xml", "styles.xml");
        xml = try_parse_xml_archive_entry(ctx, arch, styles_path, 0);
        if (!xml) xml = try_parse_xml_archive_entry(ctx, arch, "word/styles.xml", 0);
        if (!xml) break;

        /* Keep styles.xml for table border resolution (tblStyle → tblBorders). */
        info->styles_xml = xml;
        xml = NULL;

        {
            fz_xml* styles_root = fz_xml_find_dfs(info->styles_xml, "styles", NULL, NULL);
            fz_xml* child = fz_xml_down(styles_root ? styles_root : info->styles_xml);
            for (; child; child = fz_xml_next(child)) {
                const char* sid;
                const char* name = NULL;
                int level = 0;
                fz_xml* name_n;
                fz_xml* ppr;
                fz_xml* ol;

                if (fz_xml_is_tag(child, "docDefaults")) {
                    fz_xml* rpr_def = fz_xml_find_down(child, "rPrDefault");
                    fz_xml* rpr = rpr_def ? fz_xml_find_down(rpr_def, "rPr") : NULL;
                    fz_xml* rfonts = rpr ? fz_xml_find_down(rpr, "rFonts") : NULL;
                    if (rfonts && !info->doc_default_ea) {
                        const char* ea = fz_xml_att_alt(rfonts, "w:eastAsia", "eastAsia");
                        if (word_font_is_lang_placeholder(ea)) ea = NULL;
                        if (!ea) {
                            const char* th = fz_xml_att_alt(rfonts, "w:eastAsiaTheme", "eastAsiaTheme");
                            if (th && !strncmp(th, "major", 5))
                                ea = info->theme_major_ea;
                            else
                                ea = info->theme_minor_ea;
                        }
                        if (ea) info->doc_default_ea = fz_strdup(ctx, ea);
                    }
                    continue;
                }

                if (!fz_xml_is_tag(child, "style")) continue;
                style = child;
                sid = fz_xml_att_alt(style, "w:styleId", "styleId");
                {
                    word_style_slot* added = word_style_index_add(ctx, info, sid, style);
                    name_n = fz_xml_find_down(style, "name");
                    if (name_n) name = fz_xml_att_alt(name_n, "w:val", "val");
                    level = word_style_name_heading_level(name);
                    ppr = fz_xml_find_down(style, "pPr");
                    ol = ppr ? fz_xml_find_down(ppr, "outlineLvl") : NULL;
                    if (ol) {
                        const char* v = fz_xml_att_alt(ol, "w:val", "val");
                        int lvl = v ? fz_atoi(v) : -1;
                        if (lvl >= 0 && lvl <= 5) {
                            int from_ol = lvl + 1;
                            if (level == 0) level = from_ol;
                        }
                    }
                    if (added) added->heading = level;
                    if (level > 0) word_styles_set(ctx, info, sid, level);
                }
                {
                    const char* stype = fz_xml_att_alt(style, "w:type", "type");
                    const char* def = fz_xml_att_alt(style, "w:default", "default");
                    if (stype && !strcmp(stype, "paragraph") && def && !strcmp(def, "1") && sid &&
                        !info->default_pstyle)
                        info->default_pstyle = fz_strdup(ctx, sid);
                }
            }
        }
        /* Fallback: style named Normal / 正文. */
        if (!info->default_pstyle && info->styles_xml) {
            fz_xml* st = fz_xml_find_dfs(info->styles_xml, "style", NULL, NULL);
            while (st) {
                const char* stype = fz_xml_att_alt(st, "w:type", "type");
                fz_xml* name_n = fz_xml_find_down(st, "name");
                const char* nm = name_n ? fz_xml_att_alt(name_n, "w:val", "val") : NULL;
                const char* sid2 = fz_xml_att_alt(st, "w:styleId", "styleId");
                if (stype && !strcmp(stype, "paragraph") && sid2 && nm &&
                    (!ascii_strcasecmp(nm, "Normal") || !strcmp(nm, "正文"))) {
                    info->default_pstyle = fz_strdup(ctx, sid2);
                    break;
                }
                st = fz_xml_find_next_dfs(st, "style", NULL, NULL);
            }
        }
    }
    fz_always(ctx) {
        fz_drop_xml(ctx, xml);
        fz_free(ctx, styles_path);
    }
    fz_catch(ctx) {
        /* Styles are optional; body still converts without outline map. */
        fz_ignore_error(ctx);
    }
}

#define WORD_NUM_ILVL_MAX 9

static void load_word_numbering(fz_context* ctx, fz_archive* arch, doc_info* info, const char* doc_file) {
    char* path = NULL;
    fz_xml* xml = NULL;

    fz_var(path);
    fz_var(xml);

    if (!info) return;
    if (info->numbering_xml) return;
    fz_try(ctx) {
        path = make_absolute_path(ctx, doc_file ? doc_file : "word/document.xml", "numbering.xml");
        xml = try_parse_xml_archive_entry(ctx, arch, path, 0);
        if (!xml) xml = try_parse_xml_archive_entry(ctx, arch, "word/numbering.xml", 0);
        if (!xml) break;
        info->numbering_xml = xml;
        xml = NULL;
        word_numbering_build(ctx, info);
    }
    fz_always(ctx) {
        fz_drop_xml(ctx, xml);
        fz_free(ctx, path);
    }
    fz_catch(ctx) {
        /* numbering.xml is optional. */
        fz_ignore_error(ctx);
    }
}

static unsigned word_id_hash(int id) {
    return (unsigned)id * 2654435761u;
}

static int word_pow2_cap(int n) {
    int c = 16;
    if (n < 1) n = 1;
    while (c < n * 2) c *= 2;
    return c;
}

static void word_numbering_count(fz_xml* n, int* nabs, int* nnid) {
    for (; n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "abstractNum")) {
            (*nabs)++;
            continue;
        }
        if (fz_xml_is_tag(n, "num")) {
            (*nnid)++;
            continue;
        }
        if (fz_xml_down(n)) word_numbering_count(fz_xml_down(n), nabs, nnid);
    }
}

static word_abs_slot* word_abs_insert(doc_info* info, int id) {
    unsigned mask, h;
    if (!info->abs_tab || info->abs_tab_cap <= 0) return NULL;
    mask = (unsigned)info->abs_tab_cap - 1;
    h = word_id_hash(id) & mask;
    while (info->abs_tab[h].used) {
        if (info->abs_tab[h].id == id) return &info->abs_tab[h];
        h = (h + 1) & mask;
    }
    info->abs_tab[h].used = 1;
    info->abs_tab[h].id = id;
    return &info->abs_tab[h];
}

static word_nid_slot* word_nid_insert(doc_info* info, int id) {
    unsigned mask, h;
    if (!info->nid_tab || info->nid_tab_cap <= 0) return NULL;
    mask = (unsigned)info->nid_tab_cap - 1;
    h = word_id_hash(id) & mask;
    while (info->nid_tab[h].used) {
        if (info->nid_tab[h].id == id) return &info->nid_tab[h];
        h = (h + 1) & mask;
    }
    info->nid_tab[h].used = 1;
    info->nid_tab[h].id = id;
    info->nid_tab[h].abs_id = -1;
    return &info->nid_tab[h];
}

static void word_numbering_fill(doc_info* info, fz_xml* n) {
    for (; n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "abstractNum")) {
            const char* id = fz_xml_att_alt(n, "w:abstractNumId", "abstractNumId");
            word_abs_slot* slot = id ? word_abs_insert(info, fz_atoi(id)) : NULL;
            fz_xml* c;
            if (slot) {
                for (c = fz_xml_down(n); c; c = fz_xml_next(c)) {
                    const char* lv;
                    int il;
                    if (!fz_xml_is_tag(c, "lvl")) continue;
                    lv = fz_xml_att_alt(c, "w:ilvl", "ilvl");
                    il = lv ? fz_atoi(lv) : -1;
                    if (il >= 0 && il < 9) slot->lvl[il] = c;
                }
            }
            continue;
        }
        if (fz_xml_is_tag(n, "num")) {
            const char* id = fz_xml_att_alt(n, "w:numId", "numId");
            word_nid_slot* slot = id ? word_nid_insert(info, fz_atoi(id)) : NULL;
            if (slot) {
                fz_xml* abs = fz_xml_find_down(n, "abstractNumId");
                const char* av = abs ? fz_xml_att_alt(abs, "w:val", "val") : NULL;
                if (av) slot->abs_id = fz_atoi(av);
            }
            continue;
        }
        if (fz_xml_down(n)) word_numbering_fill(info, fz_xml_down(n));
    }
}

/* One pass over numbering.xml. Later list markers are hash lookups, not a full scan. */
static void word_numbering_build(fz_context* ctx, doc_info* info) {
    int nabs = 0, nnid = 0;
    fz_xml* root;
    if (!info || info->abs_tab || !info->numbering_xml) return;
    root = info->numbering_xml;
    if (!fz_xml_is_tag(root, "numbering")) {
        fz_xml* n = fz_xml_find_down(root, "numbering");
        if (n) root = n;
    }
    word_numbering_count(fz_xml_down(root), &nabs, &nnid);
    if (nabs < 1 && nnid < 1) return;
    info->abs_tab_cap = word_pow2_cap(nabs);
    info->nid_tab_cap = word_pow2_cap(nnid);
    info->abs_tab = fz_calloc(ctx, info->abs_tab_cap, sizeof *info->abs_tab);
    info->nid_tab = fz_calloc(ctx, info->nid_tab_cap, sizeof *info->nid_tab);
    word_numbering_fill(info, fz_xml_down(root));
}

static int word_num_find_abs_id(doc_info* info, int num_id) {
    unsigned mask, h;
    fz_xml* n;
    if (!info || !info->numbering_xml || num_id <= 0) return -1;
    if (info->nid_tab) {
        mask = (unsigned)info->nid_tab_cap - 1;
        h = word_id_hash(num_id) & mask;
        while (info->nid_tab[h].used) {
            if (info->nid_tab[h].id == num_id) return info->nid_tab[h].abs_id;
            h = (h + 1) & mask;
        }
        return -1;
    }
    n = fz_xml_find_dfs(info->numbering_xml, "num", NULL, NULL);
    while (n) {
        const char* id = fz_xml_att_alt(n, "w:numId", "numId");
        if (id && fz_atoi(id) == num_id) {
            fz_xml* abs = fz_xml_find_down(n, "abstractNumId");
            const char* av = abs ? fz_xml_att_alt(abs, "w:val", "val") : NULL;
            if (av) return fz_atoi(av);
            return -1;
        }
        n = fz_xml_find_next_dfs(n, "num", NULL, NULL);
    }
    return -1;
}

static int word_num_ensure_slot(fz_context* ctx, doc_info* info, int num_id) {
    int i;
    int abs_id;

    if (!info || num_id <= 0) return -1;
    for (i = 0; i < info->num_n; i++) {
        if (info->num_ids[i] == num_id) return i;
    }
    abs_id = word_num_find_abs_id(info, num_id);
    if (abs_id < 0) return -1;
    if (info->num_n >= info->num_cap) {
        int ncap = info->num_cap ? info->num_cap * 2 : 16;
        info->num_ids = fz_realloc_array(ctx, info->num_ids, ncap, int);
        info->num_abs_ids = fz_realloc_array(ctx, info->num_abs_ids, ncap, int);
        info->num_counts = fz_realloc_array(ctx, info->num_counts, ncap * WORD_NUM_ILVL_MAX, int);
        info->num_cap = ncap;
    }
    i = info->num_n++;
    info->num_ids[i] = num_id;
    info->num_abs_ids[i] = abs_id;
    memset(info->num_counts + i * WORD_NUM_ILVL_MAX, 0, WORD_NUM_ILVL_MAX * sizeof(int));
    return i;
}

static fz_xml* word_find_abstract_lvl(doc_info* info, int abs_id, int ilvl) {
    fz_xml* abs;
    fz_xml* n;
    unsigned mask, h;

    if (!info || !info->numbering_xml || abs_id < 0 || ilvl < 0 || ilvl >= 9) return NULL;
    if (info->abs_tab && info->abs_tab_cap > 0) {
        mask = (unsigned)info->abs_tab_cap - 1;
        h = word_id_hash(abs_id) & mask;
        while (info->abs_tab[h].used) {
            if (info->abs_tab[h].id == abs_id) return info->abs_tab[h].lvl[ilvl];
            h = (h + 1) & mask;
        }
        return NULL;
    }
    abs = fz_xml_find_dfs(info->numbering_xml, "abstractNum", NULL, NULL);
    while (abs) {
        const char* id = fz_xml_att_alt(abs, "w:abstractNumId", "abstractNumId");
        if (id && fz_atoi(id) == abs_id) {
            for (n = fz_xml_down(abs); n; n = fz_xml_next(n)) {
                if (!fz_xml_is_tag(n, "lvl")) continue;
                {
                    const char* lv = fz_xml_att_alt(n, "w:ilvl", "ilvl");
                    if (lv && fz_atoi(lv) == ilvl) return n;
                }
            }
            return NULL;
        }
        abs = fz_xml_find_next_dfs(abs, "abstractNum", NULL, NULL);
    }
    return NULL;
}

static void word_format_list_value(const char* fmt, int n, char* out, int cap) {
    static const char* cn[] = {"零", "一", "二", "三", "四", "五", "六", "七", "八", "九", "十"};

    if (!out || cap < 2) return;
    out[0] = 0;
    if (n < 0) n = 0;
    if (!fmt || !strcmp(fmt, "decimal") || !strcmp(fmt, "decimalZero")) {
        fz_snprintf(out, cap, "%d", n);
        return;
    }
    if (!strcmp(fmt, "bullet")) {
        fz_snprintf(out, cap, "•");
        return;
    }
    if (!strcmp(fmt, "lowerLetter") || !strcmp(fmt, "upperLetter")) {
        char tmp[16];
        int i = 0;
        int v = n <= 0 ? 1 : n;
        int upper = !strcmp(fmt, "upperLetter");
        while (v > 0 && i < (int)sizeof(tmp) - 1) {
            v--;
            tmp[i++] = (char)((upper ? 'A' : 'a') + (v % 26));
            v /= 26;
        }
        {
            int j;
            for (j = 0; j < i && j < cap - 1; j++) out[j] = tmp[i - 1 - j];
            out[j] = 0;
        }
        return;
    }
    if (!strcmp(fmt, "lowerRoman") || !strcmp(fmt, "upperRoman")) {
        static const int vals[] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
        static const char* low[] = {"m", "cm", "d", "cd", "c", "xc", "l", "xl", "x", "ix", "v", "iv", "i"};
        static const char* up[] = {"M", "CM", "D", "CD", "C", "XC", "L", "XL", "X", "IX", "V", "IV", "I"};
        const char** sym = !strcmp(fmt, "upperRoman") ? up : low;
        int v = n <= 0 ? 1 : n;
        int pos = 0;
        int i;
        for (i = 0; i < 13 && v > 0 && pos < cap - 1; i++) {
            while (v >= vals[i] && pos < cap - 1) {
                int k;
                for (k = 0; sym[i][k] && pos < cap - 1; k++) out[pos++] = sym[i][k];
                v -= vals[i];
            }
        }
        out[pos] = 0;
        return;
    }
    if (!strcmp(fmt, "chineseCounting") || !strcmp(fmt, "chineseCountingThousand") ||
        !strcmp(fmt, "japaneseCounting")) {
        if (n <= 10) {
            fz_snprintf(out, cap, "%s", cn[n <= 0 ? 0 : n]);
            return;
        }
        if (n < 20) {
            fz_snprintf(out, cap, "十%s", n == 10 ? "" : cn[n - 10]);
            return;
        }
        if (n < 100) {
            if (n % 10)
                fz_snprintf(out, cap, "%s十%s", cn[n / 10], cn[n % 10]);
            else
                fz_snprintf(out, cap, "%s十", cn[n / 10]);
            return;
        }
        fz_snprintf(out, cap, "%d", n);
        return;
    }
    fz_snprintf(out, cap, "%d", n);
}

static void word_expand_lvl_text(const char* lvl_text, const char* values[], int nvals, char* out, int cap) {
    const char* p = lvl_text ? lvl_text : "%1.";
    int pos = 0;

    if (!out || cap < 2) return;
    while (*p && pos < cap - 1) {
        if (*p == '%' && p[1] >= '1' && p[1] <= '9') {
            int idx = p[1] - '1';
            const char* v = (idx >= 0 && idx < nvals && values[idx]) ? values[idx] : "";
            while (*v && pos < cap - 1) out[pos++] = *v++;
            p += 2;
            continue;
        }
        out[pos++] = *p++;
    }
    out[pos] = 0;
}

/* Advance auto-number for numId/ilvl; write marker + list left/hanging/firstLine (pt). */
static int word_num_take(fz_context* ctx, doc_info* info, int num_id, int ilvl, char* marker, int marker_cap,
                         float* left_pt, float* hanging_pt, float* first_pt) {
    int slot;
    int abs_id;
    int* counts;
    int i;
    fz_xml* lvl;
    fz_xml* ppr;
    fz_xml* ind;
    fz_xml* start_n;
    fz_xml* fmt_n;
    fz_xml* text_n;
    const char* fmt;
    const char* lvl_text;
    char value_bufs[WORD_NUM_ILVL_MAX][32];
    const char* values[WORD_NUM_ILVL_MAX];
    const char* fmts[WORD_NUM_ILVL_MAX];

    if (left_pt) *left_pt = 0;
    if (hanging_pt) *hanging_pt = 0;
    if (first_pt) *first_pt = 0;
    if (marker && marker_cap > 0) marker[0] = 0;
    if (!info || !info->numbering_xml || num_id <= 0 || ilvl < 0 || ilvl >= WORD_NUM_ILVL_MAX) return 0;

    slot = word_num_ensure_slot(ctx, info, num_id);
    if (slot < 0) return 0;
    abs_id = info->num_abs_ids[slot];
    counts = info->num_counts + slot * WORD_NUM_ILVL_MAX;

    for (i = 0; i <= ilvl; i++) {
        fz_xml* lv = word_find_abstract_lvl(info, abs_id, i);
        int st = 1;
        fz_xml* sn = lv ? fz_xml_find_down(lv, "start") : NULL;
        const char* sv = sn ? fz_xml_att_alt(sn, "w:val", "val") : NULL;
        if (sv) st = fz_atoi(sv);
        if (st < 1) st = 1;
        fmts[i] = "decimal";
        if (lv) {
            fz_xml* fn = fz_xml_find_down(lv, "numFmt");
            const char* fv = fn ? fz_xml_att_alt(fn, "w:val", "val") : NULL;
            if (fv) fmts[i] = fv;
        }
        if (i < ilvl) {
            if (counts[i] == 0) counts[i] = st;
        } else if (counts[i] == 0)
            counts[i] = st;
        else
            counts[i]++;
    }
    for (i = ilvl + 1; i < WORD_NUM_ILVL_MAX; i++) counts[i] = 0;

    lvl = word_find_abstract_lvl(info, abs_id, ilvl);
    if (!lvl) return 0;
    start_n = fz_xml_find_down(lvl, "start");
    (void)start_n;
    fmt_n = fz_xml_find_down(lvl, "numFmt");
    fmt = fmt_n ? fz_xml_att_alt(fmt_n, "w:val", "val") : "decimal";
    if (!fmt) fmt = "decimal";
    text_n = fz_xml_find_down(lvl, "lvlText");
    lvl_text = text_n ? fz_xml_att_alt(text_n, "w:val", "val") : "%1.";
    if (!lvl_text) lvl_text = "%1.";

    ppr = fz_xml_find_down(lvl, "pPr");
    ind = ppr ? fz_xml_find_down(ppr, "ind") : NULL;
    if (ind) {
        const char* left = fz_xml_att_alt(ind, "w:left", "left");
        const char* start = fz_xml_att_alt(ind, "w:start", "start");
        const char* hang = fz_xml_att_alt(ind, "w:hanging", "hanging");
        const char* fl = fz_xml_att_alt(ind, "w:firstLine", "firstLine");
        int tw;
        if (!left) left = start;
        if (left && left_pt) {
            tw = word_measure_twips(left);
            if (tw > 0) *left_pt = (float)tw / 20.0f;
        }
        if (hang && hanging_pt) {
            tw = word_measure_twips(hang);
            if (tw > 0) *hanging_pt = (float)tw / 20.0f;
        }
        if (fl && first_pt) {
            tw = word_measure_twips(fl);
            if (tw > 0) *first_pt = (float)tw / 20.0f;
        }
    }

    for (i = 0; i <= ilvl; i++) {
        word_format_list_value(fmts[i], counts[i], value_bufs[i], (int)sizeof value_bufs[i]);
        values[i] = value_bufs[i];
    }
    for (; i < WORD_NUM_ILVL_MAX; i++) values[i] = "";

    if (marker && marker_cap > 0) {
        if (fmt && !strcmp(fmt, "bullet"))
            fz_snprintf(marker, marker_cap, "•");
        else
            word_expand_lvl_text(lvl_text, values, ilvl + 1, marker, marker_cap);
        {
            fz_xml* suff = fz_xml_find_down(lvl, "suff");
            const char* suffix = suff ? fz_xml_att_alt(suff, "w:val", "val") : NULL;
            int L = (int)strlen(marker);
            if ((!suffix || strcmp(suffix, "nothing")) && L > 0 && L < marker_cap - 2) {
                unsigned char c = (unsigned char)marker[L - 1];
                if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80) {
                    marker[L] = ' ';
                    marker[L + 1] = 0;
                }
            }
        }
    }
    return marker && marker[0] ? 1 : 0;
}

/* Paste-as-link and WPS/Excel range marks (RANGE!B2). Not a heading the author typed.
   '!' is not a legal Word bookmark character. */
static int is_generated_word_bookmark_name(const char* name) {
    if (!name || !name[0]) return 0;
    if (!strncmp(name, "OLE_LINK", 8) || !strncmp(name, "_OLE_LINK", 9)) return 1;
    if (strchr(name, '!')) return 1;
    return 0;
}

static int word_ptoc_has(doc_info* info, const char* anchor) {
    int i;
    if (!info || !anchor || !anchor[0]) return 0;
    for (i = 0; i < info->ptoc_n; i++) {
        if (info->ptoc_anchor[i] && !strcmp(info->ptoc_anchor[i], anchor)) return 1;
    }
    return 0;
}

/* Bookmarks often sit inside w:ins (tracked changes), not as direct children of w:p. */
static void paragraph_collect_bookmark(doc_info* info, fz_xml* n, const char** toc_hit, const char** fallback) {
    for (; n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "del")) continue;
        if (fz_xml_is_tag(n, "bookmarkStart")) {
            const char* name = fz_xml_att_alt(n, "w:name", "name");
            if (!name || !name[0] || !strcmp(name, "_GoBack") || is_generated_word_bookmark_name(name)) continue;
            if (word_ptoc_has(info, name)) {
                *toc_hit = name;
                return;
            }
            if (!strncmp(name, "_Toc", 4))
                *fallback = name;
            else if (name[0] != '_' && !*fallback)
                *fallback = name;
            continue;
        }
        /* Runs are the bulk of a table cell. Bookmarks are siblings, or the run's own children. */
        if (fz_xml_is_tag(n, "r")) {
            paragraph_collect_bookmark(info, fz_xml_down(n), toc_hit, fallback);
            if (*toc_hit) return;
            continue;
        }
        /* Do not walk into a nested paragraph, table, or run properties. */
        if (fz_xml_is_tag(n, "p") || fz_xml_is_tag(n, "tbl") || fz_xml_is_tag(n, "pPr") || fz_xml_is_tag(n, "rPr") ||
            fz_xml_is_tag(n, "t"))
            continue;
        if (fz_xml_down(n)) {
            paragraph_collect_bookmark(info, fz_xml_down(n), toc_hit, fallback);
            if (*toc_hit) return;
        }
    }
}

/* First useful bookmark name on a paragraph (prefer the printed-TOC target, then _Toc*). */
static const char* paragraph_bookmark_name(doc_info* info, fz_xml* p) {
    const char* toc_hit = NULL;
    const char* fallback = NULL;
    paragraph_collect_bookmark(info, fz_xml_down(p), &toc_hit, &fallback);
    return toc_hit ? toc_hit : fallback;
}

static void doc_escape(fz_context* ctx, fz_output* output, const char* str_);

/* Other bookmarks on the same paragraph (older _Toc*, user names). */
static void emit_extra_bookmark_anchors_rec(fz_context* ctx, fz_xml* n, doc_info* info, const char* primary) {
    for (; n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "del")) continue;
        if (fz_xml_is_tag(n, "bookmarkStart")) {
            const char* name = fz_xml_att_alt(n, "w:name", "name");
            if (!name || !name[0] || !strcmp(name, "_GoBack")) continue;
            if (!strncmp(name, "_Hlk", 4)) continue;
            if (is_generated_word_bookmark_name(name)) continue;
            if (primary && !strcmp(name, primary)) continue;
            if (strchr(name, '"') || strchr(name, '<')) continue;
            fz_write_string(ctx, info->out, "<a id=\"");
            doc_escape(ctx, info->out, name);
            fz_write_string(ctx, info->out, "\"></a>");
            continue;
        }
        if (fz_xml_is_tag(n, "r")) {
            emit_extra_bookmark_anchors_rec(ctx, fz_xml_down(n), info, primary);
            continue;
        }
        if (fz_xml_is_tag(n, "p") || fz_xml_is_tag(n, "tbl") || fz_xml_is_tag(n, "pPr") || fz_xml_is_tag(n, "rPr") ||
            fz_xml_is_tag(n, "t"))
            continue;
        if (fz_xml_down(n)) emit_extra_bookmark_anchors_rec(ctx, fz_xml_down(n), info, primary);
    }
}

static void emit_extra_bookmark_anchors(fz_context* ctx, fz_xml* p, doc_info* info, const char* primary) {
    if (!p || !info) return;
    if (info->pending_ptoc_extra && (!primary || strcmp(info->pending_ptoc_extra, primary))) {
        const char* name = info->pending_ptoc_extra;
        if (!strchr(name, '"') && !strchr(name, '<')) {
            fz_write_string(ctx, info->out, "<a id=\"");
            doc_escape(ctx, info->out, name);
            fz_write_string(ctx, info->out, "\"></a>");
        }
    }
    info->pending_ptoc_extra = NULL;
    emit_extra_bookmark_anchors_rec(ctx, fz_xml_down(p), info, primary);
}

static int is_user_word_bookmark_name(const char* name) {
    const char* p;
    if (!name || !name[0]) return 0;
    if (name[0] == '_') return 0; /* _Toc*, _Hlk*, _GoBack, … */
    if (is_generated_word_bookmark_name(name)) return 0;
    /* Template anchors are link targets, not visible titles. */
    if (!strcmp(name, "Content") || !strcmp(name, "文号")) return 0;
    /* Word/WPS heading anchors are navigation targets, not visible titles.
     * Keep their IDs, but do not synthesize a heading containing the ID. */
    if (!ascii_strncasecmp(name, "heading_", 8)) {
        p = name + 8;
        if (*p >= '0' && *p <= '9') {
            while (*p >= '0' && *p <= '9') p++;
            if (!*p) return 0;
        }
    }
    return 1;
}

/* "toc 1" / "TOC2" are printed-TOC levels. "TOC 标题1" is not. */
static int word_toc_style_level(doc_info* info, const char* style_id) {
    fz_xml* st;
    fz_xml* name_n;
    const char* name;
    const char* p;
    int n;

    if (!style_id || !style_id[0]) return 0;
    st = word_style_node(info, style_id);
    name_n = st ? fz_xml_find_down(st, "name") : NULL;
    name = name_n ? fz_xml_att_alt(name_n, "w:val", "val") : NULL;
    if (!name || !name[0]) name = style_id;
    if (ascii_strncasecmp(name, "toc", 3) != 0) return 0;
    p = name + 3;
    if (*p == ' ') p++;
    if (*p < '1' || *p > '9') return 0;
    n = fz_atoi(p);
    if (n < 1 || n > 9) return 0;
    while (*p >= '0' && *p <= '9') p++;
    if (*p != 0 && *p != ' ') return 0;
    return n;
}

static void word_ptoc_add(fz_context* ctx, doc_info* info, const char* anchor, const char* title, int level) {
    char* copy;
    char* end;
    int i;

    if (!info || !anchor || !anchor[0] || !title || level < 1) return;
    if (strchr(anchor, '"') || strchr(anchor, '<') || strchr(anchor, '&')) return;
    while (*title == ' ' || *title == '\t' || *title == '\n' || *title == '\r') title++;
    if (!title[0]) return;
    for (i = 0; i < info->ptoc_n; i++) {
        if (info->ptoc_anchor[i] && !strcmp(info->ptoc_anchor[i], anchor)) return;
    }
    if (info->ptoc_n == info->ptoc_cap) {
        int ncap = info->ptoc_cap ? info->ptoc_cap * 2 : 64;
        info->ptoc_anchor = fz_realloc(ctx, info->ptoc_anchor, sizeof(char*) * ncap);
        info->ptoc_title = fz_realloc(ctx, info->ptoc_title, sizeof(char*) * ncap);
        info->ptoc_level = fz_realloc(ctx, info->ptoc_level, sizeof(int) * ncap);
        info->ptoc_cap = ncap;
    }
    copy = fz_strdup(ctx, title);
    end = copy + strlen(copy);
    while (end > copy && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\n' || end[-1] == '\r' || end[-1] == '.' ||
                          end[-1] == '-'))
        *--end = 0;
    /* A page number that survived the tab split: "标题 12" / "标题-12". */
    {
        char* digit = end;
        while (digit > copy && digit[-1] >= '0' && digit[-1] <= '9') digit--;
        if (digit < end && digit > copy && (digit[-1] == ' ' || digit[-1] == '.' || digit[-1] == '-')) {
            while (digit > copy && (digit[-1] == ' ' || digit[-1] == '.' || digit[-1] == '-')) digit--;
            *digit = 0;
            end = digit;
        }
    }
    if (!copy[0]) {
        fz_free(ctx, copy);
        return;
    }
    info->ptoc_anchor[info->ptoc_n] = fz_strdup(ctx, anchor);
    info->ptoc_title[info->ptoc_n] = copy;
    info->ptoc_level[info->ptoc_n] = level;
    info->ptoc_n++;
}

/* Title text of a toc-styled paragraph, stopping at the dot-leader tab / PAGEREF. */
static void word_scan_printed_toc(fz_xml* n, char* anchor, int anchor_cap, char* title, int title_cap, int* title_n,
                                  int* mode, int* saw_tab) {
    for (; n; n = fz_xml_next(n)) {
        const char* text;
        if (fz_xml_is_tag(n, "hyperlink")) {
            const char* a = fz_xml_att_alt(n, "w:anchor", "anchor");
            if (a && a[0] && !anchor[0]) fz_strlcpy(anchor, a, anchor_cap);
            *mode = 1;
            *saw_tab = 0;
            word_scan_printed_toc(fz_xml_down(n), anchor, anchor_cap, title, title_cap, title_n, mode, saw_tab);
            *mode = 2;
            continue;
        }
        if (fz_xml_is_tag(n, "instrText")) {
            const char* t = fz_xml_text(fz_xml_down(n));
            const char* l;
            if (t && strstr(t, "HYPERLINK") && (l = strstr(t, "\\l")) != NULL) {
                int i = 0;
                l += 2;
                while (*l == ' ' || *l == '\t' || *l == '"') l++;
                while (*l && *l != '"' && *l != ' ' && *l != '\\' && *l != '\t' && i < anchor_cap - 1)
                    anchor[i++] = *l++;
                anchor[i] = 0;
                *mode = 1;
                *saw_tab = 0;
            } else if (t && strstr(t, "PAGEREF")) {
                *mode = 2;
            }
            continue;
        }
        if (fz_xml_is_tag(n, "tab")) {
            if (*mode == 1) *saw_tab = 1;
            continue;
        }
        if (fz_xml_is_tag(n, "t") && *mode == 1 && !*saw_tab) {
            text = fz_xml_text(fz_xml_down(n));
            if (text) {
                while (*text && *title_n < title_cap - 1) title[(*title_n)++] = *text++;
                title[*title_n] = 0;
            }
            continue;
        }
        if (fz_xml_down(n))
            word_scan_printed_toc(fz_xml_down(n), anchor, anchor_cap, title, title_cap, title_n, mode, saw_tab);
    }
}

static void word_collect_printed_toc(fz_context* ctx, doc_info* info, fz_xml* p, const char* style_id) {
    int level;
    int mode = 0;
    int saw_tab = 0;
    int title_n = 0;
    char anchor[160];
    char title[512];

    if (!info || !p) return;
    level = word_toc_style_level(info, style_id);
    if (level < 1) return;
    anchor[0] = 0;
    title[0] = 0;
    word_scan_printed_toc(fz_xml_down(p), anchor, (int)sizeof anchor, title, (int)sizeof title, &title_n, &mode,
                          &saw_tab);
    if (!anchor[0] || !title[0]) return;
    word_ptoc_add(ctx, info, anchor, title, level);
}

static void emit_printed_toc_nav(fz_context* ctx, doc_info* info) {
    int i;
    if (!info || !info->out || info->ptoc_n < 4) return;
    fz_write_string(ctx, info->out, "<nav id=\"sumatra-printed-toc\" style=\"display:none\">\n");
    for (i = 0; i < info->ptoc_n; i++) {
        fz_write_string(ctx, info->out, "<a href=\"#");
        doc_escape(ctx, info->out, info->ptoc_anchor[i]);
        fz_write_printf(ctx, info->out, "\" data-level=\"%d\">", info->ptoc_level[i]);
        doc_escape(ctx, info->out, info->ptoc_title[i]);
        fz_write_string(ctx, info->out, "</a>\n");
    }
    fz_write_string(ctx, info->out, "</nav>\n");
}

static void doc_escape_ex(fz_context* ctx, fz_output* output, const char* str_, int preserve_space, int roster_space,
                          const char* quote_font, int compress_quotes) {
    const unsigned char* str = (const unsigned char*)str_;
    int c;

    if (!str) return;

    while ((c = *str++) != 0) {
        if ((quote_font || compress_quotes) && c == 0xe2 && str[0] == 0x80 &&
            (str[1] == 0x98 || str[1] == 0x99 || str[1] == 0x9c || str[1] == 0x9d)) {
            if (quote_font) {
                fz_write_string(ctx, output, "<span style='font-family:");
                word_write_css_font_name(ctx, output, quote_font);
                fz_write_string(ctx, output, ",serif'>");
            } else {
                fz_write_string(ctx, output, "<span style='letter-spacing:-0.20em'>");
            }
            fz_write_byte(ctx, output, c);
            fz_write_data(ctx, output, str, 2);
            fz_write_string(ctx, output, "</span>");
            str += 2;
        } else if (c == '&') {
            fz_write_string(ctx, output, "&amp;");
        } else if (c == '<') {
            fz_write_string(ctx, output, "&lt;");
        } else if (c == '>') {
            fz_write_string(ctx, output, "&gt;");
        } else if (roster_space && c == ' ') {
            /* Two source spaces fill one Han character slot in a roster.
             * An en space keeps that width even across separately styled runs. */
            fz_write_string(ctx, output, "&#8194;");
        } else if (preserve_space && c == ' ') {
            /* Word xml:space="preserve" pads 发文机关/日期 to the right with spaces;
             * HTML otherwise collapses them and the block looks left-aligned. */
            fz_write_string(ctx, output, "&nbsp;");
        } else if (preserve_space && c == '\t') {
            fz_write_string(ctx, output, "&nbsp;&nbsp;&nbsp;&nbsp;");
        } else {
            /* We get utf-8 in, just parrot it out again. */
            fz_write_byte(ctx, output, c);
        }
    }
}

static void doc_escape(fz_context* ctx, fz_output* output, const char* str_) {
    doc_escape_ex(ctx, output, str_, 0, 0, NULL, 0);
}

/* Emit UTF-8 text one glyph per line (Word table textDirection vertical). */
static void doc_escape_vertical(fz_context* ctx, fz_output* output, const char* str_) {
    const unsigned char* s = (const unsigned char*)str_;
    int first = 1;

    if (!s) return;
    while (*s) {
        char glyph[8];
        int n = 1;
        unsigned char c = *s;
        if (c < 0x80)
            n = 1;
        else if ((c & 0xE0) == 0xC0)
            n = 2;
        else if ((c & 0xF0) == 0xE0)
            n = 3;
        else if ((c & 0xF8) == 0xF0)
            n = 4;
        if (n > 1) {
            int i;
            for (i = 1; i < n; i++) {
                if ((s[i] & 0xC0) != 0x80) {
                    n = 1;
                    break;
                }
            }
        }
        /* Skip ASCII '(' noise sometimes embedded in vertical form labels. */
        if (n == 1 && (c == '(' || c == ')')) {
            s += n;
            continue;
        }
        if (n == 1 && (c == ' ' || c == '\t')) {
            s += n;
            continue;
        }
        if (!first) fz_write_string(ctx, output, "<br/>");
        first = 0;
        if (n >= (int)sizeof glyph) n = 1;
        memcpy(glyph, s, (size_t)n);
        glyph[n] = 0;
        doc_escape_ex(ctx, output, glyph, 0, 0, NULL, 0);
        s += n;
    }
}

/* Rough advance so a TOC tab leader fills the gap without wrapping the page number. */
static float word_text_width_pt(const char* s, float font_pt) {
    float w = 0;
    if (!s || font_pt < 0.5f) return 0;
    while (*s) {
        unsigned char c = (unsigned char)*s++;
        int extra = 0;
        if (c == ' ' || c == '\t') {
            w += font_pt * 0.33f;
            continue;
        }
        if (c < 0x80) {
            w += font_pt * 0.55f;
            continue;
        }
        if ((c & 0xE0) == 0xC0)
            extra = 1;
        else if ((c & 0xF0) == 0xE0)
            extra = 2;
        else if ((c & 0xF8) == 0xF0)
            extra = 3;
        while (extra > 0 && *s) {
            s++;
            extra--;
        }
        w += font_pt;
    }
    return w;
}

static const char* word_skip_signoff_padding(const char* text) {
    while (*text == ' ' || word_utf8_eq(text, "\xc2\xa0")) text += *text == ' ' ? 1 : 2;
    return text;
}

static void show_text(fz_context* ctx, fz_xml* top, doc_info* info, const char* quote_font, int compress_quotes) {
    fz_xml* pos = top;
    fz_xml* next;
    int preserve = 0;
    const char* sp;

    /* xml:space may be stored as "space" after namespace strip. */
    sp = fz_xml_att_alt(top, "xml:space", "space");
    if (sp && !strcmp(sp, "preserve")) preserve = 1;
    if (info && info->preserve_roster_spaces) preserve = 1;
    /* 落款: strip padding spaces and right-align instead of nbsp-indent. */
    if (info && (info->signoff_emit || info->centered_signoff_block)) preserve = 0;

    while (pos) {
        const char* text = fz_xml_text(pos);
        if (text && info && top == info->centered_signoff_date) text = word_skip_signoff_padding(text);
        if (text && info && info->skip_leading_ws) {
            while (*text == ' ' || *text == '\t') text++;
            while (word_utf8_eq(text, "　")) text += 3;
            if (*text) info->skip_leading_ws = 0;
        }
        if (text && info && info->emit_vertical_breaks)
            doc_escape_vertical(ctx, info->out, text);
        else
            doc_escape_ex(ctx, info->out, text, preserve, info->preserve_roster_spaces, quote_font, compress_quotes);
        if (text && info && info->para_leader) {
            float pt = info->para_font_pt > 0.5f ? info->para_font_pt : 12.0f;
            info->para_advance_pt += word_text_width_pt(text, pt);
        }

        if (fz_xml_is_tag(pos, "lineBreak")) {
            fz_write_string(ctx, info->out, "\n");
        } else if (fz_xml_is_tag(pos, "tab")) {
            if (!(info && info->skip_leading_ws)) {
                if (preserve)
                    fz_write_string(ctx, info->out, "&nbsp;&nbsp;&nbsp;&nbsp;");
                else if (!(info && info->signoff_emit))
                    fz_write_string(ctx, info->out, "\t");
            }
        } else if (fz_xml_is_tag(pos, "lastRenderedPageBreak")) {
            info->page++;
        }

        /* Always try to move down. */
        next = fz_xml_down(pos);
        if (next) {
            pos = next;
            continue;
        }

        if (pos == top) break;

        next = fz_xml_next(pos);
        if (next) {
            pos = next;
            continue;
        }

        while (1) {
            pos = fz_xml_up(pos);
            if (pos == top) pos = NULL;
            if (pos == NULL) break;
            if (fz_xml_is_tag(pos, "p")) {
                fz_write_string(ctx, info->out, "\n");
            }
            next = fz_xml_next(pos);
            if (next) {
                pos = next;
                break;
            }
        }
    }
}

static void show_footnote(fz_context* ctx, fz_xml* v, doc_info* info) {
    int n = fz_atoi(fz_xml_att(v, "w:id"));

    if (n < 0 || n >= info->footnotes_max) return;

    if (info->footnotes[n] == NULL || info->footnotes[n][0] == 0) return;

    /* Then send the strings. */
    doc_escape(ctx, info->out, info->footnotes[n]);
}

static char* lookup_rel(fz_context* ctx, fz_xml* rels, const char* id);
static char* make_absolute_path(fz_context* ctx, const char* abs, const char* rel);

/* Word OOXML helpers: namespaces are stripped from tags; attrs often keep prefixes. */

static int rpr_flag_on(fz_xml* rpr, const char* tag) {
    fz_xml* n;
    const char* val;

    if (!rpr) return 0;
    n = fz_xml_find_down(rpr, tag);
    if (!n) return 0;
    val = fz_xml_att_alt(n, "w:val", "val");
    if (val && (!strcmp(val, "0") || !strcmp(val, "false") || !strcmp(val, "off") || !strcmp(val, "none"))) return 0;
    return 1;
}

static const char* jc_to_css_align(const char* jc) {
    if (!jc) return NULL;
    if (!strcmp(jc, "center")) return "center";
    if (!strcmp(jc, "right") || !strcmp(jc, "end")) return "right";
    if (!strcmp(jc, "both") || !strcmp(jc, "distribute")) return "justify";
    if (!strcmp(jc, "left") || !strcmp(jc, "start")) return "left";
    return NULL;
}

/* Word w:spacing → CSS margin-top/bottom + line-height. */
static void word_ppr_spacing(fz_xml* ppr, float* before_pt, float* after_pt, float* line_mult, float* line_pt) {
    fz_xml* sp;
    const char* v;
    const char* rule;

    if (before_pt) *before_pt = 0;
    if (after_pt) *after_pt = 0;
    if (line_mult) *line_mult = 0;
    if (line_pt) *line_pt = 0;
    if (!ppr) return;
    sp = fz_xml_find_down(ppr, "spacing");
    if (!sp) return;
    v = fz_xml_att_alt(sp, "w:before", "before");
    if (v && before_pt) {
        float n = word_measure_twips(v);
        if (n > 0) *before_pt = (float)n / 20.0f;
    }
    v = fz_xml_att_alt(sp, "w:after", "after");
    if (v && after_pt) {
        float n = word_measure_twips(v);
        if (n > 0) *after_pt = (float)n / 20.0f;
    }
    v = fz_xml_att_alt(sp, "w:line", "line");
    rule = fz_xml_att_alt(sp, "w:lineRule", "lineRule");
    if (v) {
        float n = word_measure_twips(v);
        if (n > 0) {
            if (!rule || !strcmp(rule, "auto")) {
                /* 240 = single spacing */
                if (line_mult) *line_mult = (float)n / 240.0f;
            } else if (line_pt) {
                /* exact / atLeast: twips */
                *line_pt = (float)n / 20.0f;
            }
        }
    }
}

/* Word w:ind: firstLine is twips (1/20 pt, layout truth); firstLineChars is
 * hundredths of a char (authoring). Prefer twips so indent stays 2 汉字 wide
 * even when <p> CSS font-size differs from run sz (em would look like ~1.5). */
static void word_ppr_text_indent(fz_xml* ppr, float* em_out, float* pt_out, float* left_pt_out, float* hanging_pt_out) {
    fz_xml* ind;
    const char* flc;
    const char* fl;
    const char* left;
    const char* start;
    const char* hang;
    int n;

    if (em_out) *em_out = 0;
    if (pt_out) *pt_out = 0;
    if (left_pt_out) *left_pt_out = 0;
    if (hanging_pt_out) *hanging_pt_out = 0;
    if (!ppr) return;
    ind = fz_xml_find_down(ppr, "ind");
    if (!ind) return;
    fl = fz_xml_att_alt(ind, "w:firstLine", "firstLine");
    flc = fz_xml_att_alt(ind, "w:firstLineChars", "firstLineChars");
    left = fz_xml_att_alt(ind, "w:left", "left");
    start = fz_xml_att_alt(ind, "w:start", "start");
    hang = fz_xml_att_alt(ind, "w:hanging", "hanging");
    if (!left) left = start;
    if (fl) {
        n = word_measure_twips(fl);
        if (n > 0 && pt_out) *pt_out = (float)n / 20.0f;
    }
    if ((!pt_out || *pt_out <= 0) && flc) {
        n = fz_atoi(flc);
        if (n > 0 && em_out) *em_out = (float)n / 100.0f;
    }
    if (left && left_pt_out) {
        n = word_measure_twips(left);
        if (n > 0) *left_pt_out = (float)n / 20.0f;
    }
    if (hang && hanging_pt_out) {
        n = word_measure_twips(hang);
        if (n > 0) *hanging_pt_out = (float)n / 20.0f;
    }
}

/* sz is inherited independently of szCs. A Chinese run with only szCs still
 * uses its inherited sz; szCs applies only when complex-script formatting is on. */
static float word_rpr_font_pt(fz_xml* rpr) {
    fz_xml* sz_n;
    const char* sv;

    if (!rpr) return 0;
    sz_n = fz_xml_find_down(rpr, (rpr_flag_on(rpr, "cs") || rpr_flag_on(rpr, "rtl")) ? "szCs" : "sz");
    if (!sz_n) return 0;
    sv = fz_xml_att_alt(sz_n, "w:val", "val");
    if (!sv || !sv[0]) return 0;
    return (float)fz_atoi(sv) / 2.0f;
}

/* Resolve run font size from styles.xml rPr (then basedOn). */
static float word_style_resolve_font_pt(doc_info* info, const char* style_id) {
    int depth;
    const char* sid = style_id;
    word_style_slot* slot = word_style_slot_for(info, style_id);
    float pt = 0;

    if (slot && slot->have_font) return slot->font_pt;
    if (!info || !info->styles_xml || !sid || !sid[0]) return 0;
    for (depth = 0; depth < 8 && sid && sid[0]; depth++) {
        fz_xml* found = word_style_node(info, sid);
        if (!found) break;
        pt = word_rpr_font_pt(fz_xml_find_down(found, "rPr"));
        if (pt > 0.5f) break;
        {
            fz_xml* based = fz_xml_find_down(found, "basedOn");
            sid = based ? fz_xml_att_alt(based, "w:val", "val") : NULL;
        }
        pt = 0;
    }
    if (slot) {
        slot->have_font = 1;
        slot->font_pt = pt;
    }
    return pt;
}

/* Read eastAsia / ascii(+hAnsi) from an rPr/rFonts node (theme placeholders cleared). */
static void word_rpr_font_names(doc_info* info, fz_xml* rpr, const char** east_out, const char** latin_out) {
    fz_xml* rfonts;
    const char* east = NULL;
    const char* latin = NULL;

    if (east_out) *east_out = NULL;
    if (latin_out) *latin_out = NULL;
    if (!rpr) return;
    rfonts = fz_xml_find_down(rpr, "rFonts");
    if (!rfonts) return;
    east = fz_xml_att_alt(rfonts, "w:eastAsia", "eastAsia");
    latin = fz_xml_att_alt(rfonts, "w:ascii", "ascii");
    if (!latin) latin = fz_xml_att_alt(rfonts, "w:hAnsi", "hAnsi");
    /* A missing face inherits the paragraph/style; only an explicit placeholder uses the theme. */
    if (east && word_font_is_lang_placeholder(east)) {
        const char* th = fz_xml_att_alt(rfonts, "w:eastAsiaTheme", "eastAsiaTheme");
        east = NULL;
        if (th && !strncmp(th, "major", 5))
            east = info ? info->theme_major_ea : NULL;
        else
            east = info ? info->theme_minor_ea : NULL;
    } else if (!east) {
        const char* th = fz_xml_att_alt(rfonts, "w:eastAsiaTheme", "eastAsiaTheme");
        if (th && !strncmp(th, "major", 5))
            east = info ? info->theme_major_ea : NULL;
        else if (th)
            east = info ? info->theme_minor_ea : NULL;
    }
    if (word_font_is_lang_placeholder(latin)) latin = NULL;
    if (!east && latin && word_font_win_alias(latin) && !fz_xml_att_alt(rfonts, "w:eastAsiaTheme", "eastAsiaTheme")) {
        const char* cs = fz_xml_att_alt(rfonts, "w:cs", "cs");
        /* Some runs omit eastAsia but use the same CJK face in the other slots. */
        if (cs && !strcmp(cs, latin)) east = latin;
    }
    if (east_out) *east_out = east;
    if (latin_out) *latin_out = latin;
}

static void word_copy_font_name(char* dst, int dst_sz, const char* src) {
    if (!dst || dst_sz <= 0) return;
    dst[0] = 0;
    if (!src || !src[0]) return;
    fz_strlcpy(dst, src, dst_sz);
}

/* Resolve eastAsia (+ latin) from styles.xml rPr, then basedOn — mirrors font-size resolve. */
static void word_style_resolve_fonts(doc_info* info, const char* style_id, char* ea_buf, int ea_sz, char* lat_buf,
                                     int lat_sz) {
    int depth;
    const char* sid = style_id;
    word_style_slot* slot = word_style_slot_for(info, style_id);

    if (ea_buf && ea_sz > 0) ea_buf[0] = 0;
    if (lat_buf && lat_sz > 0) lat_buf[0] = 0;
    if (slot && slot->have_fonts) {
        if (ea_buf && ea_sz > 0) word_copy_font_name(ea_buf, ea_sz, slot->ea);
        if (lat_buf && lat_sz > 0) word_copy_font_name(lat_buf, lat_sz, slot->lat);
        return;
    }
    if (!info || !info->styles_xml || !sid || !sid[0]) return;
    for (depth = 0; depth < 8 && sid && sid[0]; depth++) {
        fz_xml* found = word_style_node(info, sid);
        if (!found) break;
        {
            const char* ea = NULL;
            const char* lat = NULL;
            int done = 0;
            word_rpr_font_names(info, fz_xml_find_down(found, "rPr"), &ea, &lat);
            if (ea && ea[0] && ea_buf && ea_sz > 0 && !ea_buf[0]) word_copy_font_name(ea_buf, ea_sz, ea);
            if (lat && lat[0] && lat_buf && lat_sz > 0 && !lat_buf[0]) word_copy_font_name(lat_buf, lat_sz, lat);
            if ((ea_buf && ea_buf[0]) || (lat_buf && lat_buf[0])) {
                /* Prefer first style that declares either face; keep walking only if one side empty. */
                if ((!ea_buf || ea_buf[0]) && (!lat_buf || lat_buf[0])) done = 1;
            }
            if (!done) {
                fz_xml* based = fz_xml_find_down(found, "basedOn");
                sid = based ? fz_xml_att_alt(based, "w:val", "val") : NULL;
            } else
                sid = NULL;
        }
    }
    if (slot) {
        slot->have_fonts = 1;
        word_copy_font_name(slot->ea, (int)sizeof slot->ea, ea_buf);
        word_copy_font_name(slot->lat, (int)sizeof slot->lat, lat_buf);
    }
}

/* Resolve paragraph indent from styles.xml (direct ind, else basedOn chain). */
static void word_style_resolve_indent(doc_info* info, const char* style_id, float* em_out, float* pt_out,
                                      float* left_pt_out, float* hanging_pt_out) {
    int depth;
    const char* sid = style_id;
    word_style_slot* slot = word_style_slot_for(info, style_id);

    if (em_out) *em_out = 0;
    if (pt_out) *pt_out = 0;
    if (left_pt_out) *left_pt_out = 0;
    if (hanging_pt_out) *hanging_pt_out = 0;
    if (slot && slot->have_indent) {
        if (em_out) *em_out = slot->ind_em;
        if (pt_out) *pt_out = slot->ind_pt;
        if (left_pt_out) *left_pt_out = slot->ind_left;
        if (hanging_pt_out) *hanging_pt_out = slot->ind_hang;
        return;
    }
    if (!info || !info->styles_xml || !sid || !sid[0]) return;

    for (depth = 0; depth < 8 && sid && sid[0]; depth++) {
        fz_xml* found = word_style_node(info, sid);
        if (!found) break;
        {
            fz_xml* ppr = fz_xml_find_down(found, "pPr");
            fz_xml* ind = ppr ? fz_xml_find_down(ppr, "ind") : NULL;
            if (ind) {
                word_ppr_text_indent(ppr, em_out, pt_out, left_pt_out, hanging_pt_out);
                break;
            }
            {
                fz_xml* based = fz_xml_find_down(found, "basedOn");
                const char* next = based ? fz_xml_att_alt(based, "w:val", "val") : NULL;
                sid = next;
            }
        }
    }
    if (slot) {
        slot->have_indent = 1;
        slot->ind_em = em_out ? *em_out : 0;
        slot->ind_pt = pt_out ? *pt_out : 0;
        slot->ind_left = left_pt_out ? *left_pt_out : 0;
        slot->ind_hang = hanging_pt_out ? *hanging_pt_out : 0;
    }
}

/* Space-padded short lines (发文机关 / 日期) — Word fakes right align with spaces. */
static int word_looks_like_signoff(const char* plain) {
    const char* s = plain;
    const char* end;
    int lead = 0;
    int rest;

    if (!s) return 0;
    while (*s == ' ' || *s == '\t') {
        lead++;
        s++;
    }
    while (word_utf8_eq(s, "　")) {
        lead++;
        s += 3;
    }
    if (lead < 8) return 0;
    if (!s[0]) return 0;
    rest = (int)strlen(s);
    if (rest > 64) return 0;

    /* 2021年3月  日 */
    if (strstr(s, "年") && strstr(s, "月")) return 1;

    /* …厅 / …局 / …部 / …委 / …办 / …政府 / …办公室 */
    end = s + rest;
    if (rest >= 3) {
        const char* t = end - 3;
        if (word_utf8_eq(t, "厅") || word_utf8_eq(t, "局") || word_utf8_eq(t, "部") || word_utf8_eq(t, "委") ||
            word_utf8_eq(t, "办"))
            return 1;
    }
    if (rest >= 6 && word_utf8_eq(end - 6, "政府")) return 1;
    if (rest >= 9 && word_utf8_eq(end - 9, "办公室")) return 1;
    /* Generic: heavily padded short line */
    if (lead >= 16 && rest <= 40) return 1;
    return 0;
}

/* Approximate advance width in em (CJK ≈ 1em, ASCII ≈ 0.5em). */
static float word_plain_visual_em(const char* plain) {
    const char* s = word_skip_leading_space(plain);
    float w = 0;

    if (!s) return 0;
    while (*s) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x80) {
            if (*s == '\r' || *s == '\n') {
                s++;
                continue;
            }
            w += 0.5f;
            s++;
        } else if ((c & 0xE0) == 0xC0 && s[1]) {
            w += 1.0f;
            s += 2;
        } else if ((c & 0xF0) == 0xE0 && s[1] && s[2]) {
            w += 1.0f;
            s += 3;
        } else if ((c & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) {
            w += 1.0f;
            s += 4;
        } else
            s++;
    }
    return w;
}

/* Same detection path as emit_paragraph's signoff branch (no Heading / no jc). */
static int word_paragraph_is_signoff(fz_xml* p, doc_info* info) {
    fz_xml* ppr;
    fz_xml* pstyle;
    fz_xml* jc;
    const char* style_val = NULL;
    const char* align = NULL;
    int heading_level = 0;
    char plain[512];

    if (!p || (info && info->in_table)) return 0;
    ppr = fz_xml_find_down(p, "pPr");
    if (ppr) {
        pstyle = fz_xml_find_down(ppr, "pStyle");
        if (pstyle) style_val = fz_xml_att_alt(pstyle, "w:val", "val");
        jc = fz_xml_find_down(ppr, "jc");
        if (jc) align = jc_to_css_align(fz_xml_att_alt(jc, "w:val", "val"));
    }
    if (align) return 0;
    if (style_val) heading_level = word_style_heading_level(info, style_val);
    word_paragraph_plain_text(p, plain, (int)sizeof plain);
    if (heading_level == 0) heading_level = word_infer_text_heading_level(plain);
    if (heading_level != 0) return 0;
    return word_looks_like_signoff(plain);
}

static void close_word_list(fz_context* ctx, doc_info* info) {
    if (info->list_kind == 1)
        fz_write_string(ctx, info->out, "</ul>\n");
    else if (info->list_kind == 2)
        fz_write_string(ctx, info->out, "</ol>\n");
    info->list_kind = 0;
}

static void emit_page_break(fz_context* ctx, doc_info* info) {
    if (!info->do_pages) return;
    /* Never split HTML mid-table or mid-paragraph. Word's lastRenderedPageBreak
     * often sits inside a run (even mid-word). Emitting </div><div id=pageN>
     * there orphans open <span style="font-size"> / font-family / <b> tags, so
     * the continuation loses 字号/字体 until stray closers. Tables: same break
     * also orphans rowspan borders. MuPDF reflow paginates the continuous flow. */
    if (info->in_table > 0) return;
    if (info->in_paragraph > 0) return;
    if (info->page) fz_write_string(ctx, info->out, "\n</div>\n");
    info->page++;
    fz_write_printf(ctx, info->out, "<div id=\"page%d\">\n", info->page);
}

static void emit_drawing(fz_context* ctx, fz_xml* drawing, doc_info* info) {
    fz_xml* blip;
    fz_xml* extent;
    const char* embed;
    char* target;
    char* path = NULL;
    int wpx = 0, hpx = 0;

    blip = fz_xml_find_dfs(drawing, "blip", NULL, NULL);
    if (!blip) return;

    embed = fz_xml_att_alt(blip, "r:embed", "embed");
    if (!embed || !info->doc_rels || !info->doc_file) return;

    target = lookup_rel(ctx, info->doc_rels, embed);
    if (!target) return;

    path = make_absolute_path(ctx, info->doc_file, target);

    fz_try(ctx) {
        extent = fz_xml_find_dfs(drawing, "extent", NULL, NULL);
        if (extent) {
            const char* cx_s = fz_xml_att(extent, "cx");
            const char* cy_s = fz_xml_att(extent, "cy");
            /* EMUs: 914400 per inch. Layout must use this box, not the bitmap's
             * pixel size — height:auto blows a scaled screenshot up to a page
             * and pushes 落款 onto the next page. */
            if (cx_s) wpx = (int)((fz_atoi64(cx_s) * 96) / 914400);
            if (cy_s) hpx = (int)((fz_atoi64(cy_s) * 96) / 914400);
        }

        fz_write_string(ctx, info->out, "<img src=\"");
        doc_escape(ctx, info->out, path);
        fz_write_string(ctx, info->out, "\" alt=\"\"");
        if (wpx > 0 && hpx > 0) {
            float wpt = (float)wpx * 72.0f / 96.0f;
            float hpt = (float)hpx * 72.0f / 96.0f;
            if (info && info->page_content_pt > 40.0f && wpt > info->page_content_pt) {
                hpt *= info->page_content_pt / wpt;
                wpt = info->page_content_pt;
            }
            /* No width/height attributes: MuPDF treats those numbers as pt,
             * so a 96dpi px value is 4/3 too tall and the 落款 drops a page.
             * Inline pt also beats img{height:auto}. */
            fz_write_printf(ctx, info->out, " style=\"width:%.1fpt;height:%.1fpt;max-width:100%%;margin:0;\"", wpt,
                            hpt);
        } else
            fz_write_string(ctx, info->out, " style=\"max-width:100%;height:auto;\"");
        fz_write_string(ctx, info->out, "/>");
    }
    fz_always(ctx) fz_free(ctx, path);
    fz_catch(ctx) fz_rethrow(ctx);
}

static int word_vml_style_property(const char* style, const char* key, char* value, size_t cap) {
    size_t key_len = strlen(key);
    const char* p = style;
    if (!p) return 0;
    while (*p) {
        const char* end = strchr(p, ';');
        const char* colon;
        const char* start;
        size_t len;
        if (!end) end = p + strlen(p);
        while (p < end && (*p == ' ' || *p == '\t')) p++;
        colon = memchr(p, ':', end - p);
        if (colon && (size_t)(colon - p) == key_len && !strncmp(p, key, key_len)) {
            start = colon + 1;
            while (start < end && *start == ' ') start++;
            while (end > start && end[-1] == ' ') end--;
            if (end - start >= 2 && ((*start == '"' && end[-1] == '"') || (*start == '\'' && end[-1] == '\''))) {
                start++;
                end--;
            }
            len = end - start;
            if (len >= cap) return 0;
            memcpy(value, start, len);
            value[len] = 0;
            return 1;
        }
        p = *end ? end + 1 : end;
    }
    return 0;
}

static float word_vml_points(const char* value) {
    float n = value ? fz_atof(value) : 0;
    const char* unit = value ? value + strspn(value, " +-0123456789.eE") : "";
    if (!strncmp(unit, "in", 2)) return n * 72;
    if (!strncmp(unit, "cm", 2)) return n * 72 / 2.54f;
    if (!strncmp(unit, "mm", 2)) return n * 72 / 25.4f;
    if (!strncmp(unit, "px", 2)) return n * 0.75f;
    return n;
}

static void word_vml_attribute(fz_context* ctx, fz_output* out, const char* value) {
    while (*value) {
        switch (*value) {
            case '&':
                fz_write_string(ctx, out, "&amp;");
                break;
            case '<':
                fz_write_string(ctx, out, "&lt;");
                break;
            case '>':
                fz_write_string(ctx, out, "&gt;");
                break;
            case '"':
                fz_write_string(ctx, out, "&quot;");
                break;
            default:
                fz_write_byte(ctx, out, *value);
                break;
        }
        value++;
    }
}

/* Straight WordArt and rules have no imagedata. Use SVG so both remain
 * vector graphics, including the horizontal stretching of a letterhead. */
static int word_emit_vml_vector(fz_context* ctx, fz_xml* pict, doc_info* info) {
    fz_xml* shape = fz_xml_find_dfs(pict, "shape", NULL, NULL);
    fz_xml* textpath = shape ? fz_xml_find_dfs(shape, "textpath", NULL, NULL) : NULL;
    char value[256];
    if (textpath) {
        const char* type = fz_xml_att(shape, "type");
        const char* text = fz_xml_att(textpath, "string");
        const char* style = fz_xml_att(shape, "style");
        const char* text_style = fz_xml_att(textpath, "style");
        const char* color = fz_xml_att(shape, "fillcolor");
        const char* family;
        const char* alias;
        float width, height;
        int glyphs = text ? word_plain_glyph_count(text) : 0;
        if (!type || strcmp(type, "#_x0000_t136") || glyphs <= 0) return 0;
        if (!word_vml_style_property(style, "width", value, sizeof value)) return 0;
        width = word_vml_points(value);
        if (!word_vml_style_property(style, "height", value, sizeof value)) return 0;
        height = word_vml_points(value);
        if (!(width > 0 && width < 4096 && height > 0 && height < 4096)) return 0;
        family = word_vml_style_property(text_style, "font-family", value, sizeof value) ? value : "SimSun";
        alias = word_font_win_alias(family);
        fz_write_printf(ctx, info->out,
                        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%gpt\" height=\"%gpt\" viewBox=\"0 0 %g "
                        "%g\"><text x=\"0\" y=\"88\" font-size=\"100\" transform=\"scale(%g %g)\" font-family=\"",
                        width, height, width, height, width / (100 * glyphs), height / 100);
        word_vml_attribute(ctx, info->out, alias ? alias : family);
        fz_write_string(ctx, info->out, "\" fill=\"");
        word_vml_attribute(ctx, info->out, color ? color : "black");
        fz_write_string(ctx, info->out, "\">");
        doc_escape(ctx, info->out, text);
        fz_write_string(ctx, info->out, "</text></svg>");
        return 1;
    }
    if (shape) {
        fz_xml* box = fz_xml_find_dfs_top(fz_xml_down(shape), "txbxContent", NULL, NULL, shape);
        fz_xml* p = box ? fz_xml_down(box) : NULL;
        fz_xml* ppr = p ? fz_xml_find_down(p, "pPr") : NULL;
        fz_xml* jc = ppr ? fz_xml_find_down(ppr, "jc") : NULL;
        const char* align = jc ? fz_xml_att_alt(jc, "w:val", "val") : NULL;
        fz_xml* r = p ? fz_xml_find_down(p, "r") : NULL;
        fz_xml* rpr = r ? fz_xml_find_down(r, "rPr") : NULL;
        fz_xml* color_node = rpr ? fz_xml_find_down(rpr, "color") : NULL;
        const char* color = color_node ? fz_xml_att_alt(color_node, "w:val", "val") : NULL;
        const char *east, *latin;
        const char* style = fz_xml_att(shape, "style");
        float width, height;
        char plain[512];
        int glyphs;
        if (!fz_xml_is_tag(p, "p") || fz_xml_next(p) || !align || strcmp(align, "distribute")) return 0;
        word_paragraph_plain_text(p, plain, sizeof plain);
        if (word_plain_is_blank(plain)) return 0;
        glyphs = word_plain_glyph_count(plain);
        if (!word_vml_style_property(style, "width", value, sizeof value)) return 0;
        width = word_vml_points(value);
        if (!word_vml_style_property(style, "height", value, sizeof value)) return 0;
        height = word_vml_points(value);
        if (!(width > 0 && width < 4096 && height > 0 && height < 4096) || glyphs <= 0) return 0;
        if (info->page_content_pt > 0) width = fz_min(width, info->page_content_pt);
        word_rpr_font_names(info, rpr, &east, &latin);
        fz_write_printf(ctx, info->out,
                        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%gpt\" height=\"%gpt\" "
                        "viewBox=\"0 0 %g %g\"><text y=\"88\" font-size=\"100\" transform=\"scale(%g %g)\" "
                        "font-family=\"",
                        width, height, width, height, width / (100 * glyphs), height / 100);
        word_vml_attribute(ctx, info->out, east ? east : latin ? latin : "SimSun");
        fz_write_string(ctx, info->out, "\" fill=\"");
        if (color && strlen(color) == 6 && strspn(color, "0123456789abcdefABCDEF") == 6) {
            fz_write_byte(ctx, info->out, '#');
            fz_write_string(ctx, info->out, color);
        } else {
            fz_write_string(ctx, info->out, "black");
        }
        fz_write_string(ctx, info->out, "\">");
        doc_escape(ctx, info->out, plain);
        fz_write_string(ctx, info->out, "</text></svg>");
        return 1;
    }
    {
        fz_xml* line = fz_xml_find_dfs(pict, "line", NULL, NULL);
        const char *from, *to, *comma1, *comma2, *color, *weight;
        float x1, y1, x2, y2, stroke, left, top, width, height;
        if (!line) return 0;
        from = fz_xml_att(line, "from");
        to = fz_xml_att(line, "to");
        comma1 = from ? strchr(from, ',') : NULL;
        comma2 = to ? strchr(to, ',') : NULL;
        if (!comma1 || !comma2) return 0;
        x1 = word_vml_points(from);
        y1 = word_vml_points(comma1 + 1);
        x2 = word_vml_points(to);
        y2 = word_vml_points(comma2 + 1);
        color = fz_xml_att(line, "strokecolor");
        weight = fz_xml_att(line, "strokeweight");
        stroke = weight ? word_vml_points(weight) : 1;
        if (!(stroke > 0 && stroke < 100)) return 0;
        left = fz_min(x1, x2) - stroke;
        top = fz_min(y1, y2) - stroke;
        width = fz_abs(x2 - x1) + 2 * stroke;
        height = fz_abs(y2 - y1) + 2 * stroke;
        if (!(width > 0 && width < 4096 && height > 0 && height < 4096)) return 0;
        fz_write_printf(ctx, info->out,
                        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%gpt\" height=\"%gpt\" viewBox=\"%g %g %g "
                        "%g\"><line x1=\"%g\" y1=\"%g\" x2=\"%g\" y2=\"%g\" stroke-width=\"%g\" stroke=\"",
                        width, height, left, top, width, height, x1, y1, x2, y2, stroke);
        word_vml_attribute(ctx, info->out, color ? color : "black");
        fz_write_string(ctx, info->out, "\"/></svg>");
        return 1;
    }
}

/* Legacy VML pictures (Word 2003-compat drawings inside OOXML). */
static void emit_pict(fz_context* ctx, fz_xml* pict, doc_info* info) {
    fz_xml* imagedata;
    const char* embed;
    char* target;
    char* path = NULL;

    imagedata = fz_xml_find_dfs(pict, "imagedata", NULL, NULL);
    embed = imagedata ? fz_xml_att_alt(imagedata, "r:id", "id") : NULL;
    if (!embed && imagedata) embed = fz_xml_att_alt(imagedata, "r:embed", "embed");
    if (!embed) {
        word_emit_vml_vector(ctx, pict, info);
        return;
    }
    if (!embed || !info->doc_rels || !info->doc_file) return;

    target = lookup_rel(ctx, info->doc_rels, embed);
    if (!target) return;

    path = make_absolute_path(ctx, info->doc_file, target);
    fz_try(ctx) {
        fz_write_string(ctx, info->out, "<img src=\"");
        doc_escape(ctx, info->out, path);
        fz_write_string(ctx, info->out, "\" alt=\"\" style=\"max-width:100%;height:auto;\"/>");
    }
    fz_always(ctx) fz_free(ctx, path);
    fz_catch(ctx) fz_rethrow(ctx);
}

static fz_xml* word_alternate_pict(fz_xml* alternate) {
    fz_xml* fallback = fz_xml_find_down(alternate, "Fallback");
    return fallback ? fz_xml_find_down(fallback, "pict") : NULL;
}

/* Paragraph-width floating rules can be represented by a paragraph border
 * without giving the drawing its own line in the reflow. */
static int word_vml_paragraph_rule(doc_info* info, fz_xml* pict, float* offset) {
    fz_xml* line = pict ? fz_xml_find_down(pict, "line") : NULL;
    const char* style = line ? fz_xml_att(line, "style") : NULL;
    char value[64];
    if (!style || !info || info->page_content_pt <= 0 ||
        !word_vml_style_property(style, "width", value, sizeof value) ||
        word_vml_points(value) < info->page_content_pt * 0.9f ||
        word_vml_points(value) > info->page_content_pt * 1.15f ||
        !word_vml_style_property(style, "margin-top", value, sizeof value))
        return 0;
    *offset = word_vml_points(value);
    return word_vml_style_property(style, "height", value, sizeof value) && fz_abs(word_vml_points(value)) <= 2;
}

static int word_rule_css(doc_info* info, fz_xml* paragraph, char* css, int cap) {
    fz_xml* rules[2] = {NULL, NULL};
    int n = 0;
    if (!info || cap <= 0) return 0;
    for (fz_xml* r = fz_xml_down(paragraph); r; r = fz_xml_next(r)) {
        fz_xml* alternate = fz_xml_is_tag(r, "r") ? fz_xml_find_down(r, "AlternateContent") : NULL;
        fz_xml* pict = alternate ? word_alternate_pict(alternate) : NULL;
        float offset;
        if (word_vml_paragraph_rule(info, pict, &offset)) rules[offset > 2] = fz_xml_find_down(pict, "line");
    }
    for (int i = 0; i < 2; i++) {
        if (!rules[i]) continue;
        fz_xml* stroke = fz_xml_find_down(rules[i], "stroke");
        const char* color = stroke ? fz_xml_att(stroke, "color") : NULL;
        const char* weight = stroke ? fz_xml_att(stroke, "weight") : NULL;
        const char* linestyle = stroke ? fz_xml_att(stroke, "linestyle") : NULL;
        float width = weight ? word_vml_points(weight) : 0.75f;
        if (!color || strlen(color) != 7 || color[0] != '#' || strspn(color + 1, "0123456789abcdefABCDEF") != 6)
            color = "#000000";
        n += fz_snprintf(css + n, cap - n, "%sborder-%s:%.2fpt %s %s", n ? ";" : "", i ? "bottom" : "top",
                         fz_clamp(width, 0.25f, 12.0f),
                         linestyle && !strcmp(linestyle, "thickThin") ? "double" : "solid", color);
    }
    return n;
}

static void emit_paragraph(fz_context* ctx, fz_xml* p, doc_info* info);
static void emit_table(fz_context* ctx, fz_xml* tbl, doc_info* info);

static void emit_hex_color_span(fz_context* ctx, doc_info* info, const char* hex) {
    /* Word stores "auto" or RRGGBB without '#'. */
    if (!hex || !hex[0] || !strcmp(hex, "auto")) return;
    if (hex[0] == '#')
        fz_write_printf(ctx, info->out, "<span style=\"color:%s\">", hex);
    else
        fz_write_printf(ctx, info->out, "<span style=\"color:#%s\">", hex);
}

/* WPS/Word stores a soft line end as its own space run (xml:space="preserve")
 * between CJK, e.g. 贯彻| 习 and 成| 果. Emitting that as &nbsp; glues the next
 * character to a non-breaking gap, so the line breaks one glyph early and the
 * leftover (省) sits alone. A real Latin space (Word 2010) is not between Han. */
static int word_u_is_han_or_fw(int c) {
    if (c >= 0x4E00 && c <= 0x9FFF) return 1;
    if (c >= 0x3400 && c <= 0x4DBF) return 1;
    if (c >= 0x3000 && c <= 0x303F) return 1;
    if (c >= 0xFF00 && c <= 0xFFEF) return 1;
    return 0;
}

static int word_u_is_cjk_neighbor(int c) {
    if (c >= '0' && c <= '9') return 1;
    return word_u_is_han_or_fw(c);
}

/* First (last=0) or last non-space character in the run. */
static int word_run_boundary_char(fz_xml* r, int last, int* out_c) {
    fz_xml* c;
    int found = 0;
    int ch = 0;

    if (!r || !out_c) return 0;
    for (c = fz_xml_down(r); c; c = fz_xml_next(c)) {
        fz_xml* td;
        const char* tx;
        if (!fz_xml_is_tag(c, "t")) continue;
        td = fz_xml_down(c);
        tx = td ? fz_xml_text(td) : NULL;
        if (!tx) continue;
        while (tx[0]) {
            int u = 0;
            int n = fz_chartorune(&u, tx);
            if (n <= 0) break;
            tx += n;
            if (u == ' ' || u == '\t' || u == '\n' || u == '\r' || u == 0x00A0 || u == 0x3000) continue;
            ch = u;
            found = 1;
            if (!last) {
                *out_c = ch;
                return 1;
            }
        }
    }
    if (!found) return 0;
    *out_c = ch;
    return 1;
}

static int word_run_is_ascii_space_only(fz_xml* r) {
    fz_xml* c;
    int any = 0;

    if (!r) return 0;
    for (c = fz_xml_down(r); c; c = fz_xml_next(c)) {
        fz_xml* td;
        const char* tx;
        if (fz_xml_is_tag(c, "rPr")) continue;
        if (!fz_xml_is_tag(c, "t")) return 0;
        td = fz_xml_down(c);
        tx = td ? fz_xml_text(td) : NULL;
        if (!tx || !tx[0]) continue;
        any = 1;
        while (tx[0] == ' ') tx++;
        if (tx[0]) return 0;
    }
    return any;
}

static int word_run_spacing_twips(fz_xml* r) {
    fz_xml* rpr;
    fz_xml* spn;
    const char* sv;

    rpr = r ? fz_xml_find_down(r, "rPr") : NULL;
    spn = rpr ? fz_xml_find_down(rpr, "spacing") : NULL;
    sv = spn ? fz_xml_att_alt(spn, "w:val", "val") : NULL;
    if (!sv || !sv[0]) return 0;
    return fz_atoi(sv);
}

static fz_xml* word_adjacent_text_run(fz_xml* r, int forward) {
    fz_xml* n;

    n = r ? (forward ? fz_xml_next(r) : fz_xml_prev(r)) : NULL;
    while (n) {
        int ch = 0;
        if (fz_xml_is_tag(n, "r") && word_run_boundary_char(n, forward ? 0 : 1, &ch)) return n;
        n = forward ? fz_xml_next(n) : fz_xml_prev(n);
    }
    return NULL;
}

static int word_run_ascii_space_count(fz_xml* r) {
    fz_xml* c;
    int n = 0;

    if (!r) return 0;
    for (c = fz_xml_down(r); c; c = fz_xml_next(c)) {
        fz_xml* td;
        const char* tx;
        if (!fz_xml_is_tag(c, "t")) continue;
        td = fz_xml_down(c);
        tx = td ? fz_xml_text(td) : NULL;
        if (!tx) continue;
        while (*tx == ' ') {
            n++;
            tx++;
        }
    }
    return n;
}

static int word_run_is_cjk_linebreak_space(fz_xml* r) {
    int sp;
    int left_c = 0;
    int right_c = 0;
    fz_xml* left;
    fz_xml* right;

    if (!word_run_is_ascii_space_only(r)) return 0;
    /* A single space between Han can be a WPS saved wrap. Two or more spaces
     * are form padding, as in 单    位, and Word draws them. */
    if (word_run_ascii_space_count(r) > 1) return 0;
    sp = word_run_spacing_twips(r);
    /* Large negative spacing is a tracking shim (already dropped). A wide
     * positive gap is intentional, not a saved line end. */
    if (sp < -39 || sp > 40) return 0;
    left = word_adjacent_text_run(r, 0);
    right = word_adjacent_text_run(r, 1);
    if (!word_run_boundary_char(left, 1, &left_c)) return 0;
    if (!word_run_boundary_char(right, 0, &right_c)) return 0;
    if (!word_u_is_cjk_neighbor(left_c) || !word_u_is_cjk_neighbor(right_c)) return 0;
    if (!word_u_is_han_or_fw(left_c) && !word_u_is_han_or_fw(right_c)) return 0;
    return 1;
}

static int word_run_is_collapsed_space(fz_xml* r) {
    fz_xml* rpr0;
    fz_xml* spn;
    fz_xml* c;
    const char* sv;
    int only_space = 0;
    int any_t = 0;

    if (!r) return 0;
    rpr0 = fz_xml_find_down(r, "rPr");
    spn = rpr0 ? fz_xml_find_down(rpr0, "spacing") : NULL;
    sv = spn ? fz_xml_att_alt(spn, "w:val", "val") : NULL;
    if (!sv || fz_atoi(sv) > -40) return 0;
    for (c = fz_xml_down(r); c; c = fz_xml_next(c)) {
        fz_xml* td;
        const char* tx;
        if (!fz_xml_is_tag(c, "t")) continue;
        any_t = 1;
        td = fz_xml_down(c);
        tx = td ? fz_xml_text(td) : NULL;
        if (!tx) continue;
        while (*tx == ' ' || *tx == '\t') tx++;
        if (word_utf8_eq(tx, "　")) tx += 3;
        if (*tx) return 0;
        only_space = 1;
    }
    return any_t && only_space;
}

/* Visible text after a TOC tab, up to the next tab. That width is the page number. */
static float word_width_until_tab(fz_xml* n, float font_pt, int* stop) {
    float w = 0;
    fz_xml* c;
    if (!n || !stop || *stop) return 0;
    if (fz_xml_is_tag(n, "tab")) {
        *stop = 1;
        return 0;
    }
    if (fz_xml_is_tag(n, "t")) {
        fz_xml* td = fz_xml_down(n);
        return word_text_width_pt(td ? fz_xml_text(td) : NULL, font_pt);
    }
    for (c = fz_xml_down(n); c; c = fz_xml_next(c)) {
        w += word_width_until_tab(c, font_pt, stop);
        if (*stop) break;
    }
    return w;
}

static float word_page_number_width(fz_xml* run, fz_xml* tab, float font_pt) {
    int stop = 0;
    int after = 0;
    float w = 0;
    fz_xml* n;
    fz_xml* parent;

    if (!run || !tab) return 0;
    for (n = fz_xml_down(run); n; n = fz_xml_next(n)) {
        if (!after) {
            if (n == tab) after = 1;
            continue;
        }
        w += word_width_until_tab(n, font_pt, &stop);
        if (stop) return w;
    }
    for (n = fz_xml_next(run); n && !stop; n = fz_xml_next(n)) w += word_width_until_tab(n, font_pt, &stop);
    parent = fz_xml_up(run);
    if (!stop && parent && !fz_xml_is_tag(parent, "p")) {
        for (n = fz_xml_next(parent); n && !stop; n = fz_xml_next(n)) w += word_width_until_tab(n, font_pt, &stop);
    }
    return w;
}

/* Word w:tab with a dot/hyphen/underscore leader: fill to the right tab stop. */
static void emit_word_tab(fz_context* ctx, doc_info* info, fz_xml* run, fz_xml* tab) {
    float font, edge, gap, dot_w, page_w;
    int n, i;
    char ch;

    if (!info) return;
    if (!info->para_leader) {
        fz_write_string(ctx, info->out, "&nbsp;&nbsp;&nbsp;&nbsp;");
        return;
    }
    font = info->para_font_pt > 0.5f ? info->para_font_pt : 12.0f;
    edge = info->para_tab_pt;
    if (edge < 1.0f) edge = info->page_content_pt;
    page_w = word_page_number_width(run, tab, font);
    gap = edge - info->para_origin_pt - info->para_advance_pt - page_w;
    /* One space after the title, then periods. Slightly wide dots so the line does not wrap. */
    if (info->para_advance_pt > 0.5f) gap -= font * 0.5f;
    dot_w = font * 0.55f;
    if (dot_w < 1.0f) dot_w = 1.0f;
    n = (int)(gap / dot_w);
    if (n < 4) n = 4;
    if (n > 160) n = 160;
    if (info->para_advance_pt > 0.5f) {
        fz_write_string(ctx, info->out, "&#160;");
        info->para_advance_pt += font * 0.5f;
    }
    ch = (char)info->para_leader;
    if (ch != '.' && ch != '-' && ch != '_') ch = '.';
    for (i = 0; i < n; i++) fz_write_byte(ctx, info->out, (unsigned char)ch);
    info->para_advance_pt += n * dot_w;
}

static void emit_run(fz_context* ctx, fz_xml* r, doc_info* info) {
    fz_xml* rpr;
    fz_xml* n;
    fz_xml* color_n;
    int bold = 0, italic = 0, underline = 0, strike = 0;
    int opened_color = 0;
    int opened_size = 0;
    int opened_font = 0;
    int opened_spacing = 0;
    const char* inline_style = NULL;
    const char* color_hex = NULL;
    const char* east = NULL;
    const char* latin = NULL;
    const char* quote_font = NULL;
    int compress_quotes = 0;
    float font_pt = 0;

    /* A space run with large negative w:spacing is a tracking shim (附 件 → 附件).
     * A modest space run between CJK is WPS's saved line end, not a word space. */
    if (word_run_is_collapsed_space(r) || word_run_is_cjk_linebreak_space(r)) return;

    rpr = fz_xml_find_down(r, "rPr");
    if (rpr) {
        fz_xml* rstyle = fz_xml_find_down(rpr, "rStyle");
        bold = rpr_flag_on(rpr, "b") || rpr_flag_on(rpr, "bCs");
        italic = rpr_flag_on(rpr, "i") || rpr_flag_on(rpr, "iCs");
        underline = rpr_flag_on(rpr, "u");
        strike = rpr_flag_on(rpr, "strike") || rpr_flag_on(rpr, "dstrike");
        if (rstyle) {
            const char* val = fz_xml_att_alt(rstyle, "w:val", "val");
            if (val && !strcmp(val, "VerbatimChar")) inline_style = "tt";
        }
        font_pt = word_rpr_font_pt(rpr);
        if (font_pt < 0.5f && rstyle)
            font_pt = word_style_resolve_font_pt(info, fz_xml_att_alt(rstyle, "w:val", "val"));
        color_n = fz_xml_find_down(rpr, "color");
        if (color_n) color_hex = fz_xml_att_alt(color_n, "w:val", "val");
        word_rpr_font_names(info, rpr, &east, &latin);
    }

    /* Run omitted w:sz — use paragraph style / pPr size (e.g. 公文 recipient).
     */
    if (font_pt < 0.5f && info && info->run_default_font_pt > 0.5f) font_pt = info->run_default_font_pt;
    /* Run omitted w:rFonts — inherit paragraph / style eastAsia (仿宋、小标宋).
     */
    if (info) {
        if (!east && info->run_default_ea[0]) east = info->run_default_ea;
        if (!latin && info->run_default_latin[0]) latin = info->run_default_latin;
    }
    if (east && !word_run_spacing_twips(r)) {
        fz_xml* fonts = rpr ? fz_xml_find_down(rpr, "rFonts") : NULL;
        const char* hint = fonts ? fz_xml_att_alt(fonts, "w:hint", "hint") : NULL;
        // Word uses the Latin face for smart quotes unless the run requests East Asian glyphs.
        if (latin && !word_face_eq(east, latin) && (!hint || strcmp(hint, "eastAsia")) && !strpbrk(latin, "'&<>"))
            quote_font = latin;
        compress_quotes = info->compress_punctuation;
    }

    /* Word w:w character scale (%). HTML has no true horizontal glyph scale; for
     * oversized runs approximate by shrinking font-size so 红头 stays one line. */
    if (rpr && font_pt > 24.0f) {
        fz_xml* w_n = fz_xml_find_down(rpr, "w");
        const char* wv = w_n ? fz_xml_att_alt(w_n, "w:val", "val") : NULL;
        if (wv && wv[0]) {
            int scale = fz_atoi(wv);
            if (scale > 0 && scale < 100) font_pt = font_pt * ((float)scale / 100.0f);
        }
    }
    if (info && info->force_run_font_pt > 12.0f) font_pt = info->force_run_font_pt;
    if (info && font_pt > 0.5f) info->para_font_pt = font_pt;

    /* Body / paragraph already carries this face. A span per run dominates layout
     * on reports that repeat 宋体 on every w:r. */
    if ((east || latin) && !word_run_font_matches_para(info, east, latin)) {
        fz_write_string(ctx, info->out, "<span style='");
        if (!word_emit_font_family_css(ctx, info, info->out, east, latin))
            fz_write_string(ctx, info->out, "font-family:serif");
        fz_write_string(ctx, info->out, "'>");
        opened_font = 1;
    }

    if (color_hex) {
        /* 000000 matches body text. Keeping a span per run makes large reports unusable. */
        if (color_hex[0] && strcmp(color_hex, "auto") != 0 && strcmp(color_hex, "000000") != 0 &&
            strcmp(color_hex, "#000000") != 0) {
            emit_hex_color_span(ctx, info, color_hex);
            opened_color = 1;
        }
    }
    {
        float body_pt = (info && info->doc_body_font_pt > 0.5f) ? info->doc_body_font_pt : 12.0f;
        float para_pt = (info && info->run_default_font_pt > 0.5f) ? info->run_default_font_pt : body_pt;
        float dpara = para_pt - body_pt;
        float base;
        float d;
        if (dpara < 0) dpara = -dpara;
        /* Paragraph tag carries a size that differs from body; match that, not body. */
        base = (dpara > 0.6f) ? para_pt : body_pt;
        d = font_pt - base;
        if (d < 0) d = -d;
        if (font_pt > 0.5f && d > 0.6f) {
            fz_write_printf(ctx, info->out, "<span style=\"font-size:%.1fpt\">", font_pt);
            opened_size = 1;
        }
    }
    if (inline_style) fz_write_printf(ctx, info->out, "<%s>", inline_style);
    if (word_run_spacing_twips(r)) {
        fz_write_printf(ctx, info->out, "<span style=\"letter-spacing:%.2fpt\">", word_run_spacing_twips(r) / 20.0f);
        opened_spacing = 1;
    }
    if (bold) fz_write_string(ctx, info->out, "<b>");
    if (italic) fz_write_string(ctx, info->out, "<i>");
    if (underline) fz_write_string(ctx, info->out, "<u>");
    if (strike) fz_write_string(ctx, info->out, "<s>");

    for (n = fz_xml_down(r); n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "rPr")) continue;
        if (fz_xml_is_tag(n, "t")) {
            /* Word sometimes packs "2.标题 3.标题" into one paragraph. The second
             * marker is its own run ("3."); break so each item keeps the same left edge. */
            fz_xml* td = fz_xml_down(n);
            const char* tx = td ? fz_xml_text(td) : NULL;
            const char* mk = tx ? word_skip_leading_space(tx) : NULL;
            int d = 0;
            int marker = 0;
            if (mk && mk[0] >= '1' && mk[0] <= '9') {
                while (mk[d] >= '0' && mk[d] <= '9' && d < 3) d++;
                if (d > 0 && mk[d] == '.' && mk[d + 1] == 0) marker = 1;
                if (d > 0 && (word_utf8_eq(mk + d, "、") || word_utf8_eq(mk + d, "．")) && mk[d + 3] == 0) marker = 1;
            }
            if (marker && info && info->para_seen_text) fz_write_string(ctx, info->out, "<br/>\n");
            show_text(ctx, n, info, quote_font, compress_quotes);
            if (info && mk && mk[0]) info->para_seen_text = 1;
        } else if (fz_xml_is_tag(n, "br") || fz_xml_is_tag(n, "cr") || fz_xml_is_tag(n, "lineBreak")) {
            /* Soft wrap only. A manual page break after text starts the next block
             * on a new page. A leading break is applied before this paragraph opens.
             * lastRenderedPageBreak stays ignored (do_pages=0). */
            const char* bt = fz_xml_att_alt(n, "w:type", "type");
            if (word_xml_is_manual_page_break(n)) {
                if (info && info->para_seen_text && info->in_table == 0) info->pending_page_break = 1;
            } else if (bt && !strcmp(bt, "column"))
                emit_page_break(ctx, info);
            else
                fz_write_string(ctx, info->out, "<br/>\n");
        } else if (fz_xml_is_tag(n, "tab")) {
            if (info && info->para_leader)
                emit_word_tab(ctx, info, r, n);
            else
                fz_write_string(ctx, info->out, "&nbsp;&nbsp;&nbsp;&nbsp;");
        } else if (fz_xml_is_tag(n, "drawing"))
            emit_drawing(ctx, n, info);
        else if (fz_xml_is_tag(n, "pict") || fz_xml_is_tag(n, "object"))
            emit_pict(ctx, n, info);
        else if (fz_xml_is_tag(n, "AlternateContent")) {
            fz_xml* pict = word_alternate_pict(n);
            float offset;
            if (pict && !word_vml_paragraph_rule(info, pict, &offset)) emit_pict(ctx, pict, info);
        } else if (fz_xml_is_tag(n, "footnoteReference"))
            show_footnote(ctx, n, info);
        else if (fz_xml_is_tag(n, "lastRenderedPageBreak"))
            emit_page_break(ctx, info);
    }

    if (strike) fz_write_string(ctx, info->out, "</s>");
    if (underline) fz_write_string(ctx, info->out, "</u>");
    if (italic) fz_write_string(ctx, info->out, "</i>");
    if (bold) fz_write_string(ctx, info->out, "</b>");
    if (opened_spacing) fz_write_string(ctx, info->out, "</span>");
    if (inline_style) fz_write_printf(ctx, info->out, "</%s>", inline_style);
    if (opened_size) fz_write_string(ctx, info->out, "</span>");
    if (opened_color) fz_write_string(ctx, info->out, "</span>");
    if (opened_font) fz_write_string(ctx, info->out, "</span>");
}

/* Returns 1 when an opening <a> was written. Caller closes it. */
static int emit_word_anchor(fz_context* ctx, doc_info* info, const char* anchor) {
    if (!info || !anchor || !anchor[0]) return 0;
    if (!strcmp(anchor, "_GoBack") || strchr(anchor, '"') || strchr(anchor, '<')) return 0;
    fz_write_string(ctx, info->out, "<a href=\"#");
    doc_escape(ctx, info->out, anchor);
    /* Keep the printed TOC black. text-decoration:none so the dot leader is not struck through. */
    fz_write_string(ctx, info->out, "\" style=\"text-decoration:none;color:#000000\">");
    return 1;
}

static void emit_paragraph_children(fz_context* ctx, fz_xml* parent, doc_info* info) {
    fz_xml* n;
    int opened_field = 0;

    /* HYPERLINK \\l field: one link around the cached title, leader and page number. */
    if (info && info->para_field_anchor[0]) {
        char anchor[160];
        fz_strlcpy(anchor, info->para_field_anchor, sizeof anchor);
        info->para_field_anchor[0] = 0;
        opened_field = emit_word_anchor(ctx, info, anchor);
    }

    for (n = fz_xml_down(parent); n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "pPr") || fz_xml_is_tag(n, "bookmarkStart") || fz_xml_is_tag(n, "bookmarkEnd") ||
            fz_xml_is_tag(n, "proofErr"))
            continue;
        if (fz_xml_is_tag(n, "r"))
            emit_run(ctx, n, info);
        else if (fz_xml_is_tag(n, "hyperlink")) {
            const char* anchor = fz_xml_att_alt(n, "w:anchor", "anchor");
            int opened = emit_word_anchor(ctx, info, anchor);
            emit_paragraph_children(ctx, n, info);
            if (opened) fz_write_string(ctx, info->out, "</a>");
        } else if (fz_xml_is_tag(n, "ins") || fz_xml_is_tag(n, "del") || fz_xml_is_tag(n, "smartTag") ||
                   fz_xml_is_tag(n, "sdt") || fz_xml_is_tag(n, "sdtContent"))
            emit_paragraph_children(ctx, n, info);
        else if (fz_xml_is_tag(n, "drawing"))
            emit_drawing(ctx, n, info);
        else if (fz_xml_is_tag(n, "pict") || fz_xml_is_tag(n, "object"))
            emit_pict(ctx, n, info);
        else if (fz_xml_is_tag(n, "footnoteReference"))
            show_footnote(ctx, n, info);
        else if (fz_xml_is_tag(n, "lastRenderedPageBreak"))
            emit_page_break(ctx, info);
    }
    if (opened_field) fz_write_string(ctx, info->out, "</a>");
}

/* 落款日期: short line with 年, 月 and 日, not a sentence or a parenthetical. */
static int word_plain_looks_like_date_line(const char* plain) {
    const char* s = word_skip_leading_space(plain);
    int glyphs;
    if (!s || !s[0]) return 0;
    if (!strstr(s, "年") || !strstr(s, "月") || !strstr(s, "日")) return 0;
    if (strstr(s, "。") || strstr(s, "；") || strstr(s, "，") || strstr(s, "（") || strchr(s, '(')) return 0;
    glyphs = word_plain_glyph_count(s);
    return glyphs >= 4 && glyphs <= 20;
}

/* An indented signature followed by a manually padded date in the same paragraph. */
static fz_xml* word_inline_signoff_date(fz_xml* p, float font_pt, float* signature_width) {
    const char* signature = NULL;
    fz_xml* date = NULL;
    int line_break = 0;

    for (fz_xml* r = fz_xml_down(p); r; r = fz_xml_next(r)) {
        if (fz_xml_is_tag(r, "pPr")) continue;
        if (!fz_xml_is_tag(r, "r")) return NULL;
        for (fz_xml* n = fz_xml_down(r); n; n = fz_xml_next(n)) {
            if (fz_xml_is_tag(n, "rPr")) continue;
            if (!line_break && signature &&
                (fz_xml_is_tag(n, "cr") || (fz_xml_is_tag(n, "br") && !fz_xml_att_alt(n, "w:type", "type")))) {
                line_break = 1;
                continue;
            }
            if (!fz_xml_is_tag(n, "t")) return NULL;
            const char* text = fz_xml_text(fz_xml_down(n));
            if (!text) return NULL;
            if (!line_break) {
                if (signature) return NULL;
                signature = text;
            } else {
                if (date) return NULL;
                const char* value = word_skip_signoff_padding(text);
                size_t len = strlen(value);
                if (value - text < 8 || *value < '0' || *value > '9' || !word_plain_looks_like_date_line(value) ||
                    len < strlen("日") || strcmp(value + len - strlen("日"), "日"))
                    return NULL;
                date = n;
            }
        }
    }
    if (!date || word_plain_glyph_count(signature) > 32 || strstr(signature, "。")) return NULL;
    *signature_width = word_text_width_pt(signature, font_pt);
    return date;
}

/* Blank lines before 单位落款 + 日期 push the date onto the next page.
 * A following 附件 list is not a date, so those blanks stay (they paginate 附件). */
static int word_has_positioned_signoff(fz_xml* ppr, const char* plain) {
    fz_xml* ind = ppr ? fz_xml_find_down(ppr, "ind") : NULL;
    const char* first = ind ? fz_xml_att_alt(ind, "w:firstLine", "firstLine") : NULL;
    if (!first || word_measure_twips(first) <= 0) return 0;
    fz_xml* jc = fz_xml_find_down(ppr, "jc");
    const char* align = jc ? fz_xml_att_alt(jc, "w:val", "val") : NULL;
    const char* text = word_skip_leading_space(plain);
    if (align && strcmp(align, "left") && strcmp(align, "start")) return 0;
    if (word_looks_like_signoff(plain) || (text != plain && strstr(text, "（代章）"))) return 1;
    if (!fz_xml_find_down(ppr, "wordWrap") || rpr_flag_on(ppr, "wordWrap")) return 0;
    // An explicitly indented, nonwrapping agency name uses its first-line position.
    size_t len = strlen(text);
    while (len > 0 && text[len - 1] == ' ') len--;
    return len >= 3 && (word_utf8_eq(text + len - 3, "厅") || word_utf8_eq(text + len - 3, "局") ||
                        (len >= 9 && word_utf8_eq(text + len - 9, "办公室")));
}

static int word_date_follows_soon(fz_xml* p) {
    fz_xml* n;
    int seen = 0;
    int previous_right_aligned = 0;

    for (n = fz_xml_next(p); n && seen < 4; n = fz_xml_next(n)) {
        char plain[256];
        const char* s;
        if (fz_xml_is_tag(n, "tbl") || fz_xml_is_tag(n, "sectPr")) return 0;
        if (!fz_xml_is_tag(n, "p")) continue;
        if (word_paragraph_is_visually_empty(n)) continue;
        word_paragraph_plain_text(n, plain, (int)sizeof plain);
        fz_xml* ppr = fz_xml_find_down(n, "pPr");
        if (word_has_positioned_signoff(ppr, plain)) {
            // Keep the gap above the block without pushing its date onto a page by itself.
            fz_xml* prev = fz_xml_prev(p);
            return prev && fz_xml_is_tag(prev, "p") && word_paragraph_is_visually_empty(prev);
        }
        /* Explicitly centered, space-padded signatures retain their Word positioning
         * and the blank paragraph separating them from the preceding content. */
        fz_xml* jc = ppr ? fz_xml_find_down(ppr, "jc") : NULL;
        const char* align = jc ? jc_to_css_align(fz_xml_att_alt(jc, "w:val", "val")) : NULL;
        int right_aligned = align && !strcmp(align, "right");
        if (align && !strcmp(align, "center") && word_looks_like_signoff(plain)) return 0;
        // Explicitly right-aligned agency and date lines use the author's blank rows for pagination.
        if (word_plain_looks_like_date_line(plain)) return !(previous_right_aligned && right_aligned);
        previous_right_aligned = right_aligned;
        s = word_skip_leading_space(plain);
        /* A blank before 附件 is the gap under the body, not space inside the 落款. */
        if (word_utf8_eq(s, "附件")) return 0;
        if (word_plain_glyph_count(s) > 36) return 0;
        seen++;
    }
    return 0;
}

/* Leader on a paragraph tab stop: dot / middleDot / hyphen / underscore. Right tab wins. */
static void word_paragraph_tab_leader(fz_xml* ppr, int* leader, float* tab_pt) {
    fz_xml* tabs;
    fz_xml* tab;
    if (leader) *leader = 0;
    if (tab_pt) *tab_pt = 0;
    if (!ppr || !leader || !tab_pt) return;
    tabs = fz_xml_find_down(ppr, "tabs");
    if (!tabs) return;
    for (tab = fz_xml_down(tabs); tab; tab = fz_xml_next(tab)) {
        const char* lead;
        const char* val;
        const char* pos;
        int ch = 0;
        if (!fz_xml_is_tag(tab, "tab")) continue;
        lead = fz_xml_att_alt(tab, "w:leader", "leader");
        val = fz_xml_att_alt(tab, "w:val", "val");
        pos = fz_xml_att_alt(tab, "w:pos", "pos");
        if (!lead) continue;
        if (!strcmp(lead, "dot") || !strcmp(lead, "middleDot"))
            ch = '.';
        else if (!strcmp(lead, "hyphen"))
            ch = '-';
        else if (!strcmp(lead, "underscore"))
            ch = '_';
        if (!ch) continue;
        *leader = ch;
        if (pos && pos[0]) *tab_pt = word_measure_twips(pos) / 20.0f;
        if (val && !strcmp(val, "right")) return;
    }
}

static int word_name_is_toc(const char* name) {
    if (!name || !name[0]) return 0;
    if (!ascii_strncasecmp(name, "toc", 3)) return 1;
    /* UTF-8 目录 */
    if (!strncmp(name, "目录", 6)) return 1;
    return 0;
}

static fz_xml* word_style_by_id(doc_info* info, const char* style_id) {
    fz_xml* hit = word_style_node(info, style_id);
    fz_xml* root;
    fz_xml* child;
    if (hit) return hit;
    if (!info || !info->styles_xml || !style_id || !style_id[0]) return NULL;
    root = fz_xml_find_dfs(info->styles_xml, "styles", NULL, NULL);
    for (child = fz_xml_down(root ? root : info->styles_xml); child; child = fz_xml_next(child)) {
        const char* sid;
        if (!fz_xml_is_tag(child, "style")) continue;
        sid = fz_xml_att_alt(child, "w:styleId", "styleId");
        if (sid && !strcmp(sid, style_id)) return child;
    }
    return NULL;
}

/* w:pageBreakBefore with a missing val is on. val 0/false turns it off. */
static int word_ppr_page_break_before(fz_xml* ppr, int* explicit_out) {
    fz_xml* n;
    const char* v;
    if (explicit_out) *explicit_out = 0;
    if (!ppr) return 0;
    n = fz_xml_find_down(ppr, "pageBreakBefore");
    if (!n) return 0;
    if (explicit_out) *explicit_out = 1;
    v = fz_xml_att_alt(n, "w:val", "val");
    if (!v || !v[0]) return 1;
    if (!strcmp(v, "0") || !strcmp(v, "false") || !strcmp(v, "off")) return 0;
    return 1;
}

static int word_style_page_break_before(doc_info* info, const char* style_id) {
    const char* sid = style_id;
    int guard = 0;
    if (!info || !sid || !sid[0]) return 0;
    while (sid && sid[0] && guard < 8) {
        fz_xml* st = word_style_by_id(info, sid);
        fz_xml* ppr;
        fz_xml* based;
        int on = 0;
        int explicit = 0;
        const char* next = NULL;
        guard++;
        if (!st) break;
        ppr = fz_xml_find_down(st, "pPr");
        on = word_ppr_page_break_before(ppr, &explicit);
        if (explicit) return on;
        based = fz_xml_find_down(st, "basedOn");
        if (based) next = fz_xml_att_alt(based, "w:val", "val");
        sid = next;
    }
    return 0;
}

/* TOC style, and numbering inherited from the style (numId 0 stops the walk). */
static void word_style_fact(fz_context* ctx, doc_info* info, const char* style_id, int* is_toc, int* num_id,
                            int* ilvl) {
    int i;
    int toc = 0;
    int nid = 0;
    int lv = 0;
    const char* sid;
    int guard = 0;

    word_style_slot* slot = word_style_slot_for(info, style_id);

    if (is_toc) *is_toc = 0;
    if (num_id) *num_id = 0;
    if (ilvl) *ilvl = 0;
    if (!info || !style_id || !style_id[0]) return;
    if (slot && slot->have_fact) {
        if (is_toc) *is_toc = slot->fact_toc;
        if (num_id) *num_id = slot->fact_num;
        if (ilvl) *ilvl = slot->fact_ilvl;
        return;
    }
    for (i = 0; i < info->fact_n; i++) {
        if (!strcmp(info->fact_ids[i], style_id)) {
            if (is_toc) *is_toc = info->fact_toc[i];
            if (num_id) *num_id = info->fact_numid[i];
            if (ilvl) *ilvl = info->fact_ilvl[i];
            return;
        }
    }
    if (word_name_is_toc(style_id)) toc = 1;
    sid = style_id;
    while (sid && sid[0] && guard < 8) {
        fz_xml* st = word_style_by_id(info, sid);
        fz_xml* name_n;
        fz_xml* ppr;
        fz_xml* numpr;
        fz_xml* based;
        const char* name = NULL;
        const char* next = NULL;
        guard++;
        if (!st) break;
        name_n = fz_xml_find_down(st, "name");
        if (name_n) name = fz_xml_att_alt(name_n, "w:val", "val");
        if (!toc && word_name_is_toc(name)) toc = 1;
        ppr = fz_xml_find_down(st, "pPr");
        numpr = ppr ? fz_xml_find_down(ppr, "numPr") : NULL;
        if (numpr) {
            fz_xml* idn = fz_xml_find_down(numpr, "numId");
            fz_xml* iln = fz_xml_find_down(numpr, "ilvl");
            const char* iv = idn ? fz_xml_att_alt(idn, "w:val", "val") : NULL;
            const char* ilv = iln ? fz_xml_att_alt(iln, "w:val", "val") : NULL;
            nid = iv ? fz_atoi(iv) : 0;
            if (nid > 0 && ilv) lv = fz_atoi(ilv);
            if (lv < 0) lv = 0;
            if (lv >= WORD_NUM_ILVL_MAX) lv = WORD_NUM_ILVL_MAX - 1;
            break;
        }
        based = fz_xml_find_down(st, "basedOn");
        if (based) next = fz_xml_att_alt(based, "w:val", "val");
        sid = next;
    }
    if (info->fact_n == info->fact_cap) {
        int ncap = info->fact_cap ? info->fact_cap * 2 : 32;
        info->fact_ids = fz_realloc(ctx, info->fact_ids, sizeof(char*) * ncap);
        info->fact_toc = fz_realloc(ctx, info->fact_toc, ncap);
        info->fact_numid = fz_realloc(ctx, info->fact_numid, sizeof(int) * ncap);
        info->fact_ilvl = fz_realloc(ctx, info->fact_ilvl, sizeof(int) * ncap);
        info->fact_cap = ncap;
    }
    info->fact_ids[info->fact_n] = fz_strdup(ctx, style_id);
    info->fact_toc[info->fact_n] = (unsigned char)(toc ? 1 : 0);
    info->fact_numid[info->fact_n] = nid;
    info->fact_ilvl[info->fact_n] = lv;
    info->fact_n++;
    if (slot) {
        slot->have_fact = 1;
        slot->fact_toc = toc ? 1 : 0;
        slot->fact_num = nid;
        slot->fact_ilvl = lv;
    }
    if (is_toc) *is_toc = toc;
    if (num_id) *num_id = nid;
    if (ilvl) *ilvl = lv;
}

/* Paragraph tabs, else the TOC style (and its basedOn chain). */
static void word_begin_para_leader(doc_info* info, fz_xml* ppr, const char* style_id, float left_pt, float hanging_pt,
                                   float right_pt) {
    int leader = 0;
    float tab_pt = 0;
    int is_toc = 0;
    const char* sid = style_id;
    int guard = 0;

    if (!info) return;
    info->para_leader = 0;
    info->para_tab_pt = 0;
    info->para_origin_pt = 0;
    info->para_advance_pt = 0;
    if (info->para_font_pt < 0.5f) info->para_font_pt = info->doc_body_font_pt > 0.5f ? info->doc_body_font_pt : 12.0f;
    if (ppr) word_paragraph_tab_leader(ppr, &leader, &tab_pt);
    if (word_name_is_toc(style_id)) is_toc = 1;
    while (sid && sid[0] && guard < 8) {
        fz_xml* st = word_style_by_id(info, sid);
        fz_xml* name_n;
        fz_xml* sppr;
        fz_xml* based;
        const char* name = NULL;
        const char* next = NULL;
        guard++;
        if (!st) break;
        name_n = fz_xml_find_down(st, "name");
        if (name_n) name = fz_xml_att_alt(name_n, "w:val", "val");
        if (word_name_is_toc(name) || word_name_is_toc(sid)) is_toc = 1;
        if (!leader) {
            sppr = fz_xml_find_down(st, "pPr");
            if (sppr) word_paragraph_tab_leader(sppr, &leader, &tab_pt);
        }
        based = fz_xml_find_down(st, "basedOn");
        if (based) next = fz_xml_att_alt(based, "w:val", "val");
        sid = next;
    }
    if (!leader && is_toc) {
        leader = '.';
        tab_pt = 0;
    }
    if (!leader) return;
    {
        float limit = info->page_content_pt - right_pt;
        float origin = left_pt - hanging_pt;
        if (limit < 72.0f) limit = info->page_content_pt;
        if (limit < 72.0f) limit = 440.0f;
        if (tab_pt < 1.0f || tab_pt > limit) tab_pt = limit;
        if (origin < 0) origin = 0;
        info->para_leader = leader;
        info->para_tab_pt = tab_pt;
        info->para_origin_pt = origin;
    }
}

static void word_end_para_leader(doc_info* info) {
    if (!info) return;
    info->para_leader = 0;
    info->para_advance_pt = 0;
    info->para_field_anchor[0] = 0;
}

/* instrText HYPERLINK \\l "anchor" when Word did not wrap the line in w:hyperlink. */
static int word_copy_hyperlink_anchor(const char* s, char* buf, int cap) {
    const char* p;
    const char* local;
    int i = 0;
    if (!buf || cap < 2) return 0;
    buf[0] = 0;
    if (!s) return 0;
    p = strstr(s, "HYPERLINK");
    if (!p) return 0;
    p += 9;
    local = strstr(p, "\\l");
    if (!local) local = strstr(p, "\\L");
    if (!local) return 0;
    p = local + 2;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '"') {
        p++;
        while (*p && *p != '"' && i < cap - 1) buf[i++] = *p++;
    } else {
        while (*p && *p != ' ' && *p != '"' && *p != '\\' && i < cap - 1) buf[i++] = *p++;
    }
    buf[i] = 0;
    if (i == 0 || !strcmp(buf, "_GoBack")) {
        buf[0] = 0;
        return 0;
    }
    return 1;
}

static void word_note_field_anchor(doc_info* info, fz_xml* p) {
    char instr[512];
    int nlen = 0;
    fz_xml* n;
    if (!info) return;
    info->para_field_anchor[0] = 0;
    if (!p) return;
    if (fz_xml_find_dfs_top(fz_xml_down(p), "hyperlink", NULL, NULL, p)) return;
    instr[0] = 0;
    n = fz_xml_find_dfs_top(fz_xml_down(p), "instrText", NULL, NULL, p);
    while (n && nlen < (int)sizeof(instr) - 1) {
        fz_xml* t = fz_xml_down(n);
        const char* s = t ? fz_xml_text(t) : NULL;
        if (s) {
            int L = (int)strlen(s);
            if (nlen + L >= (int)sizeof(instr)) L = (int)sizeof(instr) - 1 - nlen;
            if (L > 0) {
                memcpy(instr + nlen, s, (size_t)L);
                nlen += L;
                instr[nlen] = 0;
            }
        }
        n = fz_xml_find_next_dfs_top(n, "instrText", NULL, NULL, p);
    }
    word_copy_hyperlink_anchor(instr, info->para_field_anchor, (int)sizeof info->para_field_anchor);
}

static void emit_paragraph(fz_context* ctx, fz_xml* p, doc_info* info) {
    fz_xml* ppr;
    fz_xml* pstyle;
    fz_xml* jc;
    fz_xml* numpr;
    const char* style_val = NULL;
    const char* align = NULL;
    const char* tag = "p";
    const char* cls = NULL;
    const char* bm_name = NULL;
    int list = 0; /* 1=ul, 2=ol — only when numbering.xml cannot synthesize a marker */
    int heading_level = 0;
    int outline_inferred = 0;
    int signoff = 0;
    float roster_em = 0;
    float indent_em = 0;
    float indent_pt = 0;
    float left_pt = 0;
    float right_pt = 0;
    float hanging_pt = 0;
    float space_before_pt = 0;
    float space_after_pt = 0;
    float line_mult = 0;
    float line_pt = 0;
    int num_id = 0;
    int num_off = 0;
    int ilvl = 0;
    char marker[96];
    int have_marker = 0;
    char tag_buf[4];
    char style_css[640];
    int style_n = 0;

    /* A paragraph that only holds sectPr is the section break: omitted w:type
     * means next page, not a blank line. Other empty paragraphs are real
     * vertical space (落款后的空行). Dropping them pulls 附件1 onto the
     * signature page. Table cells already size from trHeight. */
    if (word_paragraph_is_visually_empty(p)) {
        fz_xml* sect = word_paragraph_sectpr(p);
        /* A TOC bookmark often starts on the page-break paragraph and ends on the heading. */
        if (info) {
            const char* bm = paragraph_bookmark_name(info, p);
            if (bm && word_ptoc_has(info, bm)) info->pending_ptoc_bm = bm;
        }
        float before_pt = 0, after_pt = 0, line_mult = 0, line_pt = 0;
        if (sect) {
            if (info && word_sectpr_starts_new_page(sect)) {
                word_note_following_page_box(p, info);
                info->pending_page_break = 1;
            }
            return;
        }
        /* Ctrl+Enter is an empty paragraph holding w:br type=page. Do not turn it
         * into a blank line on the same page. */
        if (info && info->in_table == 0 && word_paragraph_leading_page_break(p)) {
            info->pending_page_break = 1;
            return;
        }
        /* Keep 落款 and 日期 together. Blanks after the date (before 附件) still count. */
        if (word_date_follows_soon(p)) return;
        if (!info || info->in_table) return;
        word_ppr_spacing(fz_xml_find_down(p, "pPr"), &before_pt, &after_pt, &line_mult, &line_pt);
        if (line_pt < 0.5f) {
            float pt = info->doc_body_font_pt > 0.5f ? info->doc_body_font_pt : 16.0f;
            /* Body CSS uses line-height 1.55. A Word "single" blank line should match that,
             * otherwise the gap under 特此说明 looks like it is missing. */
            if (line_mult > 0.95f && line_mult < 1.05f)
                line_pt = pt * 1.55f;
            else if (line_mult > 0.05f)
                line_pt = pt * line_mult;
            else
                line_pt = pt * 1.5f;
        }
        close_word_list(ctx, info);
        word_consume_section_page(ctx, info);
        fz_write_string(ctx, info->out, "<p style=\"");
        if (info->pending_page_break) {
            fz_write_string(ctx, info->out, "page-break-before:always;");
            info->pending_page_break = 0;
        }
        fz_write_printf(ctx, info->out, "margin:0;line-height:%.1fpt\">&#160;</p>\n", line_pt);
        return;
    }

    marker[0] = 0;
    ppr = fz_xml_find_down(p, "pPr");
    if (ppr) {
        pstyle = fz_xml_find_down(ppr, "pStyle");
        if (pstyle) style_val = fz_xml_att_alt(pstyle, "w:val", "val");
        if (info && style_val) word_collect_printed_toc(ctx, info, p, style_val);
        jc = fz_xml_find_down(ppr, "jc");
        if (jc) align = jc_to_css_align(fz_xml_att_alt(jc, "w:val", "val"));
        if (info && info->in_table == 0) {
            int explicit_break = 0;
            int break_before = word_ppr_page_break_before(ppr, &explicit_break);
            if (!explicit_break && style_val) break_before = word_style_page_break_before(info, style_val);
            if (break_before || word_paragraph_leading_page_break(p)) info->pending_page_break = 1;
        }
        word_ppr_text_indent(ppr, &indent_em, &indent_pt, &left_pt, &hanging_pt);
        {
            fz_xml* ind = fz_xml_find_down(ppr, "ind");
            const char* right = ind ? fz_xml_att_alt(ind, "w:right", "right") : NULL;
            int rw;
            if (!right && ind) right = fz_xml_att_alt(ind, "w:end", "end");
            rw = right ? word_measure_twips(right) : 0;
            /* Huge right indent forces "1. 2. 3. 4." onto one marker per line. */
            right_pt = (float)rw / 20.0f;
        }
        word_ppr_spacing(ppr, &space_before_pt, &space_after_pt, &line_mult, &line_pt);
        numpr = fz_xml_find_down(ppr, "numPr");
        if (numpr) {
            fz_xml* idn = fz_xml_find_down(numpr, "numId");
            fz_xml* iln = fz_xml_find_down(numpr, "ilvl");
            const char* iv = idn ? fz_xml_att_alt(idn, "w:val", "val") : NULL;
            const char* lv = iln ? fz_xml_att_alt(iln, "w:val", "val") : NULL;
            if (iv) num_id = fz_atoi(iv);
            if (lv) ilvl = fz_atoi(lv);
            if (ilvl < 0) ilvl = 0;
            if (ilvl >= WORD_NUM_ILVL_MAX) ilvl = WORD_NUM_ILVL_MAX - 1;
            /* numId 0 on the paragraph turns style numbering off. */
            if (iv && num_id == 0) num_off = 1;
        }
    }
    /* Heading styles keep 第1章 / 1.1 / 1.1.1 on the style, not on each paragraph. */
    if (!num_off && num_id <= 0 && style_val && info) {
        int style_toc = 0;
        int style_num = 0;
        int style_ilvl = 0;
        word_style_fact(ctx, info, style_val, &style_toc, &style_num, &style_ilvl);
        if (style_num > 0 && !style_toc) {
            num_id = style_num;
            ilvl = style_ilvl;
        }
    }

    /* Inherit firstLine/left from paragraph style (e.g. Normal firstLineChars=200).
     * Table cells throw this indent away; resolving it walks styles for every cell. */
    if (!(info && info->in_table) && indent_em < 0.01f && indent_pt < 0.01f && left_pt < 0.01f && hanging_pt < 0.01f) {
        const char* sid = style_val ? style_val : (info ? info->default_pstyle : NULL);
        /* Centered/right titles should not pick up Normal firstLine. */
        if (!(align && (!strcmp(align, "center") || !strcmp(align, "right")))) {
            float sem = 0, spt = 0, sleft = 0, shang = 0;
            word_style_resolve_indent(info, sid, &sem, &spt, &sleft, &shang);
            indent_em = sem;
            indent_pt = spt;
            left_pt = sleft;
            hanging_pt = shang;
        }
    }

    /* Effective run size when w:r omits w:sz: pPr rPr → pStyle → Normal. */
    if (info) {
        float para_pt = 0;
        const char* pea = NULL;
        const char* plat = NULL;
        info->run_default_ea[0] = 0;
        info->run_default_latin[0] = 0;
        if (ppr) {
            para_pt = word_rpr_font_pt(fz_xml_find_down(ppr, "rPr"));
            word_rpr_font_names(info, fz_xml_find_down(ppr, "rPr"), &pea, &plat);
            if (pea) word_copy_font_name(info->run_default_ea, (int)sizeof info->run_default_ea, pea);
            if (plat) word_copy_font_name(info->run_default_latin, (int)sizeof info->run_default_latin, plat);
        }
        if (para_pt < 0.5f || !info->run_default_ea[0] || !info->run_default_latin[0]) {
            const char* sid = style_val ? style_val : info->default_pstyle;
            char sea[128] = {0};
            char slat[128] = {0};
            if (para_pt < 0.5f) para_pt = word_style_resolve_font_pt(info, sid);
            word_style_resolve_fonts(info, sid, sea, (int)sizeof sea, slat, (int)sizeof slat);
            if (!info->run_default_ea[0] && sea[0])
                word_copy_font_name(info->run_default_ea, (int)sizeof info->run_default_ea, sea);
            if (!info->run_default_latin[0] && slat[0])
                word_copy_font_name(info->run_default_latin, (int)sizeof info->run_default_latin, slat);
        }
        info->run_default_font_pt = para_pt;
    }

    /* leftChars / hangingChars / rightChars are hundredths of a character.
     * Word omits the twip value when the author only set the character indent
     * (附件2's "2." is leftChars=500, aligned under "1."). */
    if (ppr && info && !info->in_table) {
        fz_xml* ind = fz_xml_find_down(ppr, "ind");
        float em = info->run_default_font_pt > 0.5f ? info->run_default_font_pt : info->doc_body_font_pt;
        float unit;
        if (em < 0.5f) em = 16.0f;
        unit = em + info->grid_track_pt;
        if (unit < 1.0f) unit = em;
        if (ind && left_pt < 0.01f && !fz_xml_att_alt(ind, "w:left", "left") &&
            !fz_xml_att_alt(ind, "w:start", "start")) {
            const char* lc = fz_xml_att_alt(ind, "w:leftChars", "leftChars");
            int n = lc ? fz_atoi(lc) : 0;
            if (n > 0) left_pt = (n / 100.0f) * unit;
        }
        if (ind && hanging_pt < 0.01f && !fz_xml_att_alt(ind, "w:hanging", "hanging")) {
            const char* hc = fz_xml_att_alt(ind, "w:hangingChars", "hangingChars");
            int n = hc ? fz_atoi(hc) : 0;
            if (n > 0) hanging_pt = (n / 100.0f) * unit;
        }
        if (ind && fz_abs(right_pt) < 0.01f && !fz_xml_att_alt(ind, "w:right", "right") &&
            !fz_xml_att_alt(ind, "w:end", "end")) {
            const char* rc = fz_xml_att_alt(ind, "w:rightChars", "rightChars");
            int n = rc ? fz_atoi(rc) : 0;
            if (n) right_pt = (n / 100.0f) * unit;
        }
    }

    bm_name = paragraph_bookmark_name(info, p);
    if (info && info->pending_ptoc_bm) {
        if (!bm_name)
            bm_name = info->pending_ptoc_bm;
        else if (strcmp(bm_name, info->pending_ptoc_bm))
            info->pending_ptoc_extra = info->pending_ptoc_bm;
        info->pending_ptoc_bm = NULL;
    }

    if (style_val) heading_level = word_style_heading_level(info, style_val);

    /* No Heading/标题 style: infer 公文 outline from paragraph text.
     * Table cells are not outline headings; skipping the plain-text walk matters
     * on investment books with tens of thousands of cells. */
    if (!(info && info->in_table)) {
        char plain[512];
        word_paragraph_plain_text(p, plain, (int)sizeof plain);
        if (info) info->preserve_roster_spaces = word_looks_like_roster_line(plain);
        /* A manually split roster can wrap one name onto its own line when
         * the replacement font is slightly wider than Word's. */
        if (!strncmp(plain, "出席人员", strlen("出席人员")) && fz_xml_is_tag(fz_xml_next(p), "p")) {
            char next[512];
            word_paragraph_plain_text(fz_xml_next(p), next, sizeof next);
            if (strstr(next, "排名不分先后")) roster_em = word_plain_visual_em(plain);
        }
        if (heading_level == 0 && info && info->in_table == 0) {
            int style_toc = 0;
            if (style_val) word_style_fact(ctx, info, style_val, &style_toc, NULL, NULL);
            /* Printed TOC lines (toc 1 / TOC1) are links, not a second outline. */
            if (!style_toc) heading_level = word_infer_text_heading_level(plain);
            if (heading_level > 0) outline_inferred = 1;
            if (heading_level == 0 && word_looks_like_official_doc_title(plain, align)) heading_level = 1;
            if (heading_level == 0 && word_has_positioned_signoff(ppr, plain)) {
                float pt = info->run_default_font_pt > 0.5f ? info->run_default_font_pt : 16.0f;
                // Word reserves half a CJK cell for each padding space in this block.
                indent_pt += word_leading_space_pt(plain, pt);
                float overflow =
                    left_pt + indent_pt + word_plain_visual_em(plain) * pt + right_pt - info->page_content_pt;
                // Word lets the end of a short, positioned signoff extend into the margin.
                if (overflow > 0 && overflow < pt) right_pt -= pt;
                align = "left";
                info->skip_leading_ws = 1;
            }
            /* For signoffs without a Word position, retain the right-aligned fallback. */
            if (heading_level == 0 && !align && word_looks_like_signoff(plain)) signoff = 1;
            /* Huge firstLine / left indent without jc → fake 红头/文号 center. */
            if (!align && !signoff && word_looks_like_fake_center_indent(plain, indent_em, indent_pt, left_pt)) {
                align = "center";
                indent_em = 0;
                indent_pt = 0;
                left_pt = 0;
            }
            /* jc=right + condensed oversized agency line → true center + fit one line. */
            {
                float max_run_pt = 0;
                int min_scale = 100;
                word_paragraph_run_metrics(p, &max_run_pt, &min_scale);
                if (info && word_looks_like_hongtou_banner(plain, align, max_run_pt, min_scale)) {
                    int glyphs = word_plain_glyph_count(word_skip_leading_space(plain));
                    float fit_pt = max_run_pt;
                    float scale = (min_scale > 0 && min_scale < 100) ? ((float)min_scale / 100.0f) : 1.0f;
                    align = "center";
                    indent_em = 0;
                    indent_pt = 0;
                    left_pt = 0;
                    hanging_pt = 0;
                    /* Approximate Word w:w (no true horizontal glyph scale in HTML). */
                    if (scale < 0.999f) fit_pt = max_run_pt * scale;
                    if (info->page_content_pt > 40.0f && glyphs > 0) {
                        float cap = (info->page_content_pt * 0.98f) / (float)glyphs;
                        if (cap > 12.0f && cap < fit_pt) fit_pt = cap;
                    }
                    if (fit_pt > 12.0f && fit_pt + 0.5f < max_run_pt) info->force_run_font_pt = fit_pt;
                } else if (info && align && !strcmp(align, "center") && strstr(plain, "清单") &&
                           info->page_content_pt > 40.0f && !word_xml_has_desc_tag(p, "br")) {
                    /* Fake-centered form title (整改清单): bold SimSun is wider than 1em,
                     * so the last few glyphs wrap. Fit one line, matching Word. */
                    int glyphs = word_plain_glyph_count(word_skip_leading_space(plain));
                    int any_bold = word_xml_has_desc_tag(p, "b") || word_xml_has_desc_tag(p, "bCs");
                    float adv = any_bold ? 1.12f : 1.0f;
                    if (max_run_pt >= 16.0f && glyphs >= 8 && glyphs <= 48 && !strstr(plain, "。") &&
                        !strstr(plain, "；")) {
                        float need = max_run_pt * (float)glyphs * adv;
                        if (need > info->page_content_pt * 0.92f) {
                            float cap = (info->page_content_pt * 0.90f) / ((float)glyphs * adv);
                            if (cap > 12.0f && cap + 0.5f < max_run_pt) info->force_run_font_pt = cap;
                        }
                    }
                }
            }
        }
        /* Empty Heading-styled lines must not become blank sidebar bookmarks. */
        if (heading_level > 0 && word_plain_is_blank(plain)) {
            heading_level = 0;
            outline_inferred = 0;
        }
        /* Word often paints 第1章 and 1.1 with the same Heading style, so the
         * HTML outline keeps them as siblings. Deepen from the visible number
         * (1.1 → h2, 1.1.1 → h3) without lifting a style that is already deeper. */
        if (heading_level > 0 && info && info->in_table == 0) {
            int structural = word_structural_heading_depth(plain);
            if (structural > heading_level && structural <= 6) heading_level = structural;
        }
    }

    if (info && info->centered_signoff_block) {
        align = "center";
        left_pt = right_pt = indent_pt = indent_em = hanging_pt = 0;
        info->skip_leading_ws = 1;
    }

    /* Center/right + firstLine shifts the block off true center (Word leftover). */
    if (align && (!strcmp(align, "center") || !strcmp(align, "right"))) {
        char centered_plain[512];
        word_paragraph_plain_text(p, centered_plain, (int)sizeof centered_plain);
        int padded_center = !strcmp(align, "center") && word_looks_like_signoff(centered_plain);
        if (!padded_center) {
            indent_em = 0;
            indent_pt = 0;
            hanging_pt = 0;
            /* Fake-centered 文号 used left indent with no jc — drop it once centered. */
            if (!strcmp(align, "center")) left_pt = 0;
        }
    }

    /* Word sometimes combines centered dates with padding spaces to position
     * them below a right-aligned signature. Preserved spaces can wrap the year. */
    if (align && !strcmp(align, "center") && !(info && info->in_table)) {
        char date_plain[512];
        word_paragraph_plain_text(p, date_plain, (int)sizeof date_plain);
        if (word_plain_looks_like_date_line(date_plain) && word_looks_like_signoff(date_plain)) {
            fz_xml* prev = fz_xml_prev(p);
            if (prev && fz_xml_is_tag(prev, "p")) {
                fz_xml* prev_jc = fz_xml_find_down(fz_xml_find_down(prev, "pPr"), "jc");
                const char* prev_align = prev_jc ? fz_xml_att_alt(prev_jc, "w:val", "val") : NULL;
                if (prev_align && !strcmp(prev_align, "right") && info) {
                    signoff = 1;
                    info->signoff_pad_em = 0;
                    char signature[512];
                    float gap;
                    word_paragraph_plain_text(prev, signature, (int)sizeof signature);
                    gap = word_plain_visual_em(signature) - word_plain_visual_em(date_plain);
                    if (gap > 0) info->signoff_pad_em = gap * 0.5f;
                }
            }
        }
    }
    if (signoff) {
        align = "right";
        indent_em = 0;
        indent_pt = 0;
        left_pt = 0;
        hanging_pt = 0;
        if (info) {
            info->signoff_emit = 1;
            info->skip_leading_ws = 1;
        }
    }

    /* Table cells: firstLine/hanging fights the grid. Keep w:ind left —
     * form headers center short labels with left indent, not jc. */
    if (info && info->in_table) {
        indent_em = 0;
        indent_pt = 0;
        hanging_pt = 0;
        /* Some forms center header labels with an explicit left indent. */
        if (info->table_row >= 0 && info->table_row < 2 && !align && left_pt > 0) {
            align = "center";
            left_pt = 0;
            right_pt = 0;
        }
        left_pt += info->table_cell_left_pt;
        right_pt += info->table_cell_right_pt;
    }

    if (heading_level >= 1 && heading_level <= 6) {
        fz_snprintf(tag_buf, sizeof tag_buf, "h%d", heading_level);
        tag = tag_buf;
        /* Strip Word space-padding so TOC titles are not nbsp-indented blanks. */
        if (info) info->skip_leading_ws = 1;
        if (outline_inferred) cls = "Outline";
        /* Keep Word firstLine on 1./（一） body-like headings — 公文 still indents them. */
    } else if (style_val) {
        if (!strcmp(style_val, "Heading1") || !strcmp(style_val, "heading 1") || !strcmp(style_val, "标题1") ||
            !strcmp(style_val, "标题 1"))
            tag = "h1";
        else if (!strcmp(style_val, "Heading2") || !strcmp(style_val, "heading 2") || !strcmp(style_val, "标题2") ||
                 !strcmp(style_val, "标题 2"))
            tag = "h2";
        else if (!strcmp(style_val, "Heading3") || !strcmp(style_val, "heading 3") || !strcmp(style_val, "标题3") ||
                 !strcmp(style_val, "标题 3"))
            tag = "h3";
        else if (!strcmp(style_val, "Heading4") || !strcmp(style_val, "heading 4") || !strcmp(style_val, "标题4") ||
                 !strcmp(style_val, "标题 4"))
            tag = "h4";
        else if (!strcmp(style_val, "Heading5") || !strcmp(style_val, "heading 5") || !strcmp(style_val, "标题5") ||
                 !strcmp(style_val, "标题 5"))
            tag = "h5";
        else if (!strcmp(style_val, "Heading6") || !strcmp(style_val, "heading 6") || !strcmp(style_val, "标题6") ||
                 !strcmp(style_val, "标题 6"))
            tag = "h6";
        else if (!strcmp(style_val, "SourceCode"))
            tag = "pre";
        else if (!strcmp(style_val, "ListBullet") || !strcmp(style_val, "ListParagraph"))
            list = 1;
        else if (!strcmp(style_val, "ListNumber"))
            list = 2;
        else if (!strcmp(style_val, "Title") || !strcmp(style_val, "标题")) {
            char plain[512];
            word_paragraph_plain_text(p, plain, (int)sizeof plain);
            if (!word_plain_is_blank(plain)) {
                tag = "h1"; /* class=Title is not in HTML outline; need a real heading */
                if (info) info->skip_leading_ws = 1;
            }
        } else if (!strcmp(style_val, "Subtitle") || !strcmp(style_val, "副标题")) {
            char plain[512];
            word_paragraph_plain_text(p, plain, (int)sizeof plain);
            if (!word_plain_is_blank(plain)) {
                tag = "h2";
                if (info) info->skip_leading_ws = 1;
            }
        } else if (!strcmp(style_val, "BodyText") || !strcmp(style_val, "Normal") || !strcmp(style_val, "正文"))
            cls = NULL;
        else
            cls = style_val;
    }

    /* Named Word bookmark (Insert → Bookmark) without a heading style: TOC entry. */
    if (bm_name && is_user_word_bookmark_name(bm_name) && !strcmp(tag, "p") && list == 0) {
        fz_write_string(ctx, info->out, "<h6 id=\"");
        doc_escape(ctx, info->out, bm_name);
        fz_write_string(ctx, info->out, "\" class=\"WordBookmark\">");
        doc_escape(ctx, info->out, bm_name);
        fz_write_string(ctx, info->out, "</h6>\n");
        bm_name = NULL; /* avoid duplicate id on the following <p> */
    }

    /* Prefer numbering.xml markers over blind <ul>/<ol> for numPr paragraphs. */
    if (num_id > 0 && info) {
        float num_left = 0, num_hang = 0, num_first = 0;
        have_marker =
            word_num_take(ctx, info, num_id, ilvl, marker, (int)sizeof marker, &num_left, &num_hang, &num_first);
        if (have_marker) {
            list = 0;
            /* Numbering lvl indent wins over paragraph firstLine (avoids double indent). */
            if (!(info->in_table)) {
                if (num_left > 0.01f) left_pt = num_left;
                if (num_hang > 0.01f) {
                    hanging_pt = num_hang;
                    indent_em = 0;
                    indent_pt = 0;
                } else if (num_first > 0.01f) {
                    /* Some list styles use firstLine on the lvl (not hanging). */
                    indent_pt = num_first;
                    indent_em = 0;
                    hanging_pt = 0;
                }
            }
            /* Auto-numbered lines stay body-sized even if text looks like 1.xxx. */
            if (outline_inferred) {
                tag = "p";
                cls = NULL;
                outline_inferred = 0;
                if (info) info->skip_leading_ws = 0;
            }
        } else if (list == 0 && !strcmp(tag, "p")) {
            /* numbering.xml missing/unresolved: keep old list fallback. */
            list = 1;
        }
    }

    if (list && !have_marker) {
        if (info->list_kind != list) {
            close_word_list(ctx, info);
            if (list == 1)
                fz_write_string(ctx, info->out, "<ul>\n");
            else
                fz_write_string(ctx, info->out, "<ol>\n");
            info->list_kind = list;
        }
        if (info && info->pending_page_break && !word_consume_section_page(ctx, info)) {
            fz_write_string(ctx, info->out, "<li style=\"page-break-before:always\">");
            info->pending_page_break = 0;
        } else
            fz_write_string(ctx, info->out, "<li>");
        if (bm_name && !is_user_word_bookmark_name(bm_name)) {
            fz_write_string(ctx, info->out, "<a id=\"");
            doc_escape(ctx, info->out, bm_name);
            fz_write_string(ctx, info->out, "\"></a>");
        }
        emit_extra_bookmark_anchors(ctx, p, info, bm_name);
        if (info) {
            info->in_paragraph++;
            info->para_seen_text = 0;
            word_note_field_anchor(info, p);
            word_begin_para_leader(info, ppr, style_val, left_pt, hanging_pt, right_pt);
        }
        emit_paragraph_children(ctx, p, info);
        word_end_para_leader(info);
        if (info && info->in_paragraph > 0) info->in_paragraph--;
        if (info) {
            info->run_default_font_pt = 0;
            info->force_run_font_pt = 0;
            info->run_default_ea[0] = 0;
            info->run_default_latin[0] = 0;
        }
        fz_write_string(ctx, info->out, "</li>\n");
        return;
    }

    close_word_list(ctx, info);

    /* 一、/二、 are indented with four spaces; 三、 uses w:ind firstLine.
     * Headings strip those spaces (TOC). Put the width back.
     * 附件 "2." is left+hanging, and the spaces fill that hanging gap so
     * "2." lines up with "1.". Stripping the spaces must not close the gap. */
    if (info && info->skip_leading_ws && !signoff &&
        !(align && (!strcmp(align, "center") || !strcmp(align, "right")))) {
        char lead_plain[512];
        float font_pt = info->run_default_font_pt > 0.5f ? info->run_default_font_pt : 16.0f;
        float lead_pt;
        {
            fz_xml* rn;
            for (rn = fz_xml_down(p); rn; rn = fz_xml_next(rn)) {
                float rpt;
                if (!fz_xml_is_tag(rn, "r")) continue;
                rpt = word_rpr_font_pt(fz_xml_find_down(rn, "rPr"));
                if (rpt > 0.5f) {
                    font_pt = rpt;
                    break;
                }
            }
        }
        word_paragraph_plain_text(p, lead_plain, (int)sizeof lead_plain);
        lead_pt = word_leading_space_pt(lead_plain, font_pt);
        if (lead_pt > 0.5f && hanging_pt > 0.01f) {
            float extra = lead_pt - hanging_pt;
            if (extra >= -0.5f) {
                hanging_pt = 0;
                if (extra > 0.5f) indent_pt += extra;
            } else
                hanging_pt = -extra;
        } else if (lead_pt > 0.5f && left_pt < 0.01f && indent_pt < 0.01f && indent_em < 0.01f)
            indent_pt = lead_pt;
    }

    if (info) {
        float upt = word_paragraph_uniform_run_pt(p);
        if (upt > 0.5f) info->run_default_font_pt = upt;
        if (roster_em > 0) {
            float size = info->run_default_font_pt > 0.5f ? info->run_default_font_pt : info->doc_body_font_pt;
            float fit = (info->page_content_pt - left_pt - right_pt) * 0.985f / roster_em;
            if (fit > 12.0f && fit >= size * 0.90f && fit < size) {
                info->run_default_font_pt = fit;
                info->force_run_font_pt = fit;
            }
        }
    }

    if (info && !info->in_table && !signoff && align && !strcmp(align, "left") && indent_pt >= 48 && indent_em == 0 &&
        hanging_pt == 0 && info->run_default_font_pt > 0.5f) {
        float width = 0;
        fz_xml* date = word_inline_signoff_date(p, info->run_default_font_pt, &width);
        float remaining = info->page_content_pt - left_pt - indent_pt - width - right_pt;
        if (date && width > 0 && remaining >= 0) {
            /* Keep the midpoint of the indented signature and give both lines room to fit. */
            float extra = fz_min(remaining, info->run_default_font_pt);
            left_pt += indent_pt - extra;
            right_pt += remaining - extra;
            indent_pt = 0;
            align = "center";
            info->centered_signoff_date = date;
        }
    }
    /* adjustRightInd + a character grid: a line that overflows by less than one
     * glyph stays on that line in Word (附件1's last 料). Only single-line
     * paragraphs, so a long body paragraph does not pull up its second line. */
    if (info && !info->in_table && ppr && info->page_content_pt > 40.0f) {
        fz_xml* adj = fz_xml_find_down(ppr, "adjustRightInd");
        const char* aval = adj ? fz_xml_att_alt(adj, "w:val", "val") : NULL;
        int adj_on = adj && !(aval && (!strcmp(aval, "0") || !strcmp(aval, "false") || !strcmp(aval, "off")));
        if (adj_on) {
            char fit_plain[512];
            float em = info->run_default_font_pt > 0.5f ? info->run_default_font_pt : info->doc_body_font_pt;
            float unit;
            float width;
            float start;
            float avail;
            if (em < 0.5f) em = 16.0f;
            unit = em + info->grid_track_pt;
            if (unit < 1.0f) unit = em;
            word_paragraph_plain_text(p, fit_plain, (int)sizeof fit_plain);
            width = word_plain_visual_em(fit_plain) * unit;
            start = left_pt;
            if (hanging_pt > 0.01f)
                start -= hanging_pt;
            else if (indent_pt > 0.01f)
                start += indent_pt;
            else if (indent_em > 0.01f)
                start += indent_em * unit;
            avail = info->page_content_pt - start - right_pt;
            if (width > avail && width < avail + unit * 1.05f) right_pt -= (width - avail + 0.75f);
        }
    }
    style_css[0] = 0;
    style_n = word_rule_css(info, p, style_css, sizeof style_css);
    if (style_n && align && !strcmp(align, "right")) left_pt = 0;
    {
        int wrote_size = 0;
        if (info && info->run_default_font_pt > 0.5f) {
            float body_pt = info->doc_body_font_pt > 0.5f ? info->doc_body_font_pt : 12.0f;
            float d = info->run_default_font_pt - body_pt;
            if (d < 0) d = -d;
            if (d > 0.6f) {
                style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%sfont-size:%.1fpt",
                                       style_n ? ";" : "", info->run_default_font_pt);
                wrote_size = 1;
            }
        }
        /* Use 1em (not font-size:inherit — MuPDF ignores inherit for font-size). */
        if (!wrote_size && cls && !strcmp(cls, "Outline"))
            style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n,
                                   "%sfont-size:1em;font-weight:normal", style_n ? ";" : "");
    }
    if (align)
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%stext-align:%s",
                               style_n ? ";" : "", align);
    if (signoff && info && info->signoff_pad_em > 0.01f)
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%spadding-right:%.2fem",
                               style_n ? ";" : "", info->signoff_pad_em);
    if (left_pt > 0.01f)
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%smargin-left:%.1fpt",
                               style_n ? ";" : "", left_pt);
    if (fz_abs(right_pt) > 0.01f)
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%smargin-right:%.1fpt",
                               style_n ? ";" : "", right_pt);
    if (hanging_pt > 0.01f)
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%stext-indent:-%.1fpt",
                               style_n ? ";" : "", hanging_pt);
    else if (indent_em > 0.01f)
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%stext-indent:%.2fem",
                               style_n ? ";" : "", indent_em);
    else if (indent_pt > 0.01f)
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%stext-indent:%.1fpt",
                               style_n ? ";" : "", indent_pt);
    if (space_before_pt > 0.01f)
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%smargin-top:%.1fpt",
                               style_n ? ";" : "", space_before_pt);
    if (space_after_pt > 0.01f)
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%smargin-bottom:%.1fpt",
                               style_n ? ";" : "", space_after_pt);
    /* atLeast is a floor, not a fixed baseline distance smaller than the text. */
    if (line_pt > 0 && ppr) {
        fz_xml* sp = fz_xml_find_down(ppr, "spacing");
        const char* rule = sp ? fz_xml_att_alt(sp, "w:lineRule", "lineRule") : NULL;
        if (rule && !strcmp(rule, "atLeast")) {
            float em = info->run_default_font_pt > 0.5f ? info->run_default_font_pt : info->doc_body_font_pt;
            line_mult = em > 0 ? fz_max(1.2f, line_pt / em) : 1.2f;
            line_pt = 0;
        }
    }

    if (info && info->grid_line_pitch_pt > 0.5f && line_pt < 0.5f) {
        fz_xml* sp = ppr ? fz_xml_find_down(ppr, "spacing") : NULL;
        const char* rule = sp ? fz_xml_att_alt(sp, "w:lineRule", "lineRule") : NULL;
        fz_xml* snap = ppr ? fz_xml_find_down(ppr, "snapToGrid") : NULL;
        const char* snap_v = snap ? fz_xml_att_alt(snap, "w:val", "val") : NULL;
        int snap_off = snap_v && (!strcmp(snap_v, "0") || !strcmp(snap_v, "false") || !strcmp(snap_v, "off"));
        int auto_line = !rule || !strcmp(rule, "auto");
        if (!snap_off && auto_line) {
            float font_pt = info->run_default_font_pt > 0.5f ? info->run_default_font_pt : info->doc_body_font_pt;
            const char* ea = info->run_default_ea[0] ? info->run_default_ea : info->doc_default_ea;
            float grid_pt = word_grid_line_height_pt(font_pt, line_mult > 0.05f ? line_mult : 1.0f,
                                                     info->grid_line_pitch_pt, word_face_is_cjk(ea));
            if (grid_pt > 0.5f) {
                line_pt = grid_pt;
                line_mult = 0;
            }
        }
    }
    if (line_mult > 0.05f && (line_mult < 0.95f || line_mult > 1.05f)) {
        /* MuPDF treats line-height < 1 as overlapping glyphs; Word's slight
         * tighten (e.g. 217/240) must not crush table form labels. */
        if (line_mult < 1.0f) line_mult = 1.0f;
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%sline-height:%.2f",
                               style_n ? ";" : "", line_mult);
    } else if (line_pt > 0.01f)
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%sline-height:%.1fpt",
                               style_n ? ";" : "", line_pt);

    if (info && info->pending_page_break && !word_consume_section_page(ctx, info)) {
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "%spage-break-before:always",
                               style_n ? ";" : "");
        info->pending_page_break = 0;
    }

    fz_write_printf(ctx, info->out, "<%s", tag);
    if (bm_name) {
        fz_write_string(ctx, info->out, " id=\"");
        doc_escape(ctx, info->out, bm_name);
        fz_write_string(ctx, info->out, "\"");
    }
    if (cls) fz_write_printf(ctx, info->out, " class=\"%s\"", cls);
    if (style_css[0] || (info && word_para_font_on_tag(info))) {
        /* Single quotes: font-family values use double quotes. */
        fz_write_string(ctx, info->out, " style='");
        if (style_css[0]) fz_write_string(ctx, info->out, style_css);
        if (info && word_para_font_on_tag(info)) {
            const char* east = info->run_default_ea[0] ? info->run_default_ea : NULL;
            const char* latin = info->run_default_latin[0] ? info->run_default_latin : NULL;
            if (style_css[0]) fz_write_byte(ctx, info->out, ';');
            if (!word_emit_font_family_css(ctx, info, info->out, east, latin))
                fz_write_string(ctx, info->out, "font-family:serif");
        }
        fz_write_byte(ctx, info->out, '\'');
    }
    fz_write_string(ctx, info->out, ">");
    emit_extra_bookmark_anchors(ctx, p, info, bm_name);
    if (info) {
        word_note_field_anchor(info, p);
        word_begin_para_leader(info, ppr, style_val, left_pt, hanging_pt, right_pt);
    }
    if (have_marker) {
        /* Numbering inherits the paragraph mark's run properties, not the body font. */
        fz_write_string(ctx, info->out, "<span class=\"w-num\" style='");
        if (info) {
            const char* east = info->run_default_ea[0] ? info->run_default_ea : NULL;
            const char* latin = info->run_default_latin[0] ? info->run_default_latin : NULL;
            if (word_emit_font_family_css(ctx, info, info->out, east, latin)) fz_write_byte(ctx, info->out, ';');
            if (info->run_default_font_pt > 0.5f)
                fz_write_printf(ctx, info->out, "font-size:%.1fpt;", info->run_default_font_pt);
        }
        fz_write_string(ctx, info->out, "'>");
        doc_escape(ctx, info->out, marker);
        fz_write_string(ctx, info->out, "</span>");
        if (info && info->para_leader) {
            float pt = info->para_font_pt > 0.5f ? info->para_font_pt
                                                 : (info->doc_body_font_pt > 0.5f ? info->doc_body_font_pt : 12.0f);
            info->para_advance_pt += word_text_width_pt(marker, pt);
        }
    }
    if (info) {
        info->in_paragraph++;
        info->para_seen_text = 0;
    }
    emit_paragraph_children(ctx, p, info);
    word_end_para_leader(info);
    if (info && info->in_paragraph > 0) info->in_paragraph--;
    if (info) {
        info->centered_signoff_date = NULL;
        info->run_default_font_pt = 0;
        info->force_run_font_pt = 0;
        info->preserve_roster_spaces = 0;
        info->run_default_ea[0] = 0;
        info->run_default_latin[0] = 0;
    }
    fz_write_printf(ctx, info->out, "</%s>\n", tag);
    if (info && (signoff || info->centered_signoff_block || (tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6'))) {
        info->signoff_emit = 0;
        info->skip_leading_ws = 0;
    }
}

/* --- Word table borders (OOXML → CSS) ---
 * w:sz is in eighths of a point. Cell edges resolve as:
 *   tcBorders edge → tblBorders outer/inside → tblStyle tblBorders → none.
 * Do not invent borders when OOXML says nil/none. */

typedef struct {
    int set; /* 0 = unset, 1 = draw, -1 = explicitly none/nil */
    float width_pt;
    unsigned char r, g, b;
} word_border_edge;

typedef struct {
    word_border_edge top, left, bottom, right, inside_h, inside_v;
} word_tbl_border_set;

static void word_border_edge_clear(word_border_edge* e) {
    e->set = 0;
    e->width_pt = 0;
    e->r = e->g = e->b = 0;
}

static void word_tbl_border_set_clear(word_tbl_border_set* s) {
    word_border_edge_clear(&s->top);
    word_border_edge_clear(&s->left);
    word_border_edge_clear(&s->bottom);
    word_border_edge_clear(&s->right);
    word_border_edge_clear(&s->inside_h);
    word_border_edge_clear(&s->inside_v);
}

static int word_border_val_is_none(const char* val) {
    if (!val || !val[0]) return 0;
    return !ascii_strcasecmp(val, "nil") || !ascii_strcasecmp(val, "none");
}

static int word_parse_hex6(const char* s, unsigned int* rgb) {
    unsigned int v = 0;
    int i;
    if (!s || !rgb) return 0;
    for (i = 0; i < 6; i++) {
        char c = s[i];
        unsigned int d;
        if (c >= '0' && c <= '9')
            d = (unsigned int)(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = (unsigned int)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            d = (unsigned int)(c - 'A' + 10);
        else
            return 0;
        v = (v << 4) | d;
    }
    *rgb = v;
    return 1;
}

static void word_parse_border_element(fz_xml* el, word_border_edge* out) {
    const char* val;
    const char* sz;
    const char* color;
    int eighths;

    if (!el || !out) return;
    val = fz_xml_att_alt(el, "w:val", "val");
    if (word_border_val_is_none(val)) {
        out->set = -1;
        out->width_pt = 0;
        return;
    }
    sz = fz_xml_att_alt(el, "w:sz", "sz");
    eighths = sz ? fz_atoi(sz) : 0;
    /* Missing sz with a line style → hairline (Word often omits sz on "single"). */
    if (eighths <= 0) eighths = 4;
    out->width_pt = (float)eighths / 8.f;
    out->set = 1;
    out->r = out->g = out->b = 0;
    color = fz_xml_att_alt(el, "w:color", "color");
    if (color && color[0] && ascii_strcasecmp(color, "auto") != 0) {
        unsigned int rgb = 0;
        if (color[0] == '#') color++;
        if (strlen(color) >= 6 && word_parse_hex6(color, &rgb)) {
            out->r = (unsigned char)((rgb >> 16) & 255);
            out->g = (unsigned char)((rgb >> 8) & 255);
            out->b = (unsigned char)(rgb & 255);
        }
    }
}

static void word_parse_tbl_borders_node(fz_xml* borders, word_tbl_border_set* out) {
    fz_xml* n;
    if (!borders || !out) return;
    for (n = fz_xml_down(borders); n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "top"))
            word_parse_border_element(n, &out->top);
        else if (fz_xml_is_tag(n, "left") || fz_xml_is_tag(n, "start"))
            word_parse_border_element(n, &out->left);
        else if (fz_xml_is_tag(n, "bottom"))
            word_parse_border_element(n, &out->bottom);
        else if (fz_xml_is_tag(n, "right") || fz_xml_is_tag(n, "end"))
            word_parse_border_element(n, &out->right);
        else if (fz_xml_is_tag(n, "insideH"))
            word_parse_border_element(n, &out->inside_h);
        else if (fz_xml_is_tag(n, "insideV"))
            word_parse_border_element(n, &out->inside_v);
    }
}

static void word_border_edge_overlay(word_border_edge* dst, const word_border_edge* src) {
    if (!dst || !src || src->set == 0) return;
    *dst = *src;
}

static void word_tbl_border_set_overlay(word_tbl_border_set* dst, const word_tbl_border_set* src) {
    if (!dst || !src) return;
    word_border_edge_overlay(&dst->top, &src->top);
    word_border_edge_overlay(&dst->left, &src->left);
    word_border_edge_overlay(&dst->bottom, &src->bottom);
    word_border_edge_overlay(&dst->right, &src->right);
    word_border_edge_overlay(&dst->inside_h, &src->inside_h);
    word_border_edge_overlay(&dst->inside_v, &src->inside_v);
}

static fz_xml* word_find_style_by_id(doc_info* info, const char* style_id) {
    fz_xml* styles_root;
    fz_xml* child;
    if (!info || !info->styles_xml || !style_id || !style_id[0]) return NULL;
    styles_root = fz_xml_find_dfs(info->styles_xml, "styles", NULL, NULL);
    child = fz_xml_down(styles_root ? styles_root : info->styles_xml);
    for (; child; child = fz_xml_next(child)) {
        const char* sid;
        if (!fz_xml_is_tag(child, "style")) continue;
        sid = fz_xml_att_alt(child, "w:styleId", "styleId");
        if (sid && !strcmp(sid, style_id)) return child;
    }
    return NULL;
}

static void word_load_tbl_borders_from_style_depth(doc_info* info, const char* style_id, word_tbl_border_set* out,
                                                   int depth) {
    fz_xml* style;
    fz_xml* based;
    fz_xml* tblpr;
    fz_xml* borders;
    const char* based_on;
    if (!out) return;
    word_tbl_border_set_clear(out);
    if (!style_id || !style_id[0] || depth > 16) return;
    style = word_find_style_by_id(info, style_id);
    if (!style) return;
    /* BasedOn first, then this style overlays (Word inheritance). */
    based = fz_xml_find_down(style, "basedOn");
    based_on = based ? fz_xml_att_alt(based, "w:val", "val") : NULL;
    if (based_on && strcmp(based_on, style_id) != 0) {
        word_tbl_border_set parent;
        word_load_tbl_borders_from_style_depth(info, based_on, &parent, depth + 1);
        word_tbl_border_set_overlay(out, &parent);
    }
    tblpr = fz_xml_find_down(style, "tblPr");
    borders = tblpr ? fz_xml_find_down(tblpr, "tblBorders") : NULL;
    if (borders) {
        word_tbl_border_set local;
        word_tbl_border_set_clear(&local);
        word_parse_tbl_borders_node(borders, &local);
        word_tbl_border_set_overlay(out, &local);
    }
}

static void word_load_tbl_borders_from_style(doc_info* info, const char* style_id, word_tbl_border_set* out) {
    word_load_tbl_borders_from_style_depth(info, style_id, out, 0);
}

static void word_resolve_table_borders(fz_xml* tbl, doc_info* info, word_tbl_border_set* out) {
    fz_xml* tblpr;
    fz_xml* style_n;
    fz_xml* borders;
    const char* style_id;
    word_tbl_border_set_clear(out);
    tblpr = fz_xml_find_down(tbl, "tblPr");
    style_n = tblpr ? fz_xml_find_down(tblpr, "tblStyle") : NULL;
    style_id = style_n ? fz_xml_att_alt(style_n, "w:val", "val") : NULL;
    if (style_id) word_load_tbl_borders_from_style(info, style_id, out);
    borders = tblpr ? fz_xml_find_down(tblpr, "tblBorders") : NULL;
    if (borders) {
        word_tbl_border_set local;
        word_tbl_border_set_clear(&local);
        word_parse_tbl_borders_node(borders, &local);
        word_tbl_border_set_overlay(out, &local);
    }
}

static void word_resolve_cell_borders(fz_xml* tc, const word_tbl_border_set* table_b, int row_i, int n_rows, int col_i,
                                      int n_cols, int colspan, int rowspan, word_border_edge* top,
                                      word_border_edge* right, word_border_edge* bottom, word_border_edge* left) {
    fz_xml* tcpr;
    fz_xml* borders;
    fz_xml* n;
    int last_col = col_i + (colspan > 0 ? colspan : 1) - 1;
    int last_row = row_i + (rowspan > 0 ? rowspan : 1) - 1;

    word_border_edge_clear(top);
    word_border_edge_clear(right);
    word_border_edge_clear(bottom);
    word_border_edge_clear(left);

    /* Table-level: outer edges vs insideH/V. */
    if (table_b) {
        *top = (row_i == 0) ? table_b->top : table_b->inside_h;
        *bottom = (last_row >= n_rows - 1) ? table_b->bottom : table_b->inside_h;
        *left = (col_i == 0) ? table_b->left : table_b->inside_v;
        *right = (last_col >= n_cols - 1) ? table_b->right : table_b->inside_v;
    }

    tcpr = fz_xml_find_down(tc, "tcPr");
    borders = tcpr ? fz_xml_find_down(tcpr, "tcBorders") : NULL;
    if (!borders) return;
    for (n = fz_xml_down(borders); n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "top"))
            word_parse_border_element(n, top);
        else if (fz_xml_is_tag(n, "left") || fz_xml_is_tag(n, "start"))
            word_parse_border_element(n, left);
        else if (fz_xml_is_tag(n, "bottom"))
            word_parse_border_element(n, bottom);
        else if (fz_xml_is_tag(n, "right") || fz_xml_is_tag(n, "end"))
            word_parse_border_element(n, right);
    }
}

static void word_append_css_border_edge(char* buf, size_t buf_n, const char* side, const word_border_edge* e) {
    size_t len;
    if (!buf || !e || e->set != 1 || e->width_pt <= 0) return;
    len = strlen(buf);
    if (len + 64 >= buf_n) return;
    /* Keep fractional pt — MuPDF maps pt numerically; avoid premature px/int. */
    fz_snprintf(buf + len, (int)(buf_n - len), "border-%s:%.3fpt solid #%02x%02x%02x;", side, e->width_pt, e->r, e->g,
                e->b);
}

static int word_tbl_count_rows(fz_xml* tbl) {
    fz_xml* n;
    int rows = 0;
    for (n = fz_xml_down(tbl); n; n = fz_xml_next(n))
        if (fz_xml_is_tag(n, "tr")) rows++;
    return rows;
}

static int word_tc_grid_span(fz_xml* tc) {
    fz_xml* tcpr;
    fz_xml* gs;
    const char* v;
    int n;

    tcpr = fz_xml_find_down(tc, "tcPr");
    if (!tcpr) return 1;
    gs = fz_xml_find_down(tcpr, "gridSpan");
    if (!gs) return 1;
    v = fz_xml_att_alt(gs, "w:val", "val");
    n = v ? fz_atoi(v) : 1;
    return n > 1 ? n : 1;
}

/* 0 = none, 1 = restart (start of vertical merge), 2 = continue. */
static int word_tc_vmerge_kind(fz_xml* tc) {
    fz_xml* tcpr;
    fz_xml* vm;
    const char* v;

    tcpr = fz_xml_find_down(tc, "tcPr");
    if (!tcpr) return 0;
    vm = fz_xml_find_down(tcpr, "vMerge");
    if (!vm) return 0;
    v = fz_xml_att_alt(vm, "w:val", "val");
    if (v && !strcmp(v, "restart")) return 1;
    /* Bare <w:vMerge/> or val="continue" */
    return 2;
}

/* Cell covering grid column want_col in this row (accounts for gridSpan). */
static fz_xml* word_row_cell_at_col(fz_xml* tr, int want_col) {
    fz_xml* n;
    int col = 0;

    if (!tr || want_col < 0) return NULL;
    for (n = fz_xml_down(tr); n; n = fz_xml_next(n)) {
        int span;
        if (!fz_xml_is_tag(n, "tc")) continue;
        span = word_tc_grid_span(n);
        if (want_col >= col && want_col < col + span) return n;
        col += span;
    }
    return NULL;
}

static int word_vmerge_rowspan(fz_xml* start_tr, int col) {
    fz_xml* tr;
    int span = 1;

    for (tr = fz_xml_next(start_tr); tr; tr = fz_xml_next(tr)) {
        fz_xml* tc;
        if (!fz_xml_is_tag(tr, "tr")) continue;
        tc = word_row_cell_at_col(tr, col);
        if (!tc || word_tc_vmerge_kind(tc) != 2) break;
        span++;
    }
    return span;
}

/* Cell margins override row exceptions and table defaults, one edge at a time. */
static float word_cell_margin_pt(fz_xml* cell, fz_xml* row, fz_xml* table, const char* edge, const char* logical_edge) {
    fz_xml* margins[] = {cell, row, table};
    for (int i = 0; i < 3; i++) {
        fz_xml* margin = fz_xml_find_down(margins[i], logical_edge);
        if (!margin) margin = fz_xml_find_down(margins[i], edge);
        if (!margin) continue;
        const char* type = fz_xml_att_alt(margin, "w:type", "type");
        if (type && !strcmp(type, "nil")) return 0;
        const char* width = fz_xml_att_alt(margin, "w:w", "w");
        if (width && (!type || !strcmp(type, "dxa"))) return fz_max(0, word_measure_twips(width)) / 20.0f;
    }
    /* Word default cell margin is 0.19 cm (108 twips) on the left and right. */
    if (!strcmp(edge, "left") || !strcmp(edge, "start") || !strcmp(edge, "right") || !strcmp(edge, "end")) return 5.4f;
    return 0;
}

static void emit_table_cell(fz_context* ctx, fz_xml* tc, doc_info* info, int rowspan, int colspan, int col, int row_i,
                            int n_rows, int n_cols, const word_tbl_border_set* table_b, const int* grid_w, int ngrid,
                            int grid_sum, float row_min_height_pt) {
    fz_xml* n;
    fz_xml* tcpr;
    float pct = 0;
    int i;
    int style_n = 0;
    int vertical = 0;
    int saved_vertical = 0;
    int saved_row = -1;
    float saved_left = 0;
    float saved_right = 0;
    const char* valign = NULL;
    char style_css[448];
    word_border_edge top, right, bottom, left;

    if (rowspan < 1) rowspan = 1;
    if (colspan < 1) colspan = 1;
    if (grid_w && grid_sum > 0 && col >= 0) {
        for (i = 0; i < colspan && col + i < ngrid; i++) pct += 100.0f * (float)grid_w[col + i] / (float)grid_sum;
    }

    tcpr = fz_xml_find_down(tc, "tcPr");
    if (tcpr) {
        fz_xml* va = fz_xml_find_down(tcpr, "vAlign");
        const char* av = va ? fz_xml_att_alt(va, "w:val", "val") : NULL;
        if (av) {
            if (!strcmp(av, "center"))
                valign = "middle";
            else if (!strcmp(av, "bottom"))
                valign = "bottom";
            else if (!strcmp(av, "top"))
                valign = "top";
        }
        fz_xml* td = fz_xml_find_down(tcpr, "textDirection");
        const char* dv = td ? fz_xml_att_alt(td, "w:val", "val") : NULL;
        /* tbRl / tbRlV / btLr: vertical forms (会议报告单 label column). */
        if (dv && (strstr(dv, "tbRl") || strstr(dv, "btLr") || !strcmp(dv, "tbLrV"))) vertical = 1;
    }

    style_css[0] = 0;
    /* Office cell margins are explicit; default td padding wraps header labels. */
    style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "padding:0;");
    if (pct > 0.01f) style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "width:%.2f%%;", pct);
    /* Word trHeight hRule=atLeast: MuPDF td height floors the cell (grows with content). */
    if (row_min_height_pt > 0.5f)
        style_n +=
            fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "height:%.1fpt;", row_min_height_pt);
    if (!valign && (vertical || row_i < 2)) valign = "middle";
    if (valign)
        style_n += fz_snprintf(style_css + style_n, (int)sizeof style_css - style_n, "vertical-align:%s;", valign);

    word_resolve_cell_borders(tc, table_b, row_i, n_rows, col, n_cols, colspan, rowspan, &top, &right, &bottom, &left);
    word_append_css_border_edge(style_css, sizeof style_css, "top", &top);
    word_append_css_border_edge(style_css, sizeof style_css, "right", &right);
    word_append_css_border_edge(style_css, sizeof style_css, "bottom", &bottom);
    word_append_css_border_edge(style_css, sizeof style_css, "left", &left);

    fz_write_string(ctx, info->out, "<td");
    if (rowspan > 1) fz_write_printf(ctx, info->out, " rowspan=\"%d\"", rowspan);
    if (colspan > 1) fz_write_printf(ctx, info->out, " colspan=\"%d\"", colspan);
    /* Width + resolved OOXML borders on each cell (no blanket td border). */
    if (style_css[0]) fz_write_printf(ctx, info->out, " style=\"%s\"", style_css);
    fz_write_string(ctx, info->out, ">");
    if (info) {
        fz_xml* tr = fz_xml_up(tc);
        fz_xml* tbl = fz_xml_up(tr);
        fz_xml* cell_mar = fz_xml_find_down(tcpr, "tcMar");
        fz_xml* row_mar = fz_xml_find_down(fz_xml_find_down(tr, "tblPrEx"), "tblCellMar");
        fz_xml* table_mar = fz_xml_find_down(fz_xml_find_down(tbl, "tblPr"), "tblCellMar");
        saved_vertical = info->emit_vertical_breaks;
        saved_row = info->table_row;
        saved_left = info->table_cell_left_pt;
        saved_right = info->table_cell_right_pt;
        info->emit_vertical_breaks = vertical;
        info->table_row = row_i;
        /* Apply the inset to text without adding it to percentage-based column widths. */
        info->table_cell_left_pt = word_cell_margin_pt(cell_mar, row_mar, table_mar, "left", "start");
        info->table_cell_right_pt = word_cell_margin_pt(cell_mar, row_mar, table_mar, "right", "end");
    }
    for (n = fz_xml_down(tc); n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "tcPr")) continue;
        if (fz_xml_is_tag(n, "p"))
            emit_paragraph(ctx, n, info);
        else if (fz_xml_is_tag(n, "tbl"))
            emit_table(ctx, n, info);
    }
    if (info) {
        info->emit_vertical_breaks = saved_vertical;
        info->table_row = saved_row;
        info->table_cell_left_pt = saved_left;
        info->table_cell_right_pt = saved_right;
    }
    fz_write_string(ctx, info->out, "</td>");
}

/* Word w:trHeight (twips). hRule atLeast/exact → pt floor for the row. */
static float word_tr_min_height_pt(fz_xml* tr) {
    fz_xml* trpr;
    fz_xml* th;
    const char* val;
    const char* rule;
    int tw;

    trpr = fz_xml_find_down(tr, "trPr");
    if (!trpr) return 0;
    th = fz_xml_find_down(trpr, "trHeight");
    if (!th) return 0;
    val = fz_xml_att_alt(th, "w:val", "val");
    if (!val || !val[0]) return 0;
    tw = word_measure_twips(val);
    if (tw <= 0) return 0;
    rule = fz_xml_att_alt(th, "w:hRule", "hRule");
    /* auto = content-sized; atLeast / exact / missing → honor val as floor. */
    if (rule && !strcmp(rule, "auto")) return 0;
    return (float)tw / 20.0f;
}

static void emit_table_row(fz_context* ctx, fz_xml* tr, doc_info* info, int row_i, int n_rows, int n_cols,
                           const word_tbl_border_set* table_b, const int* grid_w, int ngrid, int grid_sum) {
    fz_xml* n;
    int col = 0;
    float row_h = word_tr_min_height_pt(tr);

    fz_write_string(ctx, info->out, "<tr>");
    for (n = fz_xml_down(tr); n; n = fz_xml_next(n)) {
        int vm;
        int gs;
        int rs;
        if (fz_xml_is_tag(n, "trPr") || fz_xml_is_tag(n, "tblPrEx")) continue;
        if (!fz_xml_is_tag(n, "tc")) continue;
        gs = word_tc_grid_span(n);
        vm = word_tc_vmerge_kind(n);
        if (vm == 2) {
            /* Continuation of a vertical merge — already covered by rowspan. */
            col += gs;
            continue;
        }
        rs = (vm == 1) ? word_vmerge_rowspan(tr, col) : 1;
        emit_table_cell(ctx, n, info, rs, gs, col, row_i, n_rows, n_cols, table_b, grid_w, ngrid, grid_sum, row_h);
        col += gs;
    }
    fz_write_string(ctx, info->out, "</tr>\n");
}

static int word_tbl_grid_widths(fz_xml* tbl, int* widths, int max_n, int* sum_out) {
    fz_xml* grid;
    fz_xml* n;
    int nw = 0;
    int sum = 0;

    if (sum_out) *sum_out = 0;
    grid = fz_xml_find_down(tbl, "tblGrid");
    if (!grid || !widths || max_n < 1) return 0;
    for (n = fz_xml_down(grid); n && nw < max_n; n = fz_xml_next(n)) {
        const char* w;
        int tw;
        if (!fz_xml_is_tag(n, "gridCol")) continue;
        w = fz_xml_att_alt(n, "w:w", "w");
        tw = w ? word_measure_twips(w) : 0;
        if (tw <= 0) tw = 1;
        widths[nw++] = tw;
        sum += tw;
    }
    if (sum_out) *sum_out = sum;
    return nw;
}

static void emit_table(fz_context* ctx, fz_xml* tbl, doc_info* info) {
    fz_xml* n;
    int grid_w[64];
    int ngrid;
    int grid_sum = 0;
    int n_rows;
    int n_cols;
    int row_i;
    word_tbl_border_set table_b;
    const char* dump_geo = getenv("SUMATRA_DUMP_TABLE_GEOMETRY");

    close_word_list(ctx, info);
    if (info) info->in_table++;
    ngrid = word_tbl_grid_widths(tbl, grid_w, (int)(sizeof grid_w / sizeof grid_w[0]), &grid_sum);
    n_rows = word_tbl_count_rows(tbl);
    n_cols = ngrid > 0 ? ngrid : 1;
    word_resolve_table_borders(tbl, info, &table_b);

    if (dump_geo && dump_geo[0]) {
        int gi;
        fz_write_printf(ctx, fz_stddbg(ctx), "TABLE_GEO n_rows=%d n_cols=%d ngrid=%d grid_sum=%d\n", n_rows, n_cols,
                        ngrid, grid_sum);
        for (gi = 0; gi < ngrid; gi++)
            fz_write_printf(ctx, fz_stddbg(ctx), "  gridCol[%d]=%d (%.2f%%)\n", gi, grid_w[gi],
                            grid_sum > 0 ? 100.0 * grid_w[gi] / (double)grid_sum : 0);
    }

    {
        char tstyle[192];
        int tn = 0;
        fz_xml* tblpr = fz_xml_find_down(tbl, "tblPr");
        fz_xml* tblw = tblpr ? fz_xml_find_down(tblpr, "tblW") : NULL;
        fz_xml* tblind = tblpr ? fz_xml_find_down(tblpr, "tblInd") : NULL;
        const char* wtype = tblw ? fz_xml_att_alt(tblw, "w:type", "type") : NULL;
        const char* wv = tblw ? fz_xml_att_alt(tblw, "w:w", "w") : NULL;
        const char* itype = tblind ? fz_xml_att_alt(tblind, "w:type", "type") : NULL;
        const char* iv = tblind ? fz_xml_att_alt(tblind, "w:w", "w") : NULL;
        float width_pt = 0;
        float indent_pt = 0;
        tstyle[0] = 0;
        if (wv && wv[0] && (!wtype || !strcmp(wtype, "dxa"))) width_pt = word_measure_twips(wv) / 20.0f;
        if (iv && iv[0] && (!itype || !strcmp(itype, "dxa"))) indent_pt = word_measure_twips(iv) / 20.0f;
        if (info && info->pending_page_break && !word_consume_section_page(ctx, info)) {
            tn += fz_snprintf(tstyle + tn, (int)sizeof tstyle - tn, "page-break-before:always");
            info->pending_page_break = 0;
        }
        /* A Word table can be wider than the text area and sit left of the margin. */
        if (width_pt > 1.0f)
            tn += fz_snprintf(tstyle + tn, (int)sizeof tstyle - tn, "%swidth:%.1fpt", tn ? ";" : "", width_pt);
        /* Word tables sit directly under the previous paragraph. */
        tn += fz_snprintf(tstyle + tn, (int)sizeof tstyle - tn, "%smargin-top:0;margin-bottom:0", tn ? ";" : "");
        if (indent_pt > 0.05f || indent_pt < -0.05f)
            tn += fz_snprintf(tstyle + tn, (int)sizeof tstyle - tn, ";margin-left:%.1fpt", indent_pt);
        if (tn)
            fz_write_printf(ctx, info->out, "<table style=\"%s\">\n", tstyle);
        else
            fz_write_string(ctx, info->out, "<table>\n");
    }
    row_i = 0;
    for (n = fz_xml_down(tbl); n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "tblPr") || fz_xml_is_tag(n, "tblGrid")) continue;
        if (fz_xml_is_tag(n, "tr")) {
            if (dump_geo && dump_geo[0]) {
                fz_xml* tc;
                int col = 0;
                fz_write_printf(ctx, fz_stddbg(ctx), "ROW %d\n", row_i);
                for (tc = fz_xml_down(n); tc; tc = fz_xml_next(tc)) {
                    int vm, gs, rs, ii;
                    double wsum = 0;
                    if (!fz_xml_is_tag(tc, "tc")) continue;
                    gs = word_tc_grid_span(tc);
                    vm = word_tc_vmerge_kind(tc);
                    if (vm == 2) {
                        fz_write_printf(ctx, fz_stddbg(ctx), "  cell col=%d span=%d vMerge=continue (skip td)\n", col,
                                        gs);
                        col += gs;
                        continue;
                    }
                    rs = (vm == 1) ? word_vmerge_rowspan(n, col) : 1;
                    for (ii = 0; ii < gs && col + ii < ngrid; ii++) wsum += grid_w[col + ii];
                    fz_write_printf(ctx, fz_stddbg(ctx),
                                    "  cell col=%d span=%d rowspan=%d vMerge=%s html_width=%.2f%%\n", col, gs, rs,
                                    vm == 1 ? "restart" : "none", (grid_sum > 0) ? (100.0 * wsum / grid_sum) : 0.0);
                    col += gs;
                }
            }
            emit_table_row(ctx, n, info, row_i, n_rows, n_cols, &table_b, ngrid > 0 ? grid_w : NULL, ngrid, grid_sum);
            row_i++;
        }
    }
    fz_write_string(ctx, info->out, "</table>\n");
    if (info && info->in_table > 0) info->in_table--;
}

static fz_xml* emit_positioned_signoff_block(fz_context* ctx, fz_xml* first, doc_info* info) {
    float max_width = 0;
    float right_edge = 0;
    float font_pt = info->doc_body_font_pt > 0.5f ? info->doc_body_font_pt : 16.0f;
    fz_xml* p = first;
    int count = 0;
    for (; p && count < 8; p = fz_xml_next(p)) {
        const char* whitespace = fz_xml_text(p);
        if (whitespace && word_plain_is_blank(whitespace)) continue;
        if (!fz_xml_is_tag(p, "p")) break;
        char text[512];
        fz_xml* ppr = fz_xml_find_down(p, "pPr");
        word_paragraph_plain_text(p, text, sizeof text);
        if (!word_has_positioned_signoff(ppr, text)) break;
        float pt = word_rpr_font_pt(fz_xml_find_down(ppr, "rPr"));
        if (pt < 0.5f) pt = font_pt;
        float indent = 0, left = 0;
        word_ppr_text_indent(ppr, NULL, &indent, &left, NULL);
        float width = word_plain_visual_em(text) * pt;
        max_width = fz_max(max_width, width);
        right_edge = fz_max(right_edge, left + indent + word_leading_space_pt(text, pt) + width);
        if (++count < 2 || !word_plain_looks_like_date_line(text)) continue;

        // Preserve the position of the longest Word line and center its siblings beneath it.
        float right = fz_min(right_edge, info->page_content_pt + font_pt * 0.5f);
        float left_edge = right - max_width;
        if (left_edge < info->page_content_pt * 0.15f) return NULL;
        float slack = font_pt * 0.25f;
        close_word_list(ctx, info);
        fz_write_printf(ctx, info->out, "<div style='margin:10pt %.2fpt 0 %.2fpt'>\n",
                        info->page_content_pt - right - slack, left_edge - slack);
        info->centered_signoff_block = 1;
        for (fz_xml* line = first; line != fz_xml_next(p); line = fz_xml_next(line)) {
            if (fz_xml_is_tag(line, "p")) emit_paragraph(ctx, line, info);
        }
        info->centered_signoff_block = 0;
        fz_write_string(ctx, info->out, "</div>\n");
        return p;
    }
    return NULL;
}

static void emit_word_body(fz_context* ctx, fz_xml* body, doc_info* info) {
    fz_xml* n;

    for (n = fz_xml_down(body); n; n = fz_xml_next(n)) {
        if (fz_xml_is_tag(n, "sectPr")) continue;
        if (fz_xml_is_tag(n, "p")) {
            fz_xml* signoff_end = emit_positioned_signoff_block(ctx, n, info);
            if (signoff_end) {
                n = signoff_end;
                continue;
            }
            /* Consecutive space-padded 落款 lines: keep the block flush-right, but
             * center shorter lines (日期) under the longest (发文机关). Word does
             * this with extra leading spaces; we strip those and use padding-right. */
            if (word_paragraph_is_signoff(n, info)) {
                fz_xml* paras[8];
                float widths[8];
                float max_w = 0;
                int count = 0;
                int i;
                fz_xml* m;

                for (m = n; m && count < (int)(sizeof paras / sizeof paras[0]); m = fz_xml_next(m)) {
                    char plain[512];
                    float w;
                    if (!fz_xml_is_tag(m, "p") || !word_paragraph_is_signoff(m, info)) break;
                    word_paragraph_plain_text(m, plain, (int)sizeof plain);
                    w = word_plain_visual_em(plain);
                    paras[count] = m;
                    widths[count] = w;
                    if (w > max_w) max_w = w;
                    count++;
                }
                if (count >= 2) {
                    for (i = 0; i < count; i++) {
                        info->signoff_pad_em = (max_w - widths[i]) * 0.5f;
                        emit_paragraph(ctx, paras[i], info);
                        info->signoff_pad_em = 0;
                    }
                    n = paras[count - 1];
                    continue;
                }
            }
            emit_paragraph(ctx, n, info);
        } else if (fz_xml_is_tag(n, "tbl"))
            emit_table(ctx, n, info);
        else if (fz_xml_is_tag(n, "sdt")) {
            fz_xml* content = fz_xml_find_down(n, "sdtContent");
            if (content) emit_word_body(ctx, content, info);
        }
    }
    close_word_list(ctx, info);
}

/* Fallback DFS walker for non-Word packages (pptx slides, hwpx, etc.). */
static void process_doc_stream_fallback(fz_context* ctx, fz_xml* xml, doc_info* info, int do_pages) {
    fz_xml* pos;
    fz_xml* next;
    const char* paragraph_style = NULL;
    const char* inline_style = NULL;

    /* First off, see if we can do page numbers. */
    if (do_pages) {
        pos = fz_xml_find_dfs(xml, "lastRenderedPageBreak", NULL, NULL);
        if (pos) {
            fz_write_string(ctx, info->out, "<div id=\"page1\">\n");
            info->page = 1;
        }
    }

    pos = xml;
    while (pos) {
        if (fz_xml_is_tag(pos, "t")) {
            show_text(ctx, pos, info, NULL, 0);
        } else if (fz_xml_is_tag(pos, "br")) {
            if (paragraph_style && strcmp(paragraph_style, "pre"))
                fz_write_printf(ctx, info->out, "<br/>\n");
            else
                fz_write_printf(ctx, info->out, "\n");
        } else if (fz_xml_is_tag(pos, "footnoteReference")) {
            show_footnote(ctx, pos, info);
        } else if (fz_xml_is_tag(pos, "tabs")) {
            /* Skip tab definitions. */
        } else if (fz_xml_is_tag(pos, "pStyle")) {
            paragraph_style = fz_xml_att(pos, "w:val");
            if (paragraph_style) {
                if (!strcmp(paragraph_style, "BodyText"))
                    paragraph_style = NULL;
                else if (!strcmp(paragraph_style, "Heading1"))
                    paragraph_style = "h1";
                else if (!strcmp(paragraph_style, "Heading2"))
                    paragraph_style = "h2";
                else if (!strcmp(paragraph_style, "Heading3"))
                    paragraph_style = "h3";
                else if (!strcmp(paragraph_style, "Heading4"))
                    paragraph_style = "h4";
                else if (!strcmp(paragraph_style, "Heading5"))
                    paragraph_style = "h5";
                else if (!strcmp(paragraph_style, "Heading6"))
                    paragraph_style = "h6";
                else if (!strcmp(paragraph_style, "SourceCode"))
                    paragraph_style = "pre";
                else
                    paragraph_style = NULL;

                if (paragraph_style) fz_write_printf(ctx, info->out, "<%s>", paragraph_style);
            }
        } else if (fz_xml_is_tag(pos, "rStyle")) {
            inline_style = fz_xml_att(pos, "w:val");
            if (inline_style) {
                if (!strcmp(inline_style, "VerbatimChar"))
                    inline_style = "tt";
                else
                    inline_style = NULL;
                if (inline_style) fz_write_printf(ctx, info->out, "<%s>", inline_style);
            }
        } else {
            fz_xml* down;
            if (fz_xml_is_tag(pos, "lineBreak"))
                fz_write_string(ctx, info->out, "\n");
            else if (fz_xml_is_tag(pos, "p"))
                fz_write_string(ctx, info->out, "<p>");
            else if (fz_xml_is_tag(pos, "tab"))
                fz_write_string(ctx, info->out, "\t");
            else if (do_pages && fz_xml_is_tag(pos, "lastRenderedPageBreak")) {
                emit_page_break(ctx, info);
            }
            down = fz_xml_down(pos);
            if (down) {
                pos = down;
                continue;
            }
        }
        next = fz_xml_next(pos);
        if (next) {
            pos = next;
            continue;
        }

        while (1) {
            pos = fz_xml_up(pos);
            if (pos == NULL) break;
            if (fz_xml_is_tag(pos, "p")) {
                if (paragraph_style) {
                    fz_write_printf(ctx, info->out, "</%s>", paragraph_style);
                    paragraph_style = NULL;
                }
                fz_write_string(ctx, info->out, "</p>\n");
            } else if (fz_xml_is_tag(pos, "r")) {
                if (inline_style) {
                    fz_write_printf(ctx, info->out, "</%s>", inline_style);
                    inline_style = NULL;
                }
            }
            next = fz_xml_next(pos);
            if (next) {
                pos = next;
                break;
            }
        }
    }

    if (do_pages && info->page) fz_write_string(ctx, info->out, "\n</div>\n");
}

static void process_doc_stream(fz_context* ctx, fz_xml* xml, doc_info* info, int do_pages) {
    fz_xml* body;

#ifdef DEBUG_OFFICE_TO_HTML
    fz_write_printf(ctx, fz_stddbg(ctx), "process_doc_stream:\n");
    fz_output_xml(ctx, fz_stddbg(ctx), xml, 0);
#endif

    info->do_pages = do_pages;
    info->list_kind = 0;

    body = fz_xml_find_dfs(xml, "body", NULL, NULL);
    if (body) {
        if (do_pages && fz_xml_find_dfs(body, "lastRenderedPageBreak", NULL, NULL)) {
            fz_write_string(ctx, info->out, "<div id=\"page1\">\n");
            info->page = 1;
        }
        emit_word_body(ctx, body, info);
        if (do_pages && info->page) fz_write_string(ctx, info->out, "\n</div>\n");
        return;
    }

    process_doc_stream_fallback(ctx, xml, info, do_pages);
}

static void process_item(fz_context* ctx, fz_archive* arch, const char* file, doc_info* info, int do_pages) {
    fz_xml* xml = fz_parse_xml_archive_entry(ctx, arch, file, 1);

    fz_try(ctx) process_doc_stream(ctx, xml, info, do_pages);
    fz_always(ctx) fz_drop_xml(ctx, xml);
    fz_catch(ctx) fz_rethrow(ctx);
}

static void process_rootfile(fz_context* ctx, fz_archive* arch, const char* file, doc_info* info) {
    fz_xml* xml = fz_parse_xml_archive_entry(ctx, arch, file, 0);

    fz_try(ctx) {
        /* FIXME: Should really search for these just inside 'spine'. */
        fz_xml* pos = fz_xml_find_dfs(xml, "itemref", NULL, NULL);
        while (pos) {
            char* idref = fz_xml_att(pos, "idref");
            fz_xml* item = fz_xml_find_dfs(xml, "item", "id", idref);
            while (item) {
                char* type = fz_xml_att(item, "media-type");
                char* href = fz_xml_att(item, "href");
                if (type && href && !strcmp(type, "application/xml")) {
                    process_item(ctx, arch, href, info, 1);
                }
                item = fz_xml_find_next_dfs(pos, "item", "id", idref);
            }
            pos = fz_xml_find_next_dfs(pos, "itemref", NULL, NULL);
        }
    }
    fz_always(ctx) fz_drop_xml(ctx, xml);
    fz_catch(ctx) fz_rethrow(ctx);
}

/* XLSX support */
static char* make_rel_name(fz_context* ctx, const char* file) {
    size_t z = strlen(file);
    char* s = fz_malloc(ctx, z + 12);
    char* t;
    const char* p;
    const char* slash = file;

    for (p = file; *p != 0; p++)
        if (*p == '/') slash = p + 1;

    t = s;
    if (slash != file) {
        memcpy(t, file, slash - file);
        t += slash - file;
    }
    memcpy(t, "_rels/", 6);
    t += 6;
    memcpy(t, file + (slash - file), z - (slash - file));
    t += z - (slash - file);
    memcpy(t, ".rels", 6);

    return s;
}

static char* lookup_rel(fz_context* ctx, fz_xml* rels, const char* id) {
    fz_xml* pos;

    if (id == NULL) return NULL;

    pos = fz_xml_find_dfs(rels, "Relationship", NULL, NULL);
    while (pos) {
        char* id2 = fz_xml_att(pos, "Id");

        if (id2 && !strcmp(id, id2)) return fz_xml_att(pos, "Target");

        pos = fz_xml_find_next_dfs(pos, "Relationship", NULL, NULL);
    }

    return NULL;
}

static void send_cell_formatting(fz_context* ctx, doc_info* info) {
    if (info->col_signalled == 0) {
        fz_write_string(ctx, info->out, "<tr>\n");
        info->col_signalled = 1;
        if (info->col_at > 1) fz_write_string(ctx, info->out, "<td>");
    }

    /* Send the label */
    while (info->col_signalled < info->col_at) {
        fz_write_string(ctx, info->out, "</td>");
        info->col_signalled++;
        if (info->col_signalled < info->col_at) fz_write_string(ctx, info->out, "<td>");
    }
    if (info->sheet_name && info->sheet_name[0])
        fz_write_printf(ctx, info->out, "<td id=\"%s!%s\">", info->sheet_name, info->label);
    else
        fz_write_printf(ctx, info->out, "<td id=\"%s\">", info->label);
}

static void show_shared_string(fz_context* ctx, fz_xml* v, doc_info* info) {
    const char* t = fz_xml_text(fz_xml_down(v));
    int n = fz_atoi(t);

    if (n < 0 || n >= info->shared_string_len) return;

    if (info->shared_strings[n] == NULL || info->shared_strings[n][0] == 0) return;

    send_cell_formatting(ctx, info);
    /* Then send the strings. */
    doc_escape(ctx, info->out, info->shared_strings[n]);
}

static int col_from_label(const char* label) {
    int col = 0;
    int len = 26;
    int base = 0;

    /* If we can't read the column, return 0. */
    if (label == NULL || *label < 'A' || *label > 'Z') return 0;

    /*	Each section (A-Z, AA-ZZ, AAA-ZZZ etc) is of len 'len', and starts
     *	at base index 'base'. Each section is 26 times as long, and starts
     *	at base + len from the previous section.
     *
     *	A:	col = 26 * 0 + 0 + 0
     *	AA:	col = (26 * 0 + 0 + 0) * 26 + 0 + 26 = 26
     *	AAA:	col = (((26 * 0 + 0 + 0) * 26 + 0 + 26)*26 + 0 + 26*26 = 26 + 26 * 26
     */
    do {
        col = 26 * col + (*label++) - 'A' + base;
        base += len;
        len *= 26;
    } while (*label >= 'A' && *label <= 'Z');

    return col + 1;
}

static void show_cell_text(fz_context* ctx, fz_xml* top, doc_info* info) {
    fz_xml* pos = top;
    fz_xml* next;

    while (pos) {
        char* text = fz_xml_text(pos);

        if (text) {
            send_cell_formatting(ctx, info);
            doc_escape(ctx, info->out, text);
        }

        /* Always try to move down. */
        next = fz_xml_down(pos);
        if (next) {
            /* We can move down, easy! */
            pos = next;
            continue;
        }

        if (pos == top) break;

        /* We can't move down, try moving to next. */
        next = fz_xml_next(pos);
        if (next) {
            /* We can move to next, easy! */
            pos = next;
            continue;
        }

        /* If we can't go down, or next, pop up until we
         * find somewhere we can go next from. */
        while (1) {
            /* OK. So move up. */
            pos = fz_xml_up(pos);
            /* Check for hitting the top. */
            if (pos == top) pos = NULL;
            if (pos == NULL) break;
            next = fz_xml_next(pos);
            if (next) {
                pos = next;
                break;
            }
        }
    }
}

static void arrived_at_cell(fz_context* ctx, doc_info* info, const char* label) {
    int col;

    /* If we have a label queued, and no label is given here, then we're
     * processing a 'cell' callback after having had a 'cellname'
     * callback. So don't signal it twice! */
    if (label == NULL && info->label) return;

    col = label ? col_from_label(label) : 0;

    fz_free(ctx, info->label);
    info->label = NULL;
    info->label = label ? fz_strdup(ctx, label) : NULL;
    info->col_at = col;
}

static void show_cell(fz_context* ctx, fz_xml* cell, doc_info* info) {
    char* t = fz_xml_att(cell, "t");
    fz_xml* v = fz_xml_find_down(cell, "v");
    const char* r = fz_xml_att(cell, "r");

    arrived_at_cell(ctx, info, r);
    if (t && t[0] == 's' && t[1] == 0)
        show_shared_string(ctx, v, info);
    else
        show_cell_text(ctx, v, info);
}

static void new_row(fz_context* ctx, doc_info* info) {
    if (info->col_signalled) {
        /* We've sent at least one cell. So need to close the
         * td and tr */
        fz_write_string(ctx, info->out, "</td>\n</tr>\n");
    } else {
        /* We've not sent anything for this row. Keep the counts
         * correct. */
        fz_write_string(ctx, info->out, "<tr></tr>\n");
    }
    info->col_at = 1;
    info->col_signalled = 0;
    fz_free(ctx, info->label);
    info->label = NULL;
}

static void process_sheet(fz_context* ctx, fz_archive* arch, const char* name, const char* file, doc_info* info) {
    fz_xml* xml = fz_parse_xml_archive_entry(ctx, arch, file, 1);

#ifdef DEBUG_OFFICE_TO_HTML
    fz_write_printf(ctx, fz_stddbg(ctx), "process_sheet:\n");
    fz_output_xml(ctx, fz_stddbg(ctx), xml, 0);
#endif

    fz_write_printf(ctx, info->out, "<table id=\"%s\">\n", name);

    info->sheet_name = name;
    info->col_at = 0;
    info->col_signalled = 0;

    fz_try(ctx) {
        fz_xml* pos = xml;
        fz_xml* next;

        while (pos) {
            /* When we arrive on a node, check if it's a cell. */
            if (fz_xml_is_tag(pos, "c")) {
                show_cell(ctx, pos, info);
                /* Do NOT go down, we've already dealt with that. */
            } else {
                /* Try to move down. */
                next = fz_xml_down(pos);
                if (next) {
                    /* We can move down, easy! */
                    pos = next;
                    continue;
                }
            }
            /* Try moving to next. */
            next = fz_xml_next(pos);
            if (next) {
                /* We can move to next, easy! */
                pos = next;
                continue;
            }

            /* If we can't go down, or next, pop up until we
             * find somewhere we can go next from. */
            while (1) {
                /* OK. So move up. */
                pos = fz_xml_up(pos);
                /* Check for hitting the top. */
                if (pos == NULL) break;

                /* We've returned to a node. See if it's a 'row'. */
                if (fz_xml_is_tag(pos, "row")) new_row(ctx, info);

                next = fz_xml_next(pos);
                if (next) {
                    pos = next;
                    break;
                }
            }
        }
        if (info->col_signalled) fz_write_printf(ctx, info->out, "</td>\n</tr>\n");
        fz_write_printf(ctx, info->out, "</table>\n");
    }
    fz_always(ctx) fz_drop_xml(ctx, xml);
    fz_catch(ctx) fz_rethrow(ctx);
}

static void process_slide(fz_context* ctx, fz_archive* arch, const char* file, doc_info* info) {
    fz_write_printf(ctx, info->out, "<div id=\"slide%d\">\n", info->page++);
    process_item(ctx, arch, file, info, 0);
    fz_write_printf(ctx, info->out, "</div>\n");
}

static char* make_absolute_path(fz_context* ctx, const char* abs, const char* rel) {
    const char* a = abs;
    const char* aslash = a;
    int up = 0;
    size_t z1, z2;
    char* s;

    if (rel == NULL) return NULL;
    if (abs == NULL || *rel == '/') return fz_strdup(ctx, rel);

    for (a = abs; *a != 0; a++)
        if (*a == '/') aslash = a + 1;

    while (rel[0] == '.') {
        if (rel[1] == '/')
            rel += 2;
        else if (rel[1] == '.' && rel[2] == '/')
            rel += 3, up++;
        else
            fz_throw(ctx, FZ_ERROR_FORMAT, "Unresolvable path");
    }
    if (rel[0] == 0) fz_throw(ctx, FZ_ERROR_FORMAT, "Unresolvable path");

    while (up) {
        while (aslash != abs && aslash[-1] != '/') aslash--;

        up--;
    }

    z1 = aslash - abs;
    z2 = strlen(rel);
    s = fz_malloc(ctx, z1 + z2 + 1);
    if (z1) memcpy(s, abs, z1);
    memcpy(s + z1, rel, z2 + 1);

    return s;
}

static char* collate_t_content(fz_context* ctx, fz_xml* top) {
    char* val = NULL;
    fz_xml* next;
    fz_xml* pos = fz_xml_down(top);

    while (pos != top) {
        /* Capture all the 't' content. */
        if (fz_xml_is_tag(pos, "t")) {
            /* Remember the content. */
            char* s = fz_xml_text(fz_xml_down(pos));

            if (s == NULL) {
                /* Do nothing */
            } else if (val == NULL)
                val = fz_strdup(ctx, s);
            else {
                char* val2;
                size_t z1 = strlen(val);
                size_t z2 = strlen(s) + 1;
                fz_try(ctx) {
                    val2 = fz_malloc(ctx, z1 + z2);
                }
                fz_catch(ctx) {
                    fz_free(ctx, val);
                    fz_rethrow(ctx);
                }
                memcpy(val2, val, z1);
                memcpy(val2 + z1, s, z2);
                fz_free(ctx, val);
                val = val2;
            }
            /* Do NOT go down, we've already dealt with that. */
        } else if (fz_xml_is_tag(pos, "rPr") || fz_xml_is_tag(pos, "rPh")) {
            /* We do not want the 't' content from within these. */
        } else {
            /* Try to move down. */
            next = fz_xml_down(pos);
            if (next) {
                /* We can move down, easy! */
                pos = next;
                continue;
            }
        }
        /* Try moving to next. */
        next = fz_xml_next(pos);
        if (next) {
            /* We can move to next, easy! */
            pos = next;
            continue;
        }

        /* If we can't go down, or next, pop up until we
         * find somewhere we can go next from. */
        while (1) {
            /* OK. So move up. */
            pos = fz_xml_up(pos);
            /* Check for hitting the top. */
            if (pos == top) break;
            next = fz_xml_next(pos);
            if (next) {
                pos = next;
                break;
            }
        }
    }

    return val;
}

static fz_xml* try_parse_xml_archive_entry(fz_context* ctx, fz_archive* arch, const char* filename,
                                           int preserve_white) {
    if (!fz_has_archive_entry(ctx, arch, filename)) return NULL;

    return fz_parse_xml_archive_entry(ctx, arch, filename, preserve_white);
}

static void load_shared_strings(fz_context* ctx, fz_archive* arch, fz_xml* rels, doc_info* info, const char* file) {
    fz_xml* pos = fz_xml_find_dfs(rels, "Relationship", "Type",
                                  "http://schemas.openxmlformats.org/officeDocument/2006/relationships/sharedStrings");
    const char* ss_file = fz_xml_att(pos, "Target");
    char* resolved = NULL;
    fz_xml* xml = NULL;
    char* str = NULL;

    if (ss_file == NULL) return;

    fz_var(xml);
    fz_var(str);
    fz_var(resolved);

    fz_try(ctx) {
        resolved = make_absolute_path(ctx, file, ss_file);
        xml = fz_parse_xml_archive_entry(ctx, arch, resolved, 1);

        pos = fz_xml_find_dfs(xml, "si", NULL, NULL);
        while (pos) {
            int n = info->shared_string_len;
            str = collate_t_content(ctx, pos);

            if (n == info->shared_string_max) {
                int max = info->shared_string_max;
                int newmax = max ? max * 2 : 1024;
                char** arr = fz_realloc(ctx, info->shared_strings, sizeof(*arr) * newmax);
                memset(&arr[max], 0, sizeof(*arr) * (newmax - max));
                info->shared_strings = arr;
                info->shared_string_max = newmax;
            }

            info->shared_strings[n] = str;
            str = NULL;
            info->shared_string_len++;
            pos = fz_xml_find_next_dfs(pos, "si", NULL, NULL);
        }
    }
    fz_always(ctx) {
        fz_drop_xml(ctx, xml);
        fz_free(ctx, resolved);
        fz_free(ctx, str);
    }
    fz_catch(ctx) fz_rethrow(ctx);
}

static void load_footnotes(fz_context* ctx, fz_archive* arch, fz_xml* rels, doc_info* info, const char* file) {
    char* resolved = NULL;
    fz_xml* xml = NULL;
    char* str = NULL;

    fz_var(xml);
    fz_var(str);
    fz_var(resolved);

    fz_try(ctx) {
        fz_xml* pos;

        resolved = make_absolute_path(ctx, file, "footnotes.xml");
        xml = try_parse_xml_archive_entry(ctx, arch, resolved, 1);
        if (xml == NULL) break;

        pos = fz_xml_find_dfs(xml, "footnote", NULL, NULL);
        while (pos) {
            int n = fz_atoi(fz_xml_att(pos, "w:id"));

            str = collate_t_content(ctx, pos);

            if (str && n >= 0) {
                if (n >= info->footnotes_max) {
                    int max = info->footnotes_max;
                    int newmax = max ? max * 2 : 1024;
                    char** arr;
                    if (newmax < n) newmax = n + 1;
                    arr = fz_realloc(ctx, info->footnotes, sizeof(*arr) * newmax);
                    memset(&arr[max], 0, sizeof(*arr) * (newmax - max));
                    info->footnotes = arr;
                    info->footnotes_max = newmax;
                }

                info->footnotes[n] = str;
                str = NULL;
            }
            pos = fz_xml_find_next_dfs(pos, "footnote", NULL, NULL);
        }
    }
    fz_always(ctx) {
        fz_drop_xml(ctx, xml);
        fz_free(ctx, resolved);
        fz_free(ctx, str);
    }
    fz_catch(ctx) fz_rethrow(ctx);
}

static void process_office_document(fz_context* ctx, fz_archive* arch, const char* file, doc_info* info) {
    char* file_rels;
    fz_xml* xml = NULL;
    fz_xml* rels = NULL;
    char* resolved_rel = NULL;

    if (file == NULL) return;

    file_rels = make_rel_name(ctx, file);

    fz_var(resolved_rel);

    fz_var(rels);
    fz_var(xml);

    fz_try(ctx) {
        fz_xml* pos;

        rels = fz_parse_xml_archive_entry(ctx, arch, file_rels, 0);
        xml = fz_parse_xml_archive_entry(ctx, arch, file, 1);

        /* XLSX */
        pos = fz_xml_find_dfs(xml, "sheet", NULL, NULL);
        if (pos) {
            load_shared_strings(ctx, arch, rels, info, file);
            while (pos) {
                char* name = fz_xml_att(pos, "name");
                char* id = fz_xml_att(pos, "r:id");
                char* sheet = lookup_rel(ctx, rels, id);

                if (sheet) {
                    resolved_rel = make_absolute_path(ctx, file, sheet);
                    process_sheet(ctx, arch, name, resolved_rel, info);
                    fz_free(ctx, resolved_rel);
                    resolved_rel = NULL;
                }
                pos = fz_xml_find_next_dfs(pos, "sheet", NULL, NULL);
            }
            break;
        }

        /* Let's try it as a powerpoint */
        pos = fz_xml_find_dfs(xml, "sldId", NULL, NULL);
        if (pos) {
            while (pos) {
                char* id = fz_xml_att(pos, "r:id");
                char* sheet = lookup_rel(ctx, rels, id);

                if (sheet) {
                    resolved_rel = make_absolute_path(ctx, file, sheet);
                    process_slide(ctx, arch, resolved_rel, info);
                    fz_free(ctx, resolved_rel);
                    resolved_rel = NULL;
                }
                pos = fz_xml_find_next_dfs(pos, "sldId", NULL, NULL);
            }
            break;
        }

        /* Let's try it as word. */
        {
            info->arch = arch;
            info->doc_file = file;
            info->doc_rels = rels;
            load_word_theme_fonts(ctx, arch, info);
            load_word_styles(ctx, arch, info, file);
            {
                fz_xml* settings = try_parse_xml_archive_entry(ctx, arch, "word/settings.xml", 0);
                fz_xml* control = settings ? fz_xml_find_dfs(settings, "characterSpacingControl", NULL, NULL) : NULL;
                const char* val = control ? fz_xml_att_alt(control, "w:val", "val") : NULL;
                info->compress_punctuation =
                    val && (!strcmp(val, "compressPunctuation") || !strcmp(val, "compressPunctuationAndJapaneseKana"));
                fz_drop_xml(ctx, settings);
            }
            if (info->default_pstyle && info->doc_body_font_pt < 0.5f)
                info->doc_body_font_pt = word_style_resolve_font_pt(info, info->default_pstyle);
            load_word_numbering(ctx, arch, info, file);
            load_footnotes(ctx, arch, rels, info, file);
            /* do_pages=0: ignore Word lastRenderedPageBreak page <div>s. Mid-paragraph
             * soft breaks already no-op, but empty/spacer paras at page edges still left gaps;
             * MuPDF reflow paginates the continuous HTML. Author w:br type=page and
             * w:pageBreakBefore are pending_page_break, independent of do_pages. */
            process_doc_stream(ctx, xml, info, 0);
        }
    }
    fz_always(ctx) {
        fz_drop_xml(ctx, xml);
        fz_drop_xml(ctx, rels);
        fz_free(ctx, resolved_rel);
        fz_free(ctx, file_rels);
    }
    fz_catch(ctx) fz_rethrow(ctx);
}

static void process_office_document_properties(fz_context* ctx, fz_archive* arch, const char* file, doc_info* info) {
    fz_xml* xml = NULL;
    char* title;

    fz_var(xml);

    fz_try(ctx) {
        fz_xml* pos;

        xml = fz_parse_xml_archive_entry(ctx, arch, file, 1);

        pos = fz_xml_find_dfs(xml, "title", NULL, NULL);
        title = fz_xml_text(fz_xml_down(pos));
        if (title) {
            fz_write_string(ctx, info->out, "<title>");
            doc_escape(ctx, info->out, title);
            fz_write_string(ctx, info->out, "</title>");
        }
    }
    fz_always(ctx) {
        fz_drop_xml(ctx, xml);
    }
    fz_catch(ctx) fz_rethrow(ctx);
}

/* Most common explicit w:sz (half-points) when runs override Normal.
 * 0 if there is no clear majority — callers keep the style size. */
static float word_sniff_common_run_pt(fz_context* ctx, fz_archive* arch, const char* file) {
    fz_stream* stm = NULL;
    unsigned char buf[65536 + 32];
    int carry = 0;
    int hist[97];
    int total = 0;
    int best = 0;
    int best_n = 0;
    int i;
    static const char key[] = "w:sz w:val=\"";
    const int key_n = (int)(sizeof key - 1);

    if (!arch || !file) return 0;
    memset(hist, 0, sizeof hist);
    fz_var(stm);
    fz_try(ctx) {
        stm = fz_open_archive_entry(ctx, arch, file);
        for (;;) {
            size_t n = fz_read(ctx, stm, buf + carry, (sizeof buf) - 32 - (size_t)carry);
            int len;
            int p;
            if (n == 0 && carry == 0) break;
            len = carry + (int)n;
            p = 0;
            while (p + key_n + 2 < len) {
                if (buf[p] == 'w' && memcmp(buf + p, key, (size_t)key_n) == 0) {
                    int v = 0;
                    int q = p + key_n;
                    if (buf[q] >= '0' && buf[q] <= '9') {
                        while (q < len && buf[q] >= '0' && buf[q] <= '9') {
                            v = v * 10 + (buf[q] - '0');
                            q++;
                        }
                        if (v >= 8 && v <= 96) {
                            hist[v]++;
                            total++;
                        }
                    }
                    p = q;
                    continue;
                }
                p++;
            }
            if (n == 0) break;
            carry = len - p;
            if (carry < 0) carry = 0;
            if (carry > 32) carry = 32;
            if (carry > 0) memmove(buf, buf + len - carry, (size_t)carry);
        }
    }
    fz_always(ctx) fz_drop_stream(ctx, stm);
    fz_catch(ctx) fz_rethrow(ctx);

    for (i = 8; i <= 96; i++) {
        if (hist[i] > best_n) {
            best_n = hist[i];
            best = i;
        }
    }
    /* A handful of heading sizes must not replace the style's body size. */
    if (total < 400 || best_n * 2 <= total) return 0;
    return (float)best / 2.0f;
}

static fz_buffer* fz_office_to_html(fz_context* ctx, fz_html_font_set* set, fz_buffer* buffer_in, fz_archive* dir,
                                    fz_office_to_html_opts* opts) {
    fz_stream* stream = NULL;
    fz_archive* archive = NULL;
    fz_buffer* buffer_out = NULL;
    fz_xml* xml = NULL;
    fz_xml* pos = NULL;
    fz_xml* rels = NULL;
    const char* schema = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument";
    const char* strict_schema = "http://purl.oclc.org/ooxml/officeDocument/relationships/officeDocument";
    const char* schema_props = "http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties";
    doc_info info = {0};
    int i;

    fz_var(archive);
    fz_var(stream);
    fz_var(buffer_out);
    fz_var(xml);
    fz_var(rels);

    if (opts) info.opts = *opts;

    fz_try(ctx) {
        if (buffer_in) {
            stream = fz_open_buffer(ctx, buffer_in);
            archive = fz_open_archive_with_stream(ctx, stream);
        } else
            archive = fz_keep_archive(ctx, dir);
        buffer_out = fz_new_buffer(ctx, 1024);
        info.out = fz_new_output_with_buffer(ctx, buffer_out);

        /* Is it an HWPX ?*/
        xml = try_parse_xml_archive_entry(ctx, archive, "META-INF/container.xml", 0);
        if (xml) {
            pos = fz_xml_find_dfs(xml, "rootfile", "media-type", "application/hwpml-package+xml");
            if (!pos) fz_throw(ctx, FZ_ERROR_FORMAT, "Archive not hwpx.");

            while (pos) {
                const char* file = fz_xml_att(pos, "full-path");
                process_rootfile(ctx, archive, file, &info);
                pos = fz_xml_find_next_dfs(pos, "rootfile", "media-type", "application/hwpml-package+xml");
            }
            fz_close_output(ctx, info.out);
            break;
        }

        /* Try other types */
        {
            float page_mt, page_mr, page_mb, page_ml, page_w, page_h;
            const char* office_doc = NULL;

            xml = try_parse_xml_archive_entry(ctx, archive, "_rels/.rels", 0);
            if (!fz_xml_find_dfs(xml, "Relationship", "Type", schema)) schema = strict_schema;

            fz_write_string(ctx, info.out, "<html>\n");
            fz_write_string(ctx, info.out, "<head>\n");

            pos = fz_xml_find_dfs(xml, "Relationship", "Type", schema_props);
            if (pos) {
                const char* file = fz_xml_att(pos, "Target");
                process_office_document_properties(ctx, archive, file, &info);
            }

            /* Match Word printable width so centered titles wrap like in Word
             * (titles often have no <w:br/> — only page margins force the break). */
            pos = fz_xml_find_dfs(xml, "Relationship", "Type", schema);
            if (pos) office_doc = fz_xml_att(pos, "Target");
            word_load_page_box(ctx, archive, office_doc, &page_mt, &page_mr, &page_mb, &page_ml, &page_w, &page_h);
            info.grid_track_pt = word_doc_grid_track_pt(ctx, archive, office_doc);
            info.grid_line_pitch_pt = word_doc_grid_line_pitch_pt(ctx, archive, office_doc);
            info.sect_pw = page_w;
            info.sect_ph = page_h;
            info.sect_mt = page_mt;
            info.sect_mr = page_mr;
            info.sect_mb = page_mb;
            info.sect_ml = page_ml;
            info.page_content_pt = page_w - page_ml - page_mr;
            if (info.page_content_pt < 200.0f) info.page_content_pt = page_w > 200.0f ? page_w * 0.72f : 440.0f;

            /* Resolve Normal/default body size before emitting CSS (runs often omit w:sz). */
            if (office_doc) {
                load_word_theme_fonts(ctx, archive, &info);
                load_word_styles(ctx, archive, &info, office_doc);
                if (info.default_pstyle && info.doc_body_font_pt < 0.5f)
                    info.doc_body_font_pt = word_style_resolve_font_pt(&info, info.default_pstyle);
                {
                    float common = word_sniff_common_run_pt(ctx, archive, office_doc);
                    /* Explicit run sizes (w:sz) are what Word draws. One body size
                     * avoids a font-size style on every paragraph. */
                    if (common > 0.5f) info.doc_body_font_pt = common;
                }
            }

            {
                float body_pt = info.doc_body_font_pt > 0.5f ? info.doc_body_font_pt : 12.0f;
                fz_write_string(ctx, info.out, "<style type=\"text/css\">\n");
                fz_write_printf(ctx, info.out, "@page{size:%.1fpt %.1fpt;margin:%.1fpt %.1fpt %.1fpt %.1fpt;}\n",
                                page_w, page_h, page_mt, page_mr, page_mb, page_ml);
                fz_write_printf(ctx, info.out,
                                /* Prefer 公文 faces (宋体/仿宋) over YaHei; runs override via rFonts.
                                 * Body size from styles.xml Normal when present (often 16pt 仿宋公文).
                                 * grid_track is Word's per-character pitch (0 when the file has no docGrid). */
                                "body{font-family:\"宋体\",\"SimSun\",\"NSimSun\",\"FangSong\",\"FangSong_GB2312\","
                                "\"Times New Roman\",serif;font-size:%.1fpt;line-height:1.55;letter-spacing:%.2fpt;"
                                "margin:0;padding:0;color:#222;}\n",
                                body_pt, info.grid_track_pt);
            }
            fz_write_string(ctx, info.out,
                            /* Word already sets run sizes. h1{1.7em} wrapped titles such as
                             * 整改清单 onto a second line that Word keeps on one line. */
                            "h1,h2,h3,h4,h5,h6{font-size:1em;font-weight:normal;line-height:inherit;margin:0;}\n"
                            /* Typed 一、/（一）/1. outline: keep body font — only TOC level changes. */
                            "h1.Outline,h2.Outline,h3.Outline,h4.Outline,h5.Outline,h6.Outline{"
                            "font-size:1em;font-weight:normal;line-height:inherit;margin:0;}\n"
                            "p{margin:0;}\n"
                            "span.w-num{font:inherit;}\n"
                            ".Title{font-size:1.85em;font-weight:600;text-align:center;margin:1.2em 0 .6em;}\n"
                            ".Subtitle{font-size:1.25em;text-align:center;color:#444;margin:0 0 1em;}\n"
                            "table{border-collapse:collapse;border-spacing:0;margin:.8em 0;width:100%;"
                            "max-width:100%;table-layout:fixed;empty-cells:show;page-break-inside:auto;}\n"
                            "td,th{padding:.2em .35em;vertical-align:top;overflow-wrap:break-word;}\n"
                            "table p{margin:0;text-indent:0;}\n"
                            "img{max-width:100%;height:auto;display:block;margin:.6em auto;}\n"
                            "ul,ol{margin:.5em 0;padding-left:1.7em;}\n"
                            "li{margin:.2em 0;}\n"
                            "pre{font-family:Consolas,\"Courier New\",monospace;white-space:pre-wrap;"
                            "background:#f6f6f6;padding:.6em .8em;border-radius:3px;}\n"
                            "h6.WordBookmark{font-size:0.95em;font-weight:600;color:#444;margin:.8em 0 .3em;}\n"
                            "</style>\n");
            fz_write_string(ctx, info.out, "</head>\n");

            fz_write_string(ctx, info.out, "<body>\n");
            pos = fz_xml_find_dfs(xml, "Relationship", "Type", schema);
            if (!pos) fz_throw(ctx, FZ_ERROR_FORMAT, "Archive not docx.");

            while (pos) {
                const char* file = fz_xml_att(pos, "Target");
                if (file) process_office_document(ctx, archive, file, &info);
                pos = fz_xml_find_next_dfs(pos, "Relationship", "Type", schema);
            }

            emit_printed_toc_nav(ctx, &info);
            fz_write_string(ctx, info.out, "</body>\n</html>\n");
        }

        fz_close_output(ctx, info.out);
    }
    fz_always(ctx) {
        fz_drop_xml(ctx, rels);
        fz_drop_xml(ctx, xml);
        for (i = 0; i < info.shared_string_len; ++i) fz_free(ctx, info.shared_strings[i]);
        fz_free(ctx, info.shared_strings);
        for (i = 0; i < info.footnotes_max; ++i) fz_free(ctx, info.footnotes[i]);
        fz_free(ctx, info.footnotes);
        drop_word_styles(ctx, &info);
        fz_drop_output(ctx, info.out);
        fz_free(ctx, info.label);
        fz_drop_archive(ctx, archive);
        fz_drop_stream(ctx, stream);
    }
    fz_catch(ctx) {
        fz_drop_buffer(ctx, buffer_out);
        fz_rethrow(ctx);
    }

#ifdef DEBUG_OFFICE_TO_HTML
    {
        unsigned char* storage;
        size_t len = fz_buffer_storage(ctx, buffer_out, &storage);
        fz_write_printf(ctx, fz_stddbg(ctx), "fz_office_to_html: Output buffer, len=%zd:\n", len);
        fz_write_buffer(ctx, fz_stddbg(ctx), buffer_out);
    }
#endif

    /* Optional dump for browser A/B: set SUMATRA_DUMP_OFFICE_HTML=<path.html> */
    {
        const char* dump_path = getenv("SUMATRA_DUMP_OFFICE_HTML");
        if (dump_path && dump_path[0] && buffer_out) {
            fz_output* dump = NULL;
            fz_var(dump);
            fz_try(ctx) {
                dump = fz_new_output_with_path(ctx, dump_path, 0);
                fz_write_buffer(ctx, dump, buffer_out);
                fz_close_output(ctx, dump);
            }
            fz_always(ctx) fz_drop_output(ctx, dump);
            fz_catch(ctx) fz_report_error(ctx);
        }
    }

    return buffer_out;
}

/* Office document handler */

static fz_buffer* office_to_html(fz_context* ctx, fz_html_font_set* set, fz_buffer* buf, fz_archive* zip) {
    fz_office_to_html_opts opts = {0};

    return fz_office_to_html(ctx, set, buf, zip, &opts);
}

static const fz_htdoc_format_t fz_htdoc_office = {"Office document", office_to_html, 0, 1, FZ_HTML_FLAVOR_DEFAULT};

static fz_document* office_open_document(fz_context* ctx, const fz_document_handler* handler, fz_stream* file,
                                         fz_stream* accel, fz_archive* zip, void* state) {
    fz_archive* arch = NULL;
    fz_document* doc = NULL;

    fz_var(arch);
    fz_var(doc);

    /* HTML image loads use doc->zip. Opening from a bare stream used to leave
     * zip NULL after convert_to_html dropped its temporary archive — images
     * then failed with "cannot load image src='word/media/...'". Keep the
     * OOXML zip on the document for the whole lifetime. */
    fz_try(ctx) {
        if (zip)
            arch = fz_keep_archive(ctx, zip);
        else if (file)
            arch = fz_open_archive_with_stream(ctx, file);
        else
            fz_throw(ctx, FZ_ERROR_ARGUMENT, "no office document to open");

        doc = fz_htdoc_open_document_with_stream_and_dir(ctx, NULL, arch, &fz_htdoc_office);
    }
    fz_always(ctx) fz_drop_archive(ctx, arch);
    fz_catch(ctx) fz_rethrow(ctx);

    return doc;
}

static const char* office_extensions[] = {"docx", "xlsx", "pptx", "hwpx", NULL};

static const char* office_mimetypes[] = {
    // DOCX
    "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
    // XLSX
    "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
    // PPTX
    "application/vnd.openxmlformats-officedocument.presentationml.presentation",
    // HWPX
    "application/haansofthwpx", "application/vnd.hancom.hwpx", NULL};

/* We are only ever 75% sure here, to allow a 'better' handler, such as sodochandler
 * to override us by returning 100. */
static int office_recognize_doc_content(fz_context* ctx, const fz_document_handler* handler, fz_stream* stream,
                                        fz_archive* zip, void** state,
                                        fz_document_recognize_state_free_fn** free_state) {
    fz_archive* arch = NULL;
    int ret = 0;
    fz_xml* xml = NULL;

    if (state) *state = NULL;
    if (free_state) *free_state = NULL;

    fz_var(arch);
    fz_var(ret);
    fz_var(xml);

    fz_try(ctx) {
        if (stream) {
            arch = fz_try_open_archive_with_stream(ctx, stream);
            if (arch == NULL) break;
        } else
            arch = fz_keep_archive(ctx, zip);

        xml = fz_try_parse_xml_archive_entry(ctx, arch, "META-INF/container.xml", 0);
        if (xml) {
            if (fz_xml_find_dfs(xml, "rootfile", "media-type", "application/hwpml-package+xml")) ret = 75; /* HWPX */
            break;
        }
        xml = fz_try_parse_xml_archive_entry(ctx, arch, "_rels/.rels", 0);
        if (xml) {
            if (fz_xml_find_dfs(xml, "Relationship", "Type",
                                "http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument") ||
                fz_xml_find_dfs(xml, "Relationship", "Type",
                                "http://purl.oclc.org/ooxml/officeDocument/relationships/officeDocument")) {
                ret = 75; /* DOCX | PPTX | XLSX */
            }
            break;
        }
    }
    fz_always(ctx) {
        fz_drop_xml(ctx, xml);
        fz_drop_archive(ctx, arch);
    }
    fz_catch(ctx) fz_rethrow(ctx);

    return ret;
}

fz_document_handler office_document_handler = {NULL, office_open_document, office_extensions, office_mimetypes,
                                               office_recognize_doc_content};
