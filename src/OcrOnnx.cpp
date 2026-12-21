/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/FileUtil.h"
#include "utils/ScopedWin.h"
#include "utils/ThreadUtil.h"
#include "utils/Timer.h"
#include "utils/WinUtil.h"
#include "utils/OcrArgMax.h"

#include "OcrOnnx.h"
#include "Settings.h"
#include "GlobalPrefs.h"

#include "utils/Log.h"

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4100)
#endif
#include "../ext/onnxruntime/onnxruntime_c_api.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

void FreeOcrBoxes(Vec<OcrBox>& boxes) {
    for (auto& b : boxes) {
        str::Free(b.text);
        b.text = nullptr;
        free(b.charX);
        b.charX = nullptr;
        b.nChar = 0;
    }
    boxes.Reset();
}

static Mutex gOcrLock;
static HMODULE gOrtMod = nullptr;
static const OrtApi* gApi = nullptr;
static const OrtApiBase* gApiBase = nullptr;
static OrtEnv* gEnv = nullptr;
static OrtSessionOptions* gOpts = nullptr;
static int gIntraOpThreads = 0;
static OrtMemoryInfo* gMem = nullptr;
static OrtAllocator* gAlloc = nullptr;
static bool gRuntimeTried = false;
static bool gRuntimeOk = false;
static bool gOrtTried = false;
static bool gOrtReady = false;
static bool gForceProfile = false;
static OcrProfile gForcedProfile = OcrProfile::Balanced;
// Per-thread coarse-det switch for the TOC discovery pass (see DetParamsFor).
static thread_local bool tl_tocCoarseDet = false;
static bool gLoggedGenericRec = false;
static char gMissingHint[512] = {};
static char gLastError[512] = {};
static char* gOrtVersion = nullptr;
static OrtSession* gOrientation = nullptr;
static char* gOrientationIn = nullptr;
static char* gOrientationOut = nullptr;
static bool gOrientationTried = false;

static constexpr int kOcrMaxSlots = 8;
static constexpr int kOcrProfileCount = 3;
static constexpr int kOcrRecBatchMax = 16;

// REC batch size for one inference call. SUMATRA_OCR_RECBATCH overrides the
// default (8) so batch=1/4/6/8 can be benchmarked; clamped to [1,16] and
// further clamped by what the rec model actually accepts at runtime.
static int OcrRecBatchSize() {
    static int cached = 0;
    if (!cached) {
        int v = 8;
        char env[16]{};
        if (GetEnvironmentVariableA("SUMATRA_OCR_RECBATCH", env, dimof(env)) > 0) {
            int parsed = atoi(env);
            if (parsed >= 1 && parsed <= kOcrRecBatchMax) {
                v = parsed;
            }
        }
        cached = v;
    }
    return cached;
}

struct OcrOrtBundle {
    OrtSession* det = nullptr;
    OrtSession* rec = nullptr;
    OrtSession* cls = nullptr;
    char* detIn = nullptr;
    char* detOut = nullptr;
    char* recIn = nullptr;
    char* recOut = nullptr;
    char* clsIn = nullptr;
    char* clsOut = nullptr;
};

struct OcrDetParams {
    int limitSideLen = 960;
    bool limitMin = false;
    int maxSideLen = 0;
    float thresh = 0.3f;
    float boxThresh = 0.5f;
    float unclipRatio = 1.6f;
    bool dilation = false;
};

struct OcrProfileState {
    bool resolveTried = false;
    bool resolved = false;
    bool loadTried = false;
    bool loadOk = false;
    OcrProfile requested = OcrProfile::Fast;
    OcrProfile actual = OcrProfile::Fast;
    char* detPath = nullptr;
    char* recPath = nullptr;
    char* dictPath = nullptr;
    char* clsPath = nullptr;
    StrVec keys;
    int recClassCount = 0;
    int recMaxBatch = 1;
    int clsMaxBatch = 1;
    OcrOrtBundle bundles[kOcrMaxSlots];
    bool slotBusy[kOcrMaxSlots]{};
    int slotCount = 0;
    HANDLE slotSem = nullptr;
    double loadMs = 0;
};

static OcrProfileState gProfiles[kOcrProfileCount];
static HANDLE gOcrIdleTimer = nullptr;
static bool gOcrIdleStopped = false;
static ULONGLONG gOcrLastUse = 0;
static constexpr DWORD kOcrIdleMs = 30000;
static char* gSharedClsPath = nullptr;

static const char* kClsNames[] = {"cls.onnx", "ch_ppocr_mobile_v2.0_cls_infer.onnx",
                                  "ch_ppocr_mobile_v2.0_cls_mobile.onnx", nullptr};

static bool InitRuntimeLocked();
static bool EnsureOrientationLocked();

#if OS_WIN
static const char* kOrtLibraryName = "onnxruntime.dll";
#else
static const char* kOrtLibraryName = "libonnxruntime.dylib";
#endif

char* OcrSidecarDirTemp() {
#if OS_WIN
    TempStr exeDir = GetSelfExeDirTemp();
    TempStr nextToExe = path::JoinTemp(exeDir, "ocr");
    if (dir::Exists(nextToExe)) {
        return nextToExe;
    }
    TempStr up = path::JoinTemp(exeDir, "..", "..");
    TempStr repoOcr = path::JoinTemp(up, "ocr");
    if (dir::Exists(repoOcr)) {
        return path::NormalizeTemp(repoOcr);
    }
    return nextToExe;
#else
    const char* envDir = getenv("SUMATRA_OCR_DIR");
    if (envDir && envDir[0]) {
        return str::Dup(envDir);
    }
    const char* home = getenv("HOME");
    TempStr appDir = str::FormatTemp("%s/Library/Application Support/SumatraPDF Plus/ocr", home ? home : "/tmp");
    TempStr exeDir = GetSelfExeDirTemp();
    TempStr candidates[] = {
        str::FormatTemp("%s/../Resources/ocr", exeDir),
        str::FormatTemp("%s/ocr", exeDir),
        str::FormatTemp("%s/../../../resources/ocr", exeDir),
        str::DupTemp("macos/resources/ocr"),
    };
    static const char* kBundleFiles[] = {
        kOrtLibraryName,
        "PP-OCRv6_det_tiny.onnx",
        "PP-OCRv6_rec_tiny.onnx",
        "ppocrv6_tiny_dict.txt",
        nullptr,
    };
    for (TempStr candidate : candidates) {
        TempStr runtime = path::JoinTemp(candidate, kOrtLibraryName);
        if (!file::Exists(runtime)) continue;
        if (!dir::Exists(appDir)) {
            dir::CreateAll(appDir);
        }
        for (int i = 0; kBundleFiles[i]; i++) {
            TempStr src = path::JoinTemp(candidate, kBundleFiles[i]);
            if (!file::Exists(src)) continue;
            TempStr dst = path::JoinTemp(appDir, kBundleFiles[i]);
            bool needCopy = !file::Exists(dst) || file::GetSize(dst) != file::GetSize(src);
            if (needCopy && !file::Copy(dst, src, false)) {
                logf("OcrOnnx: failed to copy bundled %s to %s\n", kBundleFiles[i], appDir);
            }
        }
        break;
    }
    return appDir;
#endif
}

static bool FileInDir(const char* dir, const char* name) {
    if (!dir || !name) {
        return false;
    }
    TempStr p = path::JoinTemp(dir, name);
    return file::Exists(p);
}

static char* FindNamedFileTemp(const char* dir, const char** names) {
    for (int i = 0; names[i]; i++) {
        TempStr p = path::JoinTemp(dir, names[i]);
        if (file::Exists(p)) {
            return p;
        }
    }
    return nullptr;
}

static void SetMissingHint(const char* dir) {
    str::BufSet(gMissingHint, dimof(gMissingHint),
                "OCR models not found. Put onnxruntime.dll and PP-OCRv6 models in: ");
    str::BufAppend(gMissingHint, dimof(gMissingHint), dir ? dir : "ocr");
}

static void SetOcrError(const char* msg) {
    str::BufSet(gLastError, dimof(gLastError), msg ? msg : "");
}

static OcrVcRuntimeProblem gVcRuntimeProblem = OcrVcRuntimeProblem::None;

OcrVcRuntimeProblem OcrVcRuntimeProblemDetected() {
    return gVcRuntimeProblem;
}

// onnxruntime.dll links the Visual C++ runtime dynamically (dumpbin /dependents).
// Fresh or upgraded Windows installs often lack it; LoadLibrary then only says
// "module not found", which users cannot act on.
static bool VcRuntimeDllsLoadable(const char* ortDir) {
    const char* names[] = {
        "vcruntime140.dll",
        "msvcp140.dll",
        "msvcp140_1.dll",
#if !defined(_M_IX86)
        "vcruntime140_1.dll",
#endif
    };
    for (const char* name : names) {
        // Same search onnxruntime.dll gets with LOAD_WITH_ALTERED_SEARCH_PATH:
        // a copy next to it wins over the system one.
        TempStr local = path::JoinTemp(ortDir, name);
        HMODULE m = file::Exists(local) ? LoadLibraryExW(ToWStrTemp(local), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)
                                        : LoadLibraryW(ToWStrTemp(name));
        if (!m) {
            logf("OcrOnnx: Visual C++ runtime %s not loadable %#x\n", name, GetLastError());
            return false;
        }
        FreeLibrary(m);
    }
    return true;
}

static OcrVcRuntimeProblem DiagnoseOrtLoadFailure(const char* ortDir, DWORD err) {
    if (!VcRuntimeDllsLoadable(ortDir)) {
        return OcrVcRuntimeProblem::Missing;
    }
    // All runtime DLLs load, but onnxruntime needs exports or init from a newer one.
    if (err == ERROR_PROC_NOT_FOUND || err == ERROR_DLL_INIT_FAILED) {
        return OcrVcRuntimeProblem::Outdated;
    }
    return OcrVcRuntimeProblem::None;
}

const char* OcrLastError() {
    return gLastError[0] ? gLastError : nullptr;
}

const char* OcrModelsMissingHint() {
    if (!gMissingHint[0]) {
        SetMissingHint(OcrSidecarDirTemp());
    }
    return gMissingHint;
}

const char* OcrProfileName(OcrProfile profile) {
    switch (profile) {
        case OcrProfile::Fast:
            return "Fast";
        case OcrProfile::Balanced:
            return "Balanced";
        case OcrProfile::Hybrid:
            return "Hybrid";
    }
    return "Unknown";
}

void OcrSetForcedProfile(OcrProfile profile, bool enable) {
    gForceProfile = enable;
    gForcedProfile = profile;
}

void OcrSetTocCoarseDet(bool enable) {
    tl_tocCoarseDet = enable;
}

static OcrProfile ParseProfileEnv(const char* s) {
    if (!s || !s[0]) {
        return OcrProfile::Fast;
    }
    if (str::EqI(s, "fast") || str::EqI(s, "tiny")) {
        return OcrProfile::Fast;
    }
    if (str::EqI(s, "balanced") || str::EqI(s, "small")) {
        return OcrProfile::Balanced;
    }
    if (str::EqI(s, "hybrid")) {
        return OcrProfile::Hybrid;
    }
    return OcrProfile::Fast;
}

