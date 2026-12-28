#include "utils/BaseUtil.h"
#include "utils/WinUtil.h"
#include "utils/FileUtil.h"
#include "utils/ScopedWin.h"
#include "utils/SettingsUtil.h"
#include "utils/Log.h"
#include "utils/UITask.h"
#include "utils/ThreadUtil.h"

#include "core_api.h"

#define INCLUDE_SETTINGSSTRUCTS_METADATA
#include "Settings.h"
#include "GlobalPrefs.h"
#include "FileHistory.h"
#include "AppTools.h"

#include "wingui/UIModels.h"
#include "DocProperties.h"
#include "DocController.h"
#include "ProgressUpdateUI.h"
#include "EngineBase.h"
#include "Annotation.h"
#include "TextSelection.h"
#include "EngineAll.h"
#include "TextSearch.h"
#include "PdfDarkMode.h"
#include "EpubMediaOverlay.h"
#include "utils/Archive.h"
#include "Version.h"
#include "OcrOnnx.h"

#define CORE_STRINGIFY2(x) #x
#define CORE_STRINGIFY(x) CORE_STRINGIFY2(x)
#define CORE_CURRENT_VERSION CORE_STRINGIFY(CURR_VERSION)
#include "core_host.h"
#include "../platform/settings_mac.h"
#include "../platform/gdi_mac.h"
#include "../platform/task_mac.h"
#include "../platform/tts_mac.h"
#include "../platform/media_overlay_mac.h"
#include "../platform/http_mac.h"
#include "../platform/ocr_models.h"
#include "../platform/image_io.h"
#include "../platform/crash_mac.h"
#include <dirent.h>

#include <pthread.h>
#include <unistd.h>

namespace {

struct DispatchTask {
    int (*fn)(void*);
    void* ctx;
    int result;
    HANDLE done;
};

struct DocSession {
    int32_t id = 0;
    EngineBase* engine = nullptr;
    char* path = nullptr;
    TextSearch* search = nullptr;
    char* searchQuery = nullptr;
    int32_t searchStartPage = 1;
    bool searchStarted = false;
};

struct RenderJob {
    EngineBase* engine = nullptr;
    int32_t pageNo = 0;
    float zoom = 1.f;
    int32_t rotation = 0;
    int32_t x = 0;
    int32_t y = 0;
    int32_t w = 0;
    int32_t h = 0;
    CoreTile* out = nullptr;
    int32_t result = CORE_OK;
    char* error = nullptr;
    HANDLE done = nullptr;
};

struct Dispatcher {
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
    Vec<DispatchTask*> queue;
    pthread_t thread = 0;
    bool running = false;
};

struct RenderPool {
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
    Vec<RenderJob*> queue;
    pthread_t* threads = nullptr;
    int threadCount = 0;
    bool running = false;
};

Dispatcher gDispatcher;
RenderPool gRenderPool;
Vec<DocSession*> gSessions;
int32_t gNextSessionId = 1;
pthread_mutex_t gErrorMutex = PTHREAD_MUTEX_INITIALIZER;
char gLastError[1024] = {};

int SettingsSaveOnDispatcher(void*);

void SetLastErrorText(const char* text) {
    pthread_mutex_lock(&gErrorMutex);
    if (!text) {
        gLastError[0] = 0;
    } else {
        snprintf(gLastError, sizeof(gLastError), "%s", text);
    }
    pthread_mutex_unlock(&gErrorMutex);
}

void SetCoreError(const char* text) {
    SetLastErrorText(text);
}

bool CurrentThreadIsDispatcher() {
    return gDispatcher.running && pthread_equal(gDispatcher.thread, pthread_self());
}

int RunOnDispatcher(DispatchTask* task) {
    if (!gDispatcher.running) {
        SetCoreError("dispatcher not initialized");
        return CORE_ERR_NOT_FOUND;
    }
    if (CurrentThreadIsDispatcher()) {
        task->result = task->fn(task->ctx);
        return task->result;
    }
    task->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    pthread_mutex_lock(&gDispatcher.mutex);
    gDispatcher.queue.Append(task);
    pthread_cond_broadcast(&gDispatcher.cond);
    pthread_mutex_unlock(&gDispatcher.mutex);
    WaitForSingleObject(task->done, INFINITE);
    CloseHandle(task->done);
    return task->result;
}

void* DispatcherLoop(void*) {
    uitask::Initialize();
    gGlobalPrefs = NewGlobalPrefs(nullptr);
    for (;;) {
        pthread_mutex_lock(&gDispatcher.mutex);
        while (gDispatcher.queue.Size() == 0 && gDispatcher.running) {
            pthread_cond_wait(&gDispatcher.cond, &gDispatcher.mutex);
        }
        if (!gDispatcher.running && gDispatcher.queue.Size() == 0) {
            pthread_mutex_unlock(&gDispatcher.mutex);
            break;
        }
        DispatchTask* task = gDispatcher.queue[0];
        gDispatcher.queue.RemoveAt(0);
        pthread_mutex_unlock(&gDispatcher.mutex);
        task->result = task->fn(task->ctx);
        if (task->done) {
            SetEvent(task->done);
        }
        uitask::DrainQueue();
    }
    return nullptr;
}

int32_t WrapResult(int32_t r) {
    return r;
}

int FindSessionIndex(int32_t docId) {
    for (int i = 0; i < (int)gSessions.Size(); i++) {
        if (gSessions[i] && gSessions[i]->id == docId) {
            return i;
        }
    }
    return -1;
}

DocSession* FindSession(int32_t docId) {
    int idx = FindSessionIndex(docId);
    if (idx < 0) {
        return nullptr;
    }
    return gSessions[idx];
}

struct OpenCtx {
    const char* path;
    const char* password;
    int32_t docId;
};

struct PasswordProvider : PasswordUI {
    const char* password = nullptr;
    int asked = 0;
    bool rejected = false;

    char* GetPassword(const char*, u8*, u8[32], bool* saveKey) override {
        asked++;
        if (saveKey) {
            *saveKey = false;
        }
        if (!password || !password[0]) {
            return nullptr;
        }
        if (asked > 1) {
            rejected = true;
            return nullptr;
        }
        return str::Dup(password);
    }
};

struct EngineSessionEntry {
    EngineBase* engine;
    int32_t docId;
};

pthread_mutex_t gEngineMapMutex = PTHREAD_MUTEX_INITIALIZER;
Vec<EngineSessionEntry> gEngineMap;
CoreEventCallback gEventCallback = nullptr;
void* gEventCtx = nullptr;
pthread_mutex_t gEventMutex = PTHREAD_MUTEX_INITIALIZER;
uint32_t gEventSeq = 0;

void RegisterEngineDoc(EngineBase* engine, int32_t docId) {
    pthread_mutex_lock(&gEngineMapMutex);
    gEngineMap.Append({engine, docId});
    pthread_mutex_unlock(&gEngineMapMutex);
}

void UnregisterEngineDoc(EngineBase* engine) {
    pthread_mutex_lock(&gEngineMapMutex);
    for (int i = 0; i < (int)gEngineMap.Size(); i++) {
        if (gEngineMap[i].engine == engine) {
            gEngineMap.RemoveAt(i);
            break;
        }
    }
    pthread_mutex_unlock(&gEngineMapMutex);
}

int32_t FindDocIdByEngine(EngineBase* engine) {
    int32_t docId = 0;
    pthread_mutex_lock(&gEngineMapMutex);
    for (EngineSessionEntry& e : gEngineMap) {
        if (e.engine == engine) {
            docId = e.docId;
            break;
        }
    }
    pthread_mutex_unlock(&gEngineMapMutex);
    return docId;
}

int OpenOnDispatcher(void* ctx) {
    auto* c = (OpenCtx*)ctx;
    if (!c->path || !c->path[0]) {
        SetCoreError("empty path");
        return CORE_ERR_INVALID_ARG;
    }
    if (!file::Exists(c->path)) {
        SetCoreError("file not found");
        return CORE_ERR_NOT_FOUND;
    }
    PasswordProvider pwd;
    pwd.password = c->password;
    EngineBase* engine = CreateEngineFromFile(c->path, &pwd, true);
    if (!engine) {
        if (pwd.asked > 0) {
            SetCoreError(pwd.password && pwd.password[0] ? "incorrect password" : "password required");
            return CORE_ERR_PASSWORD;
        }
        SetCoreError("failed to open document");
        return CORE_ERR_INTERNAL;
    }
    EngineMupdfSetReflowLoadWhenForeground(engine, true);
    auto* s = new DocSession();
    s->id = gNextSessionId++;
    s->engine = engine;
    s->path = str::Dup(c->path);
    gSessions.Append(s);
    RegisterEngineDoc(engine, s->id);
    FileState* fs = gFileHistory.MarkFileLoaded(c->path);
    if (fs && fs->pageNo < 1) {
        fs->pageNo = 1;
    }
    c->docId = s->id;
    return CORE_OK;
}

struct IdCtx {
    int32_t docId;
    int32_t result;
    void* ptr;
    int32_t i32;
    float f32;
    int32_t i32b;
};

int CloseOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    int idx = FindSessionIndex(c->docId);
    if (idx < 0) {
        return CORE_ERR_NOT_FOUND;
    }
    DocSession* s = gSessions[idx];
    gSessions.RemoveAt(idx);
    if (s->search) {
        delete s->search;
    }
    str::Free(s->searchQuery);
    if (s->engine) {
        UnregisterEngineDoc(s->engine);
        s->engine->Release();
    }
    str::Free(s->path);
    delete s;
    return CORE_OK;
}

int MetaOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    auto* meta = (CoreDocMeta*)c->ptr;
    ZeroMemory(meta, sizeof(*meta));
    meta->pageCount = s->engine->PageCount();
    meta->passwordProtected = s->engine->IsPasswordProtected() ? 1 : 0;
    meta->allowsCopying = s->engine->allowsCopyingText ? 1 : 0;
    snprintf(meta->filePath, sizeof(meta->filePath), "%s", s->path ? s->path : "");
    auto copyProp = [&](const char* key, char* dst, size_t cap) {
        TempStr v = s->engine->GetPropertyTemp(key);
        if (v) {
            snprintf(dst, cap, "%s", v);
        }
    };
    copyProp("Title", meta->title, sizeof(meta->title));
    copyProp("Author", meta->author, sizeof(meta->author));
    copyProp("Subject", meta->subject, sizeof(meta->subject));
    copyProp("Creator", meta->creator, sizeof(meta->creator));
    copyProp("Producer", meta->producer, sizeof(meta->producer));
    return CORE_OK;
}

int PageCountOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    c->i32 = s->engine->PageCount();
    return CORE_OK;
}

int PageSizeOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    int pageCount = s->engine->PageCount();
    if (c->i32 < 1 || c->i32 > pageCount) {
        return CORE_ERR_INVALID_ARG;
    }
    RectF mb = s->engine->PageMediabox(c->i32);
    auto* out = (CorePageSize*)c->ptr;
    out->width = mb.dx;
    out->height = mb.dy;
    return CORE_OK;
}

int TocOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    auto* out = (CoreToc*)c->ptr;
    out->items = nullptr;
    out->count = 0;
    TocTree* toc = s->engine->GetToc();
    if (!toc || !toc->root) {
        return CORE_OK;
    }
    struct Entry {
        int depth;
        TocItem* item;
    };
    Vec<Entry> list;
    auto walk = [&](TocItem* item, int depth, auto&& self) -> void {
        for (TocItem* cur = item; cur; cur = cur->next) {
            Entry e{depth, cur};
            list.Append(e);
            if (cur->child) {
                self(cur->child, depth + 1, self);
            }
        }
    };
    walk(toc->root->child, 0, walk);
    if (list.Size() == 0) {
        return CORE_OK;
    }
    out->items = (CoreTocEntry*)calloc((size_t)list.Size(), sizeof(CoreTocEntry));
    if (!out->items) {
        return CORE_ERR_INTERNAL;
    }
    out->count = list.Size();
    for (int i = 0; i < list.Size(); i++) {
        out->items[i].depth = list[i].depth;
        out->items[i].pageNo = list[i].item->pageNo;
        out->items[i].id = list[i].item->id;
        out->items[i].title = str::Dup(list[i].item->title ? list[i].item->title : "");
    }
    return CORE_OK;
}

int TextPageOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    int pageCount = s->engine->PageCount();
    if (c->i32 < 1 || c->i32 > pageCount) {
        return CORE_ERR_INVALID_ARG;
    }
    PageTextUtf8 pt = s->engine->ExtractPageTextUtf8(c->i32);
    int len = pt.len;
    c->i32b = len;
    if (len <= 0 || !pt.text) {
        FreePageTextUtf8(&pt);
        c->ptr = str::Dup("");
        return CORE_OK;
    }
    char* copy = (char*)calloc(1, (size_t)len + 1);
    if (copy) {
        memcpy(copy, pt.text, (size_t)len);
    }
    c->ptr = copy;
    FreePageTextUtf8(&pt);
    return copy ? CORE_OK : CORE_ERR_INTERNAL;
}

int LineRectsOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    int pageCount = s->engine->PageCount();
    if (c->i32 < 1 || c->i32 > pageCount) {
        return CORE_ERR_INVALID_ARG;
    }
    auto* out = (CoreLineRects*)c->ptr;
    out->rects = nullptr;
    out->count = 0;
    int len = 0;
    Rect* coords = nullptr;
    const WCHAR* text = s->engine->GetTextForPage(c->i32, &len, &coords);
    if (!text || len <= 0 || !coords) {
        return CORE_OK;
    }
    Vec<Rect> lines;
    for (int i = 0; i < len; i++) {
        WCHAR ch = text[i];
        if (ch == L'\n' || ch == L'\r') {
            continue;
        }
        Rect r = coords[i];
        if (r.dx <= 0 || r.dy <= 0) {
            continue;
        }
        bool merged = false;
        for (int li = 0; li < lines.Size(); li++) {
            Rect& lr = lines[li];
            int top = lr.y < r.y ? lr.y : r.y;
            int bottom = lr.y + lr.dy > r.y + r.dy ? lr.y + lr.dy : r.y + r.dy;
            int overlap = bottom - top;
            int minDy = lr.dy < r.dy ? lr.dy : r.dy;
            if (overlap >= minDy / 2) {
                int left = lr.x < r.x ? lr.x : r.x;
                int right = lr.x + lr.dx > r.x + r.dx ? lr.x + r.dx : r.x + r.dx;
                lr.x = left;
                lr.y = top;
                lr.dx = right - left;
                lr.dy = bottom - top;
                merged = true;
                break;
            }
        }
        if (!merged) {
            lines.Append(r);
        }
    }
    if (lines.Size() == 0) {
        return CORE_OK;
    }
    out->rects = (CoreRect*)calloc((size_t)lines.Size(), sizeof(CoreRect));
    if (!out->rects) {
        return CORE_ERR_INTERNAL;
    }
    out->count = lines.Size();
    for (int i = 0; i < lines.Size(); i++) {
        out->rects[i].x = (float)lines[i].x;
        out->rects[i].y = (float)lines[i].y;
        out->rects[i].width = (float)lines[i].dx;
        out->rects[i].height = (float)lines[i].dy;
    }
    return CORE_OK;
}

int SearchBeginOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    auto* query = (const char*)c->ptr;
    if (!query || !query[0]) {
        return CORE_ERR_INVALID_ARG;
    }
    if (s->search) {
        delete s->search;
        s->search = nullptr;
    }
    str::Free(s->searchQuery);
    s->search = new TextSearch(s->engine);
    s->search->SetMatchCase(c->i32 != 0);
    s->search->SetMatchWholeWord(c->i32b != 0);
    s->search->SetDirection(c->f32 > 0 ? TextSearch::Direction::Forward : TextSearch::Direction::Backward);
    s->searchQuery = str::Dup(query);
    s->searchStartPage = c->f32 > 0 ? 1 : s->engine->PageCount();
    s->searchStarted = false;
    return CORE_OK;
}

static CoreRect UnionSelRect(TextSel* sel, int* pageNoOut) {
    CoreRect res{};
    if (!sel || sel->len <= 0 || !sel->rects || !sel->pages) {
        return res;
    }
    int page = sel->pages[0];
    Rect r = sel->rects[0];
    for (int i = 1; i < sel->len; i++) {
        if (sel->pages[i] != page) {
            break;
        }
        Rect rr = sel->rects[i];
        int left = r.x < rr.x ? r.x : rr.x;
        int top = r.y < rr.y ? r.y : rr.y;
        int right = r.x + r.dx > rr.x + rr.dx ? r.x + r.dx : rr.x + rr.dx;
        int bottom = r.y + r.dy > rr.y + rr.dy ? r.y + r.dy : rr.y + rr.dy;
        r = Rect(left, top, right - left, bottom - top);
    }
    res.x = (float)r.x;
    res.y = (float)r.y;
    res.width = (float)r.dx;
    res.height = (float)r.dy;
    *pageNoOut = page;
    return res;
}

int SearchNextOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    if (!s->search || !s->searchQuery) {
        return CORE_ERR_NOT_FOUND;
    }
    TextSel* sel = nullptr;
    if (!s->searchStarted) {
        s->searchStarted = true;
        TempWStr wquery = ToWStrTemp(s->searchQuery);
        sel = s->search->FindFirst(s->searchStartPage, wquery);
    } else {
        sel = s->search->FindNext();
    }
    if (!sel) {
        return CORE_ERR_NOT_FOUND;
    }
    int pageNo = 0;
    CoreRect r = UnionSelRect(sel, &pageNo);
    c->i32 = pageNo;
    auto* out = (CoreRect*)c->ptr;
    if (out) {
        *out = r;
    }
    return CORE_OK;
}

int SearchEndOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    if (s->search) {
        delete s->search;
        s->search = nullptr;
    }
    str::Free(s->searchQuery);
    s->searchQuery = nullptr;
    s->searchStarted = false;
    return CORE_OK;
}

int32_t Utf8CodePointLen(uint32_t cp) {
    if (cp < 0x80) {
        return 1;
    }
    if (cp < 0x800) {
        return 2;
    }
    if (cp < 0x10000) {
        return 3;
    }
    return 4;
}

int32_t EncodeUtf8(uint32_t cp, char* out) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

int TextGeometryOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    int pageCount = s->engine->PageCount();
    if (c->i32 < 1 || c->i32 > pageCount) {
        return CORE_ERR_INVALID_ARG;
    }
    auto* out = (CoreTextGeometry*)c->ptr;
    ZeroMemory(out, sizeof(*out));
    int len = 0;
    Rect* coords = nullptr;
    const WCHAR* text = s->engine->GetTextForPage(c->i32, &len, &coords);
    if (!text || len <= 0) {
        out->text = str::Dup("");
        return CORE_OK;
    }
    int32_t charCount = 0;
    int32_t totalBytes = 0;
    for (int i = 0; i < len; i++) {
        uint32_t cp = text[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < len) {
            uint32_t low = text[i + 1];
            if (low >= 0xDC00 && low <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                i++;
            }
        }
        charCount++;
        totalBytes += Utf8CodePointLen(cp);
    }
    out->chars = (CoreCharBox*)calloc((size_t)charCount, sizeof(CoreCharBox));
    out->text = (char*)calloc(1, (size_t)totalBytes + 1);
    if (!out->chars || !out->text) {
        free(out->chars);
        free(out->text);
        out->chars = nullptr;
        out->text = nullptr;
        return CORE_ERR_INTERNAL;
    }
    out->charCount = charCount;
    out->textLen = totalBytes;
    int32_t ci = 0;
    char* dst = out->text;
    for (int i = 0; i < len; i++) {
        uint32_t cp = text[i];
        int units = 1;
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < len) {
            uint32_t low = text[i + 1];
            if (low >= 0xDC00 && low <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                units = 2;
            }
        }
        Rect r = coords ? coords[i] : Rect();
        if (units == 2 && coords) {
            Rect r2 = coords[i + 1];
            int left = r.x < r2.x ? r.x : r2.x;
            int top = r.y < r2.y ? r.y : r2.y;
            int right = r.x + r.dx > r2.x + r2.dx ? r.x + r.dx : r2.x + r2.dx;
            int bottom = r.y + r.dy > r2.y + r2.dy ? r.y + r.dy : r2.y + r2.dy;
            r = Rect(left, top, right - left, bottom - top);
        }
        CoreCharBox& box = out->chars[ci++];
        box.byteOffset = (int32_t)(dst - out->text);
        box.byteLength = EncodeUtf8(cp, dst);
        dst += box.byteLength;
        box.rect.x = (float)r.x;
        box.rect.y = (float)r.y;
        box.rect.width = (float)r.dx;
        box.rect.height = (float)r.dy;
        i += units - 1;
    }
    *dst = 0;
    return CORE_OK;
}

int PageLabelOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    if (c->i32 < 1 || c->i32 > s->engine->PageCount()) {
        return CORE_ERR_INVALID_ARG;
    }
    TempStr label = s->engine->GetPageLabeTemp(c->i32);
    c->ptr = str::Dup(label ? label : "");
    return CORE_OK;
}

FileState* FindFileStateForSession(DocSession* s) {
    if (!s || !gGlobalPrefs || !gGlobalPrefs->fileStates) {
        return nullptr;
    }
    return gFileHistory.FindByPath(s->path);
}

int BookmarksGetOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    auto* out = (CoreBookmarks*)c->ptr;
    ZeroMemory(out, sizeof(*out));
    FileState* fs = FindFileStateForSession(s);
    if (!fs || !fs->favorites || fs->favorites->Size() == 0) {
        return CORE_OK;
    }
    int n = fs->favorites->Size();
    out->items = (CoreBookmark*)calloc((size_t)n, sizeof(CoreBookmark));
    if (!out->items) {
        return CORE_ERR_INTERNAL;
    }
    out->count = n;
    for (int i = 0; i < n; i++) {
        Favorite* fav = fs->favorites->at(i);
        out->items[i].pageNo = fav->pageNo;
        out->items[i].name = str::Dup(fav->name ? fav->name : "");
        out->items[i].pageLabel = str::Dup(fav->pageLabel ? fav->pageLabel : "");
    }
    return CORE_OK;
}

const char* BookmarkPageLabel(DocSession* s, int pageNo) {
    TempStr label = s->engine->GetPageLabeTemp(pageNo);
    if (!label || !label[0]) {
        return "";
    }
    TempStr plain = str::FormatTemp("%d", pageNo);
    if (str::Eq(label, plain)) {
        return "";
    }
    return label;
}

int BookmarkAddOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    int pageNo = c->i32;
    if (pageNo < 1 || pageNo > s->engine->PageCount()) {
        return CORE_ERR_INVALID_ARG;
    }
    FileState* fs = FindFileStateForSession(s);
    if (!fs) {
        fs = gFileHistory.MarkFileLoaded(s->path);
    }
    if (!fs) {
        return CORE_ERR_INTERNAL;
    }
    const char* name = c->ptr ? (const char*)c->ptr : "";
    TempStr fallback = str::FormatTemp("Page %d", pageNo);
    if (!name[0]) {
        name = fallback;
    }
    const char* pageLabel = BookmarkPageLabel(s, pageNo);
    int maxSeq = 0;
    Favorite* existing = nullptr;
    for (Favorite* fav : *fs->favorites) {
        if (fav->addedSeq > maxSeq) {
            maxSeq = fav->addedSeq;
        }
        if (fav->pageNo == pageNo && !existing) {
            existing = fav;
        }
    }
    if (existing) {
        str::ReplaceWithCopy(&existing->name, name);
        str::ReplaceWithCopy(&existing->pageLabel, pageLabel);
    } else {
        Favorite* fav = NewFavorite(pageNo, name, pageLabel);
        fav->addedSeq = maxSeq + 1;
        fs->favorites->Append(fav);
    }
    SettingsSaveOnDispatcher(nullptr);
    return CORE_OK;
}

int BookmarkDeleteOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    FileState* fs = FindFileStateForSession(s);
    if (!fs || !fs->favorites) {
        return CORE_ERR_NOT_FOUND;
    }
    int pageNo = c->i32;
    bool found = false;
    for (int i = fs->favorites->Size(); i > 0; i--) {
        Favorite* fav = fs->favorites->at(i - 1);
        if (fav->pageNo == pageNo) {
            fs->favorites->RemoveAt(i - 1);
            DeleteFavorite(fav);
            found = true;
        }
    }
    if (!found) {
        return CORE_ERR_NOT_FOUND;
    }
    SettingsSaveOnDispatcher(nullptr);
    return CORE_OK;
}

int DocGetSavedStateOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    auto* out = (CorePageState*)c->ptr;
    ZeroMemory(out, sizeof(*out));
    FileState* fs = FindFileStateForSession(s);
    if (!fs) {
        out->pageNo = 1;
        snprintf(out->zoom, sizeof(out->zoom), "fit width");
        return CORE_OK;
    }
    out->pageNo = fs->pageNo > 0 ? fs->pageNo : 1;
    snprintf(out->zoom, sizeof(out->zoom), "%s", fs->zoom ? fs->zoom : "fit width");
    out->rotation = fs->rotation;
    out->scrollX = fs->scrollPos.x;
    out->scrollY = fs->scrollPos.y;
    return CORE_OK;
}

int DocSaveStateOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    auto* state = (CorePageState*)c->ptr;
    FileState* fs = FindFileStateForSession(s);
    if (!fs) {
        fs = gFileHistory.MarkFileLoaded(s->path);
    }
    if (!fs) {
        return CORE_ERR_INTERNAL;
    }
    fs->pageNo = state->pageNo > 0 ? state->pageNo : 1;
    str::ReplaceWithCopy(&fs->zoom, state->zoom[0] ? state->zoom : "fit width");
    fs->rotation = state->rotation;
    fs->scrollPos = PointF(state->scrollX, state->scrollY);
    return CORE_OK;
}

int RecentFilesGetOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    auto* out = (CoreRecentFiles*)c->ptr;
    ZeroMemory(out, sizeof(*out));
    Vec<FileState*> list;
    gFileHistory.GetRecentlyOpenedOrder(list);
    int n = list.Size();
    if (n > 50) {
        n = 50;
    }
    if (n <= 0) {
        return CORE_OK;
    }
    out->items = (CoreRecentFile*)calloc((size_t)n, sizeof(CoreRecentFile));
    if (!out->items) {
        return CORE_ERR_INTERNAL;
    }
    out->count = n;
    for (int i = 0; i < n; i++) {
        FileState* fs = list[i];
        CoreRecentFile& item = out->items[i];
        item.path = str::Dup(fs->filePath ? fs->filePath : "");
        item.pageNo = fs->pageNo;
        snprintf(item.zoom, sizeof(item.zoom), "%s", fs->zoom ? fs->zoom : "");
        item.rotation = fs->rotation;
        item.openCount = fs->openCount;
        item.isPinned = fs->isPinned ? 1 : 0;
        item.favoriteCount = fs->favorites ? (int32_t)fs->favorites->Size() : 0;
    }
    return CORE_OK;
}

int RecentFileRemoveOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    const char* path = (const char*)c->ptr;
    if (!path) {
        return CORE_ERR_INVALID_ARG;
    }
    FileState* fs = gFileHistory.FindByPath(path);
    if (!fs) {
        return CORE_ERR_NOT_FOUND;
    }
    gFileHistory.Remove(fs);
    DeleteFileState(fs);
    SettingsSaveOnDispatcher(nullptr);
    return CORE_OK;
}

int RecentFilesClearOnDispatcher(void*) {
    gFileHistory.Clear(true);
    SettingsSaveOnDispatcher(nullptr);
    return CORE_OK;
}

int SessionGetOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    auto* out = (CoreSession*)c->ptr;
    ZeroMemory(out, sizeof(*out));
    if (!gGlobalPrefs || !gGlobalPrefs->sessionData || gGlobalPrefs->sessionData->Size() == 0) {
        return CORE_OK;
    }
    SessionData* sd = gGlobalPrefs->sessionData->at(0);
    if (!sd || !sd->tabStates || sd->tabStates->Size() == 0) {
        return CORE_OK;
    }
    int n = sd->tabStates->Size();
    out->tabs = (CoreSessionTab*)calloc((size_t)n, sizeof(CoreSessionTab));
    if (!out->tabs) {
        return CORE_ERR_INTERNAL;
    }
    out->count = n;
    for (int i = 0; i < n; i++) {
        TabState* ts = sd->tabStates->at(i);
        CoreSessionTab& tab = out->tabs[i];
        tab.path = str::Dup(ts->filePath ? ts->filePath : "");
        tab.pageNo = ts->pageNo > 0 ? ts->pageNo : 1;
        snprintf(tab.zoom, sizeof(tab.zoom), "%s", ts->zoom ? ts->zoom : "fit width");
        tab.rotation = ts->rotation;
    }
    out->activeIndex = sd->tabIndex > 0 ? sd->tabIndex - 1 : 0;
    if (out->activeIndex >= n) {
        out->activeIndex = n - 1;
    }
    return CORE_OK;
}

struct SessionSetReq {
    const CoreSessionTab* tabs;
    int32_t count;
    int32_t activeIndex;
};

int SessionSetOnDispatcher(void* ctx) {
    auto* req = (SessionSetReq*)ctx;
    if (!gGlobalPrefs || !gGlobalPrefs->sessionData) {
        return CORE_ERR_INTERNAL;
    }
    if (req->count < 0 || (req->count > 0 && !req->tabs)) {
        return CORE_ERR_INVALID_ARG;
    }
    FreeSessionDataVec(gGlobalPrefs->sessionData);
    if (req->count == 0) {
        return CORE_OK;
    }
    SessionData* sd = NewSessionData();
    for (int32_t i = 0; i < req->count; i++) {
        const CoreSessionTab& tab = req->tabs[i];
        if (!tab.path || !tab.path[0]) {
            continue;
        }
        FileState* temp = NewFileState(tab.path);
        temp->pageNo = tab.pageNo > 0 ? tab.pageNo : 1;
        str::ReplaceWithCopy(&temp->zoom, tab.zoom[0] ? tab.zoom : "fit width");
        temp->rotation = tab.rotation;
        TabState* ts = NewTabState(temp);
        ts->pageNo = temp->pageNo;
        str::ReplaceWithCopy(&ts->zoom, temp->zoom);
        ts->rotation = temp->rotation;
        sd->tabStates->Append(ts);
        DeleteFileState(temp);
    }
    if (sd->tabStates->Size() == 0) {
        FreeSessionData(sd);
        return CORE_OK;
    }
    sd->tabIndex = req->activeIndex + 1;
    if (sd->tabIndex < 1) {
        sd->tabIndex = 1;
    }
    sd->windowPos = gGlobalPrefs->windowPos;
    sd->windowState = 1;
    gGlobalPrefs->sessionData->Append(sd);
    return CORE_OK;
}

int ThemeSetOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    int32_t r = CoreHostThemeSet((const char*)c->ptr);
    if (r != CORE_OK) {
        return r;
    }
    for (DocSession* s : gSessions) {
        if (s && s->engine) {
            EngineMupdfInvalidateDarkMode(s->engine);
            s->engine->ClearTextCache();
        }
    }
    return SettingsSaveOnDispatcher(nullptr);
}

const FieldInfo* FindPrefField(const char* name, const char** nameOut, int* indexOut) {
    const char* fieldName = gGlobalPrefsInfo.fieldNames;
    for (int i = 0; i < gGlobalPrefsInfo.fieldCount; i++, fieldName += str::Len(fieldName) + 1) {
        if (str::Eq(fieldName, name)) {
            if (nameOut) {
                *nameOut = fieldName;
            }
            if (indexOut) {
                *indexOut = i;
            }
            return &gGlobalPrefsFields[i];
        }
    }
    return nullptr;
}

int SettingsLoadOnDispatcher(void*) {
    TempStr path = MacSettingsPathTemp();
    ByteSlice data = file::ReadFile(path);
    char* text = nullptr;
    if (data.size() > 0) {
        text = str::Dup((const char*)data.data(), data.size());
    }
    GlobalPrefs* prefs = NewGlobalPrefs(text);
    str::Free(text);
    data.Free();
    if (!prefs) {
        return CORE_ERR_INTERNAL;
    }
    if (gGlobalPrefs) {
        DeleteGlobalPrefs(gGlobalPrefs);
    }
    gGlobalPrefs = prefs;
    MacNormalizeLoadedSettings(gGlobalPrefs);
    gFileHistory.UpdateStatesSource(gGlobalPrefs->fileStates);
    return CORE_OK;
}

int SettingsSaveOnDispatcher(void*) {
    if (!gGlobalPrefs) {
        return CORE_ERR_INTERNAL;
    }
    MacPrepareSettingsForSave(gGlobalPrefs);
    TempStr path = MacSettingsPathTemp();
    dir::CreateForFile(path);
    ByteSlice prevPrefs = file::ReadFile(path);
    char* prevData = nullptr;
    if (prevPrefs.size() > 0) {
        prevData = str::Dup((const char*)prevPrefs.data(), prevPrefs.size());
    }
    prevPrefs.Free();
    ByteSlice data = SerializeGlobalPrefs(gGlobalPrefs, prevData);
    str::Free(prevData);
    if (data.empty()) {
        return CORE_ERR_INTERNAL;
    }
    bool ok = MacWriteFileAtomic(path, data.data(), data.size());
    data.Free();
    return ok ? CORE_OK : CORE_ERR_IO;
}

uint32_t PdfColorToRgb(PdfColor c) {
    u8 r = 0, g = 0, b = 0, a = 0;
    UnpackPdfColor(c, r, g, b, a);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

PdfColor RgbToPdfColor(uint32_t rgb) {
    return MkPdfColor((u8)((rgb >> 16) & 0xFF), (u8)((rgb >> 8) & 0xFF), (u8)(rgb & 0xFF), 0xFF);
}

bool IsMarkupAnnotType(AnnotationType tp) {
    return tp == AnnotationType::Highlight || tp == AnnotationType::Underline || tp == AnnotationType::Squiggly ||
           tp == AnnotationType::StrikeOut;
}

Annotation* FindAnnotationById(DocSession* s, int32_t annotId) {
    if (!s || !s->engine || annotId <= 0) {
        return nullptr;
    }
    Vec<Annotation*> annots;
    EngineMupdfGetAnnotations(s->engine, annots);
    for (Annotation* a : annots) {
        if (a && EngineMupdfAnnotationId(a) == annotId) {
            return a;
        }
    }
    return nullptr;
}

int AnnotationsGetOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    auto* out = (CoreAnnotations*)c->ptr;
    ZeroMemory(out, sizeof(*out));
    if (!s->engine) {
        return CORE_OK;
    }
    Vec<Annotation*> annots;
    EngineMupdfGetAnnotations(s->engine, annots);
    if (annots.Size() == 0) {
        return CORE_OK;
    }
    out->items = (CoreAnnotation*)calloc((size_t)annots.Size(), sizeof(CoreAnnotation));
    if (!out->items) {
        return CORE_ERR_INTERNAL;
    }
    int count = 0;
    for (Annotation* a : annots) {
        if (!a || a->pageNo < 1) {
            continue;
        }
        CoreAnnotation& dst = out->items[count++];
        dst.id = EngineMupdfAnnotationId(a);
        dst.pageNo = a->pageNo;
        dst.type = (int32_t)a->type;
        PdfColor col = GetColor(a);
        dst.color = col == kColorUnset ? CORE_ANNOT_COLOR_UNSET : PdfColorToRgb(col);
        RectF b = GetBounds(a);
        dst.bounds.x = b.x;
        dst.bounds.y = b.y;
        dst.bounds.width = b.dx;
        dst.bounds.height = b.dy;
        TempStr content = Contents(a);
        dst.content = str::Dup(content ? content : "");
        const char* author = Author(a);
        dst.author = str::Dup(author ? author : "");
        Vec<RectF> quads;
        if (IsMarkupAnnotType(a->type)) {
            quads = GetQuadPointsAsRect(a);
        }
        if (quads.Size() > 0) {
            dst.rects = (CoreRect*)calloc((size_t)quads.Size(), sizeof(CoreRect));
            if (dst.rects) {
                dst.rectCount = quads.Size();
                for (int i = 0; i < quads.Size(); i++) {
                    dst.rects[i].x = quads[i].x;
                    dst.rects[i].y = quads[i].y;
                    dst.rects[i].width = quads[i].dx;
                    dst.rects[i].height = quads[i].dy;
                }
            }
        } else if (dst.bounds.width > 0 && dst.bounds.height > 0) {
            dst.rects = (CoreRect*)calloc(1, sizeof(CoreRect));
            if (dst.rects) {
                dst.rects[0] = dst.bounds;
                dst.rectCount = 1;
            }
        }
    }
    out->count = count;
    if (count == 0) {
        free(out->items);
        out->items = nullptr;
    }
    return CORE_OK;
}

struct AddAnnotCtx {
    int32_t docId;
    const CoreAnnotationCreate* req;
    int32_t outId;
};

