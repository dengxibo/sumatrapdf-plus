#include "utils/BaseUtil.h"
#include "utils/WinUtil.h"
#include "utils/FileUtil.h"
#include "utils/Log.h"

#include <mach-o/dyld.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

bool ToBool(BOOL b) {
    return b != FALSE;
}

bool IsValidHandle(HANDLE h) {
    return h != nullptr && h != INVALID_HANDLE_VALUE;
}

bool SafeCloseHandle(HANDLE* h) {
    if (!h || !IsValidHandle(*h)) {
        return false;
    }
    CloseHandle(*h);
    *h = nullptr;
    return true;
}

bool SafeFindClose(HANDLE* h) {
    if (!h || !IsValidHandle(*h)) {
        return false;
    }
    FindClose(*h);
    *h = nullptr;
    return true;
}

void FillWndClassEx(WNDCLASSEX& wcex, const WCHAR* clsName, WNDPROC wndproc) {
    ZeroMemory(&wcex, sizeof(wcex));
    wcex.lpfnWndProc = wndproc;
    wcex.lpszClassName = clsName;
}

void MoveWindow(HWND, Rect) {}
void MoveWindow(HWND, RECT*) {}

bool IsOs64() {
    return true;
}

bool IsProcess64() {
    return true;
}

bool IsProcess32() {
    return false;
}

bool IsArmBuild() {
    return true;
}

bool IsRunningInWow64() {
    return false;
}

bool IsProcessAndOsArchSame() {
    return true;
}

bool GetOsVersion(OSVERSIONINFOEX& ver) {
    ZeroMemory(&ver, sizeof(ver));
    ver.dwMajorVersion = 15;
    ver.dwMinorVersion = 0;
    return true;
}

TempStr OsNameFromVerTemp(const OSVERSIONINFOEX&) {
    return str::DupTemp("macOS");
}

TempStr GetWindowsVerTemp() {
    return str::DupTemp("macOS");
}

TempStr GetEnvVariableTemp(const char* name) {
    if (!name) {
        return nullptr;
    }
    const char* v = getenv(name);
    if (!v) {
        return nullptr;
    }
    return str::DupTemp(v);
}

TempStr GetLastErrorStrTemp(DWORD err) {
    int code = err ? (int)err : errno;
    return str::DupTemp(strerror(code));
}

void LogLastError(DWORD err) {
    logf("LogLastError: %s\n", GetLastErrorStrTemp(err));
}

void DbgOutLastError(DWORD err) {
    LogLastError(err);
}

TempStr GetTempDirTemp() {
    const char* tmp = getenv("TMPDIR");
    if (!tmp || !tmp[0]) {
        tmp = "/tmp";
    }
    return str::DupTemp(tmp);
}

static TempStr GetHomeDirTemp() {
    const char* home = getenv("HOME");
    return str::DupTemp(home ? home : "/");
}

TempStr GetSpecialFolderTemp(int csidl, bool createIfMissing) {
    const char* sub = "Library/Application Support";
    if (csidl == CSIDL_PERSONAL) {
        sub = "Documents";
    } else if (csidl == CSIDL_PROFILE) {
        sub = "";
    } else if (csidl == CSIDL_PROGRAM_FILES || csidl == CSIDL_PROGRAM_FILESX86) {
        sub = "Applications";
    }
    TempStr home = GetHomeDirTemp();
    TempStr dir = sub[0] ? path::JoinTemp(home, sub) : home;
    if (createIfMissing) {
        dir::CreateAll(dir);
    }
    return dir;
}

TempStr GetSelfExePathTemp() {
    static char pathBuf[4096];
    uint32_t size = sizeof(pathBuf);
    if (_NSGetExecutablePath(pathBuf, &size) != 0) {
        return str::DupTemp("/usr/bin/SumatraPDF-Plus");
    }
    char resolved[PATH_MAX];
    if (realpath(pathBuf, resolved)) {
        return str::DupTemp(resolved);
    }
    return str::DupTemp(pathBuf);
}

WCHAR* GetSelfExePathW() {
    return str::Dup(ToWStrTemp(GetSelfExePathTemp()));
}