OcrProfile GetOcrProfileForOperation(OcrOperation op) {
    if (op == OcrOperation::Toc) {
        // TOC discovery is a structural coarse pass. The geometry scorer
        // validates candidate pages afterwards, so do not make the user wait
        // for the Small models across the whole front matter.
        return OcrProfile::Fast;
    }
    if (gForceProfile) {
        return gForcedProfile;
    }
    char env[64]{};
    DWORD n = GetEnvironmentVariableA("SUMATRA_OCR_PROFILE", env, dimof(env));
    if (n > 0 && n < dimof(env)) {
        return ParseProfileEnv(env);
    }
    switch (op) {
        case OcrOperation::CurrentPage:
        case OcrOperation::Region:
            // Region OCR is an explicit user action: accuracy-first (Balanced =
            // small det + small rec, the most accurate profile this build ships).
            return OcrProfile::Balanced;
        case OcrOperation::Auto:
            // Auto OCR is a latency-first interactive feature (page becomes
            // selectable while reading): always the fastest Tiny pair.
            return OcrProfile::Fast;
        case OcrOperation::AllPages:
        case OcrOperation::SaveSearchable:
            if (gGlobalPrefs && gGlobalPrefs->ocrFullDocumentMode &&
                str::EqI(gGlobalPrefs->ocrFullDocumentMode, "accurate")) {
                return OcrProfile::Balanced;
            }
            return OcrProfile::Fast;
        case OcrOperation::Toc:
            return OcrProfile::Balanced;
    }
    return OcrProfile::Balanced;
}

static OcrDetParams DetParamsFor(OcrProfile) {
    OcrDetParams p;
    // RapidOCR >= 3.9 PP-OCRv6: limit_type=min, 736; thresh/unclip/dilation
    // from config.yaml. Global.max_side_len is 2000 for camera photos.
    // PDF pages are already rasterized to ~1920; running det at that size makes
    // Small ~3.5s/page. Cap at 960 so Tiny/Hybrid stay interactive.
    // Min-side 736 still upscales small clips.
    p.limitSideLen = 736;
    p.limitMin = true;
    p.maxSideLen = 960;
    if (tl_tocCoarseDet) {
        // TOC discovery only needs page structure (indentation, dot leaders,
        // page-number columns), not readable text: a 560 min-side det input
        // has ~42% fewer pixels than 736. Text accuracy is irrelevant here —
        // the AI pass reads the original render, not this OCR.
        p.limitSideLen = 560;
        p.maxSideLen = 720;
    }
    p.thresh = 0.3f;
    p.boxThresh = 0.5f;
    p.unclipRatio = 1.6f;
    p.dilation = true;
    return p;
}

static void OrtFail(OrtStatus* st, const char* what) {
    if (!st) {
        return;
    }
    const char* msg = gApi ? gApi->GetErrorMessage(st) : "";
    str::BufSet(gLastError, dimof(gLastError), what);
    str::BufAppend(gLastError, dimof(gLastError), ": ");
    str::BufAppend(gLastError, dimof(gLastError), msg ? msg : "");
    gApi->ReleaseStatus(st);
}

static int OnnxIrVersion(const char* path) {
    if (!path) {
        return 0;
    }
    ByteSlice d = file::ReadFile(path);
    if (!d || d.size() < 3) {
        if (d) {
            d.Free();
        }
        return 0;
    }
    const u8* p = (const u8*)d.data();
    int ver = 0;
    if (p[0] == 0x08) {
        ver = p[1] & 0x7f;
        if (p[1] & 0x80 && d.size() > 2) {
            ver |= (p[2] & 0x7f) << 7;
        }
    }
    d.Free();
    return ver;
}

static OrtSession* LoadSession(const char* pathUtf8) {
    if (!pathUtf8 || !gApi || !gEnv || !gOpts) {
        return nullptr;
    }
    WCHAR wpath[MAX_PATH * 2]{};
    int n = MultiByteToWideChar(CP_UTF8, 0, pathUtf8, -1, wpath, dimof(wpath));
    if (n <= 0) {
        return nullptr;
    }
    OrtSession* session = nullptr;
#if OS_WIN
    OrtStatus* st = gApi->CreateSession(gEnv, wpath, gOpts, &session);
#else
    (void)wpath;
    OrtStatus* st = gApi->CreateSession(gEnv, pathUtf8, gOpts, &session);
#endif
    if (st) {
        OrtFail(st, pathUtf8);
        return nullptr;
    }
    return session;
}

static int CpuLogicalCount() {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    int n = (int)si.dwNumberOfProcessors;
    if (n < 1) {
        n = 1;
    }
    return n;
}

// Latency-first thread budget for OCR: leave a couple of cores to the UI /
// render pipeline so paging never stutters, then split the remaining budget
// between a few session slots and 2 intra-op threads per session. Fewer slots
// with more intra-op threads per session makes a SINGLE page finish faster
// (det runs in parallel) than many single-threaded slots competing for cores.
static int OcrThreadBudget() {
    int budget = CpuLogicalCount() - 2;
    return budget < 1 ? 1 : budget;
}

static int DesiredOcrSlotCount() {
    int slots = OcrThreadBudget() / 2;
    if (slots < 1) {
        slots = 1;
    }
    if (slots > 3) {
        slots = 3;
    }
    // Wide machines can afford a 4th slot while still leaving half the cores
    // to the UI (4 slots x 2 intra threads = 8 OCR threads).
    if (CpuLogicalCount() >= 12 && slots < 4) {
        slots = 4;
    }
    return slots;
}

int OcrInferenceSlotCount() {
    return DesiredOcrSlotCount();
}

static char* OrtDupName(OrtSession* session, bool input, size_t index) {
    if (!session || !gApi || !gAlloc) {
        return nullptr;
    }
    char* name = nullptr;
    OrtStatus* st = nullptr;
    if (input) {
        st = gApi->SessionGetInputName(session, index, gAlloc, &name);
    } else {
        st = gApi->SessionGetOutputName(session, index, gAlloc, &name);
    }
    if (st) {
        OrtFail(st, "SessionGetName");
        return nullptr;
    }
    char* copy = str::Dup(name);
    gApi->AllocatorFree(gAlloc, name);
    return copy;
}

static bool LogAndCacheIo(OrtSession* session, const char* tag, char** firstIn, char** firstOut, int* lastOutDim) {
    if (!session || !gApi) {
        return false;
    }
    size_t nIn = 0, nOut = 0;
    OrtStatus* st = gApi->SessionGetInputCount(session, &nIn);
    if (st) {
        OrtFail(st, "SessionGetInputCount");
        return false;
    }
    st = gApi->SessionGetOutputCount(session, &nOut);
    if (st) {
        OrtFail(st, "SessionGetOutputCount");
        return false;
    }
    logf("OcrOnnx: %s inputs=%zu outputs=%zu\n", tag, nIn, nOut);
    if (nIn < 1 || nOut < 1) {
        SetOcrError("ONNX session has no input/output");
        return false;
    }
    *firstIn = OrtDupName(session, true, 0);
    *firstOut = OrtDupName(session, false, 0);
    if (!*firstIn || !*firstOut) {
        return false;
    }

    auto logOne = [&](bool input, size_t i) {
        char* name = OrtDupName(session, input, i);
        OrtTypeInfo* ti = nullptr;
        if (input) {
            st = gApi->SessionGetInputTypeInfo(session, i, &ti);
        } else {
            st = gApi->SessionGetOutputTypeInfo(session, i, &ti);
        }
        if (st) {
            OrtFail(st, "SessionGetTypeInfo");
            str::Free(name);
            return;
        }
        const OrtTensorTypeAndShapeInfo* info = nullptr;
        st = gApi->CastTypeInfoToTensorInfo(ti, &info);
        if (st) {
            OrtFail(st, "CastTypeInfoToTensorInfo");
            gApi->ReleaseTypeInfo(ti);
            str::Free(name);
            return;
        }
        size_t rank = 0;
        gApi->GetDimensionsCount(info, &rank);
        int64_t dims[8]{};
        if (rank > dimof(dims)) {
            rank = dimof(dims);
        }
        gApi->GetDimensions(info, dims, rank);
        char buf[128]{};
        str::BufSet(buf, dimof(buf), "[");
        for (size_t d = 0; d < rank; d++) {
            char one[32]{};
            snprintf(one, dimof(one), "%s%lld", d ? "," : "", (long long)dims[d]);
            str::BufAppend(buf, dimof(buf), one);
        }
        str::BufAppend(buf, dimof(buf), "]");
        logf("OcrOnnx:   %s[%zu] name=%s shape=%s\n", input ? "in" : "out", i, name ? name : "?", buf);
        if (!input && lastOutDim && rank > 0) {
            *lastOutDim = (int)dims[rank - 1];
        }
        gApi->ReleaseTypeInfo(ti);
        str::Free(name);
    };

    for (size_t i = 0; i < nIn && i < 4; i++) {
        logOne(true, i);
    }
    for (size_t i = 0; i < nOut && i < 4; i++) {
        logOne(false, i);
    }
    return true;
}

// Largest batch dimension the session's first input accepts. A negative dim
// (-1 or symbolic) means dynamic batch; PP-OCR rec/cls exports are dynamic,
// hand-converted models can be pinned to 1 (then REC batching is disabled).
static int ProbeInputMaxBatch(OrtSession* session) {
    if (!session || !gApi) {
        return 1;
    }
    OrtTypeInfo* ti = nullptr;
    OrtStatus* st = gApi->SessionGetInputTypeInfo(session, 0, &ti);
    if (st) {
        OrtFail(st, "SessionGetInputTypeInfo");
        return 1;
    }
    const OrtTensorTypeAndShapeInfo* info = nullptr;
    st = gApi->CastTypeInfoToTensorInfo(ti, &info);
    if (st) {
        OrtFail(st, "CastTypeInfoToTensorInfo");
        gApi->ReleaseTypeInfo(ti);
        return 1;
    }
    size_t rank = 0;
    gApi->GetDimensionsCount(info, &rank);
    int64_t dim0 = rank > 0 ? -1 : 1;
    if (rank > 0) {
        gApi->GetDimensions(info, &dim0, 1);
    }
    gApi->ReleaseTypeInfo(ti);
    if (dim0 < 0) {
        return kOcrRecBatchMax;
    }
    if (dim0 == 0 || dim0 > kOcrRecBatchMax) {
        return kOcrRecBatchMax;
    }
    return (int)dim0;
}

static bool EnsureOrientationLocked() {
    if (gOrientationTried) {
        return gOrientation && gOrientationIn && gOrientationOut;
    }
    gOrientationTried = true;
    if (!InitRuntimeLocked()) {
        return false;
    }
    TempStr path = path::JoinTemp(OcrSidecarDirTemp(), "rapid_orientation.onnx");
    if (!file::Exists(path)) {
        logf("OcrOnnx: optional rapid_orientation.onnx not present\n");
        return false;
    }
    gOrientation = LoadSession(path);
    if (!gOrientation || !LogAndCacheIo(gOrientation, "orientation", &gOrientationIn, &gOrientationOut, nullptr)) {
        logf("OcrOnnx: failed to load rapid_orientation.onnx\n");
        return false;
    }
    logf("OcrOnnx: page orientation model: rapid_orientation.onnx (IR %d)\n", OnnxIrVersion(path));
    return true;
}

static bool CopyBundleIoNames(const OcrOrtBundle* src, OcrOrtBundle* dst) {
    if (!src || !dst || !src->detIn || !src->detOut || !src->recIn || !src->recOut) {
        return false;
    }
    // Each slot releases its names independently during idle reclamation.
    str::ReplaceWithCopy(&dst->detIn, src->detIn);
    str::ReplaceWithCopy(&dst->detOut, src->detOut);
    str::ReplaceWithCopy(&dst->recIn, src->recIn);
    str::ReplaceWithCopy(&dst->recOut, src->recOut);
    str::ReplaceWithCopy(&dst->clsIn, src->clsIn);
    str::ReplaceWithCopy(&dst->clsOut, src->clsOut);
    return dst->detIn && dst->detOut && dst->recIn && dst->recOut;
}

