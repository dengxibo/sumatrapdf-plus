// Copyright (C) 2004-2025 Artifex Software, Inc.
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
#include <math.h>

#include <zlib.h> /* for crc32 */

enum { T, R, B, L };

typedef struct epub_chapter epub_chapter;
typedef struct epub_page epub_page;

typedef struct
{
	int max_chapters;
	int num_chapters;

	float layout_w;
	float layout_h;
	float layout_em;

	uint32_t user_css_sum;
	int publisher_css;

	int *pages_in_chapter;
} epub_accelerator;

typedef struct
{
	fz_document super;
	fz_archive *zip;
	fz_html_font_set *set;
	int spine_len;
	epub_chapter **spine;
	fz_outline *outline;
	char *dc_title, *dc_creator;
	epub_accelerator *accel;
	uint32_t user_css_sum; /* cached checksum of current user_css */
	uint64_t style_epoch; /* invalidate chapter HTML lazily after CSS changes */
	uint64_t geometry_style_epoch, previous_geometry_style_epoch;

	/* A common pattern of use is for us to open a document,
	 * load a page, draw it, drop it, load the next page,
	 * draw it, drop it etc. This means that the HTML for
	 * a chapter might get thrown away between the drop and
	 * the the next load (if the chapter is large, and the
	 * store size is low). Accordingly, we store a handle
	 * to the most recently used html block here, thus
	 * ensuring that the stored copy won't be evicted. */
	fz_html *most_recent_html;

} epub_document;

struct epub_chapter
{
	epub_document *doc;
	char *path;
	int number;
	uint64_t style_epoch;
};

struct epub_page
{
	fz_page super;
	epub_chapter *ch;
	int number;
	fz_html *html;
};

static uint32_t
checksum_css(fz_context *ctx, const char *css)
{
	uint32_t sum = 0;
	sum = crc32(0, NULL, 0);
	if (css)
		sum = crc32(sum, (Byte*)css, (int)strlen(css));
	return sum;
}

static int dummy = 1;

struct encrypted {
	fz_archive super;
	fz_archive *chain;
	fz_tree *info;
};

static int has_encrypted_entry(fz_context *ctx, fz_archive *arch_, const char *name)
{
	struct encrypted *arch = (struct encrypted *)arch_;
	return fz_has_archive_entry(ctx, arch->chain, name);
}

static fz_stream *open_encrypted_entry(fz_context *ctx, fz_archive *arch_, const char *name)
{
	struct encrypted *arch = (struct encrypted *)arch_;
	if (fz_tree_lookup(ctx, arch->info, name))
		return NULL;
	return fz_open_archive_entry(ctx, arch->chain, name);
}

static fz_buffer *read_encrypted_entry(fz_context *ctx, fz_archive *arch_, const char *name)
{
	struct encrypted *arch = (struct encrypted *)arch_;
	if (fz_tree_lookup(ctx, arch->info, name))
		return NULL;
	return fz_read_archive_entry(ctx, arch->chain, name);
}

static void drop_encrypted_archive(fz_context *ctx, fz_archive *arch_)
{
	struct encrypted *arch = (struct encrypted *)arch_;
	fz_drop_tree(ctx, arch->info, NULL);
	fz_drop_archive(ctx, arch->chain);
}

static fz_archive *new_encrypted_archive(fz_context *ctx, fz_archive *chain, fz_tree *info)
{
	struct encrypted *arch;

	arch = fz_new_derived_archive(ctx, NULL, struct encrypted);
	arch->super.format = "encrypted";
	arch->super.has_entry = has_encrypted_entry;
	arch->super.read_entry = read_encrypted_entry;
	arch->super.open_entry = open_encrypted_entry;
	arch->super.drop_archive = drop_encrypted_archive;
	arch->chain = chain;
	arch->info = info;

	return &arch->super;
}

static void
epub_parse_encryption(fz_context *ctx, epub_document *doc, fz_xml *root)
{
	fz_tree *info = NULL;
	fz_xml *edata;

	for (edata = fz_xml_find_down(root, "EncryptedData"); edata; edata = fz_xml_find_next(edata, "EncryptedData"))
	{
		fz_xml *cdata = fz_xml_find_down(edata, "CipherData");
		fz_xml *cref = fz_xml_find_down(cdata, "CipherReference");
		char *uri = fz_xml_att(cref, "URI");
		if (uri)
		{
			// TODO: Support reading EncryptedKey and EncryptionMethod to decrypt content.
			info = fz_tree_insert(ctx, info, uri, &dummy);
		}
	}

	if (info)
	{
		doc->zip = new_encrypted_archive(ctx, doc->zip, info);
	}
}

static fz_html *epub_get_laid_out_html(fz_context *ctx, epub_document *doc, epub_chapter *ch);

static int count_laid_out_pages(fz_html *html)
{
	if (html->tree.root->s.layout.b > 0)
		return ceilf(html->tree.root->s.layout.b / html->page_h);
	return 1;
}

static void
invalidate_accelerator(fz_context *ctx, epub_accelerator *acc)
{
	int i;
	for (i = 0; i < acc->max_chapters; i++)
		acc->pages_in_chapter[i] = -1;
}

static void
ensure_accelerator(fz_context *ctx, epub_document *doc)
{
	if (
		(doc->accel->layout_w != doc->super.layout_w) ||
		(doc->accel->layout_h != doc->super.layout_h) ||
		(doc->accel->layout_em != doc->super.layout_em) ||
		(doc->accel->publisher_css != doc->super.publisher_css) ||
		(doc->accel->user_css_sum != doc->user_css_sum)
	) {
		doc->accel->publisher_css = doc->super.publisher_css;
		doc->accel->user_css_sum = doc->user_css_sum;
		doc->accel->layout_w = doc->super.layout_w;
		doc->accel->layout_h = doc->super.layout_h;
		doc->accel->layout_em = doc->super.layout_em;
		invalidate_accelerator(ctx, doc->accel);
	}
}

static int count_chapter_pages(fz_context *ctx, epub_document *doc, epub_chapter *ch)
{
	epub_accelerator *acc = doc->accel;

	ensure_accelerator(ctx, doc);

	if (ch->number < acc->num_chapters && acc->pages_in_chapter[ch->number] != -1)
		return acc->pages_in_chapter[ch->number];

	fz_drop_html(ctx, epub_get_laid_out_html(ctx, doc, ch));
	return acc->pages_in_chapter[ch->number];
}

static fz_link_dest
epub_resolve_link(fz_context *ctx, fz_document *doc_, const char *dest)
{
	epub_document *doc = (epub_document*)doc_;
	epub_chapter *ch;
	int i;

	const char *s = strchr(dest, '#');
	size_t n = s ? (size_t)(s - dest) : strlen(dest);
	if (s && s[1] == 0)
		s = NULL;

	for (i = 0; i < doc->spine_len; ++i)
	{
		ch = doc->spine[i];
		if (!fz_strncasecmp(ch->path, dest, n) && ch->path[n] == 0)
		{
			if (s)
			{
				float y;
				fz_html *html = epub_get_laid_out_html(ctx, doc, ch);
				int ph = html->page_h;

				/* Search for a matching fragment */
				y = fz_find_html_target(ctx, html, s+1);
				if (y >= 0)
				{
					/* Page bitmaps start at the margin; target y is in the content box. */
					int page = y / ph;
					float dest_y = y - page * ph + html->page_margin[T];
					fz_drop_html(ctx, html);
					return fz_make_link_dest_xyz(i, page, 0, dest_y, 0);
				}
				fz_drop_html(ctx, html);
			}
			return fz_make_link_dest_xyz(i, 0, 0, 0, 0);
		}
	}

	return fz_make_link_dest_none();
}