TempStr GetSelfExeDirTemp() {
    TempStr exe = GetSelfExePathTemp();
    return path::GetDirTemp(exe);
}

void ChangeCurrDirToDocuments() {
    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof(cwd))) {
        return;
    }
    TempStr docs = GetSpecialFolderTemp(CSIDL_PERSONAL, false);
    if (chdir(docs) != 0) {
        logf("ChangeCurrDirToDocuments: chdir failed\n");
    }
}

int FileTimeDiffInSecs(const FILETIME& ft1, const FILETIME& ft2) {
    uint64_t v1 = ((uint64_t)ft1.dwHighDateTime << 32) | ft1.dwLowDateTime;
    uint64_t v2 = ((uint64_t)ft2.dwHighDateTime << 32) | ft2.dwLowDateTime;
    return (int)((v1 - v2) / 10000000ULL);
}

RenderedBitmap::RenderedBitmap(HBITMAP hbmp, Size size, HANDLE hMap) {
    this->hbmp = hbmp;
    this->hMap = hMap;
    this->size = size;
}

RenderedBitmap::~RenderedBitmap() {
    if (hbmp) {
        DeleteObject(hbmp);
    }
    if (hMap) {
        CloseHandle(hMap);
    }
}

RenderedBitmap* RenderedBitmap::Clone() const {
    Size sz = GetBitmapSize(hbmp);
    HBITMAP copy = CreateMemoryBitmap(sz);
    if (!copy) {
        return nullptr;
    }
    HDC dst = CreateCompatibleDC(nullptr);
    HDC src = CreateCompatibleDC(nullptr);
    SelectObject(src, hbmp);
    BitBlt(dst, 0, 0, sz.dx, sz.dy, src, 0, 0, SRCCOPY);
    DeleteDC(src);
    DeleteDC(dst);
    return new RenderedBitmap(copy, sz);
}

HBITMAP RenderedBitmap::GetBitmap() const {
    return hbmp;
}

bool RenderedBitmap::IsValid() {
    return hbmp != nullptr;
}

bool RenderedBitmap::Blit(HDC hdc, Rect target) {
    (void)hdc;
    (void)target;
    return false;
}

Size BlittableBitmap::GetSize() {
    return size;
}

i64 BlittableBitmapByteSize(BlittableBitmap* bmp) {
    if (!bmp) {
        return 0;
    }
    return (i64)bmp->size.dx * bmp->size.dy * 4;
}

Size GetBitmapSize(HBITMAP hbmp) {
    BITMAP bm{};
    if (GetObject(hbmp, sizeof(bm), &bm) == 0) {
        return {};
    }
    return Size(bm.bmWidth, bm.bmHeight);
}

HBITMAP CreateMemoryBitmap(Size size, HANDLE* hDataMapping) {
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = size.dx;
    bmi.bmiHeader.biHeight = -size.dy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP hbmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    DeleteDC(dc);
    if (hDataMapping) {
        *hDataMapping = nullptr;
    }
    return hbmp;
}

bool BlitHBITMAP(HBITMAP hbmp, HDC hdc, Rect target) {
    (void)hdc;
    (void)target;
    return hbmp != nullptr;
}

double GetProcessRunningTime() {
    static timespec start{};
    static bool initialized = false;
    if (!initialized) {
        clock_gettime(CLOCK_MONOTONIC, &start);
        initialized = true;
    }
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)(now.tv_sec - start.tv_sec) + (double)(now.tv_nsec - start.tv_nsec) / 1e9;
}

void RectInflateTB(RECT& r, int top, int bottom) {
    r.top -= top;
    r.bottom += bottom;
}

void DivideRectH(const RECT& r, int y, int dy, RECT& r1, RECT& r2, RECT& r3) {
    r1 = r;
    r1.bottom = y;
    r2 = r;
    r2.top = y;
    r2.bottom = y + dy;
    r3 = r;
    r3.top = y + dy;
}