static bool CacheSessionNames(OcrOrtBundle* b, int* recClassCount) {
    if (!b || !b->det || !b->rec) {
        return false;
    }
    int detLast = 0;
    int recLast = 0;
    if (!LogAndCacheIo(b->det, "det", &b->detIn, &b->detOut, &detLast)) {
        return false;
    }
    if (!LogAndCacheIo(b->rec, "rec", &b->recIn, &b->recOut, &recLast)) {
        return false;
    }
    if (b->cls) {
        int clsLast = 0;
        LogAndCacheIo(b->cls, "cls", &b->clsIn, &b->clsOut, &clsLast);
    }
    if (recClassCount) {
        *recClassCount = recLast;
    }
    return b->detIn && b->detOut && b->recIn && b->recOut;
}

static void ClearBundleLocked(OcrOrtBundle* b) {
    if (b->det) gApi->ReleaseSession(b->det);
    if (b->rec) gApi->ReleaseSession(b->rec);
    if (b->cls) gApi->ReleaseSession(b->cls);
    str::Free(b->detIn);
    str::Free(b->detOut);
    str::Free(b->recIn);
    str::Free(b->recOut);
    str::Free(b->clsIn);
    str::Free(b->clsOut);
    *b = {};
}

static void CALLBACK ReleaseIdleOcrSessions(void*, BOOLEAN) {
    gOcrLock.Lock();
    bool busy = false;
    for (const auto& profile : gProfiles) {
        for (bool slotBusy : profile.slotBusy) busy |= slotBusy;
    }
    if (!busy && gOcrLastUse && GetTickCount64() - gOcrLastUse >= kOcrIdleMs) {
        for (auto& profile : gProfiles) {
            for (auto& bundle : profile.bundles) ClearBundleLocked(&bundle);
        }
        gOcrLastUse = 0;
        logf("OcrOnnx: released idle OCR sessions\n");
    }
    gOcrLock.Unlock();
}

void OcrStopIdleCleanup() {
    gOcrLock.Lock();
    gOcrIdleStopped = true;
    HANDLE timer = gOcrIdleTimer;
    gOcrIdleTimer = nullptr;
    gOcrLock.Unlock();
    if (timer) DeleteTimerQueueTimer(nullptr, timer, INVALID_HANDLE_VALUE);
}

static bool EnsureBundleLocked(OcrProfileState* st, int i) {
    if (!st || i < 0 || i >= st->slotCount) {
        return false;
    }
    OcrOrtBundle* b = &st->bundles[i];
    if (b->det && b->rec) {
        return true;
    }
    if (!st->detPath || !st->recPath) {
        return false;
    }
    LARGE_INTEGER t0 = TimeGet();
    b->det = LoadSession(st->detPath);
    b->rec = LoadSession(st->recPath);
    if (st->clsPath) {
        b->cls = LoadSession(st->clsPath);
    }
    if (!b->det || !b->rec) {
        ClearBundleLocked(b);
        return false;
    }
    if (i > 0 && st->bundles[0].detIn) {
        if (!CopyBundleIoNames(&st->bundles[0], b)) {
            ClearBundleLocked(b);
            return false;
        }
    } else {
        int recClass = 0;
        if (!CacheSessionNames(b, &recClass)) {
            ClearBundleLocked(b);
            return false;
        }
        st->recClassCount = recClass;
        st->recMaxBatch = ProbeInputMaxBatch(b->rec);
        st->clsMaxBatch = b->cls ? ProbeInputMaxBatch(b->cls) : 1;
        logf("OcrOnnx: rec dynamic-batch max=%d cls max=%d (recBatch env=%d)\n", st->recMaxBatch, st->clsMaxBatch,
             OcrRecBatchSize());
    }
    logf("OcrOnnx: OCR slot %d session load %.1f ms\n", i + 1, TimeSinceInMs(t0));
    gOcrLastUse = GetTickCount64();
    if (!gOcrIdleTimer && !gOcrIdleStopped) {
        CreateTimerQueueTimer(&gOcrIdleTimer, nullptr, ReleaseIdleOcrSessions, nullptr, 5000, 5000, WT_EXECUTEDEFAULT);
    }
    return true;
}

static int AcquireOcrSlot(OcrProfileState* st) {
    if (!st || !st->slotSem) {
        return -1;
    }
    WaitForSingleObject(st->slotSem, INFINITE);
    gOcrLock.Lock();
    int slot = -1;
    for (int i = 0; i < st->slotCount; i++) {
        if (st->slotBusy[i]) {
            continue;
        }
        if (!EnsureBundleLocked(st, i)) {
            continue;
        }
        st->slotBusy[i] = true;
        slot = i;
        break;
    }
    gOcrLock.Unlock();
    if (slot < 0) {
        ReleaseSemaphore(st->slotSem, 1, nullptr);
    }
    return slot;
}

static int TryAcquireOcrSlot(OcrProfileState* st) {
    if (!st || !st->slotSem) {
        return -1;
    }
    if (WaitForSingleObject(st->slotSem, 0) != WAIT_OBJECT_0) {
        return -1;
    }
    gOcrLock.Lock();
    int slot = -1;
    for (int i = 0; i < st->slotCount; i++) {
        if (st->slotBusy[i]) {
            continue;
        }
        if (!EnsureBundleLocked(st, i)) {
            continue;
        }
        st->slotBusy[i] = true;
        slot = i;
        break;
    }
    gOcrLock.Unlock();
    if (slot < 0) {
        ReleaseSemaphore(st->slotSem, 1, nullptr);
    }
    return slot;
}

static void ReleaseOcrSlot(OcrProfileState* st, int slot) {
    if (!st || slot < 0 || slot >= st->slotCount) {
        return;
    }
    gOcrLock.Lock();
    st->slotBusy[slot] = false;
    gOcrLastUse = GetTickCount64();
    gOcrLock.Unlock();
    if (st->slotSem) {
        ReleaseSemaphore(st->slotSem, 1, nullptr);
    }
}

static bool LoadKeysInto(StrVec& keys, const char* path) {
    keys.Reset();
    ByteSlice d = file::ReadFile(path);
    if (!d) {
        return false;
    }
    keys.Append("");
    const char* p = (const char*)d.data();
    size_t n = d.size();
    size_t i = 0;
    while (i < n) {
        size_t start = i;
        while (i < n && p[i] != '\n' && p[i] != '\r') {
            i++;
        }
        size_t len = i - start;
        if (len > 0) {
            keys.Append(p + start, len);
        }
        while (i < n && (p[i] == '\n' || p[i] == '\r')) {
            i++;
        }
    }
    d.Free();
    return keys.Size() > 8;
}

static bool InitFail(const char*) {
    return false;
}

static bool GenericPairPresent(const char* dir) {
    return FileInDir(dir, "rec.onnx") && FileInDir(dir, "keys.txt") &&
           (FileInDir(dir, "det.onnx") || FileInDir(dir, "PP-OCRv6_det_tiny.onnx") ||
            FileInDir(dir, "PP-OCRv6_det_small.onnx"));
}

static bool FastExactPresent(const char* dir) {
    return FileInDir(dir, "PP-OCRv6_det_tiny.onnx") && FileInDir(dir, "PP-OCRv6_rec_tiny.onnx") &&
           FileInDir(dir, "ppocrv6_tiny_dict.txt");
}

static bool BalancedExactPresent(const char* dir) {
    return FileInDir(dir, "PP-OCRv6_det_small.onnx") && FileInDir(dir, "PP-OCRv6_rec_small.onnx") &&
           FileInDir(dir, "ppocrv6_dict.txt");
}

static bool HybridExactPresent(const char* dir) {
    return FileInDir(dir, "PP-OCRv6_det_small.onnx") && FileInDir(dir, "PP-OCRv6_rec_tiny.onnx") &&
           FileInDir(dir, "ppocrv6_tiny_dict.txt");
}

static bool AnyOcrPairPresent(const char* dir) {
    if (FileInDir(dir, "rec.onnx") && !FileInDir(dir, "keys.txt") && !gLoggedGenericRec) {
        gLoggedGenericRec = true;
        logf("OcrOnnx: rec.onnx present but keys.txt missing; not guessing a dictionary\n");
    }
    return FastExactPresent(dir) || BalancedExactPresent(dir) || HybridExactPresent(dir) || GenericPairPresent(dir);
}

static bool FillExact(OcrProfileState* st, const char* dir, const char* det, const char* rec, const char* dict,
                      OcrProfile actual) {
    TempStr detPath = path::JoinTemp(dir, det);
    TempStr recPath = path::JoinTemp(dir, rec);
    TempStr dictPath = path::JoinTemp(dir, dict);
    str::ReplaceWithCopy(&st->detPath, detPath);
    str::ReplaceWithCopy(&st->recPath, recPath);
    str::ReplaceWithCopy(&st->dictPath, dictPath);
    st->actual = actual;
    st->resolved = true;
    return true;
}

static bool FillGeneric(OcrProfileState* st, const char* dir) {
    if (!FileInDir(dir, "rec.onnx")) {
        return false;
    }
    if (!FileInDir(dir, "keys.txt")) {
        if (!gLoggedGenericRec) {
            gLoggedGenericRec = true;
            logf("OcrOnnx: rec.onnx present but keys.txt missing; not guessing a dictionary\n");
        }
        return false;
    }
    TempStr detPath = nullptr;
    if (FileInDir(dir, "det.onnx")) {
        detPath = path::JoinTemp(dir, "det.onnx");
    } else if (FileInDir(dir, "PP-OCRv6_det_small.onnx")) {
        detPath = path::JoinTemp(dir, "PP-OCRv6_det_small.onnx");
    } else if (FileInDir(dir, "PP-OCRv6_det_tiny.onnx")) {
        detPath = path::JoinTemp(dir, "PP-OCRv6_det_tiny.onnx");
    }
    if (!detPath) {
        return false;
    }
    str::ReplaceWithCopy(&st->detPath, detPath);
    str::ReplaceWithCopy(&st->recPath, path::JoinTemp(dir, "rec.onnx"));
    str::ReplaceWithCopy(&st->dictPath, path::JoinTemp(dir, "keys.txt"));
    st->actual = st->requested;
    st->resolved = true;
    logf("OcrOnnx: using generic rec.onnx + keys.txt (will not guess a v6 dict)\n");
    return true;
}

static bool ResolveProfileLocked(OcrProfile requested, OcrProfileState* st, const char* dir) {
    st->requested = requested;
    st->resolveTried = true;
    st->resolved = false;

    auto tryFast = [&]() -> bool {
        return FastExactPresent(dir) && FillExact(st, dir, "PP-OCRv6_det_tiny.onnx", "PP-OCRv6_rec_tiny.onnx",
                                                  "ppocrv6_tiny_dict.txt", OcrProfile::Fast);
    };
    auto tryBalanced = [&]() -> bool {
        return BalancedExactPresent(dir) && FillExact(st, dir, "PP-OCRv6_det_small.onnx", "PP-OCRv6_rec_small.onnx",
                                                      "ppocrv6_dict.txt", OcrProfile::Balanced);
    };
    auto tryHybrid = [&]() -> bool {
        return HybridExactPresent(dir) && FillExact(st, dir, "PP-OCRv6_det_small.onnx", "PP-OCRv6_rec_tiny.onnx",
                                                    "ppocrv6_tiny_dict.txt", OcrProfile::Hybrid);
    };
    auto tryGeneric = [&]() -> bool { return FillGeneric(st, dir); };

    bool ok = false;
    switch (requested) {
        case OcrProfile::Fast:
            ok = tryFast() || tryBalanced() || tryGeneric();
            break;
        case OcrProfile::Balanced:
            ok = tryBalanced() || tryFast() || tryGeneric();
            break;
        case OcrProfile::Hybrid:
            ok = tryHybrid() || tryFast() || tryBalanced() || tryGeneric();
            break;
    }
    if (!ok) {
        logf("OcrOnnx: no model pair for profile %s in %s\n", OcrProfileName(requested), dir);
        return false;
    }
    if (st->actual != requested) {
        logf("OcrOnnx: requested %s, falling back to %s (det=%s rec=%s dict=%s)\n", OcrProfileName(requested),
             OcrProfileName(st->actual), path::GetBaseNameTemp(st->detPath), path::GetBaseNameTemp(st->recPath),
             path::GetBaseNameTemp(st->dictPath));
    }
    TempStr clsPath = FindNamedFileTemp(dir, kClsNames);
    str::ReplaceWithCopy(&st->clsPath, clsPath);
    if (clsPath) {
        str::ReplaceWithCopy(&gSharedClsPath, clsPath);
    }
    return true;
}