static void
epub_style(fz_context *ctx, fz_document *doc_)
{
    epub_document* doc = (epub_document*)doc_;

    doc->user_css_sum = checksum_css(ctx, doc->super.user_css);

    /* Avoid destroying every chapter on the UI thread. Each chapter replaces
     * its old HTML on first access; the bounded store can evict it normally. */
    doc->style_epoch++;
    doc->previous_geometry_style_epoch = doc->geometry_style_epoch;
    doc->geometry_style_epoch = doc->style_epoch;
    fz_drop_html(ctx, doc->most_recent_html);
    doc->most_recent_html = NULL;

    // Note: the accelerator will be checked in the layout call which always happens directly after style
}

static void
epub_layout(fz_context *ctx, fz_document *doc_)
{
	epub_document *doc = (epub_document*)doc_;
	ensure_accelerator(ctx, doc);
}

static int
epub_count_chapters(fz_context *ctx, fz_document *doc_)
{
	epub_document *doc = (epub_document*)doc_;
	return doc->spine_len;
}

static int
epub_count_pages(fz_context *ctx, fz_document *doc_, int chapter)
{
	epub_document *doc = (epub_document*)doc_;
	if (chapter < 0 || chapter >= doc->spine_len)
		return 0;
	return count_chapter_pages(ctx, doc, doc->spine[chapter]);
}

#define MAGIC_ACCELERATOR 0xacce1e7a
#define MAGIC_ACCEL_EPUB  0x62755065
#define ACCEL_VERSION     0x00010001

static void epub_load_accelerator(fz_context *ctx, epub_document *doc, fz_stream *accel)
{
	int v;
	float w, h, em;
	int num_chapters;
	epub_accelerator *acc = NULL;
	uint32_t user_css_sum;
	int publisher_css;
	int make_new = (accel == NULL);

	fz_var(acc);

	if (accel)
	{
		/* Try to read the accelerator data. If we fail silently give up. */
		fz_try(ctx)
		{
			v = fz_read_int32_le(ctx, accel);
			if (v != (int32_t)MAGIC_ACCELERATOR)
			{
				make_new = 1;
				break;
			}

			v = fz_read_int32_le(ctx, accel);
			if (v != MAGIC_ACCEL_EPUB)
			{
				make_new = 1;
				break;
			}

			v = fz_read_int32_le(ctx, accel);
			if (v != ACCEL_VERSION)
			{
				make_new = 1;
				break;
			}

			w = fz_read_float_le(ctx, accel);
			h = fz_read_float_le(ctx, accel);
			em = fz_read_float_le(ctx, accel);
			user_css_sum = fz_read_uint32_le(ctx, accel);
			publisher_css = fz_read_int32_le(ctx, accel);

			num_chapters = fz_read_int32_le(ctx, accel);
			if (num_chapters <= 0)
			{
				make_new = 1;
				break;
			}

			acc = fz_malloc_struct(ctx, epub_accelerator);
			acc->pages_in_chapter = Memento_label(fz_malloc_array(ctx, num_chapters, int), "accel_pages_in_chapter");
			acc->max_chapters = acc->num_chapters = num_chapters;
			acc->layout_w = w;
			acc->layout_h = h;
			acc->layout_em = em;
			acc->user_css_sum = user_css_sum;
			acc->publisher_css = publisher_css;

			for (v = 0; v < num_chapters; v++)
				acc->pages_in_chapter[v] = fz_read_int32_le(ctx, accel);
		}
		fz_catch(ctx)
		{
			if (acc)
				fz_free(ctx, acc->pages_in_chapter);
			fz_free(ctx, acc);
			/* Swallow the error and run unaccelerated */
			fz_rethrow_if(ctx, FZ_ERROR_SYSTEM);
			fz_report_error(ctx);
			make_new = 1;
		}
	}

	/* If we aren't given an accelerator to load (or the one we're given
	 * is bad) create a blank stub and we can fill it out as we go. */
	if (make_new)
	{
		acc = fz_malloc_struct(ctx, epub_accelerator);
		acc->user_css_sum = doc->user_css_sum;
		acc->publisher_css = doc->super.publisher_css;
	}

	doc->accel = acc;
}

static void
accelerate_chapter(fz_context *ctx, epub_document *doc, epub_chapter *ch, fz_html *html)
{
	epub_accelerator *acc = doc->accel;
	int p = count_laid_out_pages(html);

	if (ch->number < acc->num_chapters)
	{
		if (acc->pages_in_chapter[ch->number] != p && acc->pages_in_chapter[ch->number] != -1)
		{
			fz_warn(ctx, "Invalidating stale accelerator data.");
			invalidate_accelerator(ctx, doc->accel);
		}
		acc->pages_in_chapter[ch->number] = p;
		return;
	}

	if (ch->number >= acc->max_chapters)
	{
		int n = acc->max_chapters;
		int i;
		if (n == 0)
			n = 4;
		while (n <= ch->number)
			n *= 2;

		acc->pages_in_chapter = fz_realloc_array(ctx, acc->pages_in_chapter, n, int);
		for (i = acc->max_chapters; i < n; i++)
			acc->pages_in_chapter[i] = -1;
		acc->max_chapters = n;
	}
	acc->pages_in_chapter[ch->number] = p;
	if (acc->num_chapters < ch->number+1)
		acc->num_chapters = ch->number+1;
}

static void
epub_drop_page(fz_context *ctx, fz_page *page_)
{
	epub_page *page = (epub_page *)page_;
	fz_drop_html(ctx, page->html);
}

static epub_chapter *
epub_load_chapter(fz_context *ctx, epub_document *doc, const char *path, int i)
{
	epub_chapter *ch;

	ch = fz_malloc_struct(ctx, epub_chapter);
	fz_try(ctx)
	{
		ch->path = Memento_label(fz_strdup(ctx, path), "chapter_path");
		ch->number = i;
	}
	fz_catch(ctx)
	{
		fz_free(ctx, ch);
		fz_rethrow(ctx);
	}

        return ch;
}

static int wr_ascii_eq_ci(const char* a, const char* b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z') {
            ca = (unsigned char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (unsigned char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return 0;
        }
    }
    return 1;
}

static int wr_is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

static const char* wr_find_ci(const char* s, const char* end, const char* needle, size_t n) {
    if (!s || !needle || n == 0 || end < s + n) {
        return NULL;
    }
    for (const char* p = s; p + n <= end; p++) {
        if (wr_ascii_eq_ci(p, needle, n)) {
            return p;
        }
    }
    return NULL;
}

static const char* wr_find_tag_end(const char* p, const char* end) {
    char quote = 0;
    for (; p < end; p++) {
        if (quote) {
            if (*p == quote) {
                quote = 0;
            }
            continue;
        }
        if (*p == '"' || *p == '\'') {
            quote = *p;
            continue;
        }
        if (*p == '>') {
            return p;
        }
    }
    return NULL;
}

static int wr_attr_value(const char* tag, const char* tag_end, const char* name, const char** val, size_t* val_len) {
    size_t name_len = strlen(name);
    const char* p = tag;
    while (p < tag_end) {
        while (p < tag_end && wr_is_space(*p)) {
            p++;
        }
        const char* n = p;
        while (p < tag_end && !wr_is_space(*p) && *p != '=' && *p != '/' && *p != '>') {
            p++;
        }
        size_t nlen = (size_t)(p - n);
        while (p < tag_end && wr_is_space(*p)) {
            p++;
        }
        if (p >= tag_end || *p != '=') {
            continue;
        }
        p++;
        while (p < tag_end && wr_is_space(*p)) {
            p++;
        }
        if (p >= tag_end) {
            break;
        }
        const char* v;
        const char* ve;
        if (*p == '"' || *p == '\'') {
            char quote = *p++;
            v = p;
            while (p < tag_end && *p != quote) {
                p++;
            }
            ve = p;
            if (p < tag_end) {
                p++;
            }
        } else {
            v = p;
            while (p < tag_end && !wr_is_space(*p) && *p != '>') {
                p++;
            }
            ve = p;
        }
        if (nlen == name_len && wr_ascii_eq_ci(n, name, name_len)) {
            *val = v;
            *val_len = (size_t)(ve - v);
            return 1;
        }
    }
    return 0;
}