void DivideRectV(const RECT& r, int x, int dx, RECT& r1, RECT& r2, RECT& r3) {
    r1 = r;
    r1.right = x;
    r2 = r;
    r2.left = x;
    r2.right = x + dx;
    r3 = r;
    r3.left = x + dx;
}

int GetMeasurementSystem() {
    return 0;
}

class MacMemoryStream final : public IStream {
  public:
    MacMemoryStream(const u8* data, size_t len, bool takeOwnership) {
        this->takeOwnership = takeOwnership;
        if (takeOwnership) {
            this->data = (u8*)data;
        } else if (data && len > 0) {
            this->data = (u8*)malloc(len);
            memcpy(this->data, data, len);
        }
        this->len = len;
        this->pos = 0;
    }

    ~MacMemoryStream() override {
        if (takeOwnership) {
            free(data);
        }
    }

    HRESULT QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) {
            return E_POINTER;
        }
        if (memcmp(&riid, &IID_IUnknown, sizeof(GUID)) == 0 ||
            memcmp(&riid, &IID_ISequentialStream, sizeof(GUID)) == 0 ||
            memcmp(&riid, &IID_IStream, sizeof(GUID)) == 0) {
            *ppv = static_cast<IStream*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG AddRef() override {
        return (ULONG)InterlockedIncrement(&refCount);
    }

    ULONG Release() override {
        LONG r = InterlockedDecrement(&refCount);
        if (r == 0) {
            delete this;
        }
        return (ULONG)r;
    }

    HRESULT Read(void* pv, ULONG cb, ULONG* pcbRead) override {
        if (!pv && cb > 0) {
            return E_POINTER;
        }
        size_t avail = pos < len ? len - pos : 0;
        size_t n = cb < avail ? cb : avail;
        if (n > 0 && data) {
            memcpy(pv, data + pos, n);
        }
        pos += n;
        if (pcbRead) {
            *pcbRead = (ULONG)n;
        }
        return n == cb ? S_OK : S_FALSE;
    }

    HRESULT Write(const void*, ULONG, ULONG* pcbWritten) override {
        if (pcbWritten) {
            *pcbWritten = 0;
        }
        return E_NOTIMPL;
    }

    HRESULT Seek(LARGE_INTEGER dlibMove, DWORD dwOrigin, ULARGE_INTEGER* newPos) override {
        i64 base = 0;
        if (dwOrigin == STREAM_SEEK_CUR) {
            base = (i64)pos;
        } else if (dwOrigin == STREAM_SEEK_END) {
            base = (i64)len;
        }
        i64 np = base + dlibMove.QuadPart;
        if (np < 0) {
            return E_INVALIDARG;
        }
        pos = (size_t)np;
        if (newPos) {
            newPos->QuadPart = (uint64_t)pos;
        }
        return S_OK;
    }

    HRESULT SetSize(ULARGE_INTEGER newSize) override {
        size_t ns = (size_t)newSize.QuadPart;
        u8* nd = (u8*)realloc(data, ns ? ns : 1);
        if (!nd && ns > 0) {
            return E_OUTOFMEMORY;
        }
        data = nd;
        len = ns;
        if (pos > len) {
            pos = len;
        }
        return S_OK;
    }

    HRESULT CopyTo(IStream* dst, ULARGE_INTEGER cb, ULARGE_INTEGER* pcbRead, ULARGE_INTEGER* pcbWritten) override {
        if (!dst) {
            return E_POINTER;
        }
        size_t want = (size_t)cb.QuadPart;
        size_t avail = pos < len ? len - pos : 0;
        size_t n = want < avail ? want : avail;
        ULONG written = 0;
        HRESULT hr = dst->Write(data + pos, (ULONG)n, &written);
        pos += written;
        if (pcbRead) {
            pcbRead->QuadPart = written;
        }
        if (pcbWritten) {
            pcbWritten->QuadPart = written;
        }
        return hr;
    }

    HRESULT Commit(DWORD) override {
        return S_OK;
    }

    HRESULT Revert() override {
        return S_OK;
    }

    HRESULT LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override {
        return E_NOTIMPL;
    }

    HRESULT UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override {
        return E_NOTIMPL;
    }

    HRESULT Stat(STATSTG* stat, DWORD) override {
        if (!stat) {
            return E_POINTER;
        }
        ZeroMemory(stat, sizeof(*stat));
        stat->cbSize.QuadPart = len;
        stat->type = 2;
        return S_OK;
    }

    HRESULT Clone(IStream** ppstm) override {
        if (!ppstm) {
            return E_POINTER;
        }
        auto* copy = new MacMemoryStream(data, len, false);
        copy->pos = pos;
        *ppstm = copy;
        return S_OK;
    }

  private:
    u8* data = nullptr;
    size_t len = 0;
    size_t pos = 0;
    bool takeOwnership = false;
    volatile LONG refCount = 1;
};