// Loads onnxruntime.dll and creates the shared env. Does not require OCR models,
// so face-landmark sessions can use the same runtime.
static bool EnsureOrtRuntimeLocked() {
    if (gOrtReady) {
        return true;
    }
    if (gOrtTried) {
        return false;
    }
    gOrtTried = true;
    TempStr dir = OcrSidecarDirTemp();
    SetMissingHint(dir);

    TempStr dllPath = path::JoinTemp(dir, kOrtLibraryName);
    if (!file::Exists(dllPath)) {
        logf("OcrOnnx: missing %s\n", dllPath);
        return InitFail("missing dll");
    }

    gOrtMod = LoadLibraryExW(ToWStrTemp(dllPath), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!gOrtMod) {
        DWORD err = GetLastError();
        logf("OcrOnnx: LoadLibrary onnxruntime.dll failed %#x\n", err);
        gVcRuntimeProblem = DiagnoseOrtLoadFailure(dir, err);
        if (gVcRuntimeProblem == OcrVcRuntimeProblem::Missing) {
            SetOcrError("Microsoft Visual C++ Redistributable is not installed");
        } else if (gVcRuntimeProblem == OcrVcRuntimeProblem::Outdated) {
            SetOcrError("Microsoft Visual C++ Redistributable is out of date");
        } else {
            SetOcrError(str::FormatTemp("LoadLibrary onnxruntime.dll failed (error %u)", (uint)err));
        }
        return InitFail("LoadLibrary");
    }
    using FnGetApiBase = const OrtApiBase* (*)(void);
    auto getBase = (FnGetApiBase)GetProcAddress(gOrtMod, "OrtGetApiBase");
    if (!getBase) {
        logf("OcrOnnx: OrtGetApiBase missing\n");
        return InitFail("OrtGetApiBase");
    }
    gApiBase = getBase();
    if (!gApiBase || !gApiBase->GetApi) {
        return InitFail("GetApi missing");
    }
    if (gApiBase->GetVersionString) {
        str::ReplaceWithCopy(&gOrtVersion, gApiBase->GetVersionString());
    }
    gApi = gApiBase->GetApi(ORT_API_VERSION);
    if (!gApi) {
        gApi = gApiBase->GetApi(17);
    }
    if (!gApi) {
        gApi = gApiBase->GetApi(16);
    }
    if (!gApi) {
        gApi = gApiBase->GetApi(14);
    }
    if (!gApi) {
        logf("OcrOnnx: OrtApi version not supported\n");
        return InitFail("OrtApi version");
    }

    OrtStatus* st = gApi->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "SumatraOCR", &gEnv);
    if (st) {
        OrtFail(st, "CreateEnv");
        return InitFail("CreateEnv");
    }
    st = gApi->CreateSessionOptions(&gOpts);
    if (st) {
        OrtFail(st, "CreateSessionOptions");
        return InitFail("CreateSessionOptions");
    }
    // Latency-first: each session keeps 2 intra-op threads so a single page's
    // det/rec finishes faster than with 1 thread per session; the slot pool is
    // capped (DesiredOcrSlotCount) so the total stays below the core count and
    // the UI keeps cores. SUMATRA_OCR_INTRA allows experimenting with a higher
    // per-session thread count.
    int slots = DesiredOcrSlotCount();
    char envIntra[16]{};
    int intra = slots > 1 || OcrThreadBudget() >= 2 ? 2 : 1;
    if (GetEnvironmentVariableA("SUMATRA_OCR_INTRA", envIntra, dimof(envIntra)) > 0) {
        int v = atoi(envIntra);
        if (v >= 1 && v <= 16) {
            intra = v;
        }
    }
    gIntraOpThreads = intra;
    st = gApi->SetIntraOpNumThreads(gOpts, intra);
    if (st) {
        OrtFail(st, "SetIntraOpNumThreads");
    }
    // Idle detector pools must not compete with active recognition pools (or
    // other pages) for CPU time. Each slot owns separate det/rec sessions.
    st = gApi->AddSessionConfigEntry(gOpts, "session.intra_op.allow_spinning", "0");
    if (st) {
        OrtFail(st, "DisableIntraOpSpinning");
    }
    st = gApi->SetSessionGraphOptimizationLevel(gOpts, ORT_ENABLE_EXTENDED);
    if (st) {
        OrtFail(st, "SetSessionGraphOptimizationLevel");
    }
    // Keep arenas for consecutive pages; idle cleanup releases their sessions.
    // The override is restricted to the file benchmark for reproducible A/B runs.
    char benchPdf[MAX_PATH]{};
    char benchArena[8]{};
    bool disableArena = GetEnvironmentVariableA("SUMATRA_OCR_BENCH_PDF", benchPdf, dimof(benchPdf)) > 0 &&
                        GetEnvironmentVariableA("SUMATRA_OCR_BENCH_ARENA", benchArena, dimof(benchArena)) > 0 &&
                        str::Eq(benchArena, "0");
    st = disableArena ? gApi->DisableCpuMemArena(gOpts) : gApi->EnableCpuMemArena(gOpts);
    if (st) {
        OrtFail(st, "ConfigureCpuMemArena");
        return InitFail("ConfigureCpuMemArena");
    }
    st = disableArena ? gApi->DisableMemPattern(gOpts) : gApi->EnableMemPattern(gOpts);
    if (st) {
        OrtFail(st, "ConfigureMemPattern");
        return InitFail("ConfigureMemPattern");
    }
    st = gApi->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &gMem);
    if (st) {
        OrtFail(st, "CreateCpuMemoryInfo");
        return InitFail("CreateCpuMemoryInfo");
    }
    st = gApi->GetAllocatorWithDefaultOptions(&gAlloc);
    if (st) {
        OrtFail(st, "GetAllocatorWithDefaultOptions");
        return InitFail("GetAllocatorWithDefaultOptions");
    }
    gOrtReady = true;
    logf("OcrOnnx: ORT %s CPUExecutionProvider (API %d)\n", gOrtVersion ? gOrtVersion : "unknown", ORT_API_VERSION);
    return true;
}

static bool InitRuntimeLocked() {
    if (gRuntimeTried) {
        return gRuntimeOk;
    }
    gRuntimeTried = true;
    if (!EnsureOrtRuntimeLocked()) {
        return false;
    }
    TempStr dir = OcrSidecarDirTemp();
    if (!AnyOcrPairPresent(dir)) {
        logf("OcrOnnx: no usable det/rec/dict pair in %s\n", dir);
        return InitFail("missing det/rec/keys");
    }
    gRuntimeOk = true;
    return true;
}

bool OrtRuntimeAcquire(const OrtApi** api, OrtEnv** env, OrtSessionOptions** opts, OrtMemoryInfo** mem,
                       OrtAllocator** alloc) {
    gOcrLock.Lock();
    bool ok = EnsureOrtRuntimeLocked();
    if (ok) {
        if (api) {
            *api = gApi;
        }
        if (env) {
            *env = gEnv;
        }
        if (opts) {
            *opts = gOpts;
        }
        if (mem) {
            *mem = gMem;
        }
        if (alloc) {
            *alloc = gAlloc;
        }
    }
    gOcrLock.Unlock();
    return ok;
}

static bool LoadProfileLocked(OcrProfileState* st) {
    if (st->loadTried) {
        return st->loadOk;
    }
    st->loadTried = true;
    LARGE_INTEGER t0 = TimeGet();
    if (!LoadKeysInto(st->keys, st->dictPath)) {
        logf("OcrOnnx: failed to read keys %s\n", st->dictPath);
        SetOcrError("failed to read dictionary");
        return false;
    }
    st->slotCount = DesiredOcrSlotCount();
    if (st->slotCount < 1) {
        st->slotCount = 1;
    }
    if (!EnsureBundleLocked(st, 0)) {
        logf("OcrOnnx: session create failed det=%s rec=%s ir_det=%d ir_rec=%d err=%s\n", st->detPath, st->recPath,
             OnnxIrVersion(st->detPath), OnnxIrVersion(st->recPath), gLastError[0] ? gLastError : "(none)");
        return false;
    }
    int nKeys = st->keys.Size();
    int nCls = st->recClassCount;
    if (nCls > 0) {
        if (nCls == nKeys + 1) {
            st->keys.Append(" ");
            nKeys = st->keys.Size();
            logf("OcrOnnx: appended space token so dict %d matches rec classes %d\n", nKeys, nCls);
        }
        if (nCls != nKeys) {
            char msg[256]{};
            snprintf(msg, dimof(msg), "recognition class count %d does not match dictionary tokens %d (%s / %s)", nCls,
                     nKeys, path::GetBaseNameTemp(st->recPath), path::GetBaseNameTemp(st->dictPath));
            SetOcrError(msg);
            logf("OcrOnnx: %s\n", msg);
            return false;
        }
    } else {
        logf("OcrOnnx: rec output class dim is dynamic; will check on first inference (dict tokens=%d)\n", nKeys);
    }
    if (!st->slotSem) {
        st->slotSem = CreateSemaphoreW(nullptr, st->slotCount, st->slotCount, nullptr);
    }
    st->loadMs = TimeSinceInMs(t0);
    st->loadOk = true;
    logf("OCR profile: %s%s\n", OcrProfileName(st->actual),
         st->actual != st->requested ? str::FormatTemp(" (requested %s)", OcrProfileName(st->requested)) : "");
    logf("  Detection model:    %s (IR %d)\n", path::GetBaseNameTemp(st->detPath), OnnxIrVersion(st->detPath));
    logf("  Recognition model:  %s (IR %d)\n", path::GetBaseNameTemp(st->recPath), OnnxIrVersion(st->recPath));
    logf("  Dictionary:         %s (%d tokens incl. CTC blank)\n", path::GetBaseNameTemp(st->dictPath),
         st->keys.Size());
    logf("  ONNX Runtime:       %s\n", gOrtVersion ? gOrtVersion : "unknown");
    logf("                      CPUExecutionProvider\n");
    {
        OcrDetParams dp = DetParamsFor(st->actual);
        logf("  det params:         limit=%d %s max=%d thresh=%.2f box=%.2f unclip=%.1f dilation=%d\n", dp.limitSideLen,
             dp.limitMin ? "min" : "max", dp.maxSideLen, dp.thresh, dp.boxThresh, dp.unclipRatio, dp.dilation ? 1 : 0);
    }
    logf("  load_ms:            %.1f  slots=%d\n", st->loadMs, st->slotCount);
    return true;
}

static bool RequestedProfileExactPresent(OcrProfile profile, const char* dir) {
    switch (profile) {
        case OcrProfile::Fast:
            return FastExactPresent(dir);
        case OcrProfile::Balanced:
            return BalancedExactPresent(dir);
        case OcrProfile::Hybrid:
            return HybridExactPresent(dir);
    }
    return false;
}

