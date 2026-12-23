#include "crash_mac.h"
#include "utils/FileUtil.h"
#include "AppTools.h"

#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t gInCrash = 0;
static char gCrashLogPath[1024];

static const char* SignalName(int sig) {
    switch (sig) {
        case SIGSEGV:
            return "SIGSEGV";
        case SIGABRT:
            return "SIGABRT";
        case SIGBUS:
            return "SIGBUS";
        case SIGILL:
            return "SIGILL";
        case SIGFPE:
            return "SIGFPE";
        case SIGTRAP:
            return "SIGTRAP";
        default:
            return "SIGNAL";
    }
}

static void WriteAll(int fd, const char* data, size_t len) {
    while (len > 0) {
        ssize_t n = write(fd, data, len);
        if (n <= 0) break;
        data += n;
        len -= (size_t)n;
    }
}

static void WriteCrashReport(int sig, const char* extra) {
    TempStr dir = MacCrashLogDirTemp();
    if (!dir::Exists(dir)) {
        dir::CreateAll(dir);
    }
    time_t now = time(nullptr);
    struct tm tmBuf{};
    localtime_r(&now, &tmBuf);
    char stamp[32]{};
    strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tmBuf);
    snprintf(gCrashLogPath, sizeof(gCrashLogPath), "%s/crash-%s-%d.log", dir, stamp, (int)getpid());
    int fd = open(gCrashLogPath, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (fd < 0) return;
    char header[512]{};
    int n = snprintf(header, sizeof(header), "SumatraPDF Plus crash report\nsignal: %s (%d)\npid: %d\ntime: %s\n",
                     SignalName(sig), sig, (int)getpid(), ctime(&now));
    if (n > 0) WriteAll(fd, header, (size_t)n);
    if (extra && extra[0]) {
        WriteAll(fd, "detail: ", 8);
        WriteAll(fd, extra, strlen(extra));
        WriteAll(fd, "\n", 1);
    }
    WriteAll(fd, "\nbacktrace:\n", 12);
    void* frames[64];
    int count = backtrace(frames, 64);
    backtrace_symbols_fd(frames, count, fd);
    close(fd);
}

static void CrashSignalHandler(int sig) {
    if (gInCrash) {
        signal(sig, SIG_DFL);
        raise(sig);
        return;
    }
    gInCrash = 1;
    WriteCrashReport(sig, nullptr);
    signal(sig, SIG_DFL);
    raise(sig);
}

void MacCrashInstallHandler() {
    struct sigaction action{};
    action.sa_handler = CrashSignalHandler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESETHAND | SA_NODEFER;
    sigaction(SIGSEGV, &action, nullptr);
    sigaction(SIGABRT, &action, nullptr);
    sigaction(SIGBUS, &action, nullptr);
    sigaction(SIGILL, &action, nullptr);
    sigaction(SIGFPE, &action, nullptr);
    sigaction(SIGTRAP, &action, nullptr);
}

TempStr MacCrashLogDirTemp() {
    const char* env = getenv("SUMATRA_CRASH_LOG_DIR");
    if (env && env[0]) {
        return str::DupTemp(env);
    }
    TempStr appDir = GetAppDataDirTemp();
    return path::JoinTemp(appDir, "logs");
}
