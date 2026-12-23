#include "utils/BaseUtil.h"
#include "utils/UITask.h"
#include "task_mac.h"

#include <pthread.h>

namespace {

struct TaskQueue {
    Vec<Func0> items;
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
    pthread_t owner = 0;
    bool initialized = false;
};

TaskQueue gQueue;

void EnsureInitializedLocked() {
    if (!gQueue.initialized) {
        gQueue.owner = pthread_self();
        gQueue.initialized = true;
    }
}

} // namespace

void MacUiTaskWaitForWork() {
    pthread_mutex_lock(&gQueue.mutex);
    while (gQueue.items.Size() == 0) {
        pthread_cond_wait(&gQueue.cond, &gQueue.mutex);
    }
    pthread_mutex_unlock(&gQueue.mutex);
}

void MacUiTaskWakeAll() {
    pthread_mutex_lock(&gQueue.mutex);
    pthread_cond_broadcast(&gQueue.cond);
    pthread_mutex_unlock(&gQueue.mutex);
}

namespace uitask {

void Initialize() {
    pthread_mutex_lock(&gQueue.mutex);
    gQueue.owner = pthread_self();
    gQueue.initialized = true;
    pthread_mutex_unlock(&gQueue.mutex);
}

void Destroy() {
    pthread_mutex_lock(&gQueue.mutex);
    gQueue.items.Clear();
    gQueue.initialized = false;
    gQueue.owner = 0;
    pthread_mutex_unlock(&gQueue.mutex);
}

bool IsMainUIThread() {
    pthread_mutex_lock(&gQueue.mutex);
    bool result = gQueue.initialized && pthread_equal(gQueue.owner, pthread_self());
    pthread_mutex_unlock(&gQueue.mutex);
    return result;
}

void DrainQueue() {
    for (;;) {
        pthread_mutex_lock(&gQueue.mutex);
        if (gQueue.items.Size() == 0) {
            pthread_mutex_unlock(&gQueue.mutex);
            return;
        }
        Func0 fn = gQueue.items[0];
        gQueue.items.RemoveAt(0);
        pthread_mutex_unlock(&gQueue.mutex);
        fn.Call();
    }
}

void Post(const Func0& fn, Kind) {
    pthread_mutex_lock(&gQueue.mutex);
    EnsureInitializedLocked();
    gQueue.items.Append(fn);
    pthread_cond_broadcast(&gQueue.cond);
    pthread_mutex_unlock(&gQueue.mutex);
}

void PostOptimized(const Func0& fn, Kind kind) {
    Post(fn, kind);
}

struct InvokeState {
    Func0 fn;
    HANDLE done;
};

void Invoke(const Func0& fn, Kind kind) {
    if (IsMainUIThread()) {
        fn.Call();
        return;
    }
    pthread_mutex_lock(&gQueue.mutex);
    bool initialized = gQueue.initialized;
    pthread_mutex_unlock(&gQueue.mutex);
    if (!initialized) {
        fn.Call();
        return;
    }
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    InvokeState state{fn, done};
    Func0 wrapper = MkFunc0<void>([](void* ctx) {
        auto* s = (InvokeState*)ctx;
        s->fn.Call();
        SetEvent(s->done);
    }, &state);
    Post(wrapper, kind);
    WaitForSingleObject(done, INFINITE);
    CloseHandle(done);
}

} // namespace uitask