static void ResetProfileStateLocked(OcrProfileState* st) {
    for (auto& bundle : st->bundles) ClearBundleLocked(&bundle);
    str::Free(st->detPath);
    str::Free(st->recPath);
    str::Free(st->dictPath);
    str::Free(st->clsPath);
    st->detPath = nullptr;
    st->recPath = nullptr;
    st->dictPath = nullptr;
    st->clsPath = nullptr;
    st->keys.Reset();
    st->recClassCount = 0;
    st->recMaxBatch = 1;
    st->clsMaxBatch = 1;
    st->loadMs = 0;
    st->loadTried = false;
    st->loadOk = false;
    st->resolveTried = false;
    st->resolved = false;
    st->actual = st->requested;
}

static OcrProfileState* EnsureProfileReadyLocked(OcrProfile requested) {
    if (!InitRuntimeLocked()) {
        return nullptr;
    }
    OcrProfileState* st = &gProfiles[(int)requested];
    TempStr dir = OcrSidecarDirTemp();
    if (st->resolved && st->actual != requested && RequestedProfileExactPresent(requested, dir)) {
        bool busy = false;
        for (bool slotBusy : st->slotBusy) busy |= slotBusy;
        if (!busy) {
            logf("OcrOnnx: %s models now available, reloading profile\n", OcrProfileName(requested));
            ResetProfileStateLocked(st);
        }
    }
    if (!st->resolved && !ResolveProfileLocked(requested, st, dir)) {
        return nullptr;
    }
    if (!LoadProfileLocked(st)) {
        return nullptr;
    }
    return st;
}

bool OcrSidecarLooksPresent() {
    TempStr dir = OcrSidecarDirTemp();
    TempStr dllPath = path::JoinTemp(dir, kOrtLibraryName);
    if (!file::Exists(dllPath)) {
        return false;
    }
    return AnyOcrPairPresent(dir);
}

bool OcrModelsAvailable() {
    gOcrLock.Lock();
    bool ok = InitRuntimeLocked();
    gOcrLock.Unlock();
    return ok;
}

static void BilinearRgb(const u8* src, int sw, int sh, int sstride, u8* dst, int dw, int dh) {
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) {
        return;
    }
    struct Column {
        int x0, x1;
        float weight;
    };
    Vec<Column> columns;
    Column* cols = columns.AppendBlanks(dw);
    // Horizontal sampling is identical on every row. Calculate it once rather
    // than repeating divisions and floorf for every pixel of a page/crop.
    for (int x = 0; x < dw; x++) {
        float fx = ((float)x + 0.5f) * (float)sw / (float)dw - 0.5f;
        int x0 = (int)floorf(fx);
        int x1 = x0 + 1;
        float wx = fx - (float)x0;
        if (x0 < 0) {
            x0 = 0;
            wx = 0;
        }
        if (x1 >= sw) x1 = sw - 1;
        cols[x] = {x0, x1, wx};
    }
    for (int y = 0; y < dh; y++) {
        float fy = ((float)y + 0.5f) * (float)sh / (float)dh - 0.5f;
        int y0 = (int)floorf(fy);
        int y1 = y0 + 1;
        float wy = fy - (float)y0;
        if (y0 < 0) {
            y0 = 0;
            wy = 0;
        }
        if (y1 >= sh) {
            y1 = sh - 1;
        }
        u8* row = dst + (size_t)y * (size_t)dw * 3;
        for (int x = 0; x < dw; x++) {
            int x0 = cols[x].x0;
            int x1 = cols[x].x1;
            float wx = cols[x].weight;
            const u8* p00 = src + (size_t)y0 * (size_t)sstride + (size_t)x0 * 3;
            const u8* p01 = src + (size_t)y0 * (size_t)sstride + (size_t)x1 * 3;
            const u8* p10 = src + (size_t)y1 * (size_t)sstride + (size_t)x0 * 3;
            const u8* p11 = src + (size_t)y1 * (size_t)sstride + (size_t)x1 * 3;
            for (int c = 0; c < 3; c++) {
                float v = (1 - wy) * ((1 - wx) * p00[c] + wx * p01[c]) + wy * ((1 - wx) * p10[c] + wx * p11[c]);
                row[x * 3 + c] = (u8)(v + 0.5f);
            }
        }
    }
}

struct OcrNormalization {
    float rgb[256]{};
    float bgr[3][256]{};
    constexpr OcrNormalization() {
        const float mean[] = {.485f, .456f, .406f};
        const float stddev[] = {.229f, .224f, .225f};
        for (int i = 0; i < 256; i++) {
            float v = (float)i / 255.f;
            rgb[i] = (v - 0.5f) / 0.5f;
            for (int c = 0; c < 3; c++) bgr[c][i] = (v - mean[c]) / stddev[c];
        }
    }
};
static constexpr OcrNormalization kOcrNormalization;

static void RgbToNchwNorm(const u8* rgb, int w, int h, int stride, float* out) {
    size_t plane = (size_t)w * (size_t)h;
    for (int y = 0; y < h; y++) {
        const u8* row = rgb + (size_t)y * (size_t)stride;
        for (int x = 0; x < w; x++) {
            size_t i = (size_t)y * (size_t)w + (size_t)x;
            out[i] = kOcrNormalization.rgb[row[x * 3]];
            out[plane + i] = kOcrNormalization.rgb[row[x * 3 + 1]];
            out[2 * plane + i] = kOcrNormalization.rgb[row[x * 3 + 2]];
        }
    }
}

// RapidOrientation's reference loader is OpenCV imread(), hence BGR. OCR
// raster data here is RGB, so preserve the model's documented channel order.
static void RgbToNchwNormBgr(const u8* rgb, int w, int h, int stride, float* out) {
    size_t plane = (size_t)w * (size_t)h;
    for (int y = 0; y < h; y++) {
        const u8* row = rgb + (size_t)y * (size_t)stride;
        for (int x = 0; x < w; x++) {
            size_t i = (size_t)y * (size_t)w + (size_t)x;
            out[i] = kOcrNormalization.bgr[0][row[x * 3 + 2]];
            out[plane + i] = kOcrNormalization.bgr[1][row[x * 3 + 1]];
            out[2 * plane + i] = kOcrNormalization.bgr[2][row[x * 3]];
        }
    }
}

struct ScopedOrtOutput {
    OrtValue* value = nullptr;
    ~ScopedOrtOutput() {
        if (value) {
            gApi->ReleaseValue(value);
        }
    }
};

static bool RunTensor(OrtSession* session, const char* inName, const char* outName, float* in, const int64_t* inShape,
                      size_t inDim, float** out, size_t* outCount, OrtValue** ownedOutput = nullptr) {
    *out = nullptr;
    *outCount = 0;
    OrtValue* inVal = nullptr;
    size_t inElems = 1;
    for (size_t i = 0; i < inDim; i++) {
        inElems *= (size_t)inShape[i];
    }
    OrtStatus* st = gApi->CreateTensorWithDataAsOrtValue(gMem, in, inElems * sizeof(float), inShape, inDim,
                                                         ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &inVal);
    if (st) {
        OrtFail(st, "CreateTensor");
        return false;
    }
    OrtValue* outVal = nullptr;
    const char* ins[] = {inName};
    const char* outs[] = {outName};
    st = gApi->Run(session, nullptr, ins, (const OrtValue* const*)&inVal, 1, outs, 1, &outVal);
    gApi->ReleaseValue(inVal);
    if (st) {
        OrtFail(st, "Run");
        return false;
    }
    float* data = nullptr;
    st = gApi->GetTensorMutableData(outVal, (void**)&data);
    if (st) {
        OrtFail(st, "GetTensorMutableData");
        gApi->ReleaseValue(outVal);
        return false;
    }
    OrtTensorTypeAndShapeInfo* info = nullptr;
    st = gApi->GetTensorTypeAndShape(outVal, &info);
    if (st) {
        OrtFail(st, "GetTensorTypeAndShape");
        gApi->ReleaseValue(outVal);
        return false;
    }
    size_t count = 0;
    gApi->GetTensorShapeElementCount(info, &count);
    gApi->ReleaseTensorTypeAndShapeInfo(info);
    if (ownedOutput) {
        // Recognition logits can occupy tens of MB per batch. Decode directly
        // from the runtime tensor, keeping it alive until decoding finishes.
        *ownedOutput = outVal;
        *out = data;
    } else {
        *out = AllocArray<float>(count);
        memcpy(*out, data, count * sizeof(float));
        gApi->ReleaseValue(outVal);
    }
    *outCount = count;
    return true;
}

struct DetBox {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float score = 0;
};

static void FloodBox(const u8* bin, const float* pred, int w, int h, int x, int y, u8* seen, DetBox* box) {
    Vec<int> st;
    st.Append(x);
    st.Append(y);
    seen[(size_t)y * (size_t)w + (size_t)x] = 1;
    int x0 = x, y0 = y, x1 = x, y1 = y;
    double sum = 0;
    int n = 0;
    while (st.Size() >= 2) {
        int cy = st.Pop();
        int cx = st.Pop();
        sum += pred[(size_t)cy * (size_t)w + (size_t)cx];
        n++;
        if (cx < x0) {
            x0 = cx;
        }
        if (cy < y0) {
            y0 = cy;
        }
        if (cx > x1) {
            x1 = cx;
        }
        if (cy > y1) {
            y1 = cy;
        }
        const int dx[4] = {1, -1, 0, 0};
        const int dy[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++) {
            int nx = cx + dx[k];
            int ny = cy + dy[k];
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) {
                continue;
            }
            size_t i = (size_t)ny * (size_t)w + (size_t)nx;
            if (seen[i] || !bin[i]) {
                continue;
            }
            seen[i] = 1;
            st.Append(nx);
            st.Append(ny);
        }
    }
    box->x0 = x0;
    box->y0 = y0;
    box->x1 = x1;
    box->y1 = y1;
    box->score = n > 0 ? (float)(sum / n) : 0;
}

static void DilateBin2x2(u8* bin, int w, int h) {
    u8* src = AllocArray<u8>((size_t)w * (size_t)h);
    memcpy(src, bin, (size_t)w * (size_t)h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            u8 v = 0;
            for (int dy = 0; dy < 2 && !v; dy++) {
                for (int dx = 0; dx < 2 && !v; dx++) {
                    int nx = x + dx;
                    int ny = y + dy;
                    if (nx < w && ny < h && src[(size_t)ny * (size_t)w + (size_t)nx]) {
                        v = 1;
                    }
                }
            }
            bin[(size_t)y * (size_t)w + (size_t)x] = v;
        }
    }
    free(src);
}