static int wr_class_has_footer_note(const char* val, size_t len) {
    const char* end = val + len;
    const char* p = val;
    while (p < end) {
        while (p < end && wr_is_space(*p)) {
            p++;
        }
        const char* s = p;
        while (p < end && !wr_is_space(*p)) {
            p++;
        }
        if ((size_t)(p - s) == 18 && wr_ascii_eq_ci(s, "reader_footer_note", 18)) {
            return 1;
        }
    }
    return 0;
}

static int wr_all_digits(const char* s, size_t n) {
    if (!s || n == 0 || n > 16) {
        return 0;
    }
    for (size_t i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') {
            return 0;
        }
    }
    return 1;
}

static void wr_append_marker(fz_context* ctx, fz_buffer* out, int n) {
    int cp = 0;
    if (n >= 1 && n <= 20) {
        cp = 0x2460 + n - 1;
    } else if (n >= 21 && n <= 35) {
        cp = 0x3251 + n - 21;
    } else if (n >= 36 && n <= 50) {
        cp = 0x32B1 + n - 36;
    }
    if (cp) {
        fz_append_rune(ctx, out, cp);
    } else {
        fz_append_printf(ctx, out, "%d", n);
    }
}

/* WeRead marks a footnote with an empty span. The book CSS paints that span
   with background-image, which MuPDF does not draw, so the marker vanishes.
   Turn each empty span into a visible noteref whose fragment matches the
   note index collected from data-wr-footernote. */
static fz_buffer* epub_rewrite_weread_notes(fz_context* ctx, fz_buffer* buf) {
    unsigned char* data = NULL;
    size_t len = fz_buffer_storage(ctx, buf, &data);
    const char* s = (const char*)data;
    const char* end = s + len;
    if (!s || len < 24 || !wr_find_ci(s, end, "reader_footer_note", 18)) {
        return buf;
    }

    fz_buffer* out = NULL;
    fz_var(out);
    fz_try(ctx) {
        out = fz_new_buffer(ctx, len + 256);
        const char* p = s;
        int note_no = 0;
        int changed = 0;
        while (p < end) {
            const char* lt = p;
            while (lt < end && *lt != '<') {
                lt++;
            }
            if (lt > p) {
                fz_append_data(ctx, out, p, (size_t)(lt - p));
            }
            if (lt >= end) {
                break;
            }
            int is_span = lt + 5 <= end && wr_ascii_eq_ci(lt + 1, "span", 4) &&
                          (wr_is_space(lt[5]) || lt[5] == '>' || lt[5] == '/');
            if (!is_span) {
                fz_append_byte(ctx, out, '<');
                p = lt + 1;
                continue;
            }
            const char* tag_end = wr_find_tag_end(lt + 5, end);
            if (!tag_end) {
                fz_append_data(ctx, out, lt, (size_t)(end - lt));
                break;
            }
            const char* cls = NULL;
            const char* note = NULL;
            const char* co = NULL;
            size_t cls_len = 0, note_len = 0, co_len = 0;
            int self_close = tag_end > lt && tag_end[-1] == '/';
            if (wr_attr_value(lt + 5, tag_end, "class", &cls, &cls_len) && wr_class_has_footer_note(cls, cls_len) &&
                wr_attr_value(lt + 5, tag_end, "data-wr-footernote", &note, &note_len) && note_len > 0 &&
                wr_attr_value(lt + 5, tag_end, "data-wr-co", &co, &co_len) && wr_all_digits(co, co_len)) {
                const char* after = tag_end + 1;
                const char* close = after;
                int empty = self_close;
                if (!self_close) {
                    while (close < end && wr_is_space(*close)) {
                        close++;
                    }
                    if (close + 7 <= end && wr_ascii_eq_ci(close, "</span>", 7)) {
                        empty = 1;
                        after = close + 7;
                    }
                }
                if (empty) {
                    note_no++;
                    changed = 1;
                    fz_append_string(ctx, out, "<a class=\"noteref wr-footnote\" id=\"wrfn-");
                    fz_append_data(ctx, out, co, co_len);
                    fz_append_string(ctx, out, "\" href=\"#wrfn-");
                    fz_append_data(ctx, out, co, co_len);
                    fz_append_string(ctx, out, "\" title=\"");
                    fz_append_data(ctx, out, note, note_len);
                    fz_append_string(ctx, out, "\"><sup>");
                    wr_append_marker(ctx, out, note_no);
                    fz_append_string(ctx, out, "</sup></a>");
                    p = after;
                    continue;
                }
            }
            fz_append_data(ctx, out, lt, (size_t)(tag_end + 1 - lt));
            p = tag_end + 1;
        }
        if (!changed) {
            fz_drop_buffer(ctx, out);
            out = NULL;
        }
    }
    fz_catch(ctx) {
        fz_drop_buffer(ctx, out);
        fz_rethrow(ctx);
    }
    if (!out) {
        return buf;
    }
    fz_drop_buffer(ctx, buf);
    return out;
}

static int wr_class_has_token(const char* val, size_t len, const char* token) {
    size_t token_len = strlen(token);
    const char* end = val + len;
    const char* p = val;
    while (p < end) {
        while (p < end && wr_is_space(*p)) {
            p++;
        }
        const char* s = p;
        while (p < end && !wr_is_space(*p)) {
            p++;
        }
        if ((size_t)(p - s) == token_len && wr_ascii_eq_ci(s, token, token_len)) {
            return 1;
        }
    }
    return 0;
}

static const char* wr_tag_open_before(const char* s, const char* p) {
    while (p > s && wr_is_space(p[-1])) {
        p--;
    }
    if (p <= s || p[-1] != '>') {
        return NULL;
    }
    p--;
    while (p > s && *p != '<') {
        p--;
    }
    return *p == '<' ? p : NULL;
}

/* Calibre/Sigil books often mark a note with a gray "注" bitmap and leave the
   note body in an <aside> that MuPDF then paints as a paragraph. Replace the
   bitmap with a tight superscript number, and mark the aside so CSS can hide
   it. The original href stays, so the existing note preview still opens. */
