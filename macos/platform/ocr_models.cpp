#include "utils/BaseUtil.h"
#include "utils/FileUtil.h"
#include "utils/WinUtil.h"
#include "AppTools.h"
#include "coretext_shim.h"
#include "http_mac.h"
#include "ocr_models.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

namespace {

struct OcrModelFile {
    char* name = nullptr;
    char* url = nullptr;
    char* sha256 = nullptr;
};

void FreeFiles(Vec<OcrModelFile>& files) {
    for (auto& f : files) {
        str::Free(f.name);
        str::Free(f.url);
        str::Free(f.sha256);
    }
    files.Reset();
}

bool ExtractJsonString(const char* start, const char* end, const char* key, char** out) {
    *out = nullptr;
    TempStr pattern = str::FormatTemp("\"%s\"", key);
    const char* p = start;
    while (p < end) {
        const char* found = strstr(p, pattern);
        if (!found || found >= end) {
            return false;
        }
        const char* q = found + strlen(pattern);
        while (q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
        if (q >= end || *q != ':') {
            p = found + 1;
            continue;
        }
        q++;
        while (q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
        if (q >= end || *q != '"') {
            return false;
        }
        q++;
        const char* valueStart = q;
        while (q < end && *q != '"') {
            if (*q == '\\' && q + 1 < end) q++;
            q++;
        }
        if (q >= end) {
            return false;
        }
        size_t len = (size_t)(q - valueStart);
        char* value = (char*)malloc(len + 1);
        if (!value) return false;
        size_t di = 0;
        for (size_t i = 0; i < len; i++) {
            char ch = valueStart[i];
            if (ch == '\\' && i + 1 < len) {
                i++;
                ch = valueStart[i];
            }
            value[di++] = ch;
        }
        value[di] = 0;
        *out = value;
        return true;
    }
    return false;
}

bool ParseManifest(const char* text, size_t len, Vec<OcrModelFile>& files, char** baseUrlOut, char** errOut) {
    *baseUrlOut = nullptr;
    *errOut = nullptr;
    const char* end = text + len;
    const char* filesPos = strstr(text, "\"files\"");
    if (!filesPos || filesPos >= end) {
        *errOut = str::Dup("OCR manifest missing files list");
        return false;
    }
    const char* arrStart = strchr(filesPos, '[');
    if (!arrStart || arrStart >= end) {
        *errOut = str::Dup("OCR manifest invalid files array");
        return false;
    }
    ExtractJsonString(text, end, "baseUrl", baseUrlOut);
    const char* p = arrStart + 1;
    while (p < end) {
        const char* objStart = strchr(p, '{');
        if (!objStart || objStart >= end) break;
        const char* objEnd = strchr(objStart, '}');
        if (!objEnd || objEnd >= end) break;
        OcrModelFile f;
        if (ExtractJsonString(objStart, objEnd + 1, "name", &f.name) && f.name && f.name[0] &&
            ExtractJsonString(objStart, objEnd + 1, "url", &f.url) && f.url && f.url[0]) {
            ExtractJsonString(objStart, objEnd + 1, "sha256", &f.sha256);
            files.Append(f);
        } else {
            str::Free(f.name);
            str::Free(f.url);
            str::Free(f.sha256);
        }
        p = objEnd + 1;
        const char* arrEnd = strchr(arrStart, ']');
        if (arrEnd && p > arrEnd) break;
    }
    if (files.Size() == 0) {
        *errOut = str::Dup("OCR manifest contains no files");
        return false;
    }
    return true;
}

bool ComputeSha256Hex(const char* path, char out[65]) {
    out[0] = 0;
    ByteSlice d = file::ReadFile(path);
    if (!d.data()) {
        return false;
    }
    u8 digest[32]{};
    MacShimSHA256((const uint8_t*)d.data(), d.size(), digest);
    d.Free();
    for (int i = 0; i < 32; i++) {
        snprintf(out + i * 2, 3, "%02x", digest[i]);
    }
    return true;
}

bool FileMatches(const char* path, const char* expectedSha) {
    if (!file::Exists(path)) return false;
    if (!expectedSha || !expectedSha[0]) return true;
    char actual[65]{};
    if (!ComputeSha256Hex(path, actual)) return false;
    return str::EqI(actual, expectedSha);
}

bool ResolveUrl(const char* baseUrl, const char* envBase, const char* url, char* out, size_t cap) {
    if (str::StartsWithI(url, "http://") || str::StartsWithI(url, "https://")) {
        snprintf(out, cap, "%s", url);
        return true;
    }
    const char* base = envBase && envBase[0] ? envBase : baseUrl;
    if (!base || !base[0]) return false;
    size_t bl = strlen(base);
    while (bl > 0 && base[bl - 1] == '/') bl--;
    snprintf(out, cap, "%.*s/%s", (int)bl, base, url);
    return true;
}

pthread_mutex_t gOcrModelsMutex = PTHREAD_MUTEX_INITIALIZER;

} // namespace

TempStr OcrModelsDirTemp() {
    const char* envDir = getenv("SUMATRA_OCR_DIR");
    if (envDir && envDir[0]) {
        return str::DupTemp(envDir);
    }
    TempStr appDir = GetAppDataDirTemp();
    return path::JoinTemp(appDir, "ocr");
}

TempStr OcrModelsManifestPathTemp() {
    const char* envPath = getenv("SUMATRA_OCR_MANIFEST");
    if (envPath && envPath[0]) {
        return str::DupTemp(envPath);
    }
    TempStr exeDir = GetSelfExeDirTemp();
    static const char* kCandidates[] = {"../Resources/ocr-models.json", "ocr-models.json",
                                        "macos/resources/ocr-models.json", "resources/ocr-models.json", nullptr};
    for (int i = 0; kCandidates[i]; i++) {
        TempStr p = path::JoinTemp(exeDir, kCandidates[i]);
        if (file::Exists(p)) return p;
    }
    for (int i = 0; kCandidates[i]; i++) {
        TempStr p = path::JoinTemp(".", kCandidates[i]);
        if (file::Exists(p)) return p;
    }
    return path::JoinTemp(exeDir, "ocr-models.json");
}

int OcrModelsEnsure(OcrModelProgressFn fn, char** errOut) {
    if (errOut) *errOut = nullptr;
    pthread_mutex_lock(&gOcrModelsMutex);
    char* localErr = nullptr;
    int result = 0;
    TempStr manifestPath = OcrModelsManifestPathTemp();
    ByteSlice manifest = file::ReadFile(manifestPath);
    if (!manifest.data()) {
        localErr = str::Dup(str::FormatTemp("OCR manifest not found: %s", manifestPath));
        result = 1;
    }
    Vec<OcrModelFile> files;
    char* baseUrl = nullptr;
    if (!result) {
        if (!ParseManifest((const char*)manifest.data(), manifest.size(), files, &baseUrl, &localErr)) {
            result = 1;
        }
    }
    if (manifest.data()) manifest.Free();
    TempStr dir = OcrModelsDirTemp();
    if (!result && !dir::Exists(dir)) {
        dir::CreateAll(dir);
    }
    const char* envBase = getenv("SUMATRA_OCR_BASE_URL");
    int total = files.Size();
    for (int i = 0; !result && i < total; i++) {
        OcrModelFile& f = files[i];
        TempStr target = path::JoinTemp(dir, f.name);
        if (FileMatches(target, f.sha256)) {
            if (fn) fn((i + 1) * 100 / total, 1, f.name);
            continue;
        }
        char url[1024]{};
        if (!ResolveUrl(baseUrl, envBase, f.url, url, sizeof(url))) {
            localErr = str::Dup(str::FormatTemp("invalid OCR model url for %s", f.name));
            result = 1;
            break;
        }
        if (fn) fn(i * 100 / total, 0, f.name);
        char tempName[512]{};
        snprintf(tempName, sizeof(tempName), ".%s.tmp.%d", f.name, (int)getpid());
        TempStr tempPath = path::JoinTemp(dir, tempName);
        MacHttpResult http{};
        int rc = MacHttpDownload(url, tempPath, 120000, &http);
        if (rc != 0 || http.status < 200 || http.status >= 300) {
            const char* reason = http.error ? http.error : "http error";
            localErr = str::Dup(str::FormatTemp("download %s failed: %s (status %d)", f.name, reason, http.status));
            MacHttpResultFree(&http);
            result = 1;
            break;
        }
        MacHttpResultFree(&http);
        if (f.sha256 && f.sha256[0]) {
            char actual[65]{};
            if (!ComputeSha256Hex(tempPath, actual) || !str::EqI(actual, f.sha256)) {
                localErr = str::Dup(str::FormatTemp("checksum mismatch for %s", f.name));
                unlink(tempPath);
                result = 1;
                break;
            }
        }
        if (rename(tempPath, target) != 0) {
            localErr = str::Dup(str::FormatTemp("failed to move %s into place", f.name));
            unlink(tempPath);
            result = 1;
            break;
        }
        if (fn) fn((i + 1) * 100 / total, 1, f.name);
    }
    if (result && fn) fn(100, 2, localErr ? localErr : "failed");
    FreeFiles(files);
    str::Free(baseUrl);
    pthread_mutex_unlock(&gOcrModelsMutex);
    if (result && errOut) {
        *errOut = localErr;
    } else {
        str::Free(localErr);
    }
    return result;
}

int OcrModelsCheckMissing(char** firstMissingOut, char** errOut) {
    if (firstMissingOut) *firstMissingOut = nullptr;
    if (errOut) *errOut = nullptr;
    TempStr manifestPath = OcrModelsManifestPathTemp();
    ByteSlice manifest = file::ReadFile(manifestPath);
    if (!manifest.data()) {
        if (errOut) *errOut = str::Dup(str::FormatTemp("OCR manifest not found: %s", manifestPath));
        return -1;
    }
    Vec<OcrModelFile> files;
    char* baseUrl = nullptr;
    char* err = nullptr;
    bool ok = ParseManifest((const char*)manifest.data(), manifest.size(), files, &baseUrl, &err);
    manifest.Free();
    str::Free(baseUrl);
    if (!ok) {
        if (errOut)
            *errOut = err;
        else
            str::Free(err);
        return -1;
    }
    TempStr dir = OcrModelsDirTemp();
    int missing = 0;
    for (auto& f : files) {
        TempStr target = path::JoinTemp(dir, f.name);
        if (!FileMatches(target, f.sha256)) {
            if (missing == 0 && firstMissingOut) *firstMissingOut = str::Dup(f.name);
            missing++;
        }
    }
    FreeFiles(files);
    return missing;
}
