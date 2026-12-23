#include "utils/BaseUtil.h"
#include "utils/FileUtil.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"
#include "utils/ThreadUtil.h"
#include "utils/StrQueue.h"
#include "utils/DirIter.h"

#include <dirent.h>
#include <fnmatch.h>
#include <sys/stat.h>
#include <unistd.h>

#define ZERO_PADDING_COUNT 3

namespace path {

bool IsSep(char c) {
    return c == '/' || c == '\\';
}

Type GetType(const char* path) {
    if (!path) {
        return Type::None;
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        return Type::None;
    }
    return S_ISDIR(st.st_mode) ? Type::Dir : Type::File;
}

TempStr GetBaseNameTemp(const char* path) {
    char* s = (char*)path + str::Len(path);
    for (; s > path; s--) {
        if (IsSep(s[-1])) {
            break;
        }
    }
    return s;
}

static const char* GetExtPos(const char* path) {
    const char* ext = nullptr;
    char c = *path;
    while (c) {
        if (c == '.') {
            ext = path;
        } else if (IsSep(c)) {
            ext = nullptr;
        }
        path++;
        c = *path;
    }
    return ext;
}

TempStr GetExtTemp(const char* path) {
    const char* ext = GetExtPos(path);
    if (!ext) {
        return str::DupTemp("");
    }
    return str::DupTemp(ext);
}

TempStr GetPathNoExtTemp(const char* path) {
    const char* ext = GetExtPos(path);
    if (!ext) {
        return str::DupTemp(path);
    }
    return str::DupTemp(path, ext - path);
}

TempStr JoinTemp(const char* path, const char* fileName, const char* fileName2) {
    if (fileName && IsSep(*fileName)) {
        fileName++;
    }
    size_t pathLen = str::Len(path);
    const char* sepStr = pathLen > 0 && !IsSep(path[pathLen - 1]) ? "/" : "";
    TempStr res = str::JoinTemp(path, sepStr, fileName);
    if (fileName2) {
        res = JoinTemp(res, fileName2);
    }
    return res;
}

char* Join(Arena* allocator, const char* path, const char* fileName) {
    return str::Dup(allocator, JoinTemp(path, fileName));
}

char* Join(const char* path, const char* fileName) {
    return str::Dup(JoinTemp(path, fileName));
}

bool IsDirectory(const char* path) {
    if (!path) {
        return false;
    }
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool IsSep(WCHAR c) {
    return c == L'/' || c == L'\\';
}

static const WCHAR* GetBaseNameTemp(const WCHAR* path) {
    const WCHAR* end = path + str::Len(path);
    while (end > path) {
        if (IsSep(end[-1])) {
            break;
        }
        --end;
    }
    return end;
}

TempWStr GetDirTemp(const WCHAR* path) {
    const WCHAR* baseName = GetBaseNameTemp(path);
    if (baseName == path) {
        return str::DupTemp(L".");
    }
    if (baseName == path + 1) {
        return str::DupTemp(path, 1);
    }
    return str::DupTemp(path, baseName - path - 1);
}

TempStr GetDirTemp(const char* path) {
    TempStr baseName = GetBaseNameTemp(path);
    if (baseName == path) {
        return str::DupTemp(".");
    }
    if (baseName == path + 1) {
        return str::DupTemp(path, 1);
    }
    return str::DupTemp(path, baseName - path - 1);
}

TempWStr JoinTemp(const WCHAR* path, const WCHAR* fileName, const WCHAR* fileName2) {
    if (fileName && IsSep(*fileName)) {
        fileName++;
    }
    size_t pathLen = str::Len(path);
    const WCHAR* sepStr = pathLen > 0 && !IsSep(path[pathLen - 1]) ? L"/" : L"";
    TempWStr res = str::JoinTemp(path, sepStr, fileName);
    if (fileName2) {
        res = JoinTemp(res, fileName2);
    }
    return res;
}

WCHAR* Join(const WCHAR* path, const WCHAR* fileName, const WCHAR* fileName2) {
    return str::Dup(JoinTemp(path, fileName, fileName2));
}

TempStr NormalizeTemp(const char* path) {
    if (!path) {
        return str::DupTemp("");
    }
    char resolved[PATH_MAX];
    if (realpath(path, resolved)) {
        return str::DupTemp(resolved);
    }
    return str::DupTemp(path);
}

TempStr ShortPathTemp(const char* path) {
    return NormalizeTemp(path);
}

bool IsSame(const char* path1, const char* path2) {
    if (!path1 || !path2) {
        return false;
    }
    struct stat st1;
    struct stat st2;
    if (stat(path1, &st1) == 0 && stat(path2, &st2) == 0) {
        return st1.st_dev == st2.st_dev && st1.st_ino == st2.st_ino;
    }
    return str::Eq(path1, path2);
}

bool HasVariableDriveLetter(const char*) {
    return false;
}

bool IsOnFixedDrive(const char*) {
    return true;
}

bool IsOnNetworkDrive(const char*) {
    return false;
}

bool IsCloudPlaceholder(const char*) {
    return false;
}

bool SupportsChangeNotifications(const char*) {
    return false;
}

bool Match(const char* path, const char* filter) {
    if (!path || !filter) {
        return false;
    }
    return fnmatch(filter, path, 0) == 0;
}

bool IsAbsolute(const char* path) {
    return path && path[0] == '/';
}

TempStr GetNonVirtualTemp(const char* virtualPath) {
    return str::DupTemp(virtualPath);
}

} // namespace path

TempStr GetTempFilePathTemp(const char* filePrefix) {
    const char* tempDir = getenv("TMPDIR");
    if (!tempDir || !tempDir[0]) {
        tempDir = "/tmp";
    }
    if (!filePrefix) {
        return str::DupTemp(tempDir);
    }
    TempStr pattern = str::FormatTemp("%s/%sXXXXXX", tempDir, filePrefix);
    char* buf = str::Dup(pattern);
    int fd = mkstemp(buf);
    if (fd < 0) {
        str::Free(buf);
        return nullptr;
    }
    close(fd);
    TempStr res = str::DupTemp(buf);
    str::Free(buf);
    return res;
}

TempStr GetPathInExeDirTemp(const char* fileName) {
    TempStr dir = GetSelfExeDirTemp();
    TempStr path = path::JoinTemp(dir, fileName);
    return path::NormalizeTemp(path);
}

TempStr MakeUniqueFilePathTemp(const char* path) {
    if (!file::Exists(path)) {
        return str::DupTemp(path);
    }
    TempStr noExt = path::GetPathNoExtTemp(path);
    TempStr ext = path::GetExtTemp(path);
    for (int i = 1; i < 10000; i++) {
        TempStr candidate = str::FormatTemp("%s.%d%s", noExt, i, ext);
        if (!file::Exists(candidate)) {
            return candidate;
        }
    }
    return str::DupTemp(path);
}

static FILETIME FileTimeFromTimespec(const struct timespec& ts) {
    uint64_t v = ((uint64_t)ts.tv_sec + 11644473600ULL) * 10000000ULL + (uint64_t)ts.tv_nsec / 100;
    FILETIME ft;
    ft.dwLowDateTime = (DWORD)(v & 0xFFFFFFFF);
    ft.dwHighDateTime = (DWORD)(v >> 32);
    return ft;
}

static struct timespec TimespecFromFileTime(const FILETIME& ft) {
    uint64_t v = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    uint64_t sec = v / 10000000ULL;
    uint64_t nsec = (v % 10000000ULL) * 100ULL;
    struct timespec ts;
    ts.tv_sec = sec >= 11644473600ULL ? (time_t)(sec - 11644473600ULL) : 0;
    ts.tv_nsec = (long)nsec;
    return ts;
}

namespace file {

thread_local CopyProgressCb gFileCopyProgressCb;

bool Exists(const char* path) {
    if (!path) {
        return false;
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        return false;
    }
    return !S_ISDIR(st.st_mode);
}

FILE* OpenFILE(const char* path) {
    if (!path) {
        return nullptr;
    }
    return fopen(path, "rb");
}

HANDLE OpenReadOnly(const char* path) {
    return CreateFileW(ToWStrTemp(path), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
}

ByteSlice ReadFileWithAllocator(const char* filePath, Arena* allocator) {
    FILE* fp = OpenFILE(filePath);
    if (!fp) {
        return {};
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return {};
    }
    long endPos = ftell(fp);
    if (endPos < 0) {
        fclose(fp);
        return {};
    }
    size_t size = (size_t)endPos;
    if (addOverflows<size_t>(size, ZERO_PADDING_COUNT)) {
        fclose(fp);
        return {};
    }
    char* data = AllocArray<char>(allocator, size + ZERO_PADDING_COUNT);
    if (!data) {
        fclose(fp);
        return {};
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        Free(allocator, data);
        fclose(fp);
        return {};
    }
    size_t read = size > 0 ? fread(data, 1, size, fp) : 0;
    fclose(fp);
    if (read != size) {
        Free(allocator, data);
        return {};
    }
    return {(u8*)data, size};
}

ByteSlice ReadFile(const char* path) {
    return ReadFileWithAllocator(path, nullptr);
}

bool WriteFile(const char* path, const ByteSlice& d) {
    FILE* fp = fopen(path, "wb");
    if (!fp) {
        return false;
    }
    size_t written = d.size() > 0 ? fwrite(d.data(), 1, d.size(), fp) : 0;
    bool closed = fclose(fp) == 0;
    return closed && written == d.size();
}

i64 GetSize(HANDLE h) {
    if (!h || h == INVALID_HANDLE_VALUE) {
        return -1;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size)) {
        return -1;
    }
    return size.QuadPart;
}

i64 GetSize(const char* path) {
    if (!path) {
        return -1;
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        return -1;
    }
    return (i64)st.st_size;
}

int ReadN(const char* path, char* buf, size_t toRead) {
    HANDLE h = OpenReadOnly(path);
    if (h == INVALID_HANDLE_VALUE) {
        return -1;
    }
    ZeroMemory(buf, toRead);
    DWORD read = 0;
    BOOL ok = ::ReadFile(h, buf, (DWORD)toRead, &read, nullptr);
    CloseHandle(h);
    if (!ok) {
        return -1;
    }
    return (int)read;
}

bool Delete(const char* path) {
    if (!path) {
        return false;
    }
    if (unlink(path) == 0) {
        return true;
    }
    return errno == ENOENT;
}

bool DeleteFileToTrash(const char* path) {
    if (!path) {
        return false;
    }
    return unlink(path) == 0;
}

bool Copy(const char* dst, const char* src, bool dontOverwrite, const CopyProgressCb& cbProgress) {
    if (dontOverwrite && Exists(dst)) {
        return false;
    }
    FILE* in = fopen(src, "rb");
    if (!in) {
        return false;
    }
    FILE* out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        return false;
    }
    struct stat st;
    i64 total = stat(src, &st) == 0 ? (i64)st.st_size : 0;
    char buf[64 * 1024];
    i64 copied = 0;
    bool ok = true;
    for (;;) {
        size_t n = fread(buf, 1, sizeof(buf), in);
        if (n > 0 && fwrite(buf, 1, n, out) != n) {
            ok = false;
            break;
        }
        if (n > 0) {
            copied += (i64)n;
            if (!cbProgress.IsEmpty()) {
                CopyProgress p{copied, total};
                cbProgress.Call(&p);
            }
        }
        if (n < sizeof(buf)) {
            ok = ferror(in) == 0;
            break;
        }
    }
    fclose(in);
    if (fclose(out) != 0) {
        ok = false;
    }
    return ok;
}

bool Copy(const char* dst, const char* src, bool dontOverwrite) {
    return Copy(dst, src, dontOverwrite, gFileCopyProgressCb);
}

bool Rename(const char* newPath, const char* oldPath) {
    if (!newPath || !oldPath) {
        return false;
    }
    return rename(oldPath, newPath) == 0;
}

FILETIME GetAccessTime(const char* path) {
    struct stat st;
    if (!path || stat(path, &st) != 0) {
        return FILETIME{};
    }
    return FileTimeFromTimespec(st.st_atimespec);
}

bool SetAccessTime(const char* path, FILETIME accessTime) {
    struct timespec times[2];
    times[0] = TimespecFromFileTime(accessTime);
    times[1].tv_sec = 0;
    times[1].tv_nsec = UTIME_OMIT;
    return utimensat(AT_FDCWD, path, times, 0) == 0;
}

FILETIME GetModificationTime(const char* path) {
    struct stat st;
    if (!path || stat(path, &st) != 0) {
        return FILETIME{};
    }
    return FileTimeFromTimespec(st.st_mtimespec);
}

bool SetModificationTime(const char* path, FILETIME lastMod) {
    struct timespec times[2];
    times[0].tv_sec = 0;
    times[0].tv_nsec = UTIME_OMIT;
    times[1] = TimespecFromFileTime(lastMod);
    return utimensat(AT_FDCWD, path, times, 0) == 0;
}

DWORD GetAttributes(const char* path) {
    struct stat st;
    if (!path || stat(path, &st) != 0) {
        return INVALID_FILE_ATTRIBUTES;
    }
    if (S_ISDIR(st.st_mode)) {
        return FILE_ATTRIBUTE_DIRECTORY;
    }
    DWORD attrs = FILE_ATTRIBUTE_NORMAL;
    if ((st.st_mode & S_IWUSR) == 0) {
        attrs |= FILE_ATTRIBUTE_READONLY;
    }
    return attrs;
}

bool SetAttributes(const char* path, DWORD attrs) {
    struct stat st;
    if (!path || stat(path, &st) != 0) {
        return false;
    }
    mode_t mode = st.st_mode;
    if (attrs & FILE_ATTRIBUTE_READONLY) {
        mode &= (mode_t)~0222;
    } else {
        mode |= S_IWUSR;
    }
    return chmod(path, mode) == 0;
}

bool StartsWithN(const char* path, const char* s, size_t len) {
    char* buf = AllocArrayTemp<char>(len);
    if (!buf) {
        return false;
    }
    if (ReadN(path, buf, len) != (int)len) {
        return false;
    }
    return memcmp(buf, s, len) == 0;
}

bool StartsWith(const char* path, const char* s) {
    return StartsWithN(path, s, str::Len(s));
}

int GetZoneIdentifier(const char*) {
    return -1;
}

bool SetZoneIdentifier(const char*, int) {
    return false;
}

bool DeleteZoneIdentifier(const char*) {
    return true;
}

} // namespace file