static void CollectDetBoxes(const float* pred, int pw, int ph, float sx, float sy, int imgW, int imgH, Vec<DetBox>& out,
                            const OcrDetParams& dp) {
    u8* bin = AllocArray<u8>((size_t)pw * (size_t)ph);
    u8* seen = AllocArray<u8>((size_t)pw * (size_t)ph);
    for (int i = 0; i < pw * ph; i++) {
        bin[i] = pred[i] > dp.thresh ? 1 : 0;
    }
    if (dp.dilation) {
        DilateBin2x2(bin, pw, ph);
    }
    int nCand = 0;
    for (int y = 0; y < ph; y++) {
        for (int x = 0; x < pw; x++) {
            size_t i = (size_t)y * (size_t)pw + (size_t)x;
            if (!bin[i] || seen[i]) {
                continue;
            }
            if (nCand >= 1000) {
                break;
            }
            DetBox b{};
            FloodBox(bin, pred, pw, ph, x, y, seen, &b);
            nCand++;
            int bw = b.x1 - b.x0 + 1;
            int bh = b.y1 - b.y0 + 1;
            if (bw < 3 || bh < 3 || b.score < dp.boxThresh) {
                continue;
            }
            float area = (float)bw * (float)bh;
            float peri = 2.f * (float)(bw + bh);
            float d = peri > 1 ? (area * dp.unclipRatio / peri) : 2.f;
            int x0 = (int)((float)b.x0 * sx - d * sx);
            int y0 = (int)((float)b.y0 * sy - d * sy);
            int x1 = (int)((float)(b.x1 + 1) * sx + d * sx);
            int y1 = (int)((float)(b.y1 + 1) * sy + d * sy);
            if (x0 < 0) {
                x0 = 0;
            }
            if (y0 < 0) {
                y0 = 0;
            }
            if (x1 > imgW) {
                x1 = imgW;
            }
            if (y1 > imgH) {
                y1 = imgH;
            }
            if (x1 - x0 < 4 || y1 - y0 < 4) {
                continue;
            }
            DetBox mapped{x0, y0, x1, y1, b.score};
            out.Append(mapped);
        }
    }
    free(bin);
    free(seen);

    int n = out.Size();
    for (int i = 0; i < n; i++) {
        int best = i;
        for (int j = i + 1; j < n; j++) {
            int midI = (out[best].y0 + out[best].y1) / 2;
            int midJ = (out[j].y0 + out[j].y1) / 2;
            int h = (out[best].y1 - out[best].y0 + out[j].y1 - out[j].y0) / 2;
            bool sameRow = abs(midI - midJ) < (h > 8 ? h / 2 : 8);
            if (sameRow) {
                if (out[j].x0 < out[best].x0) {
                    best = j;
                }
            } else if (midJ < midI) {
                best = j;
            }
        }
        if (best != i) {
            DetBox tmp = out[i];
            out[i] = out[best];
            out[best] = tmp;
        }
    }
}

static void CropRgb(const u8* rgb, int w, int h, int stride, const DetBox& b, Vec<u8>& crop, int* cw, int* ch) {
    int x0 = b.x0, y0 = b.y0, x1 = b.x1, y1 = b.y1;
    *cw = x1 - x0;
    *ch = y1 - y0;
    crop.Reset();
    u8* dst = crop.AppendBlanks((size_t)(*cw) * (size_t)(*ch) * 3);
    for (int y = 0; y < *ch; y++) {
        const u8* src = rgb + (size_t)(y0 + y) * (size_t)stride + (size_t)x0 * 3;
        memcpy(dst + (size_t)y * (size_t)(*cw) * 3, src, (size_t)(*cw) * 3);
    }
}

// Packed RGB. (x,y) -> (y, w-1-x). Dest is h x w so a tall column becomes a wide line.
static void RotateRgbPacked90Ccw(const u8* src, int w, int h, Vec<u8>& dst) {
    dst.Reset();
    if (!src || w < 1 || h < 1) {
        return;
    }
    int nw = h;
    int nh = w;
    u8* d = dst.AppendBlanks((size_t)nw * (size_t)nh * 3);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int dx = y;
            int dy = w - 1 - x;
            const u8* s = src + ((size_t)y * (size_t)w + (size_t)x) * 3;
            u8* p = d + ((size_t)dy * (size_t)nw + (size_t)dx) * 3;
            p[0] = s[0];
            p[1] = s[1];
            p[2] = s[2];
        }
    }
}

static void Rotate180(Vec<u8>& img, int w, int h) {
    int n = w * h;
    for (int i = 0, j = n - 1; i < j; i++, j--) {
        for (int c = 0; c < 3; c++) {
            u8 t = img[i * 3 + c];
            img[i * 3 + c] = img[j * 3 + c];
            img[j * 3 + c] = t;
        }
    }
}

static void CtcEmit(StrBuilder& sb, Vec<int>& xs, int clsId, int s, int e, int cropW, int t, const StrVec& keys) {
    int nKeys = keys.Size();
    if (clsId <= 0 || clsId >= nKeys || t < 1) {
        return;
    }
    const char* ch = keys.At(clsId);
    if (!ch || !ch[0]) {
        return;
    }
    sb.Append(ch);
    int x0 = (int)((float)s * (float)cropW / (float)t + 0.5f);
    int x1 = (int)((float)(e + 1) * (float)cropW / (float)t + 0.5f);
    if (x1 <= x0) {
        x1 = x0 + 1;
    }
    xs.Append(x0);
    xs.Append(x1);
}

static char* CtcDecode(const float* out, int t, int cls, int cropW, const StrVec& keys, int** charXOut, int* nCharOut) {
    if (charXOut) {
        *charXOut = nullptr;
    }
    if (nCharOut) {
        *nCharOut = 0;
    }
    StrBuilder sb;
    Vec<int> xs;
    int cur = -1, s = 0, e = 0;
    for (int i = 0; i < t; i++) {
        const float* row = out + (size_t)i * (size_t)cls;
        int best = OcrArgMax(row, cls);
        if (best == 0) {
            if (cur > 0) {
                CtcEmit(sb, xs, cur, s, e, cropW, t, keys);
                cur = -1;
            }
            continue;
        }
        if (best == cur) {
            e = i;
            continue;
        }
        if (cur > 0) {
            CtcEmit(sb, xs, cur, s, e, cropW, t, keys);
        }
        cur = best;
        s = e = i;
    }
    if (cur > 0) {
        CtcEmit(sb, xs, cur, s, e, cropW, t, keys);
    }
    if (charXOut && nCharOut && xs.Size() >= 2) {
        int n = xs.Size();
        int* p = AllocArray<int>(n);
        for (int i = 0; i < n; i++) {
            p[i] = xs[i];
        }
        *charXOut = p;
        *nCharOut = n / 2;
    }
    if (sb.Size() == 0) {
        return nullptr;
    }
    return sb.StealData();
}

static char* RecognizeCrop(OcrOrtBundle* b, OcrProfileState* st, const u8* rgb, int w, int h, int** charXOut,
                           int* nCharOut, OcrPageTiming* timing) {
    if (w < 4 || h < 4) {
        return nullptr;
    }
    LARGE_INTEGER tPre = TimeGet();
    const int recH = 48;
    int recW = (int)((float)w * (float)recH / (float)h + 0.5f);
    if (recW < 8) {
        recW = 8;
    }
    if (recW > 960) {
        recW = 960;
    }
    recW = (recW + 7) & ~7;
    u8* resized = AllocArray<u8>((size_t)recW * recH * 3);
    BilinearRgb(rgb, w, h, w * 3, resized, recW, recH);
    float* nchw = AllocArray<float>((size_t)3 * recW * recH);
    RgbToNchwNorm(resized, recW, recH, recW * 3, nchw);
    free(resized);
    if (timing) {
        timing->recPreprocessMs += TimeSinceInMs(tPre);
    }

    if (!b || !b->rec || !b->recIn || !b->recOut) {
        free(nchw);
        return nullptr;
    }
    int64_t shape[4] = {1, 3, recH, recW};
    float* out = nullptr;
    size_t outN = 0;
    LARGE_INTEGER tInf = TimeGet();
    bool ok = RunTensor(b->rec, b->recIn, b->recOut, nchw, shape, 4, &out, &outN);
    if (timing) {
        timing->recInferenceMs += TimeSinceInMs(tInf);
    }
    free(nchw);
    if (!ok || !out || outN < 2) {
        free(out);
        return nullptr;
    }
    LARGE_INTEGER tPost = TimeGet();
    int cls = st->recClassCount > 0 ? st->recClassCount : st->keys.Size();
    int t = 0;
    if (cls > 0 && outN % (size_t)cls == 0) {
        t = (int)(outN / (size_t)cls);
    } else {
        SetOcrError("recognition output size does not match dictionary class count");
        logf("OcrOnnx: rec outN=%zu classCount=%d dict=%d — refusing CTC decode\n", outN, cls, st->keys.Size());
        free(out);
        return nullptr;
    }
    if (st->recClassCount <= 0) {
        st->recClassCount = cls;
        if (cls != st->keys.Size()) {
            SetOcrError("recognition class count does not match dictionary");
            logf("OcrOnnx: inferred rec classes %d != dict %d\n", cls, st->keys.Size());
            free(out);
            return nullptr;
        }
    }
    char* text = CtcDecode(out, t, cls, w, st->keys, charXOut, nCharOut);
    free(out);
    if (timing) {
        timing->recPostprocessMs += TimeSinceInMs(tPost);
    }
    return text;
}

static bool ShouldRotate180(OcrOrtBundle* b, const u8* rgb, int w, int h) {
    if (!b || !b->cls || !b->clsIn || !b->clsOut || w < 4 || h < 4) {
        return false;
    }
    const int cw = 192, ch = 48;
    u8* resized = AllocArray<u8>((size_t)cw * ch * 3);
    BilinearRgb(rgb, w, h, w * 3, resized, cw, ch);
    float* nchw = AllocArray<float>((size_t)3 * cw * ch);
    RgbToNchwNorm(resized, cw, ch, cw * 3, nchw);
    free(resized);
    int64_t shape[4] = {1, 3, ch, cw};
    float* out = nullptr;
    size_t outN = 0;
    bool ok = RunTensor(b->cls, b->clsIn, b->clsOut, nchw, shape, 4, &out, &outN);
    free(nchw);
    bool rot = false;
    if (ok && out && outN >= 2) {
        rot = out[1] > out[0] && out[1] > 0.9f;
    }
    free(out);
    return rot;
}

static constexpr int kRecH = 48; // rec model input height

struct RecChunkItem {
    int detIdx = 0; // index into share->dets / share->out
    Vec<u8> crop;   // packed RGB after optional 90° CCW rotation
    int cw = 0;
    int ch = 0;
    int recW = 0; // resized width at kRecH, multiple of 8
    bool vertical = false;
    bool skip = false;
};

struct RecParShare {
    const u8* rgb = nullptr;
    int w = 0;
    int h = 0;
    int stride = 0;
    DetBox* dets = nullptr;
    int nDets = 0;
    OcrBox* out = nullptr;
    OcrProfileState* st = nullptr;
    int recBatch = 1;
    volatile LONG next = 0;
};

struct RecParCtx {
    RecParShare* share = nullptr;
    OcrOrtBundle* b = nullptr;
    OcrPageTiming local{};
};

// Batched cls: one inference decides the 180° flag for every crop in a chunk.
static void ChunkRotate180Batch(RecParCtx* ctx, RecChunkItem* items, int nItems, OcrPageTiming* timing) {
    RecParShare* s = ctx->share;
    OcrProfileState* st = s->st;
    OcrOrtBundle* b = ctx->b;
    const int clsW = 192, clsH = 48;
    bool batchCls = b->cls && b->clsIn && b->clsOut && st->clsMaxBatch > 1 && nItems > 1;
    if (!b->cls || !b->clsIn || !b->clsOut) {
        return;
    }
    if (!batchCls) {
        for (int i = 0; i < nItems; i++) {
            if (items[i].skip) {
                continue;
            }
            if (ShouldRotate180(b, items[i].crop.LendData(), items[i].cw, items[i].ch)) {
                Rotate180(items[i].crop, items[i].cw, items[i].ch);
            }
        }
        return;
    }
    LARGE_INTEGER tInf = TimeGet();
    float* nchw = AllocArray<float>((size_t)nItems * 3 * clsH * clsW);
    u8* tmp = AllocArray<u8>((size_t)clsW * clsH * 3);
    if (!nchw || !tmp) {
        free(nchw);
        free(tmp);
        for (int i = 0; i < nItems; i++) {
            if (!items[i].skip && ShouldRotate180(b, items[i].crop.LendData(), items[i].cw, items[i].ch)) {
                Rotate180(items[i].crop, items[i].cw, items[i].ch);
            }
        }
        return;
    }
    for (int i = 0; i < nItems; i++) {
        if (items[i].skip) {
            continue;
        }
        BilinearRgb(items[i].crop.LendData(), items[i].cw, items[i].ch, items[i].cw * 3, tmp, clsW, clsH);
        RgbToNchwNorm(tmp, clsW, clsH, clsW * 3, nchw + (size_t)i * 3 * clsH * clsW);
    }
    free(tmp);
    int64_t shape[4] = {nItems, 3, clsH, clsW};
    float* out = nullptr;
    size_t outN = 0;
    bool ok = RunTensor(b->cls, b->clsIn, b->clsOut, nchw, shape, 4, &out, &outN);
    free(nchw);
    if (timing) {
        timing->recInferenceMs += TimeSinceInMs(tInf);
    }
    if (ok && out && outN >= (size_t)nItems * 2) {
        for (int i = 0; i < nItems; i++) {
            if (items[i].skip) {
                continue;
            }
            if (out[i * 2 + 1] > out[i * 2] && out[i * 2 + 1] > 0.9f) {
                Rotate180(items[i].crop, items[i].cw, items[i].ch);
            }
        }
    }
    free(out);
}