int AnnotationsAddOnDispatcher(void* ctx) {
    auto* c = (AddAnnotCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    const CoreAnnotationCreate* req = c->req;
    if (!req || req->pageNo < 1 || req->pageNo > s->engine->PageCount()) {
        return CORE_ERR_INVALID_ARG;
    }
    if (!EngineMupdfSupportsAnnotations(s->engine)) {
        return CORE_ERR_UNSUPPORTED;
    }
    int typeInt = req->type;
    if (typeInt < 0 || typeInt > (int)AnnotationType::Projection) {
        return CORE_ERR_INVALID_ARG;
    }
    AnnotationType tp = (AnnotationType)typeInt;
    if (tp != AnnotationType::Text && tp != AnnotationType::FreeText && !IsMarkupAnnotType(tp)) {
        return CORE_ERR_UNSUPPORTED;
    }
    AnnotCreateArgs args;
    args.annotType = tp;
    uint32_t rgb = req->color;
    if (rgb == CORE_ANNOT_COLOR_UNSET || rgb == 0) {
        COLORREF def = FactoryAnnotationColor(tp);
        u8 r = 0, g = 0, b = 0;
        UnpackColor(def, r, g, b);
        rgb = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    }
    char hex[16]{};
    snprintf(hex, sizeof(hex), "#%06x", rgb & 0xFFFFFFu);
    ParseColor(args.col, hex);
    if (req->content) {
        args.content = (char*)req->content;
    }
    PointF pos{};
    if (req->rectCount > 0 && req->rects) {
        const CoreRect& r = req->rects[0];
        pos = PointF(r.x + r.width / 2.f, r.y + r.height / 2.f);
    }
    Annotation* annot = EngineMupdfCreateAnnotation(s->engine, req->pageNo, pos, &args);
    if (!annot) {
        SetCoreError("failed to create annotation");
        return CORE_ERR_INTERNAL;
    }
    if (IsMarkupAnnotType(tp) && req->rectCount > 0 && req->rects) {
        Vec<RectF> rects;
        for (int32_t i = 0; i < req->rectCount; i++) {
            const CoreRect& r = req->rects[i];
            rects.Append(RectF(r.x, r.y, r.width, r.height));
        }
        SetQuadPointsAsRect(annot, rects, false);
    } else if (!IsMarkupAnnotType(tp) && tp != AnnotationType::Text && req->rectCount > 0 && req->rects) {
        const CoreRect& r = req->rects[0];
        SetRect(annot, RectF(r.x, r.y, r.width, r.height));
    }
    if (tp == AnnotationType::Text && req->content && req->content[0]) {
        SetContents(annot, req->content);
    }
    c->outId = EngineMupdfAnnotationId(annot);
    return CORE_OK;
}

struct UpdateAnnotCtx {
    int32_t docId;
    int32_t annotId;
    const char* content;
    uint32_t color;
};

int AnnotationsUpdateOnDispatcher(void* ctx) {
    auto* c = (UpdateAnnotCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    Annotation* annot = FindAnnotationById(s, c->annotId);
    if (!annot) {
        return CORE_ERR_NOT_FOUND;
    }
    bool changed = false;
    if (c->content) {
        changed = SetContents(annot, c->content) || changed;
    }
    if (c->color != CORE_ANNOT_COLOR_UNSET) {
        changed = SetColor(annot, RgbToPdfColor(c->color)) || changed;
    }
    if (changed) {
        SetModificationDate(annot, time(nullptr));
    }
    return CORE_OK;
}

int AnnotationsDeleteOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    Annotation* annot = FindAnnotationById(s, c->i32);
    if (!annot) {
        return CORE_ERR_NOT_FOUND;
    }
    DeleteAnnotation(annot);
    return CORE_OK;
}

int AnnotationsHasUnsavedOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    c->i32 = EngineMupdfHasUnsavedAnnotations(s->engine) ? 1 : 0;
    return CORE_OK;
}

bool ReopenSessionEngine(DocSession* s) {
    if (!s || !s->path) {
        return false;
    }
    EngineBase* fresh = CreateEngineFromFile(s->path, nullptr, true);
    if (!fresh) {
        return false;
    }
    EngineMupdfSetReflowLoadWhenForeground(fresh, true);
    EngineBase* old = s->engine;
    s->engine = fresh;
    UnregisterEngineDoc(old);
    RegisterEngineDoc(fresh, s->id);
    old->Release();
    return true;
}

int AnnotationsSaveOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    if (!EngineMupdfHasUnsavedPdfChanges(s->engine)) {
        return CORE_OK;
    }
    char* tmp = nullptr;
    ShowErrorCb onError{};
    bool ok = EngineMupdfSaveUpdated(s->engine, nullptr, onError, &tmp);
    if (!ok) {
        SetCoreError("failed to save annotations");
        return CORE_ERR_IO;
    }
    if (tmp) {
        if (rename(tmp, s->path) != 0) {
            str::Free(tmp);
            SetCoreError("failed to replace saved document");
            return CORE_ERR_IO;
        }
        str::Free(tmp);
    }
    if (!ReopenSessionEngine(s)) {
        SetCoreError("saved but failed to reopen document");
        return CORE_ERR_INTERNAL;
    }
    return CORE_OK;
}

struct RenderReq {
    int32_t pageNo;
    float zoom;
    int32_t rotation;
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
    EngineBase* engine;
};

int RenderLookupOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    auto* req = (RenderReq*)c->ptr;
    if (req->pageNo < 1 || req->pageNo > s->engine->PageCount()) {
        return CORE_ERR_INVALID_ARG;
    }
    req->engine = s->engine;
    s->engine->AddRef();
    return CORE_OK;
}

static u8* RenderTilePixels(EngineBase* engine, RenderReq* req, int* outW, int* outH) {
    DarkModeProfile darkProfile;
    BuildViewDarkModeProfile(engine, &darkProfile);
    RenderPageArgs args(req->pageNo, req->zoom, req->rotation, nullptr, RenderTarget::View, nullptr);
    args.darkProfile = &darkProfile;
    RenderedBitmap* bmp = engine->RenderPage(args);
    if (!bmp) {
        return nullptr;
    }
    HBITMAP hbmp = bmp->GetBitmap();
    MacDib* dib = MacDibFromHandle(hbmp);
    if (!dib) {
        delete bmp;
        return nullptr;
    }
    int fullW = dib->width;
    int fullH = dib->height;
    int tx = req->x;
    int ty = req->y;
    int tw = req->w;
    int th = req->h;
    if (tw <= 0 || th <= 0) {
        tx = 0;
        ty = 0;
        tw = fullW;
        th = fullH;
    }
    if (tx < 0 || ty < 0 || tx + tw > fullW || ty + th > fullH) {
        delete bmp;
        return nullptr;
    }
    u8* pixels = (u8*)calloc(1, (size_t)tw * th * 4);
    if (!pixels) {
        delete bmp;
        return nullptr;
    }
    for (int y = 0; y < th; y++) {
        u8* srcRow = MacDibPixelAt(dib, tx, ty + y);
        if (!srcRow) {
            break;
        }
        u8* dstRow = pixels + (size_t)y * tw * 4;
        if (dib->bpp == 32) {
            memcpy(dstRow, srcRow, (size_t)tw * 4);
        } else if (dib->bpp == 8) {
            for (int x = 0; x < tw; x++) {
                RGBQUAD q = dib->palette[srcRow[x]];
                dstRow[x * 4 + 0] = q.rgbBlue;
                dstRow[x * 4 + 1] = q.rgbGreen;
                dstRow[x * 4 + 2] = q.rgbRed;
                dstRow[x * 4 + 3] = 0xFF;
            }
        } else if (dib->bpp == 24) {
            for (int x = 0; x < tw; x++) {
                dstRow[x * 4 + 0] = srcRow[x * 3 + 0];
                dstRow[x * 4 + 1] = srcRow[x * 3 + 1];
                dstRow[x * 4 + 2] = srcRow[x * 3 + 2];
                dstRow[x * 4 + 3] = 0xFF;
            }
        }
    }
    *outW = tw;
    *outH = th;
    delete bmp;
    return pixels;
}

void* RenderWorker(void*) {
    for (;;) {
        pthread_mutex_lock(&gRenderPool.mutex);
        while (gRenderPool.queue.Size() == 0 && gRenderPool.running) {
            pthread_cond_wait(&gRenderPool.cond, &gRenderPool.mutex);
        }
        if (!gRenderPool.running && gRenderPool.queue.Size() == 0) {
            pthread_mutex_unlock(&gRenderPool.mutex);
            break;
        }
        RenderJob* job = gRenderPool.queue[0];
        gRenderPool.queue.RemoveAt(0);
        pthread_mutex_unlock(&gRenderPool.mutex);
        RenderReq req{};
        req.pageNo = job->pageNo;
        req.zoom = job->zoom;
        req.rotation = job->rotation;
        req.x = job->x;
        req.y = job->y;
        req.w = job->w;
        req.h = job->h;
        int outW = 0;
        int outH = 0;
        u8* pixels = RenderTilePixels(job->engine, &req, &outW, &outH);
        if (!pixels) {
            job->result = CORE_ERR_INTERNAL;
        } else {
            job->out->pixels = pixels;
            job->out->width = outW;
            job->out->height = outH;
            job->out->stride = outW * 4;
            job->out->zoom = job->zoom;
            job->out->rotation = job->rotation;
            job->out->pageNo = job->pageNo;
            job->result = CORE_OK;
        }
        if (job->engine) {
            job->engine->Release();
        }
        if (job->done) {
            SetEvent(job->done);
        }
    }
    return nullptr;
}

} // namespace

static int gMediaParIndex = 0;

static void TtsBridgeEvent(int event, int arg0, int arg1) {
    if (event == 1) {
        CoreHostEmitSimpleEvent(CORE_EVENT_TTS_STATE, arg0, arg1);
    } else if (event == 2) {
        CoreHostEmitSimpleEvent(CORE_EVENT_TTS_RANGE, arg0, arg1);
    }
}

static void MediaBridgeEvent(int event, int arg0) {
    if (event == 1) {
        CoreHostEmitSimpleEvent(CORE_EVENT_MEDIA_STATE, arg0, gMediaParIndex);
    } else if (event == 2) {
        CoreHostEmitSimpleEvent(CORE_EVENT_MEDIA_PROGRESS, gMediaParIndex, arg0);
    }
}

void CoreHostEmitSimpleEvent(int32_t event, int32_t arg0, int32_t arg1) {
    CoreEventCallback cb = nullptr;
    void* cbCtx = nullptr;
    uint32_t seq = 0;
    pthread_mutex_lock(&gEventMutex);
    cb = gEventCallback;
    cbCtx = gEventCtx;
    seq = ++gEventSeq;
    pthread_mutex_unlock(&gEventMutex);
    if (!cb) {
        return;
    }
    CoreEvent ev{};
    ev.event = event;
    ev.seq = seq;
    ev.arg0 = arg0;
    ev.arg1 = arg1;
    cb(cbCtx, event, &ev, sizeof(ev));
}

void CoreHostEmitEvent(int32_t event, const char* path, void* engine) {
    CoreEventCallback cb = nullptr;
    void* cbCtx = nullptr;
    uint32_t seq = 0;
    pthread_mutex_lock(&gEventMutex);
    cb = gEventCallback;
    cbCtx = gEventCtx;
    seq = ++gEventSeq;
    pthread_mutex_unlock(&gEventMutex);
    if (!cb) {
        return;
    }
    CoreEvent ev{};
    ev.event = event;
    ev.seq = seq;
    ev.docId = FindDocIdByEngine((EngineBase*)engine);
    if (path) {
        snprintf(ev.path, sizeof(ev.path), "%s", path);
    }
    cb(cbCtx, event, &ev, sizeof(ev));
}

static u8* ReadArchiveEntry(MultiFormatArchive* arch, const char* name, size_t* sizeOut) {
    *sizeOut = 0;
    if (!arch || !name || !name[0]) {
        return nullptr;
    }
    auto* fi = arch->GetFileDataByName(name);
    if (!fi || !fi->data) {
        return nullptr;
    }
    u8* data = (u8*)fi->data;
    fi->data = nullptr;
    *sizeOut = fi->fileSizeUncompressed;
    return data;
}

struct EpubMediaEntry {
    const char* textPath;
    const char* textFragment;
    const char* audioPath;
    int32_t spineIndex;
    int32_t clipBeginMs;
    int32_t clipEndMs;
};