IStream* CreateStreamFromData(const ByteSlice& data) {
    if (data.empty()) {
        return nullptr;
    }
    return new MacMemoryStream(data.data(), data.size(), false);
}

bool ReadDataFromStream(IStream* stream, void* buffer, size_t len, size_t offset) {
    if (!stream || !buffer) {
        return false;
    }
    LARGE_INTEGER move;
    move.QuadPart = (LONGLONG)offset;
    if (stream->Seek(move, STREAM_SEEK_SET, nullptr) != S_OK) {
        return false;
    }
    ULONG read = 0;
    HRESULT hr = stream->Read(buffer, (ULONG)len, &read);
    return hr == S_OK && read == len;
}

ByteSlice GetDataFromStream(IStream* stream, HRESULT* resOpt) {
    if (!stream) {
        if (resOpt) {
            *resOpt = E_INVALIDARG;
        }
        return {};
    }
    ULARGE_INTEGER oldPos{};
    LARGE_INTEGER zero{};
    stream->Seek(zero, STREAM_SEEK_CUR, &oldPos);
    STATSTG stat{};
    HRESULT hr = stream->Stat(&stat, 0);
    if (hr != S_OK) {
        if (resOpt) {
            *resOpt = hr;
        }
        return {};
    }
    size_t len = (size_t)stat.cbSize.QuadPart;
    LARGE_INTEGER start{};
    stream->Seek(start, STREAM_SEEK_SET, nullptr);
    u8* buf = AllocArray<u8>(nullptr, len);
    if (!buf) {
        if (resOpt) {
            *resOpt = E_OUTOFMEMORY;
        }
        return {};
    }
    ByteSlice result(buf, len);
    ULONG read = 0;
    hr = stream->Read(buf, (ULONG)len, &read);
    if (hr != S_OK || read != len) {
        result.Free();
        if (resOpt) {
            *resOpt = hr != S_OK ? hr : E_FAIL;
        }
        return {};
    }
    LARGE_INTEGER restore;
    restore.QuadPart = (LONGLONG)oldPos.QuadPart;
    stream->Seek(restore, STREAM_SEEK_SET, nullptr);
    if (resOpt) {
        *resOpt = S_OK;
    }
    return result;
}

ByteSlice GetStreamOrFileData(IStream* stream, const char* filePath) {
    if (stream) {
        return GetDataFromStream(stream, nullptr);
    }
    if (filePath) {
        return file::ReadFile(filePath);
    }
    return {};
}

HBITMAP CreateStreamBitmap(IStream*);

uint GuessTextCodepage(const char* data, size_t len, uint defVal) {
    (void)data;
    (void)len;
    return defVal;
}

char* NormalizeString(const char* str, int) {
    return str::Dup(str);
}

void ResizeHwndToClientArea(HWND, int, int, bool) {}
void ResizeWindow(HWND, int, int) {}

void MessageBoxWarningSimple(HWND, const WCHAR* msg, const WCHAR* title) {
    logf("MessageBoxWarningSimple: %ls %ls\n", msg ? msg : L"", title ? title : L"");
}

void MessageBoxNYI(HWND) {}

bool RegisterServerDLL(const char*, const char*) {
    return false;
}

bool UnRegisterServerDLL(const char*, const char*) {
    return false;
}

bool RegisterOrUnregisterServerDLL(const char*, bool, const char*) {
    return false;
}
