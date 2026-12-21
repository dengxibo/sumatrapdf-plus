#include "utils/BaseUtil.h"
#include "utils/ThreadUtil.h"

AtomicInt gDangerousThreadCount{0};

static DWORD WINAPI ThreadProc(LPVOID param) {
    auto* fn = (Func0*)param;
    fn->Call();
    delete fn;
    return 0;
}

void SetThreadName(const char* threadName, DWORD threadId) {
    (void)threadName;
    (void)threadId;
}

HANDLE StartThread(const Func0& fn, const char* threadName) {
    (void)threadName;
    auto* copy = new Func0(fn);
    HANDLE h = CreateThread(nullptr, 0, ThreadProc, copy, 0, nullptr);
    if (!h) {
        delete copy;
    }
    return h;
}

void RunAsync(const Func0& fn, const char* threadName) {
    HANDLE h = StartThread(fn, threadName);
    if (h) {
        CloseHandle(h);
    }
}

bool AreDangerousThreadsPending() {
    return AtomicIntGet(&gDangerousThreadCount) > 0;
}