static fz_buffer* epub_rewrite_image_footnotes(fz_context* ctx, fz_buffer* buf) {
    unsigned char* data = NULL;
    size_t len = fz_buffer_storage(ctx, buf, &data);
    const char* s = (const char*)data;
    const char* end = s + len;
    if (!s || len < 24 || (!wr_find_ci(s, end, "epub-footnote", 13) && !wr_find_ci(s, end, "epub:type=\"footnote\"", 20) &&
                           !wr_find_ci(s, end, "epub:type='footnote'", 20))) {
        return buf;
    }

    fz_buffer* out = NULL;
    fz_var(out);
    fz_try(ctx) {
        out = fz_new_buffer(ctx, len + 256);
        const char* p = s;
        int note_no = 0;
        int changed = 0;
        while (p < end) {
            const char* lt = p;
            while (lt < end && *lt != '<') {
                lt++;
            }
            if (lt > p) {
                fz_append_data(ctx, out, p, (size_t)(lt - p));
            }
            if (lt >= end) {
                break;
            }
            const char* tag_end = wr_find_tag_end(lt + 1, end);
            if (!tag_end) {
                fz_append_data(ctx, out, lt, (size_t)(end - lt));
                break;
            }
            int is_aside = lt + 6 <= end && wr_ascii_eq_ci(lt + 1, "aside", 5) &&
                           (wr_is_space(lt[6]) || lt[6] == '>' || lt[6] == '/');
            if (is_aside) {
                const char* typ = NULL;
                size_t typ_len = 0;
                if (wr_attr_value(lt + 6, tag_end, "epub:type", &typ, &typ_len) && wr_class_has_token(typ, typ_len, "footnote")) {
                    fz_append_string(ctx, out, "<aside class=\"sumatra-fn-body\" ");
                    fz_append_data(ctx, out, lt + 6, (size_t)(tag_end + 1 - (lt + 6)));
                    changed = 1;
                    p = tag_end + 1;
                    continue;
                }
            }
            int is_img = lt + 4 <= end && wr_ascii_eq_ci(lt + 1, "img", 3) &&
                         (wr_is_space(lt[4]) || lt[4] == '>' || lt[4] == '/');
            if (is_img) {
                const char* cls = NULL;
                size_t cls_len = 0;
                if (wr_attr_value(lt + 4, tag_end, "class", &cls, &cls_len) &&
                    (wr_class_has_token(cls, cls_len, "epub-footnote") || wr_class_has_token(cls, cls_len, "epub-footnote1"))) {
                    const char* a_lt = wr_tag_open_before(s, lt);
                    const char* a_end = a_lt ? wr_find_tag_end(a_lt + 1, end) : NULL;
                    const char* href = NULL;
                    size_t href_len = 0;
                    if (a_lt && a_end && a_end < lt && wr_ascii_eq_ci(a_lt + 1, "a", 1) &&
                        (wr_is_space(a_lt[2]) || a_lt[2] == '>') &&
                        wr_attr_value(a_lt + 2, a_end, "href", &href, &href_len) && href_len > 0 && href_len < 200) {
                        const char* after = tag_end + 1;
                        while (after < end && wr_is_space(*after)) {
                            after++;
                        }
                        if (after + 4 <= end && wr_ascii_eq_ci(after, "</a>", 4)) {
                            const char* sup_lt = wr_tag_open_before(s, a_lt);
                            int wrapped = sup_lt && wr_ascii_eq_ci(sup_lt + 1, "sup", 3) &&
                                          (wr_is_space(sup_lt[4]) || sup_lt[4] == '>');
                            after += 4;
                            if (wrapped) {
                                const char* close = after;
                                while (close < end && wr_is_space(*close)) {
                                    close++;
                                }
                                if (close + 6 <= end && wr_ascii_eq_ci(close, "</sup>", 6)) {
                                    after = close + 6;
                                } else {
                                    wrapped = 0;
                                }
                            }
                            /* Drop the bytes already copied for <sup> and <a>. */
                            size_t drop = (size_t)(lt - (wrapped ? sup_lt : a_lt));
                            if (out->len >= drop) {
                                out->len -= drop;
                            }
                            note_no++;
                            changed = 1;
                            fz_append_string(ctx, out, "<a class=\"noteref wr-footnote\" href=\"");
                            fz_append_data(ctx, out, href, href_len);
                            fz_append_string(ctx, out, "\"><sup>");
                            wr_append_marker(ctx, out, note_no);
                            fz_append_string(ctx, out, "</sup></a>");
                            p = after;
                            continue;
                        }
                    }
                }
            }
            fz_append_data(ctx, out, lt, (size_t)(tag_end + 1 - lt));
            p = tag_end + 1;
        }
        if (!changed) {
            fz_drop_buffer(ctx, out);
            out = NULL;
        }
    }
    fz_catch(ctx) {
        fz_drop_buffer(ctx, out);
        fz_rethrow(ctx);
    }
    if (!out) {
        return buf;
    }
    fz_drop_buffer(ctx, buf);
    return out;
}

static fz_html* epub_parse_chapter_colors(fz_context* ctx, epub_document* doc, epub_chapter* ch) {
    fz_archive* zip = doc->zip;
    fz_buffer* buf;
    char base_uri[2048];
    fz_html* html;

    fz_dirname(base_uri, ch->path, sizeof base_uri);

    buf = fz_try_read_archive_entry(ctx, zip, ch->path);
    if (!buf)
        buf = fz_new_buffer_from_printf(ctx, "<html><body><p><i>ERROR: cannot find chapter %<</i></p></body></html>",
                                        ch->path);
    fz_var(buf);
    fz_try(ctx) {
        buf = epub_rewrite_weread_notes(ctx, buf);
        buf = epub_rewrite_image_footnotes(ctx, buf);
        html = fz_parse_html(ctx, doc->set, zip, base_uri, buf, doc->super.user_css, 1, 1, FZ_HTML_FLAVOR_DEFAULT,
                             doc->super.publisher_css);
    }
    fz_always(ctx) fz_drop_buffer(ctx, buf);
    fz_catch(ctx) fz_rethrow(ctx);

    return html;
}

static fz_html* epub_parse_chapter(fz_context* ctx, epub_document* doc, epub_chapter* ch) {
    fz_html* html = fz_find_html(ctx, doc, ch->number);
    fz_html* colors = NULL;
    fz_var(html);
    fz_var(colors);
    if (html && ch->style_epoch == doc->style_epoch) return html;
    fz_try(ctx) {
        colors = epub_parse_chapter_colors(ctx, doc, ch);
        if (html && ch->style_epoch >= doc->geometry_style_epoch && fz_recolor_html(ctx, html, colors)) {
            if (getenv("SUMATRA_EPUB_THEME_BENCH"))
                fz_warn(ctx, "EPUB palette: retained chapter %d layout", ch->number);
            /* Preserve the old tree, glyph positions, page runs and layout dimensions. */
            fz_drop_html(ctx, colors);
            colors = NULL;
        } else {
            if (html && getenv("SUMATRA_EPUB_THEME_BENCH"))
                fz_warn(ctx, "EPUB palette: rebuilt chapter %d layout", ch->number);
            fz_drop_html(ctx, html);
            html = NULL;
            fz_purge_stored_html_chapter(ctx, doc, ch->number);
            html = fz_store_html(ctx, colors, doc, ch->number);
            colors = NULL;
        }
        ch->style_epoch = doc->style_epoch;
    }
    fz_catch(ctx) {
        fz_drop_html(ctx, colors);
        fz_drop_html(ctx, html);
        fz_rethrow(ctx);
    }
    return html;
}

static fz_html *
epub_get_laid_out_html(fz_context *ctx, epub_document *doc, epub_chapter *ch)
{
	fz_html *html = epub_parse_chapter(ctx, doc, ch);
	fz_try(ctx)
	{
		fz_layout_html(ctx, html, doc->super.layout_w, doc->super.layout_h, doc->super.layout_em);
		accelerate_chapter(ctx, doc, ch, html);
	}
	fz_catch(ctx)
	{
		fz_drop_html(ctx, html);
		fz_rethrow(ctx);
	}

	fz_drop_html(ctx, doc->most_recent_html);
	doc->most_recent_html = fz_keep_html(ctx, html);

	return html;
}

static fz_rect
epub_bound_page(fz_context *ctx, fz_page *page_, fz_box_type box)
{
	epub_document *doc = (epub_document*)page_->doc;
	epub_page *page = (epub_page*)page_;
	epub_chapter *ch = page->ch;
	fz_rect bbox;
	fz_html *html = epub_get_laid_out_html(ctx, doc, ch);

	bbox.x0 = 0;
	bbox.y0 = 0;
	bbox.x1 = html->page_w + html->page_margin[L] + html->page_margin[R];
	bbox.y1 = html->page_h + html->page_margin[T] + html->page_margin[B];
	fz_drop_html(ctx, html);
	return bbox;
}

static void
epub_run_page(fz_context *ctx, fz_page *page_, fz_device *dev, fz_matrix ctm, fz_cookie *cookie)
{
	epub_page *page = (epub_page*)page_;

	fz_draw_html(ctx, dev, ctm, page->html, page->number);
}