// One resized rec crop -> planes inside the batch tensor. Padding columns are
// white ((255/255 - 0.5) / 0.5 == 1.0), matching PaddleOCR batch padding.
static void RecItemToBatchPlanes(const u8* resized, int rw, int batchW, int n, float* nchw) {
    size_t plane = (size_t)kRecH * (size_t)batchW;
    float* base = nchw + (size_t)n * 3 * plane;
    for (int c = 0; c < 3; c++) {
        float* p = base + (size_t)c * plane;
        for (size_t j = 0; j < plane; j++) {
            p[j] = 1.f;
        }
    }
    for (int y = 0; y < kRecH; y++) {
        const u8* row = resized + (size_t)y * (size_t)rw * 3;
        size_t yo = (size_t)y * (size_t)batchW;
        for (int x = 0; x < rw; x++) {
            size_t i = yo + (size_t)x;
            base[i] = kOcrNormalization.rgb[row[x * 3]];
            base[plane + i] = kOcrNormalization.rgb[row[x * 3 + 1]];
            base[2 * plane + i] = kOcrNormalization.rgb[row[x * 3 + 2]];
        }
    }
}

// Recognize up to ctx->share->recBatch crops with a single rec inference.
static void RecognizeChunk(RecParCtx* ctx, int start, int count) {
    RecParShare* s = ctx->share;
    OcrProfileState* st = s->st;
    OcrOrtBundle* b = ctx->b;
    RecChunkItem items[kOcrRecBatchMax];
    int nItems = 0;

    // 1) crop + vertical handling (identical semantics to the per-item path)
    for (int k = 0; k < count; k++) {
        int i = start + k;
        DetBox& box = s->dets[i];
        RecChunkItem& it = items[nItems];
        LARGE_INTEGER tCrop = TimeGet();
        CropRgb(s->rgb, s->w, s->h, s->stride, box, it.crop, &it.cw, &it.ch);
        ctx->local.cropMs += TimeSinceInMs(tCrop);
        it.detIdx = i;
        it.skip = it.cw < 4 || it.ch < 4;
        if (!it.skip) {
            // Vertical book columns are tall. Rec expects a wide strip (height ~48).
            bool vertical = it.ch > it.cw * 3 / 2 && it.ch > 20;
            if (vertical) {
                Vec<u8> rot;
                RotateRgbPacked90Ccw(it.crop.LendData(), it.cw, it.ch, rot);
                if (rot.Size() > 0) {
                    it.crop.Reset();
                    u8* p = it.crop.AppendBlanks((size_t)rot.Size());
                    memcpy(p, rot.LendData(), (size_t)rot.Size());
                    int t = it.cw;
                    it.cw = it.ch;
                    it.ch = t;
                } else {
                    vertical = false;
                }
            }
            it.vertical = vertical;
            nItems++;
        }
    }
    if (nItems == 0) {
        return;
    }

    // 2) 180° orientation fix (batched when the cls model supports it)
    LARGE_INTEGER tPre = TimeGet();
    ChunkRotate180Batch(ctx, items, nItems, &ctx->local);

    // 3) resize to (recW x 48) and pack into one (N,3,48,batchW) tensor
    int batchW = 8;
    for (int i = 0; i < nItems; i++) {
        RecChunkItem& it = items[i];
        int rw = (int)((float)it.cw * (float)kRecH / (float)it.ch + 0.5f);
        if (rw < 8) {
            rw = 8;
        }
        if (rw > 960) {
            rw = 960;
        }
        rw = (rw + 7) & ~7;
        it.recW = rw;
        if (rw > batchW) {
            batchW = rw;
        }
    }
    batchW = (batchW + 7) & ~7;
    float* nchw = AllocArray<float>((size_t)nItems * 3 * kRecH * (size_t)batchW);
    u8* tmp = AllocArray<u8>((size_t)960 * kRecH * 3);
    if (!nchw || !tmp) {
        free(nchw);
        free(tmp);
        return;
    }
    for (int i = 0; i < nItems; i++) {
        RecChunkItem& it = items[i];
        BilinearRgb(it.crop.LendData(), it.cw, it.ch, it.cw * 3, tmp, it.recW, kRecH);
        RecItemToBatchPlanes(tmp, it.recW, batchW, i, nchw);
    }
    free(tmp);
    ctx->local.recPreprocessMs += TimeSinceInMs(tPre);

    // 4) one batched inference for the whole chunk
    LARGE_INTEGER tInf = TimeGet();
    int64_t shape[4] = {nItems, 3, kRecH, batchW};
    float* out = nullptr;
    size_t outN = 0;
    ScopedOrtOutput output;
    bool ok = RunTensor(b->rec, b->recIn, b->recOut, nchw, shape, 4, &out, &outN, &output.value);
    free(nchw);
    ctx->local.recInferenceMs += TimeSinceInMs(tInf);
    ctx->local.nRecBatches++;
    if (!ok || !out || outN < 2) {
        // Robustness fallback: the model probe should prevent this, but if a
        // batched run is rejected fall back to the proven per-item path.
        for (int i = 0; i < nItems; i++) {
            RecChunkItem& it = items[i];
            if (it.skip) {
                continue;
            }
            int* charX = nullptr;
            int nChar = 0;
            char* text = RecognizeCrop(b, st, it.crop.LendData(), it.cw, it.ch, &charX, &nChar, &ctx->local);
            if (!text) {
                free(charX);
                continue;
            }
            DetBox& box = s->dets[it.detIdx];
            s->out[it.detIdx].rect = Rect(box.x0, box.y0, box.x1 - box.x0, box.y1 - box.y0);
            s->out[it.detIdx].text = text;
            s->out[it.detIdx].charX = charX;
            s->out[it.detIdx].nChar = nChar;
            s->out[it.detIdx].vertical = it.vertical;
        }
        return;
    }

    // 5) CTC decode per item
    LARGE_INTEGER tPost = TimeGet();
    int cls = st->recClassCount > 0 ? st->recClassCount : st->keys.Size();
    if (cls <= 0 || outN % (size_t)(nItems * cls) != 0) {
        SetOcrError("recognition output size does not match dictionary class count");
        logf("OcrOnnx: rec batch outN=%zu n=%d cls=%d — refusing CTC decode\n", outN, nItems, cls);
        ctx->local.recPostprocessMs += TimeSinceInMs(tPost);
        return;
    }
    int t = (int)(outN / (size_t)(nItems * cls));
    for (int i = 0; i < nItems; i++) {
        RecChunkItem& it = items[i];
        if (it.skip) {
            continue;
        }
        // The tensor is batchW wide but item i only fills its own recW; its
        // CTC time steps cover recW, not the padded batch width. Decoding all
        // t steps mapped charX with the batch denominator, compressing short
        // items' glyph positions toward the crop start whenever the batch
        // contained a wider item. Decode with the item's own step count.
        int tItem = (int)((float)it.recW * (float)t / (float)batchW + 0.5f);
        if (tItem < 1) {
            tItem = 1;
        }
        if (tItem > t) {
            tItem = t;
        }
        int* charX = nullptr;
        int nChar = 0;
        char* text = CtcDecode(out + (size_t)i * (size_t)t * (size_t)cls, tItem, cls, it.cw, st->keys, &charX, &nChar);
        if (!text) {
            free(charX);
            continue;
        }
        DetBox& box = s->dets[it.detIdx];
        s->out[it.detIdx].rect = Rect(box.x0, box.y0, box.x1 - box.x0, box.y1 - box.y0);
        s->out[it.detIdx].text = text;
        s->out[it.detIdx].charX = charX;
        s->out[it.detIdx].nChar = nChar;
        s->out[it.detIdx].vertical = it.vertical;
    }
    ctx->local.recPostprocessMs += TimeSinceInMs(tPost);
}

static void RecParLoop(RecParCtx* ctx) {
    if (!ctx || !ctx->share || !ctx->b || !ctx->share->st) {
        return;
    }
    RecParShare* s = ctx->share;
    if (!ctx->b->rec || !ctx->b->recIn || !ctx->b->recOut) {
        return;
    }
    int batch = s->recBatch > 0 ? s->recBatch : 1;
    for (;;) {
        // Pull a whole chunk atomically so boxes that sit next to each other
        // (detector order) share one inference with minimal padding waste.
        LONG start = InterlockedAdd(&s->next, (LONG)batch) - (LONG)batch;
        if (start >= (LONG)s->nDets) {
            return;
        }
        int count = batch;
        if (start + count > (LONG)s->nDets) {
            count = (int)((LONG)s->nDets - start);
        }
        RecognizeChunk(ctx, start, count);
    }
}

