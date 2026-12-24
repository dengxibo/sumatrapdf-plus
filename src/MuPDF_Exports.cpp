/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

// Re-declare variables for when building libmupdf.dll,
// as exporting/importing them prevents sharing of .obj
// files for all files using them - instead we can just
// link this file along libmupdf.lib and omit it when
// building a static SumatraPDF.exe.

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4100)
#pragma warning(disable : 4611)
#endif /* _MSC_VER */

extern "C" {
#include <mupdf/fitz/geometry.h>
}

// copied from mupdf/source/fitz/geometry.c
// Values MUST match upstream exactly: in DLL builds these symbols shadow
// the ones in libmupdf.dll for the EXE side, but the DLL's own code keeps
// using its internal values. A stale value here means EXE-side code passes
// a different "constant" than the DLL expects, which silently corrupts
// behavior (e.g. fz_infinite_rect as scissor culls every draw call).

const fz_matrix fz_identity = {1, 0, 0, 1, 0, 0};

const fz_rect fz_infinite_rect = {FZ_MIN_INF_RECT, FZ_MIN_INF_RECT, FZ_MAX_INF_RECT, FZ_MAX_INF_RECT};
const fz_rect fz_empty_rect = {FZ_MAX_INF_RECT, FZ_MAX_INF_RECT, FZ_MIN_INF_RECT, FZ_MIN_INF_RECT};
const fz_rect fz_invalid_rect = {0, 0, -1, -1};
const fz_rect fz_unit_rect = {0, 0, 1, 1};

const fz_irect fz_infinite_irect = {FZ_MIN_INF_RECT, FZ_MIN_INF_RECT, FZ_MAX_INF_RECT, FZ_MAX_INF_RECT};
const fz_irect fz_empty_irect = {FZ_MAX_INF_RECT, FZ_MAX_INF_RECT, FZ_MIN_INF_RECT, FZ_MIN_INF_RECT};
const fz_irect fz_invalid_irect = {0, 0, -1, -1};
const fz_irect fz_unit_bbox = {0, 0, 1, 1};

extern "C" {
#include <mupdf/fitz/color.h>
#include <mupdf/pdf/document.h>
}
// copied from colorspace.c
const fz_color_params fz_default_color_params = {FZ_RI_RELATIVE_COLORIMETRIC, 1, 0, 0};

// copied from mupdf/source/pdf/pdf-write.c
// DATA exports are not usable as ordinary externs unless the client is built
// with FZ_DLL_CLIENT, so DLL clients shadow the default write options here.
const pdf_write_options pdf_default_write_options = {
    0,  /* do_incremental */
    0,  /* do_pretty */
    0,  /* do_ascii */
    0,  /* do_compress */
    0,  /* do_compress_images */
    0,  /* do_compress_fonts */
    0,  /* do_decompress */
    0,  /* do_garbage */
    0,  /* do_linear */
    0,  /* do_clean */
    0,  /* do_sanitize */
    0,  /* do_appearance */
    0,  /* do_encrypt */
    0,  /* dont_regenerate_id */
    ~0, /* permissions */
    "", /* opwd_utf8[128] */
    "", /* upwd_utf8[128] */
    0,  /* do_snapshot */
};
