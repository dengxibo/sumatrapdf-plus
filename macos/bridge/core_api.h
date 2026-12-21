#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    CORE_OK = 0,
    CORE_ERR_INVALID_ARG = 1,
    CORE_ERR_NOT_FOUND = 2,
    CORE_ERR_BUSY = 3,
    CORE_ERR_CANCELLED = 4,
    CORE_ERR_IO = 5,
    CORE_ERR_UNSUPPORTED = 6,
    CORE_ERR_INTERNAL = 7
};

typedef struct CoreDocMeta {
    int32_t pageCount;
    int32_t passwordProtected;
    int32_t allowsCopying;
    char title[512];
    char author[256];
    char subject[256];
    char creator[256];
    char producer[256];
    char filePath[1024];
} CoreDocMeta;

typedef struct CorePageSize {
    float width;
    float height;
} CorePageSize;

typedef struct CoreTile {
    uint8_t* pixels;
    int32_t width;
    int32_t height;
    int32_t stride;
    float zoom;
    int32_t rotation;
    int32_t pageNo;
} CoreTile;

typedef struct CoreTocEntry {
    int32_t depth;
    int32_t pageNo;
    int32_t id;
    char* title;
} CoreTocEntry;

typedef struct CoreToc {
    CoreTocEntry* items;
    int32_t count;
} CoreToc;

typedef struct CoreRect {
    float x;
    float y;
    float width;
    float height;
} CoreRect;

typedef struct CoreLineRects {
    CoreRect* rects;
    int32_t count;
} CoreLineRects;

int32_t core_init(void);
void core_shutdown(void);
const char* core_last_error(void);
void core_free(void* ptr);

int32_t doc_open(const char* path, int32_t* outDocId);
void doc_close(int32_t docId);
int32_t doc_get_meta(int32_t docId, CoreDocMeta* out);
int32_t doc_is_loading(int32_t docId);
int32_t doc_get_page_count(int32_t docId, int32_t* outPageCount);
int32_t doc_get_page_size(int32_t docId, int32_t pageNo, CorePageSize* out);
int32_t render_tile(int32_t docId, int32_t pageNo, float zoom, int32_t rotation, int32_t x, int32_t y, int32_t w,
                    int32_t h, CoreTile* outTile);
void core_free_tile(CoreTile* tile);
int32_t render_cancel(int32_t docId);

int32_t doc_get_toc(int32_t docId, CoreToc* outToc);
void core_free_toc(CoreToc* toc);
int32_t doc_get_text_page(int32_t docId, int32_t pageNo, char** outText, int32_t* outLen);
int32_t get_line_rects(int32_t docId, int32_t pageNo, CoreLineRects* outRects);
void core_free_line_rects(CoreLineRects* rects);
int32_t search_begin(int32_t docId, const char* query, int32_t matchCase, int32_t matchWholeWord, int32_t forward);
int32_t search_next(int32_t docId, int32_t* outPageNo, CoreRect* outRect);
int32_t search_end(int32_t docId);

int32_t settings_load(void);
int32_t settings_save(void);
int32_t settings_get_int(const char* name, int32_t* out);
int32_t settings_get_bool(const char* name, int32_t* out);
char* settings_get_string(const char* name);
int32_t settings_set_int(const char* name, int32_t value);
int32_t settings_set_bool(const char* name, int32_t value);
int32_t settings_set_string(const char* name, const char* value);
int32_t settings_get_rect(const char* name, CoreRect* out);
int32_t settings_set_rect(const char* name, float x, float y, float width, float height);
char* settings_resolve_font(const char* name);

int32_t doc_get_annotations(int32_t docId, int32_t pageNo, void** outData);
int32_t doc_add_annotation(int32_t docId, const void* data);
int32_t doc_delete_annotation(int32_t docId, int32_t annotId);
int32_t doc_get_bookmarks(int32_t docId, char** outData);
int32_t doc_set_bookmarks(int32_t docId, const char* data);
int32_t doc_set_theme(int32_t docId, int32_t theme);
int32_t doc_set_zoom(int32_t docId, float zoom);
int32_t doc_goto_page(int32_t docId, int32_t pageNo);

typedef void (*CoreEventCallback)(void* ctx, int32_t event, const void* data, size_t len);
void core_set_event_callback(CoreEventCallback cb, void* ctx);

#ifdef __cplusplus
}
#endif