static bool RecognizeRgbLocked(OcrProfileState* st, OcrOrtBundle* b, const u8* rgb, int w, int h, int stride,
                               Vec<OcrBox>& boxesOut, OcrPageTiming* timing) {
    if (!st || !b || !b->det || !b->detIn || !b->detOut) {
        return false;
    }
    OcrDetParams dp = DetParamsFor(st->actual);
    LARGE_INTEGER tPre = TimeGet();
    float ratio = 1.f;
    if (dp.limitMin) {
        int minSide = w < h ? w : h;
        if (minSide < dp.limitSideLen) {
            ratio = (float)dp.limitSideLen / (float)minSide;
        }
    } else {
        int maxSide = w > h ? w : h;
        if (maxSide > dp.limitSideLen) {
            ratio = (float)dp.limitSideLen / (float)maxSide;
        }
    }
    if (dp.maxSideLen > 0) {
        int maxSide = w > h ? w : h;
        if ((float)maxSide * ratio > (float)dp.maxSideLen) {
            ratio = (float)dp.maxSideLen / (float)maxSide;
        }
    }
    int rw = (int)((float)w * ratio);
    int rh = (int)((float)h * ratio);
    rw = ((rw + 31) / 32) * 32;
    rh = ((rh + 31) / 32) * 32;
    if (rw < 32) {
        rw = 32;
    }
    if (rh < 32) {
        rh = 32;
    }
    u8* resized = AllocArray<u8>((size_t)rw * rh * 3);
    memset(resized, 255, (size_t)rw * rh * 3);
    int copyW = (int)((float)w * ratio);
    int copyH = (int)((float)h * ratio);
    if (copyW > rw) {
        copyW = rw;
    }
    if (copyH > rh) {
        copyH = rh;
    }
    BilinearRgb(rgb, w, h, stride, resized, copyW, copyH);
    if (copyW != rw || copyH != rh) {
        u8* canvas = AllocArray<u8>((size_t)rw * rh * 3);
        memset(canvas, 255, (size_t)rw * rh * 3);
        for (int y = 0; y < copyH; y++) {
            memcpy(canvas + (size_t)y * rw * 3, resized + (size_t)y * copyW * 3, (size_t)copyW * 3);
        }
        free(resized);
        resized = canvas;
    }

    float* nchw = AllocArray<float>((size_t)3 * rw * rh);
    RgbToNchwNorm(resized, rw, rh, rw * 3, nchw);
    free(resized);
    if (timing) {
        timing->detPreprocessMs += TimeSinceInMs(tPre);
    }

    int64_t shape[4] = {1, 3, rh, rw};
    float* pred = nullptr;
    size_t predN = 0;
    LARGE_INTEGER tInf = TimeGet();
    bool ok = RunTensor(b->det, b->detIn, b->detOut, nchw, shape, 4, &pred, &predN);
    if (timing) {
        timing->detInferenceMs += TimeSinceInMs(tInf);
    }
    free(nchw);
    if (!ok || !pred) {
        free(pred);
        return false;
    }
    LARGE_INTEGER tPost = TimeGet();
    int pw = rw, ph = rh;
    if (predN == (size_t)rw * (size_t)rh) {
        pw = rw;
        ph = rh;
    } else if (predN > 0) {
        ph = rh;
        pw = (int)(predN / (size_t)ph);
        if (pw <= 0 || (size_t)pw * (size_t)ph != predN) {
            pw = rw;
            ph = (int)(predN / (size_t)pw);
        }
    }
    float contentPw = (float)copyW * (float)pw / (float)rw;
    float contentPh = (float)copyH * (float)ph / (float)rh;
    if (contentPw < 1.f) {
        contentPw = (float)pw;
    }
    if (contentPh < 1.f) {
        contentPh = (float)ph;
    }
    float sx = (float)w / contentPw;
    float sy = (float)h / contentPh;
    Vec<DetBox> dets;
    CollectDetBoxes(pred, pw, ph, sx, sy, w, h, dets, dp);
    int nDet = dets.Size();
    free(pred);
    if (timing) {
        timing->detPostprocessMs += TimeSinceInMs(tPost);
        timing->nDetBoxes = nDet;
    }

    if (nDet > 0) {
        RecParShare share;
        share.rgb = rgb;
        share.w = w;
        share.h = h;
        share.stride = stride;
        share.dets = dets.LendData();
        share.nDets = nDet;
        share.out = AllocArray<OcrBox>((size_t)nDet);
        share.st = st;
        share.next = 0;
        share.recBatch = OcrRecBatchSize();
        if (share.recBatch > st->recMaxBatch) {
            share.recBatch = st->recMaxBatch;
        }
        if (share.recBatch < 1) {
            share.recBatch = 1;
        }

        HANDLE extraTh[kOcrMaxSlots]{};
        int extraSlot[kOcrMaxSlots]{};
        RecParCtx extraCtx[kOcrMaxSlots]{};
        int nExtra = 0;
        if (nDet > 1) {
            for (;;) {
                int s = TryAcquireOcrSlot(st);
                if (s < 0) {
                    break;
                }
                extraSlot[nExtra] = s;
                extraCtx[nExtra].share = &share;
                extraCtx[nExtra].b = &st->bundles[s];
                extraTh[nExtra] = StartThread(MkFunc0(RecParLoop, &extraCtx[nExtra]), "OcrRec");
                if (!extraTh[nExtra]) {
                    ReleaseOcrSlot(st, s);
                    break;
                }
                nExtra++;
                if (nExtra >= kOcrMaxSlots - 1) {
                    break;
                }
            }
        }
        RecParCtx mainCtx;
        mainCtx.share = &share;
        mainCtx.b = b;
        RecParLoop(&mainCtx);
        if (timing) {
            timing->cropMs += mainCtx.local.cropMs;
            timing->recPreprocessMs += mainCtx.local.recPreprocessMs;
            timing->recInferenceMs += mainCtx.local.recInferenceMs;
            timing->recPostprocessMs += mainCtx.local.recPostprocessMs;
            timing->nRecBatches += mainCtx.local.nRecBatches;
        }
        if (nExtra > 0) {
            WaitForMultipleObjects((DWORD)nExtra, extraTh, TRUE, INFINITE);
            for (int i = 0; i < nExtra; i++) {
                CloseHandle(extraTh[i]);
                ReleaseOcrSlot(st, extraSlot[i]);
                if (timing) {
                    timing->cropMs += extraCtx[i].local.cropMs;
                    timing->recPreprocessMs += extraCtx[i].local.recPreprocessMs;
                    timing->recInferenceMs += extraCtx[i].local.recInferenceMs;
                    timing->recPostprocessMs += extraCtx[i].local.recPostprocessMs;
                    timing->nRecBatches += extraCtx[i].local.nRecBatches;
                }
            }
        }
        for (int i = 0; i < nDet; i++) {
            if (!share.out[i].text) {
                continue;
            }
            boxesOut.Append(share.out[i]);
            share.out[i].text = nullptr;
            share.out[i].charX = nullptr;
        }
        free(share.out);
    }
    if (timing) {
        timing->nRecBoxes = boxesOut.Size();
    }
    if (boxesOut.Size() == 0) {
        SetOcrError(nDet == 0 ? "detector found no text lines" : "recognizer returned empty text");
    }
    return boxesOut.Size() > 0;
}

bool OcrRecognizeRgb(const u8* rgb, int w, int h, int stride, Vec<OcrBox>& boxesOut, OcrProfile profile,
                     OcrPageTiming* timing) {
    boxesOut.Reset();
    LARGE_INTEGER t0 = TimeGet();
    if (!rgb || w < 8 || h < 8 || stride < w * 3) {
        return false;
    }
    gOcrLock.Lock();
    OcrProfileState* st = EnsureProfileReadyLocked(profile);
    gOcrLock.Unlock();
    if (!st) {
        return false;
    }
    // Print the real resolved profile + model files once per profile so the
    // runtime log proves which ONNX pair each entry actually uses.
    {
        static OcrProfile gLoggedProfiles[kOcrProfileCount] = {OcrProfile(-1), OcrProfile(-1), OcrProfile(-1)};
        OcrProfile logged = gLoggedProfiles[(int)profile];
        if (logged != profile) {
            gLoggedProfiles[(int)profile] = profile;
            logfa("OcrOnnx[%s] actual=%s det=%s rec=%s dict=%s slots=%d intraOpThreads=%d graphOpt=EXTENDED\n",
                  OcrProfileName(profile), OcrProfileName(st->actual), path::GetBaseNameTemp(st->detPath),
                  path::GetBaseNameTemp(st->recPath), path::GetBaseNameTemp(st->dictPath), st->slotCount,
                  gIntraOpThreads);
        }
    }
    int slot = AcquireOcrSlot(st);
    if (slot < 0) {
        return false;
    }
    bool ok = RecognizeRgbLocked(st, &st->bundles[slot], rgb, w, h, stride, boxesOut, timing);
    ReleaseOcrSlot(st, slot);
    if (timing) {
        timing->pageTotalMs += TimeSinceInMs(t0);
    }
    return ok;
}

bool OcrClassifyPageOrientationRgb(const u8* rgb, int w, int h, int stride, int* clockwiseDegrees, float* confidence,
                                   int* altClockwiseDegrees, float* altConfidence) {
    if (clockwiseDegrees) {
        *clockwiseDegrees = 0;
    }
    if (confidence) {
        *confidence = 0;
    }
    if (altClockwiseDegrees) {
        *altClockwiseDegrees = 0;
    }
    if (altConfidence) {
        *altConfidence = 0;
    }
    if (!rgb || w < 16 || h < 16 || stride < w * 3) {
        logfa("orientModel: early return rgb=%p w=%d h=%d stride=%d\n", rgb, w, h, stride);
        return false;
    }

    gOcrLock.Lock();
    bool ready = EnsureOrientationLocked();
    gOcrLock.Unlock();
    if (!ready) {
        logfa("orientModel: model NOT ready (rapid_orientation.onnx not found or failed to load)\n");
        return false;
    }

    // RapidOrientation preprocess: short edge -> 256, one centre 224 crop,
    // ImageNet norm on BGR (OpenCV imread order). Do not batch three identical
    // crops — that only wasted work.
    int shortEdge = w < h ? w : h;
    float scale = 256.f / (float)shortEdge;
    int rw = (int)(w * scale + .5f);
    int rh = (int)(h * scale + .5f);
    if (rw < 224 || rh < 224) {
        return false;
    }
    Vec<u8> resized;
    resized.SetSize((size_t)rw * (size_t)rh * 3);
    BilinearRgb(rgb, w, h, stride, &resized[0], rw, rh);
    int x0 = (rw - 224) / 2;
    int y0 = (rh - 224) / 2;
    float* input = AllocArray<float>((size_t)3 * 224 * 224);
    if (!input) {
        return false;
    }
    RgbToNchwNormBgr(&resized[0] + ((size_t)y0 * rw + x0) * 3, 224, 224, rw * 3, input);
    int64_t shape[4] = {1, 3, 224, 224};
    float* output = nullptr;
    size_t outputN = 0;
    bool ok = RunTensor(gOrientation, gOrientationIn, gOrientationOut, input, shape, 4, &output, &outputN);
    free(input);
    if (!ok || !output || outputN < 4) {
        free(output);
        return false;
    }
    // rapid_orientation.onnx already emits a 4-class probability vector
    // (sums to 1). Softmaxing again collapses e.g. 0.95 -> ~0.45 and made
    // every page look like conf≈0.45, so the 0.6 model-first gate never fired.
    float probs[4]{};
    float sum = 0;
    bool inUnit = true;
    for (int c = 0; c < 4; c++) {
        probs[c] = output[c];
        sum += probs[c];
        if (probs[c] < -0.01f || probs[c] > 1.01f) {
            inUnit = false;
        }
    }
    free(output);
    if (!(inUnit && sum > 0.95f && sum < 1.05f)) {
        float maxLogit = probs[0];
        for (int c = 1; c < 4; c++) {
            if (probs[c] > maxLogit) {
                maxLogit = probs[c];
            }
        }
        float denom = 0;
        for (int c = 0; c < 4; c++) {
            probs[c] = expf(probs[c] - maxLogit);
            denom += probs[c];
        }
        if (denom > 0) {
            for (int c = 0; c < 4; c++) {
                probs[c] /= denom;
            }
        }
    }
    int best = 0;
    int alt = 1;
    for (int c = 1; c < 4; c++) {
        if (probs[c] > probs[best]) {
            alt = best;
            best = c;
        } else if (c != best && probs[c] > probs[alt]) {
            alt = c;
        }
    }
    if (alt == best) {
        alt = best == 0 ? 1 : 0;
        for (int c = 0; c < 4; c++) {
            if (c != best && probs[c] > probs[alt]) {
                alt = c;
            }
        }
    }
    float conf = probs[best];
    float altConf = probs[alt];
    // Labels are the input's current direction (0/90/180/270). PDF correction
    // is the inverse clockwise rotation that stands the page up.
    int currentDegrees = best * 90;
    int correction = (360 - currentDegrees) % 360;
    int altCurrent = alt * 90;
    int altCorrection = (360 - altCurrent) % 360;
    logfa("orientModel: current=%d bestIdx=%d conf=%.3f correction=%d alt=%d/%.3f probs=[%.3f %.3f %.3f %.3f]\n",
          currentDegrees, best, conf, correction, altCorrection, altConf, probs[0], probs[1], probs[2], probs[3]);
    if (clockwiseDegrees) {
        *clockwiseDegrees = correction;
    }
    if (confidence) {
        *confidence = conf;
    }
    if (altClockwiseDegrees) {
        *altClockwiseDegrees = altCorrection;
    }
    if (altConfidence) {
        *altConfidence = altConf;
    }
    return true;
}