static bool BuildMediaOverlay(const char* path, CoreMediaOverlay* out) {
    ZeroMemory(out, sizeof(*out));
    if (!path || !str::EndsWithI(path, ".epub")) {
        return false;
    }
    ArchiveExtractProgressCb emptyCb;
    MultiFormatArchive* arch = OpenArchiveFromFile(path, ArchiveLoadMode::Lazy, emptyCb);
    if (!arch) {
        return false;
    }
    size_t n = 0;
    u8* container = ReadArchiveEntry(arch, "META-INF/container.xml", &n);
    char* opf = container ? EpubParseContainerXml((const char*)container, n) : nullptr;
    free(container);
    if (!opf) {
        delete arch;
        return false;
    }
    u8* opfXml = ReadArchiveEntry(arch, opf, &n);
    EpubPackage* pkg = new EpubPackage();
    bool parsed = opfXml && EpubParsePackage(pkg, opf, (const char*)opfXml, n) && pkg->HasMediaOverlays();
    free(opfXml);
    str::Free(opf);
    delete arch;
    if (!parsed) {
        delete pkg;
        return false;
    }
    Vec<EpubMediaEntry> entries;
    for (int si = 0; si < pkg->spine.Size(); si++) {
        EpubMoDocument* doc = pkg->OverlayForSpine(si);
        if (!doc) {
            continue;
        }
        if (!doc->parsed && !doc->failed) {
            ArchiveExtractProgressCb cb;
            MultiFormatArchive* smilArch = OpenArchiveFromFile(path, ArchiveLoadMode::Lazy, cb);
            size_t sn = 0;
            u8* smil = ReadArchiveEntry(smilArch, doc->smilPath, &sn);
            if (smil) {
                if (!EpubParseSmil(pkg, doc, (const char*)smil, sn)) {
                    doc->failed = true;
                }
                free(smil);
            } else {
                doc->failed = true;
            }
            delete smilArch;
        }
        if (!doc->parsed || doc->failed) {
            continue;
        }
        for (EpubMoPar& par : doc->pars) {
            EpubMediaEntry e{};
            e.textPath = par.textPath;
            e.textFragment = par.textFragment;
            e.audioPath = par.audioPath;
            e.spineIndex = si;
            e.clipBeginMs = (int32_t)(par.clipBeginUs / 1000);
            e.clipEndMs = par.clipEndUs < 0 ? -1 : (int32_t)(par.clipEndUs / 1000);
            entries.Append(e);
        }
    }
    if (entries.Size() > 0) {
        out->items = (CoreMediaOverlayPar*)calloc((size_t)entries.Size(), sizeof(CoreMediaOverlayPar));
        if (out->items) {
            out->count = entries.Size();
            for (int i = 0; i < entries.Size(); i++) {
                CoreMediaOverlayPar& dst = out->items[i];
                const EpubMediaEntry& src = entries[i];
                dst.index = i;
                dst.spineIndex = src.spineIndex;
                dst.clipBeginMs = src.clipBeginMs;
                dst.clipEndMs = src.clipEndMs;
                dst.textPath = str::Dup(src.textPath ? src.textPath : "");
                dst.textFragment = str::Dup(src.textFragment ? src.textFragment : "");
                dst.audioPath = str::Dup(src.audioPath ? src.audioPath : "");
            }
        }
    }
    delete pkg;
    return true;
}

static bool ExtractMediaEntryToTemp(const char* epubPath, const char* entry, char* outPath, size_t cap) {
    if (!epubPath || !entry || !entry[0]) {
        return false;
    }
    ArchiveExtractProgressCb cb;
    MultiFormatArchive* arch = OpenArchiveFromFile(epubPath, ArchiveLoadMode::Lazy, cb);
    if (!arch) {
        return false;
    }
    size_t n = 0;
    u8* data = ReadArchiveEntry(arch, entry, &n);
    delete arch;
    if (!data || n == 0) {
        free(data);
        return false;
    }
    const char* tmpDir = getenv("TMPDIR");
    if (!tmpDir || !tmpDir[0]) {
        tmpDir = "/tmp";
    }
    const char* dot = strrchr(entry, '.');
    if (dot && strlen(dot) > 8) {
        dot = nullptr;
    }
    static int sTempSeq = 0;
    snprintf(outPath, cap, "%s/sumatra-mo-%d-%d%s", tmpDir, (int)getpid(), sTempSeq++, dot ? dot : ".audio");
    FILE* f = fopen(outPath, "wb");
    if (!f) {
        free(data);
        return false;
    }
    bool ok = fwrite(data, 1, n, f) == n;
    fclose(f);
    free(data);
    return ok;
}

int MediaPlayOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    CoreMediaOverlay ov{};
    BuildMediaOverlay(s->path, &ov);
    CoreMediaOverlayPar* target = nullptr;
    for (int i = 0; i < ov.count; i++) {
        if (ov.items[i].index == c->i32) {
            target = &ov.items[i];
            break;
        }
    }
    if (!target) {
        core_free_media_overlays(&ov);
        return CORE_ERR_NOT_FOUND;
    }
    if (!target->audioPath || !target->audioPath[0]) {
        core_free_media_overlays(&ov);
        SetCoreError("overlay par has no audio");
        return CORE_ERR_NOT_FOUND;
    }
    char tempPath[1024]{};
    if (!ExtractMediaEntryToTemp(s->path, target->audioPath, tempPath, sizeof(tempPath))) {
        core_free_media_overlays(&ov);
        SetCoreError("failed to extract media overlay audio");
        return CORE_ERR_IO;
    }
    int beginMs = target->clipBeginMs;
    int endMs = target->clipEndMs;
    core_free_media_overlays(&ov);
    gMediaParIndex = c->i32;
    int rc = MacMediaPlay(tempPath, beginMs, endMs, c->f32);
    return rc == 0 ? CORE_OK : CORE_ERR_INTERNAL;
}

static void OcrProgressBridge(int percent, int state, const char* name) {
    (void)name;
    CoreHostEmitSimpleEvent(CORE_EVENT_OCR_PROGRESS, percent, state);
}

struct SaveImageCtx {
    int32_t docId;
    int32_t pageNo;
    const CoreImageSaveOptions* opts;
    const char* destPath;
    char error[256];
};

