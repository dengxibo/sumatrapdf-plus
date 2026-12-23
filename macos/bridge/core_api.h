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
    CORE_ERR_INTERNAL = 7,
    CORE_ERR_PASSWORD = 8
};

enum {
    CORE_EVENT_EBOOK_PAGES_LOADING = 1,
    CORE_EVENT_ENGINE_DISPLAY_READY = 2,
    CORE_EVENT_FOLLOW_THEME_PROBE = 3,
    CORE_EVENT_TTS_STATE = 10,
    CORE_EVENT_TTS_RANGE = 11,
    CORE_EVENT_MEDIA_STATE = 20,
    CORE_EVENT_MEDIA_PROGRESS = 21,
    CORE_EVENT_OCR_PROGRESS = 30
};

enum {
    CORE_TTS_IDLE = 0,
    CORE_TTS_SPEAKING = 1,
    CORE_TTS_PAUSED = 2,
    CORE_TTS_COMPLETED = 3,
    CORE_TTS_ERROR = 4
};

enum {
    CORE_MEDIA_IDLE = 0,
    CORE_MEDIA_PLAYING = 1,
    CORE_MEDIA_PAUSED = 2,
    CORE_MEDIA_COMPLETED = 3,
    CORE_MEDIA_ERROR = 4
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

typedef struct CoreCharBox {
    CoreRect rect;
    int32_t byteOffset;
    int32_t byteLength;
} CoreCharBox;

typedef struct CoreTextGeometry {
    char* text;
    int32_t textLen;
    CoreCharBox* chars;
    int32_t charCount;
} CoreTextGeometry;

typedef struct CoreBookmark {
    int32_t pageNo;
    char* name;
    char* pageLabel;
} CoreBookmark;

typedef struct CoreBookmarks {
    CoreBookmark* items;
    int32_t count;
} CoreBookmarks;

typedef struct CoreRecentFile {
    char* path;
    int32_t pageNo;
    char zoom[64];
    int32_t rotation;
    int32_t openCount;
    int32_t isPinned;
    int32_t favoriteCount;
} CoreRecentFile;

typedef struct CoreRecentFiles {
    CoreRecentFile* items;
    int32_t count;
} CoreRecentFiles;

typedef struct CorePageState {
    int32_t pageNo;
    char zoom[64];
    int32_t rotation;
    float scrollX;
    float scrollY;
} CorePageState;

typedef struct CoreSessionTab {
    char* path;
    int32_t pageNo;
    char zoom[64];
    int32_t rotation;
} CoreSessionTab;

typedef struct CoreSession {
    CoreSessionTab* tabs;
    int32_t count;
    int32_t activeIndex;
} CoreSession;

typedef struct CoreThemeInfo {
    char name[64];
    int32_t isDark;
    uint32_t background;
    uint32_t surface;
    uint32_t border;
    uint32_t text;
    uint32_t secondaryText;
    uint32_t accent;
    uint32_t pageBackground;
    uint32_t pageText;
} CoreThemeInfo;

typedef struct CoreEvent {
    int32_t event;
    uint32_t seq;
    int32_t docId;
    char path[1024];
    int32_t arg0;
    int32_t arg1;
} CoreEvent;

typedef struct CoreAnnotation {
    int32_t id;
    int32_t pageNo;
    int32_t type;
    uint32_t color;
    CoreRect bounds;
    CoreRect* rects;
    int32_t rectCount;
    char* content;
    char* author;
} CoreAnnotation;

typedef struct CoreAnnotations {
    CoreAnnotation* items;
    int32_t count;
} CoreAnnotations;

typedef struct CoreAnnotationCreate {
    int32_t pageNo;
    int32_t type;
    uint32_t color;
    const CoreRect* rects;
    int32_t rectCount;
    const char* content;
} CoreAnnotationCreate;

#define CORE_ANNOT_COLOR_UNSET 0xFFFFFFFFu

typedef struct CoreMediaOverlayPar {
    int32_t index;
    int32_t spineIndex;
    int32_t clipBeginMs;
    int32_t clipEndMs;
    char* textPath;
    char* textFragment;
    char* audioPath;
} CoreMediaOverlayPar;

typedef struct CoreMediaOverlay {
    CoreMediaOverlayPar* items;
    int32_t count;
} CoreMediaOverlay;

int32_t core_init(void);
void core_shutdown(void);
const char* core_last_error(void);
void core_free(void* ptr);

int32_t doc_open(const char* path, int32_t* outDocId);
int32_t doc_open_with_password(const char* path, const char* password, int32_t* outDocId);
void doc_close(int32_t docId);
int32_t doc_get_meta(int32_t docId, CoreDocMeta* out);
int32_t doc_is_loading(int32_t docId);
int32_t doc_get_page_count(int32_t docId, int32_t* outPageCount);
int32_t doc_get_page_size(int32_t docId, int32_t pageNo, CorePageSize* out);
int32_t render_tile(int32_t docId, int32_t pageNo, float zoom, int32_t rotation, int32_t x, int32_t y, int32_t w,
                    int32_t h, CoreTile* outTile);
int32_t doc_render_thumbnail(int32_t docId, int32_t pageNo, int32_t maxWidth, CoreTile* outTile);
void core_free_tile(CoreTile* tile);
int32_t render_cancel(int32_t docId);

int32_t doc_get_toc(int32_t docId, CoreToc* outToc);
void core_free_toc(CoreToc* toc);
int32_t doc_get_text_page(int32_t docId, int32_t pageNo, char** outText, int32_t* outLen);
int32_t doc_get_text_geometry(int32_t docId, int32_t pageNo, CoreTextGeometry* out);
void core_free_text_geometry(CoreTextGeometry* geometry);
int32_t doc_get_page_label(int32_t docId, int32_t pageNo, char** outLabel);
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

int32_t doc_get_annotations(int32_t docId, CoreAnnotations* out);
void core_free_annotations(CoreAnnotations* annotations);
int32_t doc_add_annotation(int32_t docId, const CoreAnnotationCreate* create, int32_t* outAnnotId);
int32_t doc_update_annotation(int32_t docId, int32_t annotId, const char* content, uint32_t color);
int32_t doc_delete_annotation(int32_t docId, int32_t annotId);
int32_t doc_has_unsaved_annotations(int32_t docId);
int32_t doc_save_annotations(int32_t docId);
int32_t doc_get_bookmarks(int32_t docId, CoreBookmarks* out);
int32_t doc_add_bookmark(int32_t docId, int32_t pageNo, const char* name);
int32_t doc_delete_bookmark(int32_t docId, int32_t pageNo);
void core_free_bookmarks(CoreBookmarks* bookmarks);
int32_t doc_get_saved_state(int32_t docId, CorePageState* out);
int32_t doc_save_state(int32_t docId, const CorePageState* state);
int32_t recent_files_get(CoreRecentFiles* out);
void core_free_recent_files(CoreRecentFiles* files);
int32_t recent_files_remove(const char* path);
int32_t recent_files_clear(void);
int32_t session_get(CoreSession* out);
void core_free_session(CoreSession* session);
int32_t session_set(const CoreSessionTab* tabs, int32_t count, int32_t activeIndex);
int32_t theme_set(const char* name);
int32_t theme_get_info(CoreThemeInfo* out);
int32_t doc_set_theme(int32_t docId, int32_t theme);
int32_t doc_set_zoom(int32_t docId, float zoom);
int32_t doc_goto_page(int32_t docId, int32_t pageNo);

int32_t tts_start(const char* text, const char* voice, float rate, int32_t preferEdge);
int32_t tts_pause(void);
int32_t tts_resume(void);
int32_t tts_stop(void);
int32_t tts_get_state(void);
char* tts_get_voices_json(void);

int32_t doc_get_media_overlays(int32_t docId, CoreMediaOverlay* out);
void core_free_media_overlays(CoreMediaOverlay* overlays);
int32_t media_overlay_play(int32_t docId, int32_t parIndex, float rate);
int32_t media_overlay_pause(void);
int32_t media_overlay_resume(void);
int32_t media_overlay_stop(void);
int32_t media_overlay_get_state(void);

typedef struct CoreHttpResponse {
    int32_t status;
    char* body;
    int32_t bodyLen;
    char* error;
} CoreHttpResponse;

typedef struct CoreUpdateInfo {
    int32_t hasUpdate;
    char* currentVersion;
    char* latestVersion;
    char* downloadUrl;
    char* notes;
    char* notesZh;
} CoreUpdateInfo;

int32_t http_request(const char* url, const char* method, const char* headersJson, const char* body, int32_t timeoutMs,
                     CoreHttpResponse* out);
int32_t http_download_file(const char* url, const char* destPath, int32_t timeoutMs, CoreHttpResponse* out);
void core_free_http_response(CoreHttpResponse* response);
int32_t update_check_fetch(const char* feedUrl, const char* currentVersion, CoreUpdateInfo* out);
int32_t update_check_parse(const char* text, const char* currentVersion, CoreUpdateInfo* out);
void core_free_update_info(CoreUpdateInfo* info);
char* core_current_version(void);

typedef struct CoreImageSaveOptions {
    int32_t format;
    float cropX;
    float cropY;
    float cropW;
    float cropH;
    float scale;
    int32_t quality;
} CoreImageSaveOptions;

int32_t doc_save_page_image(int32_t docId, int32_t pageNo, const CoreImageSaveOptions* options, const char* destPath);

typedef struct CoreOcrStatus {
    int32_t modelsReady;
    int32_t runtimeReady;
    int32_t missingCount;
    char* dir;
    char* missing;
    char* error;
} CoreOcrStatus;

typedef struct CoreOcrLine {
    CoreRect rect;
    char* text;
} CoreOcrLine;

typedef struct CoreOcrResult {
    CoreOcrLine* lines;
    int32_t count;
} CoreOcrResult;

typedef struct CoreCrashLogs {
    char* dir;
    char** names;
    int32_t count;
} CoreCrashLogs;

int32_t crash_logs_list(CoreCrashLogs* out);
void core_free_crash_logs(CoreCrashLogs* logs);
char* crash_logs_read(const char* name);

int32_t ocr_get_status(CoreOcrStatus* out);
void core_free_ocr_status(CoreOcrStatus* status);
int32_t ocr_download_models(void);
int32_t ocr_recognize_page(int32_t docId, int32_t pageNo, float scale, CoreOcrResult* out);
void core_free_ocr_result(CoreOcrResult* result);

typedef void (*CoreEventCallback)(void* ctx, int32_t event, const void* data, size_t len);
void core_set_event_callback(CoreEventCallback cb, void* ctx);

#ifdef __cplusplus
}
#endif
