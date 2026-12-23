#include "utils/BaseUtil.h"

extern "C" {
#include <mupdf/fitz.h>
}

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("usage: sumatra-headless <document>\n");
        return 1;
    }
    fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
    if (!ctx) {
        printf("failed to create mupdf context\n");
        return 1;
    }
    fz_register_document_handlers(ctx);
    fz_document* doc = nullptr;
    fz_try(ctx) {
        doc = fz_open_document(ctx, argv[1]);
        int pages = fz_count_pages(ctx, doc);
        TempStr out = str::FormatTemp("%s pages=%d\n", argv[1], pages);
        fputs(out, stdout);
    }
    fz_catch(ctx) {
        printf("failed to open document: %s\n", fz_caught_message(ctx));
        fz_drop_context(ctx);
        return 1;
    }
    fz_drop_document(ctx, doc);
    fz_drop_context(ctx);
    return 0;
}