static fz_link *
epub_load_links(fz_context *ctx, fz_page *page_)
{
	epub_page *page = (epub_page*)page_;
	epub_chapter *ch = page->ch;

	return fz_load_html_links(ctx, page->html, page->number, ch->path);
}

static fz_bookmark
epub_make_bookmark(fz_context *ctx, fz_document *doc_, fz_location loc)
{
	epub_document *doc = (epub_document*)doc_;
	epub_chapter *ch;
	fz_html *html;
	fz_bookmark mark;

	if (loc.chapter >= 0 && loc.chapter < doc->spine_len)
	{
		ch = doc->spine[loc.chapter];
		html = epub_get_laid_out_html(ctx, doc, ch);
		mark = fz_make_html_bookmark(ctx, html, loc.page);
		fz_drop_html(ctx, html);
		return mark;
	}

	return 0;
}

static fz_location
epub_lookup_bookmark(fz_context *ctx, fz_document *doc_, fz_bookmark mark)
{
	epub_document *doc = (epub_document*)doc_;
	epub_chapter *ch;
	fz_html *html;
	int i, p;

	for (i = 0; i < doc->spine_len; ++i)
	{
		ch = doc->spine[i];
		html = epub_get_laid_out_html(ctx, doc, ch);
		p = fz_lookup_html_bookmark(ctx, html, mark);
		fz_drop_html(ctx, html);
		if (p != -1)
			return fz_make_location(i, p);
	}
	return fz_make_location(-1, -1);
}

static fz_page *
epub_load_page(fz_context *ctx, fz_document *doc_, int chapter, int number)
{
	epub_document *doc = (epub_document*)doc_;
	epub_chapter *ch;
	epub_page *page;

	if (chapter < 0 || chapter >= doc->spine_len)
		fz_throw(ctx, FZ_ERROR_ARGUMENT, "invalid chapter number: %d", chapter);
	if (number < 0)
		fz_throw(ctx, FZ_ERROR_ARGUMENT, "invalid page number: %d", number);

	ch = doc->spine[chapter];

	page = fz_new_derived_page(ctx, epub_page, doc_);
	fz_try(ctx)
	{
		page->super.bound_page = epub_bound_page;
		page->super.run_page_contents = epub_run_page;
		page->super.load_links = epub_load_links;
		page->super.drop_page = epub_drop_page;
		page->ch = ch;
		page->number = number;
		page->html = epub_get_laid_out_html(ctx, doc, ch);
	}
	fz_catch(ctx)
	{
		fz_drop_page(ctx, &page->super);
		fz_rethrow(ctx);
	}

	return (fz_page*)page;
}

static void
epub_page_label(fz_context *ctx, fz_document *doc_, int chapter, int number, char *buf, size_t size)
{
	fz_snprintf(buf, size, "ch. %d, p. %d", chapter+1, number+1);
}

static void
epub_drop_accelerator(fz_context *ctx, epub_accelerator *acc)
{
	if (acc == NULL)
		return;

	fz_free(ctx, acc->pages_in_chapter);
	fz_free(ctx, acc);
}

static void
epub_drop_document(fz_context *ctx, fz_document *doc_)
{
	epub_document *doc = (epub_document*)doc_;
	epub_chapter *ch;
	int i;
	for (i = 0; i < doc->spine_len; ++i)
	{
		ch = doc->spine[i];
		fz_free(ctx, ch->path);
		fz_free(ctx, ch);
	}
	fz_free(ctx, doc->spine);
	epub_drop_accelerator(ctx, doc->accel);
	fz_drop_archive(ctx, doc->zip);
	fz_drop_html_font_set(ctx, doc->set);
	fz_drop_outline(ctx, doc->outline);
	fz_free(ctx, doc->dc_title);
	fz_free(ctx, doc->dc_creator);
	fz_drop_html(ctx, doc->most_recent_html);
	fz_purge_stored_html(ctx, doc);
}

static const char *
rel_path_from_idref(fz_xml *manifest, const char *idref)
{
	fz_xml *item;
	if (!idref)
		return NULL;
	item = fz_xml_find_down(manifest, "item");
	while (item)
	{
		const char *id = fz_xml_att(item, "id");
		if (id && !strcmp(id, idref))
			return fz_xml_att(item, "href");
		item = fz_xml_find_next(item, "item");
	}
	return NULL;
}

static const char *
path_from_idref(char *path, fz_xml *manifest, const char *base_uri, const char *idref, int n)
{
	const char *rel_path = rel_path_from_idref(manifest, idref);
	if (!rel_path)
	{
		path[0] = 0;
		return NULL;
	}
	fz_strlcpy(path, base_uri, n);
	fz_strlcat(path, "/", n);
	fz_strlcat(path, rel_path, n);
	return fz_cleanname(fz_urldecode(path));
}

/* properties is a space-separated token list (EPUB 3.3: "nav scripted", "nav svg", ...) */
static int
has_property_token(const char *list, const char *prop)
{
	size_t n = strlen(prop);
	const char *p = list;
	while (p && *p)
	{
		const char *start;
		while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
			p++;
		start = p;
		while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r')
			p++;
		if ((size_t)(p - start) == n && !memcmp(start, prop, n))
			return 1;
	}
	return 0;
}

static const char *
rel_path_from_prop(fz_xml *manifest, const char *prop)
{
	fz_xml *item;
	if (!prop)
		return NULL;
	item = fz_xml_find_down(manifest, "item");
	while (item)
	{
		const char *id = fz_xml_att(item, "properties");
		if (id && has_property_token(id, prop))
			return fz_xml_att(item, "href");
		item = fz_xml_find_next(item, "item");
	}
	return NULL;
}

static const char *
path_from_prop(char *path, fz_xml *manifest, const char *base_uri, const char *prop, int n)
{
	const char *rel_path = rel_path_from_prop(manifest, prop);
	if (!rel_path)
	{
		path[0] = 0;
		return NULL;
	}
	fz_strlcpy(path, base_uri, n);
	fz_strlcat(path, "/", n);
	fz_strlcat(path, rel_path, n);
	return fz_cleanname(fz_urldecode(path));
}

static fz_outline *
epub_parse_ncx_imp(fz_context *ctx, epub_document *doc, fz_xml *node, char *base_uri)
{
	char path[2048];
	fz_outline *outline, *head, **tailp;

	head = NULL;
	tailp = &head;

	node = fz_xml_find_down(node, "navPoint");
	while (node)
	{
		char *text = fz_xml_text(fz_xml_down(fz_xml_find_down(fz_xml_find_down(node, "navLabel"), "text")));
		char *content = fz_xml_att(fz_xml_find_down(node, "content"), "src");
		if (text && content)
		{
			fz_strlcpy(path, base_uri, sizeof path);
			fz_strlcat(path, "/", sizeof path);
			fz_strlcat(path, content, sizeof path);
			fz_urldecode(path);
			fz_cleanname(path);

			fz_try(ctx)
			{
				*tailp = outline = fz_new_outline(ctx);
				tailp = &(*tailp)->next;
				outline->title = Memento_label(fz_strdup(ctx, text), "outline_title");
				outline->uri = Memento_label(fz_strdup(ctx, path), "outline_uri");
				outline->page = fz_make_location(-1, -1);
				outline->down = epub_parse_ncx_imp(ctx, doc, node, base_uri);
				outline->is_open = 1;
			}
			fz_catch(ctx)
			{
				fz_drop_outline(ctx, head);
				fz_rethrow(ctx);
			}
		}
		node = fz_xml_find_next(node, "navPoint");
	}

	return head;
}

