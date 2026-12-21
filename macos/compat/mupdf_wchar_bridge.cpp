#include "base_compat.h"

extern "C" {
#include <mupdf/fitz.h>
}

extern "C" fz_stream* fz_open_file_w(fz_context* ctx, const wchar_t* wpath) {
    if (!wpath) return nullptr;
    int cb = WideCharToMultiByte(CP_UTF8, 0, wpath, -1, nullptr, 0, nullptr, nullptr);
    if (cb <= 0) return nullptr;
    char* utf8 = (char*)malloc((size_t)cb);
    if (!utf8) return nullptr;
    WideCharToMultiByte(CP_UTF8, 0, wpath, -1, utf8, cb, nullptr, nullptr);
    fz_stream* stm = nullptr;
    fz_try(ctx) {
        stm = fz_open_file(ctx, utf8);
    }
    fz_catch(ctx) {
        fz_rethrow(ctx);
    }
    free(utf8);
    return stm;
}