namespace dir {

bool Exists(const WCHAR* dir) {
    return Exists(ToUtf8Temp(dir));
}

bool Exists(const char* dir) {
    return path::IsDirectory(dir);
}

bool Create(const char* dir) {
    if (!dir) {
        return false;
    }
    if (mkdir(dir, 0755) == 0) {
        return true;
    }
    return errno == EEXIST && path::IsDirectory(dir);
}

bool CreateAll(const char* dir) {
    TempStr parent = path::GetDirTemp(dir);
    if (!str::Eq(parent, dir) && !Exists(parent)) {
        CreateAll(parent);
    }
    return Create(dir);
}

bool CreateForFile(const char* path) {
    TempStr dir = path::GetDirTemp(path);
    return CreateAll(dir);
}

bool RemoveAll(const char* dir) {
    return rmdir(dir) == 0;
}

bool HasWriteAccess(const char* dir) {
    if (!dir) {
        return false;
    }
    return access(dir, W_OK) == 0;
}

} // namespace dir

bool FileTimeEq(const FILETIME& a, const FILETIME& b) {
    return a.dwLowDateTime == b.dwLowDateTime && a.dwHighDateTime == b.dwHighDateTime;
}

bool IsRegularFile(DWORD fileAttr) {
    if (fileAttr & FILE_ATTRIBUTE_DEVICE) {
        return false;
    }
    if (fileAttr & FILE_ATTRIBUTE_DIRECTORY) {
        return false;
    }
    if (fileAttr & FILE_ATTRIBUTE_OFFLINE) {
        return false;
    }
    if (fileAttr & FILE_ATTRIBUTE_TEMPORARY) {
        return false;
    }
    if (fileAttr & FILE_ATTRIBUTE_REPARSE_POINT) {
        return false;
    }
    return true;
}