static void
epub_parse_ncx(fz_context *ctx, epub_document *doc, const char *path)
{
	fz_archive *zip = doc->zip;
	fz_buffer *buf = NULL;
	fz_xml_doc *ncx = NULL;
	char base_uri[2048];

	fz_var(buf);
	fz_var(ncx);

	fz_try(ctx)
	{
		fz_dirname(base_uri, path, sizeof base_uri);
		buf = fz_read_archive_entry(ctx, zip, path);
		ncx = fz_parse_xml(ctx, buf, 0);
		doc->outline = epub_parse_ncx_imp(ctx, doc, fz_xml_find_down(fz_xml_root(ncx), "navMap"), base_uri);
	}
	fz_always(ctx)
	{
		fz_drop_buffer(ctx, buf);
		fz_drop_xml(ctx, ncx);
	}
	fz_catch(ctx)
		fz_rethrow(ctx);
}

static fz_outline *
epub_parse_nav_imp(fz_context *ctx, epub_document *doc, fz_xml *ol, char *base_uri)
{
	/* see https://www.w3.org/TR/epub-33/#sec-nav

		<nav epub:type="toc">
			<h1> ... </h1>
			<ol>
				<li>
					<a> or <span> -- label
					<ol> -- optional
						... recursive
					</ol>
				</li> -- repeat
			</ol>
		</nav>

	*/

	char path[2048];
	fz_outline *outline, *head, **tailp;
	fz_xml *li, *li_a, *li_ol;

	head = NULL;
	tailp = &head;

	fz_try(ctx)
	{
		li = fz_xml_find_down(ol, "li");
		while (li)
		{
			li_a = fz_xml_down(li);
			li_ol = fz_xml_next(li_a);

			*tailp = outline = fz_new_outline(ctx);
			tailp = &(*tailp)->next;

			outline->is_open = 1;
			outline->page = fz_make_location(-1, -1);

			if (fz_xml_is_tag(li_a, "a"))
			{
				char *href = fz_xml_att(li_a, "href");
				if (href)
				{
					fz_strlcpy(path, base_uri, sizeof path);
					fz_strlcat(path, "/", sizeof path);
					fz_strlcat(path, href, sizeof path);
					fz_urldecode(path);
					fz_cleanname(path);
					outline->uri = fz_strdup(ctx, path);
				}
			}

			outline->title = fz_new_text_from_xml(ctx, li_a);

			if (fz_xml_is_tag(li_ol, "ol"))
				outline->down = epub_parse_nav_imp(ctx, doc, li_ol, base_uri);

			li = fz_xml_find_next(li, "li");
		}
	}
	fz_catch(ctx)
	{
		fz_drop_outline(ctx, head);
		fz_rethrow(ctx);
	}

	return head;
}
static void
epub_parse_nav(fz_context *ctx, epub_document *doc, const char *path)
{
	fz_archive *zip = doc->zip;
	fz_buffer *buf = NULL;
	fz_xml_doc *nav_doc = NULL;
	fz_xml *nav;
	char base_uri[2048];

	fz_var(buf);
	fz_var(nav_doc);

	fz_try(ctx)
	{
		fz_dirname(base_uri, path, sizeof base_uri);
		buf = fz_read_archive_entry(ctx, zip, path);
		nav_doc = fz_parse_xml(ctx, buf, 0);
		nav = fz_xml_find_dfs(fz_xml_root(nav_doc), "nav", "epub:type", "toc");
		if (nav)
			doc->outline = epub_parse_nav_imp(ctx, doc, fz_xml_find_down(nav, "ol"), base_uri);
	}
	fz_always(ctx)
	{
		fz_drop_buffer(ctx, buf);
		fz_drop_xml(ctx, nav_doc);
	}
	fz_catch(ctx)
		fz_rethrow(ctx);
}

static char *
find_metadata(fz_context *ctx, fz_xml *metadata, char *key)
{
	char *text = fz_xml_text(fz_xml_down(fz_xml_find_down(metadata, key)));
	if (text)
		return fz_strdup(ctx, text);
	return NULL;
}

static fz_buffer *
read_container_and_prefix(fz_context *ctx, fz_archive *zip, char *prefix, size_t prefix_len)
{
	int n = fz_count_archive_entries(ctx, zip);
	int i;

	prefix[0] = 0;

	/* First off, look for the container.xml at the top level. */
	for (i = 0; i < n; i++)
	{
		const char *p = fz_list_archive_entry(ctx, zip, i);

		if (!strcmp(p, "META-INF/container.xml"))
			return fz_read_archive_entry(ctx, zip, "META-INF/container.xml");
	}

	/* If that failed, look for the first such file in a subdirectory. */
	for (i = 0; i < n; i++)
	{
		const char *p = fz_list_archive_entry(ctx, zip, i);
		size_t z = strlen(p);
		size_t z0 = sizeof("META-INF/container.xml")-1;

		if (z < z0)
			continue;
		if (!strcmp(p + z - z0, "META-INF/container.xml"))
		{
			if (z - z0 >= prefix_len)
			{
				fz_warn(ctx, "Ignoring %s as path too long.", p);
				continue;
			}
			memcpy(prefix, p, z-z0);
			prefix[z-z0] = 0;
			return fz_read_archive_entry(ctx, zip, p);
		}
	}

	return fz_read_archive_entry(ctx, zip, "META-INF/container.xml");
}