int SavePageImageOnDispatcher(void* ctx) {
    auto* c = (SaveImageCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    int pageCount = s->engine->PageCount();
    if (c->pageNo < 1 || c->pageNo > pageCount) {
        return CORE_ERR_INVALID_ARG;
    }
    const CoreImageSaveOptions* opts = c->opts;
    if (!opts || !c->destPath || !c->destPath[0]) {
        return CORE_ERR_INVALID_ARG;
    }
    if (opts->format < 0 || opts->format > 2) {
        return CORE_ERR_INVALID_ARG;
    }
    float zoom = opts->scale > 0.f ? opts->scale : 2.f;
    if (zoom < 0.25f) zoom = 0.25f;
    if (zoom > 4.f) zoom = 4.f;
    RectF mb = s->engine->PageMediabox(c->pageNo);
    if (mb.dx <= 0.f || mb.dy <= 0.f) {
        return CORE_ERR_INTERNAL;
    }
    float maxDim = mb.dx > mb.dy ? mb.dx : mb.dy;
    if (maxDim * zoom > 4000.f) {
        zoom = 4000.f / maxDim;
    }
    RenderReq req{};
    req.pageNo = c->pageNo;
    req.zoom = zoom;
    req.rotation = 0;
    s->engine->AddRef();
    req.engine = s->engine;
    int w = 0, h = 0;
    u8* pixels = RenderTilePixels(s->engine, &req, &w, &h);
    s->engine->Release();
    if (!pixels || w <= 0 || h <= 0) {
        free(pixels);
        SetCoreError("failed to render page image");
        return CORE_ERR_INTERNAL;
    }
    MacImageSaveRequest saveReq{};
    saveReq.format = opts->format;
    saveReq.quality = opts->quality > 0 ? opts->quality : 90;
    saveReq.cropW = w;
    saveReq.cropH = h;
    saveReq.outW = w;
    saveReq.outH = h;
    if (opts->cropW > 0.f && opts->cropH > 0.f) {
        int cx = (int)((opts->cropX - mb.x) * zoom);
        int cy = (int)((opts->cropY - mb.y) * zoom);
        int cw = (int)(opts->cropW * zoom);
        int ch = (int)(opts->cropH * zoom);
        if (cx < 0) cx = 0;
        if (cy < 0) cy = 0;
        if (cx + cw > w) cw = w - cx;
        if (cy + ch > h) ch = h - cy;
        if (cw <= 0 || ch <= 0) {
            free(pixels);
            return CORE_ERR_INVALID_ARG;
        }
        saveReq.cropX = cx;
        saveReq.cropY = cy;
        saveReq.cropW = cw;
        saveReq.cropH = ch;
        saveReq.outW = cw;
        saveReq.outH = ch;
    }
    int rc = MacWriteImageFromBgra(pixels, w, h, w * 4, &saveReq, c->destPath, c->error, sizeof(c->error));
    free(pixels);
    if (rc != 0) {
        SetCoreError(c->error[0] ? c->error : "image save failed");
        return CORE_ERR_IO;
    }
    return CORE_OK;
}

struct OcrPageCtx {
    int32_t docId;
    int32_t pageNo;
    float scale;
    CoreOcrResult* out;
};

int OcrRecognizePageOnDispatcher(void* ctx) {
    auto* c = (OcrPageCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    if (c->pageNo < 1 || c->pageNo > s->engine->PageCount()) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(c->out, sizeof(*c->out));
    if (!OcrModelsAvailable()) {
        const char* err = OcrLastError();
        SetCoreError(err && err[0] ? err : OcrModelsMissingHint());
        return CORE_ERR_UNSUPPORTED;
    }
    float scale = c->scale;
    if (scale <= 0.f) scale = 2.0f;
    if (scale < 0.5f) scale = 0.5f;
    if (scale > 3.0f) scale = 3.0f;
    RenderReq req{};
    req.pageNo = c->pageNo;
    req.zoom = scale;
    req.rotation = 0;
    s->engine->AddRef();
    req.engine = s->engine;
    int w = 0, h = 0;
    u8* pixels = RenderTilePixels(s->engine, &req, &w, &h);
    s->engine->Release();
    if (!pixels || w <= 0 || h <= 0) {
        free(pixels);
        SetCoreError("failed to render page for OCR");
        return CORE_ERR_INTERNAL;
    }
    u8* rgb = (u8*)malloc((size_t)w * h * 3);
    if (!rgb) {
        free(pixels);
        return CORE_ERR_INTERNAL;
    }
    for (int i = 0; i < w * h; i++) {
        rgb[i * 3 + 0] = pixels[i * 4 + 2];
        rgb[i * 3 + 1] = pixels[i * 4 + 1];
        rgb[i * 3 + 2] = pixels[i * 4 + 0];
    }
    free(pixels);
    Vec<OcrBox> boxes;
    bool ok = OcrRecognizeRgb(rgb, w, h, w * 3, boxes, GetOcrProfileForOperation(OcrOperation::CurrentPage), nullptr);
    free(rgb);
    if (!ok) {
        FreeOcrBoxes(boxes);
        const char* err = OcrLastError();
        SetCoreError(err && err[0] ? err : "OCR failed");
        return CORE_ERR_INTERNAL;
    }
    if (boxes.Size() > 0) {
        c->out->lines = (CoreOcrLine*)calloc((size_t)boxes.Size(), sizeof(CoreOcrLine));
        if (c->out->lines) {
            int count = 0;
            for (OcrBox& b : boxes) {
                if (!b.text || !b.text[0]) continue;
                CoreOcrLine& line = c->out->lines[count++];
                line.rect.x = (float)b.rect.x / scale;
                line.rect.y = (float)b.rect.y / scale;
                line.rect.width = (float)b.rect.dx / scale;
                line.rect.height = (float)b.rect.dy / scale;
                line.text = str::Dup(b.text);
            }
            c->out->count = count;
            if (count == 0) {
                free(c->out->lines);
                c->out->lines = nullptr;
            }
        }
    }
    FreeOcrBoxes(boxes);
    return CORE_OK;
}

int MediaOverlaysGetOnDispatcher(void* ctx) {
    auto* c = (IdCtx*)ctx;
    DocSession* s = FindSession(c->docId);
    if (!s) {
        return CORE_ERR_NOT_FOUND;
    }
    auto* out = (CoreMediaOverlay*)c->ptr;
    ZeroMemory(out, sizeof(*out));
    BuildMediaOverlay(s->path, out);
    return CORE_OK;
}

extern "C" {

int32_t core_init(void) {
    if (gDispatcher.running) {
        return CORE_OK;
    }
    pthread_mutex_lock(&gDispatcher.mutex);
    gDispatcher.running = true;
    pthread_mutex_unlock(&gDispatcher.mutex);
    if (pthread_create(&gDispatcher.thread, nullptr, DispatcherLoop, nullptr) != 0) {
        gDispatcher.running = false;
        return CORE_ERR_INTERNAL;
    }
    DispatchTask ready{};
    ready.fn = [](void*) -> int { return CORE_OK; };
    RunOnDispatcher(&ready);
    MacTtsSetEventHandler(TtsBridgeEvent);
    MacMediaSetEventHandler(MediaBridgeEvent);
    MacCrashInstallHandler();

    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    int workerCount = ncpu > 4 ? 4 : (ncpu > 0 ? (int)ncpu : 1);
    gRenderPool.running = true;
    gRenderPool.threadCount = workerCount;
    gRenderPool.threads = (pthread_t*)calloc((size_t)workerCount, sizeof(pthread_t));
    for (int i = 0; i < workerCount; i++) {
        pthread_create(&gRenderPool.threads[i], nullptr, RenderWorker, nullptr);
    }
    return CORE_OK;
}

void core_shutdown(void) {
    if (gRenderPool.running) {
        pthread_mutex_lock(&gRenderPool.mutex);
        gRenderPool.running = false;
        pthread_cond_broadcast(&gRenderPool.cond);
        pthread_mutex_unlock(&gRenderPool.mutex);
        for (int i = 0; i < gRenderPool.threadCount; i++) {
            pthread_join(gRenderPool.threads[i], nullptr);
        }
        free(gRenderPool.threads);
        gRenderPool.threads = nullptr;
        gRenderPool.threadCount = 0;
    }
    if (gDispatcher.running) {
        pthread_mutex_lock(&gDispatcher.mutex);
        gDispatcher.running = false;
        pthread_cond_broadcast(&gDispatcher.cond);
        pthread_mutex_unlock(&gDispatcher.mutex);
        pthread_join(gDispatcher.thread, nullptr);
    }
    for (DocSession* s : gSessions) {
        if (s) {
            if (s->search) {
                delete s->search;
            }
            str::Free(s->searchQuery);
            if (s->engine) {
                s->engine->Release();
            }
            str::Free(s->path);
            delete s;
        }
    }
    gSessions.Clear();
}

const char* core_last_error(void) {
    return gLastError;
}

void core_free(void* ptr) {
    free(ptr);
}

int32_t doc_open(const char* path, int32_t* outDocId) {
    return doc_open_with_password(path, nullptr, outDocId);
}

int32_t doc_open_with_password(const char* path, const char* password, int32_t* outDocId) {
    if (!outDocId) {
        return CORE_ERR_INVALID_ARG;
    }
    *outDocId = 0;
    OpenCtx ctx{path, password, 0};
    DispatchTask task{};
    task.fn = OpenOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r == CORE_OK) {
        *outDocId = ctx.docId;
    }
    return r;
}

void doc_close(int32_t docId) {
    IdCtx ctx{};
    ctx.docId = docId;
    DispatchTask task{};
    task.fn = CloseOnDispatcher;
    task.ctx = &ctx;
    RunOnDispatcher(&task);
}

int32_t doc_get_meta(int32_t docId, CoreDocMeta* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.ptr = out;
    DispatchTask task{};
    task.fn = MetaOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t doc_is_loading(int32_t docId) {
    IdCtx ctx{};
    ctx.docId = docId;
    DispatchTask task{};
    task.fn = [](void* c) -> int {
        auto* p = (IdCtx*)c;
        DocSession* s = FindSession(p->docId);
        if (!s) {
            return CORE_ERR_NOT_FOUND;
        }
        p->i32 = EngineIsProgressiveEbookLoading(s->engine) ? 1 : 0;
        return CORE_OK;
    };
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r != CORE_OK) {
        return r;
    }
    return ctx.i32;
}

int32_t doc_get_page_count(int32_t docId, int32_t* outPageCount) {
    if (!outPageCount) {
        return CORE_ERR_INVALID_ARG;
    }
    IdCtx ctx{};
    ctx.docId = docId;
    DispatchTask task{};
    task.fn = PageCountOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r == CORE_OK) {
        *outPageCount = ctx.i32;
    }
    return r;
}

int32_t doc_get_page_size(int32_t docId, int32_t pageNo, CorePageSize* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.i32 = pageNo;
    ctx.ptr = out;
    DispatchTask task{};
    task.fn = PageSizeOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t render_tile(int32_t docId, int32_t pageNo, float zoom, int32_t rotation, int32_t x, int32_t y, int32_t w,
                    int32_t h, CoreTile* outTile) {
    if (!outTile) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(outTile, sizeof(*outTile));
    if (zoom <= 0.f) {
        zoom = 1.f;
    }
    RenderReq req{};
    req.pageNo = pageNo;
    req.zoom = zoom;
    req.rotation = rotation;
    req.x = x;
    req.y = y;
    req.w = w;
    req.h = h;
    IdCtx lctx{};
    lctx.docId = docId;
    lctx.ptr = &req;
    DispatchTask lookup{};
    lookup.fn = RenderLookupOnDispatcher;
    lookup.ctx = &lctx;
    int32_t lr = RunOnDispatcher(&lookup);
    if (lr != CORE_OK) {
        return lr;
    }
    if (!gRenderPool.running) {
        if (req.engine) {
            req.engine->Release();
        }
        return CORE_ERR_BUSY;
    }
    RenderJob job{};
    job.engine = req.engine;
    job.pageNo = pageNo;
    job.zoom = zoom;
    job.rotation = rotation;
    job.x = x;
    job.y = y;
    job.w = w;
    job.h = h;
    job.out = outTile;
    job.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    pthread_mutex_lock(&gRenderPool.mutex);
    gRenderPool.queue.Append(&job);
    pthread_cond_broadcast(&gRenderPool.cond);
    pthread_mutex_unlock(&gRenderPool.mutex);
    WaitForSingleObject(job.done, INFINITE);
    CloseHandle(job.done);
    return job.result;
}

void core_free_tile(CoreTile* tile) {
    if (!tile) {
        return;
    }
    free(tile->pixels);
    ZeroMemory(tile, sizeof(*tile));
}

int32_t doc_render_thumbnail(int32_t docId, int32_t pageNo, int32_t maxWidth, CoreTile* outTile) {
    if (!outTile || maxWidth <= 0) {
        return CORE_ERR_INVALID_ARG;
    }
    CorePageSize size{};
    int32_t r = doc_get_page_size(docId, pageNo, &size);
    if (r != CORE_OK) {
        return r;
    }
    float maxDim = size.width > size.height ? size.width : size.height;
    if (maxDim <= 0.f) {
        return CORE_ERR_INTERNAL;
    }
    float zoom = (float)maxWidth / maxDim;
    return render_tile(docId, pageNo, zoom, 0, 0, 0, 0, 0, outTile);
}

int32_t render_cancel(int32_t) {
    return CORE_OK;
}

int32_t doc_get_toc(int32_t docId, CoreToc* outToc) {
    if (!outToc) {
        return CORE_ERR_INVALID_ARG;
    }
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.ptr = outToc;
    DispatchTask task{};
    task.fn = TocOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

void core_free_toc(CoreToc* toc) {
    if (!toc) {
        return;
    }
    for (int i = 0; i < toc->count; i++) {
        free(toc->items[i].title);
    }
    free(toc->items);
    toc->items = nullptr;
    toc->count = 0;
}

int32_t doc_get_text_page(int32_t docId, int32_t pageNo, char** outText, int32_t* outLen) {
    if (!outText || !outLen) {
        return CORE_ERR_INVALID_ARG;
    }
    *outText = nullptr;
    *outLen = 0;
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.i32 = pageNo;
    DispatchTask task{};
    task.fn = TextPageOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r == CORE_OK) {
        *outText = (char*)ctx.ptr;
        *outLen = ctx.i32b;
    }
    return r;
}

int32_t get_line_rects(int32_t docId, int32_t pageNo, CoreLineRects* outRects) {
    if (!outRects) {
        return CORE_ERR_INVALID_ARG;
    }
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.i32 = pageNo;
    ctx.ptr = outRects;
    DispatchTask task{};
    task.fn = LineRectsOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

void core_free_line_rects(CoreLineRects* rects) {
    if (!rects) {
        return;
    }
    free(rects->rects);
    rects->rects = nullptr;
    rects->count = 0;
}

int32_t doc_get_text_geometry(int32_t docId, int32_t pageNo, CoreTextGeometry* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.i32 = pageNo;
    ctx.ptr = out;
    DispatchTask task{};
    task.fn = TextGeometryOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

void core_free_text_geometry(CoreTextGeometry* geometry) {
    if (!geometry) {
        return;
    }
    free(geometry->text);
    free(geometry->chars);
    ZeroMemory(geometry, sizeof(*geometry));
}

int32_t doc_get_page_label(int32_t docId, int32_t pageNo, char** outLabel) {
    if (!outLabel) {
        return CORE_ERR_INVALID_ARG;
    }
    *outLabel = nullptr;
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.i32 = pageNo;
    DispatchTask task{};
    task.fn = PageLabelOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r == CORE_OK) {
        *outLabel = (char*)ctx.ptr;
    }
    return r;
}

int32_t search_begin(int32_t docId, const char* query, int32_t matchCase, int32_t matchWholeWord, int32_t forward) {
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.ptr = (void*)query;
    ctx.i32 = matchCase;
    ctx.i32b = matchWholeWord;
    ctx.f32 = forward != 0 ? 1.f : -1.f;
    DispatchTask task{};
    task.fn = SearchBeginOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t search_next(int32_t docId, int32_t* outPageNo, CoreRect* outRect) {
    if (!outPageNo) {
        return CORE_ERR_INVALID_ARG;
    }
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.ptr = outRect;
    DispatchTask task{};
    task.fn = SearchNextOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r == CORE_OK) {
        *outPageNo = ctx.i32;
    }
    return r;
}

int32_t search_end(int32_t docId) {
    IdCtx ctx{};
    ctx.docId = docId;
    DispatchTask task{};
    task.fn = SearchEndOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t settings_load(void) {
    DispatchTask task{};
    task.fn = SettingsLoadOnDispatcher;
    return RunOnDispatcher(&task);
}

int32_t settings_save(void) {
    DispatchTask task{};
    task.fn = SettingsSaveOnDispatcher;
    return RunOnDispatcher(&task);
}

int32_t settings_get_int(const char* name, int32_t* out) {
    if (!name || !out) {
        return CORE_ERR_INVALID_ARG;
    }
    DispatchTask task{};
    struct GetReq {
        const char* name;
        int32_t* out;
    } req{name, out};
    task.ctx = &req;
    task.fn = [](void* c) -> int {
        auto* r = (GetReq*)c;
        const char* fieldName = nullptr;
        const FieldInfo* f = FindPrefField(r->name, &fieldName, nullptr);
        if (!f) {
            return CORE_ERR_NOT_FOUND;
        }
        if (f->type != SettingType::Int) {
            return CORE_ERR_INVALID_ARG;
        }
        *r->out = *(int*)((u8*)gGlobalPrefs + f->offset);
        return CORE_OK;
    };
    return RunOnDispatcher(&task);
}

int32_t settings_get_bool(const char* name, int32_t* out) {
    if (!name || !out) {
        return CORE_ERR_INVALID_ARG;
    }
    DispatchTask task{};
    struct GetReq {
        const char* name;
        int32_t* out;
    } req{name, out};
    task.ctx = &req;
    task.fn = [](void* c) -> int {
        auto* r = (GetReq*)c;
        const FieldInfo* f = FindPrefField(r->name, nullptr, nullptr);
        if (!f) {
            return CORE_ERR_NOT_FOUND;
        }
        if (f->type != SettingType::Bool) {
            return CORE_ERR_INVALID_ARG;
        }
        *r->out = *(bool*)((u8*)gGlobalPrefs + f->offset) ? 1 : 0;
        return CORE_OK;
    };
    return RunOnDispatcher(&task);
}

char* settings_get_string(const char* name) {
    if (!name) {
        return nullptr;
    }
    struct Req {
        const char* name;
        char* out;
    } req{name, nullptr};
    DispatchTask task{};
    task.ctx = &req;
    task.fn = [](void* c) -> int {
        auto* r = (Req*)c;
        const FieldInfo* f = FindPrefField(r->name, nullptr, nullptr);
        if (!f || f->type != SettingType::String) {
            return CORE_ERR_INVALID_ARG;
        }
        char* s = *(char**)((u8*)gGlobalPrefs + f->offset);
        r->out = str::Dup(s ? s : "");
        return CORE_OK;
    };
    int32_t res = RunOnDispatcher(&task);
    if (res != CORE_OK) {
        return nullptr;
    }
    return req.out;
}

int32_t settings_set_int(const char* name, int32_t value) {
    if (!name) {
        return CORE_ERR_INVALID_ARG;
    }
    struct Req {
        const char* name;
        int32_t value;
    } req{name, value};
    DispatchTask task{};
    task.ctx = &req;
    task.fn = [](void* c) -> int {
        auto* r = (Req*)c;
        const FieldInfo* f = FindPrefField(r->name, nullptr, nullptr);
        if (!f) {
            return CORE_ERR_NOT_FOUND;
        }
        if (f->type != SettingType::Int) {
            return CORE_ERR_INVALID_ARG;
        }
        *(int*)((u8*)gGlobalPrefs + f->offset) = r->value;
        return CORE_OK;
    };
    return RunOnDispatcher(&task);
}

int32_t settings_set_bool(const char* name, int32_t value) {
    if (!name) {
        return CORE_ERR_INVALID_ARG;
    }
    struct Req {
        const char* name;
        int32_t value;
    } req{name, value};
    DispatchTask task{};
    task.ctx = &req;
    task.fn = [](void* c) -> int {
        auto* r = (Req*)c;
        const FieldInfo* f = FindPrefField(r->name, nullptr, nullptr);
        if (!f) {
            return CORE_ERR_NOT_FOUND;
        }
        if (f->type != SettingType::Bool) {
            return CORE_ERR_INVALID_ARG;
        }
        *(bool*)((u8*)gGlobalPrefs + f->offset) = r->value != 0;
        return CORE_OK;
    };
    return RunOnDispatcher(&task);
}

int32_t settings_set_string(const char* name, const char* value) {
    if (!name) {
        return CORE_ERR_INVALID_ARG;
    }
    struct Req {
        const char* name;
        const char* value;
    } req{name, value};
    DispatchTask task{};
    task.ctx = &req;
    task.fn = [](void* c) -> int {
        auto* r = (Req*)c;
        const FieldInfo* f = FindPrefField(r->name, nullptr, nullptr);
        if (!f) {
            return CORE_ERR_NOT_FOUND;
        }
        if (f->type != SettingType::String) {
            return CORE_ERR_INVALID_ARG;
        }
        char** dst = (char**)((u8*)gGlobalPrefs + f->offset);
        str::ReplaceWithCopy(dst, r->value);
        return CORE_OK;
    };
    return RunOnDispatcher(&task);
}

static Rect* FindPrefRect(GlobalPrefs* prefs, const char* name) {
    if (!prefs || !name) {
        return nullptr;
    }
    if (str::Eq(name, "WindowPos")) {
        return &prefs->windowPos;
    }
    if (str::Eq(name, "SearchUIWindowPos")) {
        return &prefs->searchUIWindowPos;
    }
    return nullptr;
}

int32_t settings_get_rect(const char* name, CoreRect* out) {
    if (!name || !out) {
        return CORE_ERR_INVALID_ARG;
    }
    struct Req {
        const char* name;
        CoreRect* out;
    } req{name, out};
    DispatchTask task{};
    task.ctx = &req;
    task.fn = [](void* c) -> int {
        auto* r = (Req*)c;
        Rect* rect = FindPrefRect(gGlobalPrefs, r->name);
        if (!rect) {
            return CORE_ERR_NOT_FOUND;
        }
        r->out->x = (float)rect->x;
        r->out->y = (float)rect->y;
        r->out->width = (float)rect->dx;
        r->out->height = (float)rect->dy;
        return CORE_OK;
    };
    return RunOnDispatcher(&task);
}

int32_t settings_set_rect(const char* name, float x, float y, float width, float height) {
    if (!name) {
        return CORE_ERR_INVALID_ARG;
    }
    struct Req {
        const char* name;
        float x;
        float y;
        float width;
        float height;
    } req{name, x, y, width, height};
    DispatchTask task{};
    task.ctx = &req;
    task.fn = [](void* c) -> int {
        auto* r = (Req*)c;
        Rect* rect = FindPrefRect(gGlobalPrefs, r->name);
        if (!rect) {
            return CORE_ERR_NOT_FOUND;
        }
        *rect = Rect((int)r->x, (int)r->y, (int)r->width, (int)r->height);
        return CORE_OK;
    };
    return RunOnDispatcher(&task);
}

char* settings_resolve_font(const char* name) {
    return str::Dup(MacResolveFontNameTemp(name));
}

int32_t doc_get_annotations(int32_t docId, CoreAnnotations* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.ptr = out;
    DispatchTask task{};
    task.fn = AnnotationsGetOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r != CORE_OK) {
        ZeroMemory(out, sizeof(*out));
    }
    return r;
}

void core_free_annotations(CoreAnnotations* annotations) {
    if (!annotations) {
        return;
    }
    for (int32_t i = 0; i < annotations->count; i++) {
        CoreAnnotation& a = annotations->items[i];
        free(a.rects);
        free(a.content);
        free(a.author);
    }
    free(annotations->items);
    ZeroMemory(annotations, sizeof(*annotations));
}

int32_t doc_add_annotation(int32_t docId, const CoreAnnotationCreate* create, int32_t* outAnnotId) {
    if (!create) {
        return CORE_ERR_INVALID_ARG;
    }
    if (outAnnotId) {
        *outAnnotId = 0;
    }
    AddAnnotCtx ctx{docId, create, 0};
    DispatchTask task{};
    task.fn = AnnotationsAddOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r == CORE_OK && outAnnotId) {
        *outAnnotId = ctx.outId;
    }
    return r;
}

int32_t doc_update_annotation(int32_t docId, int32_t annotId, const char* content, uint32_t color) {
    UpdateAnnotCtx ctx{docId, annotId, content, color};
    DispatchTask task{};
    task.fn = AnnotationsUpdateOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t doc_delete_annotation(int32_t docId, int32_t annotId) {
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.i32 = annotId;
    DispatchTask task{};
    task.fn = AnnotationsDeleteOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t doc_has_unsaved_annotations(int32_t docId) {
    IdCtx ctx{};
    ctx.docId = docId;
    DispatchTask task{};
    task.fn = AnnotationsHasUnsavedOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r != CORE_OK) {
        return r;
    }
    return ctx.i32;
}

int32_t doc_save_annotations(int32_t docId) {
    IdCtx ctx{};
    ctx.docId = docId;
    DispatchTask task{};
    task.fn = AnnotationsSaveOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t doc_get_bookmarks(int32_t docId, CoreBookmarks* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.ptr = out;
    DispatchTask task{};
    task.fn = BookmarksGetOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r != CORE_OK) {
        ZeroMemory(out, sizeof(*out));
    }
    return r;
}

int32_t doc_add_bookmark(int32_t docId, int32_t pageNo, const char* name) {
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.i32 = pageNo;
    ctx.ptr = (void*)name;
    DispatchTask task{};
    task.fn = BookmarkAddOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t doc_delete_bookmark(int32_t docId, int32_t pageNo) {
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.i32 = pageNo;
    DispatchTask task{};
    task.fn = BookmarkDeleteOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

void core_free_bookmarks(CoreBookmarks* bookmarks) {
    if (!bookmarks) {
        return;
    }
    for (int32_t i = 0; i < bookmarks->count; i++) {
        free(bookmarks->items[i].name);
        free(bookmarks->items[i].pageLabel);
    }
    free(bookmarks->items);
    ZeroMemory(bookmarks, sizeof(*bookmarks));
}

int32_t doc_get_saved_state(int32_t docId, CorePageState* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.ptr = out;
    DispatchTask task{};
    task.fn = DocGetSavedStateOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t doc_save_state(int32_t docId, const CorePageState* state) {
    if (!state) {
        return CORE_ERR_INVALID_ARG;
    }
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.ptr = (void*)state;
    DispatchTask task{};
    task.fn = DocSaveStateOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t recent_files_get(CoreRecentFiles* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    IdCtx ctx{};
    ctx.ptr = out;
    DispatchTask task{};
    task.fn = RecentFilesGetOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r != CORE_OK) {
        ZeroMemory(out, sizeof(*out));
    }
    return r;
}

void core_free_recent_files(CoreRecentFiles* files) {
    if (!files) {
        return;
    }
    for (int32_t i = 0; i < files->count; i++) {
        free(files->items[i].path);
    }
    free(files->items);
    ZeroMemory(files, sizeof(*files));
}

int32_t recent_files_remove(const char* path) {
    if (!path) {
        return CORE_ERR_INVALID_ARG;
    }
    IdCtx ctx{};
    ctx.ptr = (void*)path;
    DispatchTask task{};
    task.fn = RecentFileRemoveOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t recent_files_clear(void) {
    DispatchTask task{};
    task.fn = RecentFilesClearOnDispatcher;
    return RunOnDispatcher(&task);
}

int32_t session_get(CoreSession* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    IdCtx ctx{};
    ctx.ptr = out;
    DispatchTask task{};
    task.fn = SessionGetOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r != CORE_OK) {
        ZeroMemory(out, sizeof(*out));
    }
    return r;
}

void core_free_session(CoreSession* session) {
    if (!session) {
        return;
    }
    for (int32_t i = 0; i < session->count; i++) {
        free(session->tabs[i].path);
    }
    free(session->tabs);
    ZeroMemory(session, sizeof(*session));
}

int32_t session_set(const CoreSessionTab* tabs, int32_t count, int32_t activeIndex) {
    SessionSetReq req{tabs, count, activeIndex};
    DispatchTask task{};
    task.fn = SessionSetOnDispatcher;
    task.ctx = &req;
    return RunOnDispatcher(&task);
}

int32_t theme_set(const char* name) {
    if (!name) {
        return CORE_ERR_INVALID_ARG;
    }
    IdCtx ctx{};
    ctx.ptr = (void*)name;
    DispatchTask task{};
    task.fn = ThemeSetOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t theme_get_info(CoreThemeInfo* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    DispatchTask task{};
    task.ctx = out;
    task.fn = [](void* c) -> int {
        CoreHostThemeInfo((CoreThemeInfo*)c);
        return CORE_OK;
    };
    return RunOnDispatcher(&task);
}

int32_t doc_set_theme(int32_t, int32_t) {
    return CORE_ERR_UNSUPPORTED;
}

int32_t doc_set_zoom(int32_t docId, float zoom) {
    CorePageState st{};
    int32_t r = doc_get_saved_state(docId, &st);
    if (r != CORE_OK) {
        return r;
    }
    snprintf(st.zoom, sizeof(st.zoom), "%.2f%%", (double)(zoom * 100.f));
    return doc_save_state(docId, &st);
}

int32_t doc_goto_page(int32_t docId, int32_t pageNo) {
    CorePageState st{};
    int32_t r = doc_get_saved_state(docId, &st);
    if (r != CORE_OK) {
        return r;
    }
    st.pageNo = pageNo;
    return doc_save_state(docId, &st);
}

void core_set_event_callback(CoreEventCallback cb, void* ctx) {
    pthread_mutex_lock(&gEventMutex);
    gEventCallback = cb;
    gEventCtx = ctx;
    pthread_mutex_unlock(&gEventMutex);
}

int32_t tts_start(const char* text, const char* voice, float rate, int32_t preferEdge) {
    if (!text || !text[0]) {
        return CORE_ERR_INVALID_ARG;
    }
    if (rate <= 0.f) {
        rate = 1.f;
    }
    int prefer = preferEdge != 0 ? 1 : 0;
    MacTtsStart(text, voice ? voice : "", rate, prefer);
    return CORE_OK;
}

int32_t tts_pause(void) {
    return MacTtsPause() == 0 ? CORE_OK : CORE_ERR_INTERNAL;
}

int32_t tts_resume(void) {
    return MacTtsResume() == 0 ? CORE_OK : CORE_ERR_INTERNAL;
}

int32_t tts_stop(void) {
    return MacTtsStop() == 0 ? CORE_OK : CORE_ERR_INTERNAL;
}

int32_t tts_get_state(void) {
    return MacTtsState();
}

char* tts_get_voices_json(void) {
    return MacTtsVoicesJson();
}

int32_t doc_get_media_overlays(int32_t docId, CoreMediaOverlay* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.ptr = out;
    DispatchTask task{};
    task.fn = MediaOverlaysGetOnDispatcher;
    task.ctx = &ctx;
    int32_t r = RunOnDispatcher(&task);
    if (r != CORE_OK) {
        ZeroMemory(out, sizeof(*out));
    }
    return r;
}

void core_free_media_overlays(CoreMediaOverlay* overlays) {
    if (!overlays) {
        return;
    }
    for (int32_t i = 0; i < overlays->count; i++) {
        free(overlays->items[i].textPath);
        free(overlays->items[i].textFragment);
        free(overlays->items[i].audioPath);
    }
    free(overlays->items);
    ZeroMemory(overlays, sizeof(*overlays));
}

int32_t media_overlay_play(int32_t docId, int32_t parIndex, float rate) {
    IdCtx ctx{};
    ctx.docId = docId;
    ctx.i32 = parIndex;
    ctx.f32 = rate > 0.f ? rate : 1.f;
    DispatchTask task{};
    task.fn = MediaPlayOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t media_overlay_pause(void) {
    return MacMediaPause() == 0 ? CORE_OK : CORE_ERR_INTERNAL;
}

int32_t media_overlay_resume(void) {
    return MacMediaResume() == 0 ? CORE_OK : CORE_ERR_INTERNAL;
}

int32_t media_overlay_stop(void) {
    return MacMediaStop() == 0 ? CORE_OK : CORE_ERR_INTERNAL;
}

int32_t media_overlay_get_state(void) {
    return MacMediaState();
}

static void TransferHttpResult(MacHttpResult& src, CoreHttpResponse* out, int32_t rc) {
    out->status = src.status;
    out->body = src.body ? src.body : strdup("");
    out->bodyLen = (int32_t)src.bodyLen;
    out->error = src.error;
    src.body = nullptr;
    src.error = nullptr;
}

int32_t http_request(const char* url, const char* method, const char* headersJson, const char* body, int32_t timeoutMs,
                     CoreHttpResponse* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    MacHttpResult result{};
    int rc = MacHttpRequest(url, method, headersJson, body, timeoutMs, &result);
    if (rc != 0) {
        TransferHttpResult(result, out, rc);
        if (!out->body) {
            out->body = strdup("");
        }
        return CORE_ERR_IO;
    }
    TransferHttpResult(result, out, rc);
    return CORE_OK;
}

int32_t http_download_file(const char* url, const char* destPath, int32_t timeoutMs, CoreHttpResponse* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    MacHttpResult result{};
    int rc = MacHttpDownload(url, destPath, timeoutMs, &result);
    if (rc != 0) {
        TransferHttpResult(result, out, rc);
        if (!out->body) {
            out->body = strdup("");
        }
        return CORE_ERR_IO;
    }
    TransferHttpResult(result, out, rc);
    return CORE_OK;
}

void core_free_http_response(CoreHttpResponse* response) {
    if (!response) {
        return;
    }
    free(response->body);
    free(response->error);
    ZeroMemory(response, sizeof(*response));
}

static char* TrimCopy(const char* start, size_t len) {
    while (len > 0 && (start[0] == ' ' || start[0] == '\t' || start[0] == '\r' || start[0] == '\n')) {
        start++;
        len--;
    }
    while (len > 0 &&
           (start[len - 1] == ' ' || start[len - 1] == '\t' || start[len - 1] == '\r' || start[len - 1] == '\n')) {
        len--;
    }
    char* res = (char*)malloc(len + 1);
    if (!res) {
        return nullptr;
    }
    memcpy(res, start, len);
    res[len] = 0;
    return res;
}

static int CompareVersionStrings(const char* a, const char* b) {
    if (!a) a = "";
    if (!b) b = "";
    if (a[0] == 'v' || a[0] == 'V') a++;
    if (b[0] == 'v' || b[0] == 'V') b++;
    int ai = 0, bi = 0;
    while (a[ai] || b[bi]) {
        long av = 0, bv = 0;
        while (a[ai] >= '0' && a[ai] <= '9') {
            av = av * 10 + (a[ai] - '0');
            ai++;
        }
        while (b[bi] >= '0' && b[bi] <= '9') {
            bv = bv * 10 + (b[bi] - '0');
            bi++;
        }
        if (av != bv) {
            return av < bv ? -1 : 1;
        }
        if (a[ai] == '.') ai++;
        if (b[bi] == '.') bi++;
        if (!a[ai] && !b[bi]) break;
        if (!a[ai]) return -1;
        if (!b[bi]) return 1;
    }
    return 0;
}

int32_t update_check_parse(const char* text, const char* currentVersion, CoreUpdateInfo* out) {
    if (!text || !out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    const char* current = currentVersion && currentVersion[0] ? currentVersion : CORE_CURRENT_VERSION;
    char* latest = nullptr;
    char* dmgUrl = nullptr;
    char* macDmg64 = nullptr;
    char* portableExe64 = nullptr;
    char* notes = nullptr;
    char* notesZh = nullptr;
    const char* p = text;
    while (*p) {
        const char* lineEnd = strchr(p, '\n');
        size_t lineLen = lineEnd ? (size_t)(lineEnd - p) : strlen(p);
        const char* colon = (const char*)memchr(p, ':', lineLen);
        if (colon) {
            char* key = TrimCopy(p, (size_t)(colon - p));
            char* value = TrimCopy(colon + 1, lineLen - (size_t)(colon - p) - 1);
            if (key && value) {
                if (str::Eq(key, "Latest") && !latest)
                    latest = str::Dup(value);
                else if (str::Eq(key, "DmgUrl") && !dmgUrl)
                    dmgUrl = str::Dup(value);
                else if (str::Eq(key, "MacDmg64") && !macDmg64)
                    macDmg64 = str::Dup(value);
                else if (str::Eq(key, "PortableExe64") && !portableExe64)
                    portableExe64 = str::Dup(value);
                else if (str::Eq(key, "Notes") && !notes)
                    notes = str::Dup(value);
                else if (str::Eq(key, "NotesZh") && !notesZh)
                    notesZh = str::Dup(value);
            }
            free(key);
            free(value);
        }
        if (!lineEnd) {
            break;
        }
        p = lineEnd + 1;
    }
    if (!latest || !latest[0]) {
        free(latest);
        free(dmgUrl);
        free(macDmg64);
        free(portableExe64);
        free(notes);
        free(notesZh);
        SetCoreError("update feed missing Latest");
        return CORE_ERR_INVALID_ARG;
    }
    out->currentVersion = str::Dup(current);
    out->latestVersion = latest;
    out->hasUpdate = CompareVersionStrings(latest, current) > 0 ? 1 : 0;
    const char* chosen = dmgUrl ? dmgUrl : macDmg64;
    if (chosen && chosen[0]) {
        out->downloadUrl = str::Dup(chosen);
    } else if (str::StartsWithI(portableExe64 ? portableExe64 : "", "https://github.com/")) {
        out->downloadUrl = str::Dup(portableExe64);
    } else {
        out->downloadUrl = str::Dup("https://github.com/dengxibo/sumatrapdf-plus/releases/latest");
    }
    out->notes = str::Dup(notes ? notes : "");
    out->notesZh = str::Dup(notesZh ? notesZh : "");
    free(dmgUrl);
    free(macDmg64);
    free(portableExe64);
    free(notes);
    free(notesZh);
    return CORE_OK;
}

void core_free_update_info(CoreUpdateInfo* info) {
    if (!info) {
        return;
    }
    free(info->currentVersion);
    free(info->latestVersion);
    free(info->downloadUrl);
    free(info->notes);
    free(info->notesZh);
    ZeroMemory(info, sizeof(*info));
}

int32_t update_check_fetch(const char* feedUrl, const char* currentVersion, CoreUpdateInfo* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    const char* urls[2] = {
        "https://raw.githubusercontent.com/dengxibo/sumatrapdf-plus/main/update-check.txt",
        "https://gitee.com/dengxibo/sumatrapdf-plus/raw/main/update-check.txt",
    };
    int urlCount = (feedUrl && feedUrl[0]) ? 1 : 2;
    int32_t lastRc = CORE_ERR_IO;
    for (int i = 0; i < urlCount; i++) {
        const char* url = (feedUrl && feedUrl[0]) ? feedUrl : urls[i];
        CoreHttpResponse resp{};
        int32_t rc = http_request(url, "GET", nullptr, nullptr, 15000, &resp);
        if (rc != CORE_OK || resp.status != 200 || !resp.body) {
            lastRc = rc != CORE_OK ? rc : CORE_ERR_IO;
            if (rc != CORE_OK) {
                SetCoreError(resp.error ? resp.error : "update check http failed");
            } else {
                char buf[96];
                snprintf(buf, sizeof(buf), "update check HTTP %d", resp.status);
                SetCoreError(buf);
            }
            core_free_http_response(&resp);
            continue;
        }
        int32_t parseRc = update_check_parse(resp.body, currentVersion, out);
        core_free_http_response(&resp);
        if (parseRc == CORE_OK) {
            return CORE_OK;
        }
        lastRc = parseRc;
    }
    return lastRc;
}

char* core_current_version(void) {
    return str::Dup(CORE_CURRENT_VERSION);
}

int32_t doc_save_page_image(int32_t docId, int32_t pageNo, const CoreImageSaveOptions* options, const char* destPath) {
    if (!options || !destPath) {
        return CORE_ERR_INVALID_ARG;
    }
    SaveImageCtx ctx{docId, pageNo, options, destPath, {}};
    DispatchTask task{};
    task.fn = SavePageImageOnDispatcher;
    task.ctx = &ctx;
    return RunOnDispatcher(&task);
}

int32_t crash_logs_list(CoreCrashLogs* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    TempStr dir = MacCrashLogDirTemp();
    out->dir = str::Dup(dir);
    DIR* d = opendir(dir);
    if (!d) {
        return CORE_OK;
    }
    Vec<char*> names;
    struct dirent* ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        if (strncmp(ent->d_name, "crash-", 6) != 0) continue;
        size_t len = strlen(ent->d_name);
        if (len < 5 || strcmp(ent->d_name + len - 4, ".log") != 0) continue;
        names.Append(str::Dup(ent->d_name));
    }
    closedir(d);
    for (int i = 0; i < names.Size(); i++) {
        for (int j = i + 1; j < names.Size(); j++) {
            if (strcmp(names[i], names[j]) < 0) {
                char* tmp = names[i];
                names[i] = names[j];
                names[j] = tmp;
            }
        }
    }
    if (names.Size() > 0) {
        out->names = (char**)calloc((size_t)names.Size(), sizeof(char*));
        if (!out->names) {
            for (char* n : names) str::Free(n);
            return CORE_ERR_INTERNAL;
        }
        out->count = names.Size();
        for (int i = 0; i < names.Size(); i++) {
            out->names[i] = names[i];
        }
    } else {
        for (char* n : names) str::Free(n);
    }
    return CORE_OK;
}

void core_free_crash_logs(CoreCrashLogs* logs) {
    if (!logs) return;
    free(logs->dir);
    for (int32_t i = 0; i < logs->count; i++) {
        free(logs->names[i]);
    }
    free(logs->names);
    ZeroMemory(logs, sizeof(*logs));
}

char* crash_logs_read(const char* name) {
    if (!name || !name[0]) return nullptr;
    TempStr dir = MacCrashLogDirTemp();
    TempStr path = path::JoinTemp(dir, name);
    ByteSlice data = file::ReadFile(path);
    if (!data.data()) {
        return nullptr;
    }
    size_t len = data.size();
    char* text = (char*)malloc(len + 1);
    if (text) {
        memcpy(text, data.data(), len);
        text[len] = 0;
    }
    data.Free();
    return text;
}

int32_t ocr_get_status(CoreOcrStatus* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    TempStr dir = OcrModelsDirTemp();
    out->dir = str::Dup(dir);
    char* missing = nullptr;
    char* err = nullptr;
    int missingCount = OcrModelsCheckMissing(&missing, &err);
    out->missingCount = missingCount < 0 ? 0 : missingCount;
    out->missing = missing ? missing : str::Dup("");
    out->error = err ? err : str::Dup("");
    TempStr runtimePath = path::JoinTemp(dir, "libonnxruntime.dylib");
    out->runtimeReady = file::Exists(runtimePath) ? 1 : 0;
    out->modelsReady = (out->runtimeReady && OcrSidecarLooksPresent()) ? 1 : 0;
    return CORE_OK;
}

void core_free_ocr_status(CoreOcrStatus* status) {
    if (!status) return;
    free(status->dir);
    free(status->missing);
    free(status->error);
    ZeroMemory(status, sizeof(*status));
}

int32_t ocr_download_models(void) {
    char* err = nullptr;
    int rc = OcrModelsEnsure(OcrProgressBridge, &err);
    if (rc != 0) {
        SetCoreError(err && err[0] ? err : "OCR model download failed");
        str::Free(err);
        return CORE_ERR_IO;
    }
    return CORE_OK;
}

int32_t ocr_recognize_page(int32_t docId, int32_t pageNo, float scale, CoreOcrResult* out) {
    if (!out) {
        return CORE_ERR_INVALID_ARG;
    }
    ZeroMemory(out, sizeof(*out));
    OcrPageCtx ctx{docId, pageNo, scale, out};
    DispatchTask task{};
    task.fn = OcrRecognizePageOnDispatcher;
    task.ctx = &ctx;
    int32_t rc = RunOnDispatcher(&task);
    if (rc != CORE_OK) {
        ZeroMemory(out, sizeof(*out));
    }
    return rc;
}

void core_free_ocr_result(CoreOcrResult* result) {
    if (!result) return;
    for (int32_t i = 0; i < result->count; i++) {
        free(result->lines[i].text);
    }
    free(result->lines);
    ZeroMemory(result, sizeof(*result));
}

} // extern "C"