bool IsDirectory(DWORD fileAttr) {
    return (fileAttr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

static bool IsSpecialDir(const char* s) {
    return str::Eq(s, ".") || str::Eq(s, "..");
}

static void AdvanceDirIter(DirIter::iterator* it) {
    if (it->didFinish) {
        return;
    }
    if (it->data.stopTraversal) {
        it->didFinish = true;
        return;
    }
    bool includeFiles = it->di->includeFiles;
    bool includeDirs = it->di->includeDirs;
    bool recur = it->di->recurse;
NextDir:
    if (!it->pattern) {
        int nDirs = it->dirsToVisit.Size();
        if (nDirs == 0) {
            goto DidFinish;
        }
        it->currDir = it->dirsToVisit.RemoveAt(nDirs - 1);
        TempWStr ws = ToWStrTemp(it->currDir);
        it->pattern = path::Join(ws, L"*");
        it->h = FindFirstFileW(it->pattern, &it->fd);
        if (!IsValidHandle(it->h)) {
            str::FreePtr(&it->pattern);
            goto NextDir;
        }
    } else {
        if (!FindNextFileW(it->h, &it->fd)) {
            SafeFindClose(&it->h);
            str::FreePtr(&it->pattern);
            goto NextDir;
        }
    }
    while (true) {
        bool isFile = IsRegularFile(it->fd.dwFileAttributes);
        bool isDir = IsDirectory(it->fd.dwFileAttributes);
        char* name = ToUtf8Temp(it->fd.cFileName);
        char* fullPath = path::JoinTemp(it->currDir, name);
        it->data.name = name;
        it->data.filePath = fullPath;
        if (isFile && includeFiles) {
            return;
        }
        if (isDir && !IsSpecialDir(name)) {
            if (recur) {
                it->dirsToVisit.Append(fullPath);
            }
            if (includeDirs) {
                return;
            }
        }
        if (!FindNextFileW(it->h, &it->fd)) {
            SafeFindClose(&it->h);
            str::FreePtr(&it->pattern);
            goto NextDir;
        }
    }
DidFinish:
    str::FreePtr(&it->pattern);
    SafeFindClose(&it->h);
    it->didFinish = true;
}

DirIter::iterator::iterator(const DirIter* di, bool didFinish) {
    this->di = di;
    this->dirsToVisit.Append(di->dir);
    this->didFinish = didFinish;
    this->data.fd = &this->fd;
    AdvanceDirIter(this);
}

DirIter::iterator::~iterator() {
    str::Free(pattern);
}

DirIter::iterator DirIter::begin() const {
    return DirIter::iterator(this, false);
}

DirIter::iterator DirIter::end() const {
    return DirIter::iterator(this, true);
}

DirIterEntry* DirIter::iterator::operator*() {
    if (didFinish) {
        return nullptr;
    }
    return &data;
}

DirIter::iterator DirIter::iterator::operator++(int) {
    auto res = *this;
    AdvanceDirIter(this);
    return res;
}

DirIter::iterator& DirIter::iterator::operator++() {
    AdvanceDirIter(this);
    return *this;
}

DirIter::iterator& DirIter::iterator::operator+(int n) {
    for (int i = 0; i < n; i++) {
        AdvanceDirIter(this);
    }
    return *this;
}

bool operator==(const DirIter::iterator& a, const DirIter::iterator& b) {
    return a.di == b.di && a.didFinish == b.didFinish;
}

bool operator!=(const DirIter::iterator& a, const DirIter::iterator& b) {
    return !(a == b);
}

i64 GetFileSize(WIN32_FIND_DATAW* fd) {
    ULARGE_INTEGER ul;
    ul.HighPart = fd->nFileSizeHigh;
    ul.LowPart = fd->nFileSizeLow;
    return (i64)ul.QuadPart;
}

struct DirTraverseThreadData {
    StrQueue* queue = nullptr;
    const char* dir = nullptr;
    bool recurse = false;
    ~DirTraverseThreadData() {
        str::FreePtr(&dir);
    }
};

static void DirTraverseThread(DirTraverseThreadData* td) {
    DirIter di(td->dir);
    di.includeFiles = true;
    di.includeDirs = false;
    di.recurse = td->recurse;
    for (DirIterEntry* de : di) {
        td->queue->Append(de->filePath);
    }
    td->queue->MarkFinished();
    delete td;
}

void StartDirTraverseAsync(StrQueue* queue, const char* dir, bool recurse) {
    auto* td = new DirTraverseThreadData{queue, str::Dup(dir), recurse};
    auto fn = MkFunc0(DirTraverseThread, td);
    RunAsync(fn, "DirTraverseThread");
}