static void
epub_parse_header(fz_context *ctx, epub_document *doc)
{
	fz_archive *zip = doc->zip;
	fz_buffer *buf = NULL;
	fz_xml_doc *encryption_xml = NULL;
	fz_xml_doc *container_xml = NULL;
	fz_xml_doc *content_opf = NULL;
	fz_xml *container, *rootfiles, *rootfile;
	fz_xml *package, *manifest, *spine, *itemref, *metadata;
	char base_uri[2048];
	const char *full_path;
	const char *version;
	char ncx[2048], s[2048];
	char *prefixed_full_path = NULL;
	size_t prefix_len;
	int i;

	fz_var(buf);
	fz_var(encryption_xml);
	fz_var(container_xml);
	fz_var(content_opf);
	fz_var(prefixed_full_path);

	fz_try(ctx)
	{
		/* parse META-INF/encryption.xml to figure out which entries are encrypted */

		/* parse META-INF/container.xml to find OPF */
		/* Reuse base_uri to read the prefix. */
		buf = read_container_and_prefix(ctx, zip, base_uri, sizeof(base_uri));
		container_xml = fz_parse_xml(ctx, buf, 0);
		fz_drop_buffer(ctx, buf);
		buf = NULL;

		/* Some epub files can be prefixed by a directory name. This (normally
		 * empty!) will be in base_uri. */
		prefix_len = strlen(base_uri);
		{
			/* Further abuse base_uri to hold a temporary name. */
			const size_t z0 = sizeof("META-INF/encryption.xml")-1;
			if (sizeof(base_uri) <= prefix_len + z0)
				fz_throw(ctx, FZ_ERROR_FORMAT, "Prefix too long in epub");
			strcpy(base_uri + prefix_len, "META-INF/encryption.xml");
			if (fz_has_archive_entry(ctx, zip, base_uri))
			{
				fz_warn(ctx, "EPUB may be locked by DRM");

				buf = fz_read_archive_entry(ctx, zip, base_uri);
				encryption_xml = fz_parse_xml(ctx, buf, 0);
				fz_drop_buffer(ctx, buf);
				buf = NULL;

				epub_parse_encryption(ctx, doc, fz_xml_find(fz_xml_root(encryption_xml), "encryption"));
				zip = doc->zip;
			}
		}

		container = fz_xml_find(fz_xml_root(container_xml), "container");
		rootfiles = fz_xml_find_down(container, "rootfiles");
		rootfile = fz_xml_find_down(rootfiles, "rootfile");
		full_path = fz_xml_att(rootfile, "full-path");
		if (!full_path)
			fz_throw(ctx, FZ_ERROR_FORMAT, "cannot find root file in EPUB");

		fz_dirname(base_uri+prefix_len, full_path, sizeof(base_uri) - prefix_len);

		prefixed_full_path = fz_malloc(ctx, strlen(full_path) + prefix_len + 1);
		memcpy(prefixed_full_path, base_uri, prefix_len);
		strcpy(prefixed_full_path + prefix_len, full_path);

		/* parse OPF to find NCX and spine */

		buf = fz_read_archive_entry(ctx, zip, prefixed_full_path);
		content_opf = fz_parse_xml(ctx, buf, 0);
		fz_drop_buffer(ctx, buf);
		buf = NULL;

		package = fz_xml_find(fz_xml_root(content_opf), "package");
		version = fz_xml_att(package, "version");
		if (!version || (strncmp(version, "2.", 2) && strncmp(version, "3.", 2)))
			fz_warn(ctx, "unknown epub version: %s", version ? version : "<none>");

		metadata = fz_xml_find_down(package, "metadata");
		if (metadata)
		{
			doc->dc_title = Memento_label(find_metadata(ctx, metadata, "title"), "epub_title");
			doc->dc_creator = Memento_label(find_metadata(ctx, metadata, "creator"), "epub_creator");
		}

		manifest = fz_xml_find_down(package, "manifest");
		spine = fz_xml_find_down(package, "spine");

		if (path_from_idref(ncx, manifest, base_uri, fz_xml_att(spine, "toc"), sizeof ncx))
		{
			epub_parse_ncx(ctx, doc, ncx);
		}
		else if (path_from_prop(ncx, manifest, base_uri, "nav", sizeof(ncx)))
		{
			epub_parse_nav(ctx, doc, ncx);
		}

		// count number of chapters
		itemref = fz_xml_find_down(spine, "itemref");
		i = 0;
		while (itemref)
		{
			if (path_from_idref(s, manifest, base_uri, fz_xml_att(itemref, "idref"), sizeof s))
				++i;
			itemref = fz_xml_find_next(itemref, "itemref");
		}
		doc->spine_len = i;

		// load chapters
		doc->spine = fz_malloc_array(ctx, doc->spine_len, epub_chapter*);
		itemref = fz_xml_find_down(spine, "itemref");
		i = 0;
		while (itemref)
		{
			if (path_from_idref(s, manifest, base_uri, fz_xml_att(itemref, "idref"), sizeof s))
			{
				fz_try(ctx)
				{
					doc->spine[i] = epub_load_chapter(ctx, doc, s, i);
					i++;
				}
				fz_catch(ctx)
				{
					fz_rethrow_if(ctx, FZ_ERROR_TRYLATER);
					fz_rethrow_if(ctx, FZ_ERROR_SYSTEM);
					fz_report_error(ctx);
					fz_warn(ctx, "ignoring chapter %s", s);
				}
			}
			itemref = fz_xml_find_next(itemref, "itemref");
		}
		doc->spine_len = i;
	}
	fz_always(ctx)
	{
		fz_drop_xml(ctx, content_opf);
		fz_drop_xml(ctx, container_xml);
		fz_drop_xml(ctx, encryption_xml);
		fz_drop_buffer(ctx, buf);
		fz_free(ctx, prefixed_full_path);
	}
	fz_catch(ctx)
		fz_rethrow(ctx);
}

static fz_outline *
epub_load_outline(fz_context *ctx, fz_document *doc_)
{
	epub_document *doc = (epub_document*)doc_;
	return fz_keep_outline(ctx, doc->outline);
}

static int
epub_lookup_metadata(fz_context *ctx, fz_document *doc_, const char *key, char *buf, size_t size)
{
	epub_document *doc = (epub_document*)doc_;
	if (!strcmp(key, FZ_META_FORMAT))
		return 1 + (int)fz_strlcpy(buf, "EPUB", size);
	if (!strcmp(key, FZ_META_INFO_TITLE) && doc->dc_title)
		return 1 + (int)fz_strlcpy(buf, doc->dc_title, size);
	if (!strcmp(key, FZ_META_INFO_AUTHOR) && doc->dc_creator)
		return 1 + (int)fz_strlcpy(buf, doc->dc_creator, size);
	return -1;
}

static void
epub_output_accelerator(fz_context *ctx, fz_document *doc_, fz_output *out)
{
	epub_document *doc = (epub_document*)doc_;
	int i;

	fz_try(ctx)
	{
		if (doc->accel == NULL)
			fz_throw(ctx, FZ_ERROR_ARGUMENT, "No accelerator data to write");

		fz_write_int32_le(ctx, out, MAGIC_ACCELERATOR);
		fz_write_int32_le(ctx, out, MAGIC_ACCEL_EPUB);
		fz_write_int32_le(ctx, out, ACCEL_VERSION);
		fz_write_float_le(ctx, out, doc->accel->layout_w);
		fz_write_float_le(ctx, out, doc->accel->layout_h);
		fz_write_float_le(ctx, out, doc->accel->layout_em);
		fz_write_uint32_le(ctx, out, doc->accel->user_css_sum);
		fz_write_int32_le(ctx, out, doc->accel->publisher_css);
		fz_write_int32_le(ctx, out, doc->accel->num_chapters);
		for (i = 0; i < doc->accel->num_chapters; i++)
			fz_write_int32_le(ctx, out, doc->accel->pages_in_chapter[i]);

		fz_close_output(ctx, out);
	}
	fz_always(ctx)
		fz_drop_output(ctx, out);
	fz_catch(ctx)
		fz_rethrow(ctx);
}

/* Takes ownership of zip. Will always eventually drop it.
 * Never takes ownership of accel. */
static fz_document *
epub_init(fz_context *ctx, fz_archive *zip, fz_stream *accel)
{
	epub_document *doc = NULL;

	fz_var(doc);
	fz_var(zip);

	fz_try(ctx)
	{
		doc = fz_new_derived_document(ctx, epub_document);
		doc->zip = zip;
		zip = NULL;

		doc->super.drop_document = epub_drop_document;
		doc->super.style = epub_style;
		doc->super.layout = epub_layout;
		doc->super.load_outline = epub_load_outline;
		doc->super.resolve_link_dest = epub_resolve_link;
		doc->super.make_bookmark = epub_make_bookmark;
		doc->super.lookup_bookmark = epub_lookup_bookmark;
		doc->super.count_chapters = epub_count_chapters;
		doc->super.count_pages = epub_count_pages;
		doc->super.load_page = epub_load_page;
		doc->super.page_label = epub_page_label;
		doc->super.lookup_metadata = epub_lookup_metadata;
		doc->super.output_accelerator = epub_output_accelerator;
		doc->super.is_reflowable = 1;

		doc->set = fz_new_html_font_set(ctx);
		doc->set->prefer_regular_cjk_sans = 1;
		epub_load_accelerator(ctx, doc, accel);
		epub_parse_header(ctx, doc);
	}
	fz_catch(ctx)
	{
		fz_drop_archive(ctx, zip);
		fz_drop_document(ctx, &doc->super);
		fz_rethrow(ctx);
	}

	return (fz_document*)doc;
}

static fz_document *
epub_open_document(fz_context *ctx, const fz_document_handler *handler, fz_stream *file, fz_stream *accel, fz_archive *dir, void *state)
{
	fz_stream *file2 = NULL;
	fz_document *doc;
	fz_archive *zip = NULL;

	if (file == NULL)
	{
		/* Directory case: file == NULL and dir == the directory. */
		if (fz_has_archive_entry(ctx, dir, "META-INF/container.xml"))
			file2 = file = fz_open_archive_entry(ctx, dir, "META-INF/container.xml");
		else
			file2 = file = fz_open_archive_entry(ctx, dir, "META-INF\\container.xml");
		if (file == NULL)
			fz_throw(ctx, FZ_ERROR_FORMAT, "Not an epub file");
		zip = fz_keep_archive(ctx, dir);
	}
	else
	{
		/* File case: file != NULL and dir can be ignored. */
		zip = fz_open_archive_with_stream(ctx, file);
	}

	fz_try(ctx)
		doc = epub_init(ctx, zip, accel);
	fz_always(ctx)
		fz_drop_stream(ctx, file2);
	fz_catch(ctx)
		fz_rethrow(ctx);

	return doc;
}

