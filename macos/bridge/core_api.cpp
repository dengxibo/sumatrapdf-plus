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
#include "TextSelection.h"
#include "EngineAll.h"
#include "TextSearch.h"
#include "../platform/settings_mac.h"
#include "../platform/gdi_mac.h"
#include "../platform/task_mac.h"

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
    int32_t docId;
};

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
    EngineBase* engine = CreateEngineFromFile(c->path, nullptr, true);
    if (!engine) {
        SetCoreError("failed to open document");
        return CORE_ERR_INTERNAL;
    }
    EngineMupdfSetReflowLoadWhenForeground(engine, true);
    auto* s = new DocSession();
    s->id = gNextSessionId++;
    s->engine = engine;
    s->path = str::Dup(c->path);
    gSessions.Append(s);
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
    RenderPageArgs args(req->pageNo, req->zoom, req->rotation, nullptr, RenderTarget::View, nullptr);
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
    if (!outDocId) {
        return CORE_ERR_INVALID_ARG;
    }
    *outDocId = 0;
    OpenCtx ctx{path, 0};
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

int32_t doc_get_annotations(int32_t, int32_t, void**) {
    return CORE_ERR_UNSUPPORTED;
}

int32_t doc_add_annotation(int32_t, const void*) {
    return CORE_ERR_UNSUPPORTED;
}

int32_t doc_delete_annotation(int32_t, int32_t) {
    return CORE_ERR_UNSUPPORTED;
}

int32_t doc_get_bookmarks(int32_t, char**) {
    return CORE_ERR_UNSUPPORTED;
}

int32_t doc_set_bookmarks(int32_t, const char*) {
    return CORE_ERR_UNSUPPORTED;
}

int32_t doc_set_theme(int32_t, int32_t) {
    return CORE_ERR_UNSUPPORTED;
}

int32_t doc_set_zoom(int32_t, float) {
    return CORE_ERR_UNSUPPORTED;
}

int32_t doc_goto_page(int32_t, int32_t) {
    return CORE_ERR_UNSUPPORTED;
}

void core_set_event_callback(CoreEventCallback, void*) {}

} // extern "C"