static int
epub_recognize(fz_context *doc, const fz_document_handler *handler, const char *magic)
{
	if (strstr(magic, "META-INF/container.xml") || strstr(magic, "META-INF\\container.xml"))
		return 200;
	return 0;
}

static int
epub_recognize_content(fz_context *ctx, const fz_document_handler *handler, fz_stream *stream, fz_archive *dir, void **state, fz_document_recognize_state_free_fn **free_state)
{
	fz_archive *arch = NULL;
	int ret = 0;

	fz_var(arch);
	fz_var(ret);

	if (state)
		*state = NULL;
	if (free_state)
		*free_state = NULL;

	fz_try(ctx)
	{
		if (stream == NULL)
			arch = fz_keep_archive(ctx, dir);
		else
		{
			arch = fz_try_open_archive_with_stream(ctx, stream);
			if (arch == NULL)
				break;
		}

		if (fz_has_archive_entry(ctx, arch, "META-INF/container.xml") ||
			fz_has_archive_entry(ctx, arch, "META-INF\\container.xml"))
			ret = 74; /* One less than the 75 that HWPX files are detected as. */
	}
	fz_always(ctx)
		fz_drop_archive(ctx, arch);
	fz_catch(ctx)
		fz_rethrow(ctx);

	return ret;
}

/* SumatraPDF Plus: drop the EPUB HTML font set so a reader font-family change
 * reloads fonts. Adapted for MuPDF 1.28 per-document layout/CSS fields. */
void
fz_reset_epub_html_font_set(fz_context *ctx, fz_document *doc_)
{
	epub_document *doc;
	char format[16];

	if (!ctx || !doc_)
		return;
	if (!doc_->lookup_metadata || !doc_->lookup_metadata(ctx, doc_, FZ_META_FORMAT, format, sizeof format))
		return;
	if (strcmp(format, "EPUB") != 0)
		return;

	doc = (epub_document *)doc_;
	fz_purge_stored_html(ctx, doc_);
	fz_drop_html(ctx, doc->most_recent_html);
	doc->most_recent_html = NULL;
	if (doc->accel)
		invalidate_accelerator(ctx, doc->accel);
	doc->super.layout_w = 0;
	doc->super.layout_h = 0;
	doc->super.layout_em = 0;
	fz_drop_html_font_set(ctx, doc->set);
	doc->set = fz_new_html_font_set(ctx);
	doc->set->prefer_regular_cjk_sans = 1;
	doc->user_css_sum = checksum_css(ctx, doc->super.user_css);
}

static epub_document *
as_epub_document(fz_context *ctx, fz_document *doc_)
{
	char format[16];
	if (!ctx || !doc_)
		return NULL;
	if (!doc_->lookup_metadata || !doc_->lookup_metadata(ctx, doc_, FZ_META_FORMAT, format, sizeof format))
		return NULL;
	if (strcmp(format, "EPUB") != 0)
		return NULL;
        return (epub_document*)doc_;
}

/* Palette-only CSS does not change pagination. Keep the accelerator valid
 * as well as the caller's page map: resolving an in-page link otherwise counts
 * every preceding chapter synchronously after the first theme toggle. */
void fz_epub_preserve_palette_page_counts(fz_context* ctx, fz_document* doc_) {
    epub_document* doc = as_epub_document(ctx, doc_);
    if (!doc || !doc->accel) return;
    epub_accelerator* acc = doc->accel;
    if (acc->layout_w == doc->super.layout_w && acc->layout_h == doc->super.layout_h &&
        acc->layout_em == doc->super.layout_em && acc->publisher_css == doc->super.publisher_css) {
        /* fz_style_document defers its callback until the next page access.
         * Apply it here before updating the accelerator checksum; otherwise
         * ensure_accelerator sees the old checksum and invalidates all pages. */
        if (doc->super.did_style == FZ_STYLE_NEEDS_UPDATE) {
            epub_style(ctx, doc_);
            doc->geometry_style_epoch = doc->previous_geometry_style_epoch;
            doc->super.did_style = FZ_STYLE_APPLIED;
        }
        acc->user_css_sum = doc->user_css_sum;
        doc->super.did_layout = FZ_LAYOUT_APPLIED;
    }
}

/* SumatraPDF Plus: spine index of the chapter whose archive path is path, or -1. */
int
fz_epub_chapter_for_path(fz_context *ctx, fz_document *doc_, const char *path)
{
	epub_document *doc = as_epub_document(ctx, doc_);
	int i;
	if (!doc || !path)
		return -1;
	/* an OPF in the container root gives chapter paths like "/c1.xhtml" */
	while (*path == '/')
		path++;
	for (i = 0; i < doc->spine_len; ++i)
	{
		const char *p = doc->spine[i]->path;
		size_t lp, lq;
		while (*p == '/')
			p++;
		if (!fz_strcasecmp(p, path))
			return i;
		/* OPF href and MuPDF archive path may differ by a folder prefix */
		lp = strlen(p);
		lq = strlen(path);
		if (lp > lq && p[lp - lq - 1] == '/' && !fz_strcasecmp(p + (lp - lq), path))
			return i;
		if (lq > lp && path[lq - lp - 1] == '/' && !fz_strcasecmp(path + (lq - lp), p))
			return i;
	}
	return -1;
}

/* SumatraPDF Plus: archive path of spine[chapter], or NULL. */
const char *
fz_epub_chapter_path(fz_context *ctx, fz_document *doc_, int chapter)
{
	epub_document *doc = as_epub_document(ctx, doc_);
	if (!doc || chapter < 0 || chapter >= doc->spine_len)
		return NULL;
	return doc->spine[chapter]->path;
}

/* SumatraPDF Plus: line rectangles of the element with the given id in a chapter, laid
 * out with the current layout. pages[i] is the page within the chapter, rects[i] is in
 * that page's coordinates. Returns the number of rects. */
int
fz_epub_fragment_rects(fz_context *ctx, fz_document *doc_, int chapter, const char *id, int *pages, fz_rect *rects, int max)
{
	epub_document *doc = as_epub_document(ctx, doc_);
	fz_html *html;
	int n = 0;
	if (!doc || chapter < 0 || chapter >= doc->spine_len || !id || !*id)
		return 0;
	html = epub_get_laid_out_html(ctx, doc, doc->spine[chapter]);
	fz_try(ctx)
		n = fz_html_target_rects(ctx, html, id, pages, rects, max);
	fz_always(ctx)
		fz_drop_html(ctx, html);
	fz_catch(ctx)
		fz_rethrow(ctx);
	return n;
}

int fz_epub_find_reflow_anchor(fz_context* ctx, fz_document* doc_, int chapter, const char* text, int* page,
                               fz_rect* rect) {
    epub_document* doc = as_epub_document(ctx, doc_);
    fz_html* html;
    int found = 0;
    if (!doc || chapter < 0 || chapter >= doc->spine_len) return 0;
    html = epub_get_laid_out_html(ctx, doc, doc->spine[chapter]);
    fz_try(ctx) found = fz_html_find_reflow_anchor(ctx, html, text, page, rect);
    fz_always(ctx) fz_drop_html(ctx, html);
    fz_catch(ctx) fz_rethrow(ctx);
    return found;
}

static const char* epub_extensions[] = {"epub", NULL};

static const char *epub_mimetypes[] =
{
	"application/epub+zip",
	NULL
};

fz_document_handler epub_document_handler =
{
	epub_recognize,
	epub_open_document,
	epub_extensions,
	epub_mimetypes,
	epub_recognize_content
};
