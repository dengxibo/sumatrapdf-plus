#ifndef MacCompatBaseCompat_h
#define MacCompatBaseCompat_h

#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <time.h>
#include <ctype.h>
#include <wchar.h>
#include <sys/stat.h>
#include <sys/types.h>

#if defined(__cplusplus)
#include <cmath>
#endif

#ifndef WINAPI
#define WINAPI
#endif
#ifndef APIENTRY
#define APIENTRY
#endif
#ifndef CALLBACK
#define CALLBACK
#endif
#ifndef PASCAL
#define PASCAL
#endif
#ifndef CDECL
#define CDECL
#endif
#ifndef __stdcall
#define __stdcall
#endif
#ifndef __cdecl
#define __cdecl
#endif
#ifndef __fastcall
#define __fastcall
#endif
#ifndef DECLSPEC_IMPORT
#define DECLSPEC_IMPORT
#endif
#ifndef __declspec
#define __declspec(x)
#endif
#ifndef FORCEINLINE
#define FORCEINLINE inline __attribute__((always_inline))
#endif
#ifndef __forceinline
#define __forceinline inline __attribute__((always_inline))
#endif
#ifndef NOINLINE
#define NOINLINE __attribute__((noinline))
#endif

typedef char CHAR;
typedef unsigned char UCHAR;
typedef wchar_t WCHAR;
typedef uint8_t BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef int32_t INT;
typedef uint32_t UINT;
typedef int32_t BOOL;
typedef int16_t SHORT;
typedef uint16_t USHORT;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef int64_t INT64;
typedef uint64_t UINT64;
typedef uintptr_t UINT_PTR;
typedef intptr_t INT_PTR;
typedef intptr_t LONG_PTR;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef intptr_t LPARAM;
typedef uintptr_t WPARAM;
typedef intptr_t LRESULT;
typedef float FLOAT;
typedef double DOUBLE;
typedef uint32_t COLORREF;
typedef int32_t HRESULT;
typedef uint16_t ATOM;
typedef uint32_t LCID;
typedef uint32_t LCTYPE;
typedef uint16_t LANGID;
typedef void VOID;
typedef const void* LPCVOID;
typedef void* LPVOID;
typedef void* PVOID;
typedef unsigned char byte;
typedef char* LPSTR;
typedef const char* LPCSTR;
typedef WCHAR* LPWSTR;
typedef const WCHAR* LPCWSTR;
typedef BYTE* LPBYTE;
typedef uint8_t BOOLEAN;
typedef unsigned char* PUCHAR;
typedef void* HGLOBAL;
typedef void* HLOCAL;
typedef void* HRSRC;
typedef void* HANDLE;
typedef HANDLE HINTERNET;

#define DECLARE_HANDLE(name) \
    struct name##__ {        \
        int unused;          \
    };                       \
    typedef struct name##__* name

DECLARE_HANDLE(HWND);
DECLARE_HANDLE(HDC);
typedef void* HBITMAP;
typedef void* HICON;
typedef void* HCURSOR;
typedef void* HBRUSH;
typedef void* HFONT;
typedef void* HPEN;
typedef void* HRGN;
typedef void* HPALETTE;
typedef void* HGDIOBJ;
DECLARE_HANDLE(HDWP);
DECLARE_HANDLE(HMENU);
DECLARE_HANDLE(HINSTANCE);
DECLARE_HANDLE(HKEY);
DECLARE_HANDLE(HMONITOR);
DECLARE_HANDLE(HIMAGELIST);
DECLARE_HANDLE(HWINEVENTHOOK);
DECLARE_HANDLE(HGLRC);
DECLARE_HANDLE(HHOOK);
DECLARE_HANDLE(HACCEL);
DECLARE_HANDLE(HDROP);
typedef HINSTANCE HMODULE;

#define HKEY_CLASSES_ROOT ((HKEY)(uintptr_t)0x80000000)
#define HKEY_CURRENT_USER ((HKEY)(uintptr_t)0x80000001)
#define HKEY_LOCAL_MACHINE ((HKEY)(uintptr_t)0x80000002)
#define HKEY_CURRENT_CONFIG ((HKEY)(uintptr_t)0x80000005)

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#ifndef S_OK
#define S_OK ((HRESULT)0)
#endif
#ifndef S_FALSE
#define S_FALSE ((HRESULT)1)
#endif
#ifndef E_NOTIMPL
#define E_NOTIMPL ((HRESULT)0x80004001)
#endif
#ifndef E_NOINTERFACE
#define E_NOINTERFACE ((HRESULT)0x80004002)
#endif
#ifndef E_FAIL
#define E_FAIL ((HRESULT)0x80004005)
#endif
#ifndef E_ABORT
#define E_ABORT ((HRESULT)0x80004004)
#endif
#ifndef E_INVALIDARG
#define E_INVALIDARG ((HRESULT)0x80070057)
#endif
#ifndef E_OUTOFMEMORY
#define E_OUTOFMEMORY ((HRESULT)0x8007000E)
#endif
#ifndef E_POINTER
#define E_POINTER ((HRESULT)0x80004003)
#endif
#ifndef CSIDL_PERSONAL
#define CSIDL_PERSONAL 0x0005
#define CSIDL_PROFILE 0x0028
#define CSIDL_APPDATA 0x001a
#define CSIDL_LOCAL_APPDATA 0x001c
#define CSIDL_PROGRAM_FILES 0x0026
#define CSIDL_PROGRAM_FILESX86 0x002a
#endif
#ifndef SUCCEEDED
#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)
#endif
#ifndef FAILED
#define FAILED(hr) (((HRESULT)(hr)) < 0)
#endif

#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define INVALID_FILE_ATTRIBUTES ((DWORD)0xFFFFFFFF)
#define INVALID_FILE_SIZE ((DWORD)0xFFFFFFFF)
#define MAX_PATH 260
#define LF_FACESIZE 32
#define LF_FULLFACESIZE 64

struct _GUID {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t Data4[8];
};
typedef struct _GUID GUID;
typedef GUID IID;
typedef GUID CLSID;
typedef const GUID& REFIID;
typedef const GUID& REFCLSID;
typedef GUID* LPGUID;
typedef GUID* LPCLSID;

struct POINT {
    LONG x;
    LONG y;
};
struct POINTL {
    LONG x;
    LONG y;
};
struct SIZE {
    LONG cx;
    LONG cy;
};
struct RECT {
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
};
struct RECTL {
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
};
typedef struct POINT* LPPOINT;
typedef struct SIZE* LPSIZE;
typedef struct RECT* LPRECT;
typedef const RECT* LPCRECT;

struct FILETIME {
    DWORD dwLowDateTime;
    DWORD dwHighDateTime;
};
struct SYSTEMTIME {
    WORD wYear;
    WORD wMonth;
    WORD wDayOfWeek;
    WORD wDay;
    WORD wHour;
    WORD wMinute;
    WORD wSecond;
    WORD wMilliseconds;
};
typedef SYSTEMTIME* LPSYSTEMTIME;

#define _stat stat
typedef FILETIME* LPFILETIME;

union LARGE_INTEGER {
    struct {
        DWORD LowPart;
        LONG HighPart;
    };
    LONGLONG QuadPart;
};
typedef LARGE_INTEGER* PLARGE_INTEGER;

union ULARGE_INTEGER {
    struct {
        DWORD LowPart;
        DWORD HighPart;
    };
    ULONGLONG QuadPart;
};
typedef ULARGE_INTEGER* PULARGE_INTEGER;

typedef struct {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
    DWORD dwReserved0;
    DWORD dwReserved1;
    WCHAR cFileName[MAX_PATH];
    WCHAR cAlternateFileName[14];
} WIN32_FIND_DATAW;
typedef WIN32_FIND_DATAW WIN32_FIND_DATA;
typedef WIN32_FIND_DATAW* PWIN32_FIND_DATAW;

typedef struct {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
} WIN32_FILE_ATTRIBUTE_DATA;

typedef struct {
    union {
        DWORD dwOemId;
        struct {
            WORD wProcessorArchitecture;
            WORD wReserved;
        };
    };
    DWORD dwPageSize;
    LPVOID lpMinimumApplicationAddress;
    LPVOID lpMaximumApplicationAddress;
    ULONG_PTR dwActiveProcessorMask;
    DWORD dwNumberOfProcessors;
    DWORD dwProcessorType;
    DWORD dwAllocationGranularity;
    WORD wProcessorLevel;
    WORD wProcessorRevision;
} SYSTEM_INFO;

typedef struct {
    DWORD dwLength;
    DWORD dwMemoryLoad;
    ULONGLONG ullTotalPhys;
    ULONGLONG ullAvailPhys;
    ULONGLONG ullTotalPageFile;
    ULONGLONG ullAvailPageFile;
    ULONGLONG ullTotalVirtual;
    ULONGLONG ullAvailVirtual;
    ULONGLONG ullAvailExtendedVirtual;
} MEMORYSTATUSEX;

typedef struct {
    DWORD dwOSVersionInfoSize;
    DWORD dwMajorVersion;
    DWORD dwMinorVersion;
    DWORD dwBuildNumber;
    DWORD dwPlatformId;
    WCHAR szCSDVersion[128];
    WORD wServicePackMajor;
    WORD wServicePackMinor;
    WORD wSuiteMask;
    BYTE wProductType;
    BYTE wReserved;
} OSVERSIONINFOEX;

typedef struct {
    DWORD dwOSVersionInfoSize;
    DWORD dwMajorVersion;
    DWORD dwMinorVersion;
    DWORD dwBuildNumber;
    DWORD dwPlatformId;
    WCHAR szCSDVersion[128];
} OSVERSIONINFO;

typedef struct {
    LARGE_INTEGER start;
    LARGE_INTEGER end;
} EVENT_TRACE_HEADER;

typedef struct {
    pthread_mutex_t mutex;
} CRITICAL_SECTION;
typedef CRITICAL_SECTION* PCRITICAL_SECTION;
typedef CRITICAL_SECTION* LPCRITICAL_SECTION;

typedef struct {
    void* ptr;
} SRWLOCK;
typedef SRWLOCK* PSRWLOCK;
#define SRWLOCK_INIT {nullptr}

typedef struct {
    pthread_cond_t cond;
    pthread_mutex_t mutex;
    int signaled;
} CONDITION_VARIABLE;
typedef CONDITION_VARIABLE* PCONDITION_VARIABLE;

typedef struct {
    pthread_once_t once;
    int done;
} INIT_ONCE;
typedef INIT_ONCE* PINIT_ONCE;
#define INIT_ONCE_STATIC_INIT {PTHREAD_ONCE_INIT, 0}
typedef BOOL(CALLBACK* PINIT_ONCE_FN)(PINIT_ONCE, PVOID, PVOID*);

typedef struct {
    LONG lfHeight;
    LONG lfWidth;
    LONG lfEscapement;
    LONG lfOrientation;
    LONG lfWeight;
    BYTE lfItalic;
    BYTE lfUnderline;
    BYTE lfStrikeOut;
    BYTE lfCharSet;
    BYTE lfOutPrecision;
    BYTE lfClipPrecision;
    BYTE lfQuality;
    BYTE lfPitchAndFamily;
    WCHAR lfFaceName[LF_FACESIZE];
} LOGFONTW;
typedef LOGFONTW LOGFONT;

typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef struct {
    UINT style;
    WNDPROC lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    const WCHAR* lpszMenuName;
    const WCHAR* lpszClassName;
    HICON hIconSm;
} WNDCLASSEXW;
typedef WNDCLASSEXW WNDCLASSEX;
typedef struct {
    UINT cbSize;
    DWORD style;
    WNDPROC lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    const WCHAR* lpszMenuName;
    const WCHAR* lpszClassName;
} WNDCLASSW;

typedef struct {
    HDC hdc;
    BOOL fErase;
    RECT rcPaint;
    BOOL fRestore;
    BOOL fIncUpdate;
    BYTE rgbReserved[32];
} PAINTSTRUCT;

typedef struct {
    HWND hwnd;
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
    DWORD time;
    POINT pt;
    LONG lPrivate;
} MSG;

typedef struct {
    UINT cbSize;
    DWORD dwFlags;
    int iBorderWidth;
    int iScrollWidth;
    int iScrollHeight;
    int iCaptionWidth;
    int iCaptionHeight;
    int iSmCaptionWidth;
    int iSmCaptionHeight;
    int iMenuWidth;
    int iMenuHeight;
    int iPaddedBorderWidth;
    LOGFONTW lfCaptionFont;
    LOGFONTW lfSmCaptionFont;
    LOGFONTW lfMenuFont;
    LOGFONTW lfStatusFont;
    LOGFONTW lfMessageFont;
} NONCLIENTMETRICSW;
typedef NONCLIENTMETRICSW NONCLIENTMETRICS;

typedef struct {
    UINT lopnStyle;
    POINT lopnWidth;
    COLORREF lopnColor;
} LOGPEN;

typedef struct {
    uint32_t biSize;
    int32_t biWidth;
    int32_t biHeight;
    uint16_t biPlanes;
    uint16_t biBitCount;
    uint32_t biCompression;
    uint32_t biSizeImage;
    int32_t biXPelsPerMeter;
    int32_t biYPelsPerMeter;
    uint32_t biClrUsed;
    uint32_t biClrImportant;
} BITMAPINFOHEADER;
typedef struct {
    uint8_t rgbBlue;
    uint8_t rgbGreen;
    uint8_t rgbRed;
    uint8_t rgbReserved;
} RGBQUAD;
typedef struct {
    BITMAPINFOHEADER bmiHeader;
    RGBQUAD bmiColors[1];
} BITMAPINFO;

typedef struct {
    int32_t bmType;
    int32_t bmWidth;
    int32_t bmHeight;
    int32_t bmWidthBytes;
    uint16_t bmPlanes;
    uint16_t bmBitsPixel;
    void* bmBits;
} BITMAP;

// COM subset
struct IUnknown {
    virtual ~IUnknown() = default;
    virtual HRESULT QueryInterface(REFIID riid, void** ppv) = 0;
    virtual ULONG AddRef() = 0;
    virtual ULONG Release() = 0;
};
struct ISequentialStream : IUnknown {
    virtual HRESULT Read(void* pv, ULONG cb, ULONG* pcbRead) = 0;
    virtual HRESULT Write(const void* pv, ULONG cb, ULONG* pcbWritten) = 0;
};
struct STATSTG {
    LPWSTR pwcsName;
    DWORD type;
    ULARGE_INTEGER cbSize;
    FILETIME mtime;
    FILETIME ctime;
    FILETIME atime;
    DWORD grfMode;
    DWORD grfLocksSupported;
    CLSID clsid;
    DWORD grfStateBits;
    DWORD reserved;
};
struct IStream : ISequentialStream {
    virtual HRESULT Seek(LARGE_INTEGER dlibMove, DWORD dwOrigin, ULARGE_INTEGER* plibNewPosition) = 0;
    virtual HRESULT SetSize(ULARGE_INTEGER libNewSize) = 0;
    virtual HRESULT CopyTo(IStream* pstm, ULARGE_INTEGER cb, ULARGE_INTEGER* pcbRead, ULARGE_INTEGER* pcbWritten) = 0;
    virtual HRESULT Commit(DWORD grfCommitFlags) = 0;
    virtual HRESULT Revert() = 0;
    virtual HRESULT LockRegion(ULARGE_INTEGER libOffset, ULARGE_INTEGER cb, DWORD dwLockType) = 0;
    virtual HRESULT UnlockRegion(ULARGE_INTEGER libOffset, ULARGE_INTEGER cb, DWORD dwLockType) = 0;
    virtual HRESULT Stat(STATSTG* pstatstg, DWORD grfStatFlag) = 0;
    virtual HRESULT Clone(IStream** ppstm) = 0;
};

#ifndef STDMETHODCALLTYPE
#define STDMETHODCALLTYPE
#endif
#define STDMETHODIMP HRESULT STDMETHODCALLTYPE
#define STDMETHODIMP_(type) type STDMETHODCALLTYPE
#define IFACEMETHODIMP HRESULT STDMETHODCALLTYPE
#define IFACEMETHODIMP_(type) type STDMETHODCALLTYPE

typedef struct {
    const char* name;
} QITAB;
#define QITABENT(Class, Interface) {#Interface}
#define QITABENTMULTI(Class, Interface, SubInterface) {#Interface}
#define QITABENT2(Class, Interface, Name) {#Interface}

struct IDataObject;

#ifdef __cplusplus
extern "C" {
#endif
extern const GUID IID_IUnknown;
extern const GUID IID_ISequentialStream;
extern const GUID IID_IStream;
HRESULT CreateStreamOnHGlobal(HGLOBAL hGlobal, BOOL fDeleteOnRelease, IStream** ppstm);
HRESULT QISearch(void* pv, const QITAB* pqit, REFIID riid, void** ppv);
HRESULT CoCreateInstance(REFCLSID clsid, IUnknown* outer, DWORD clsctx, REFIID riid, void** ppv);
#ifdef __cplusplus
}
#endif
#define IID_PPV_ARGS(ppType) GUID{}, (void**)(ppType)

#define CLSCTX_INPROC_SERVER 1
#define CLSCTX_ALL 0x17
#define STGM_READ 0x0
#define STGM_WRITE 0x1
#define STGM_CREATE 0x1000
#define STGM_SHARE_EXCLUSIVE 0x10
#define STGM_READWRITE 0x2
#define STREAM_SEEK_SET 0
#define STREAM_SEEK_CUR 1
#define STREAM_SEEK_END 2
#define STATFLAG_DEFAULT 0
#define STATFLAG_NONAME 1
#define STATFLAG_NOOPEN 2
#define STGC_DEFAULT 0

typedef struct tagSTGOPTIONS_UNUSED {
    int unused;
} STGOPTIONS;

#if defined(__cplusplus)
extern "C" {
#endif

// Windows-only wide string helpers (standard ones are declared by <wchar.h>)
WCHAR* _wcsdup(const WCHAR* s);
int _wcsicmp(const WCHAR* a, const WCHAR* b);
int _wcsnicmp(const WCHAR* a, const WCHAR* b, size_t n);
WCHAR* _wcsrev(WCHAR* s);
WCHAR* _wcslwr(WCHAR* s);
WCHAR* _wcsupr(WCHAR* s);

#if defined(__cplusplus)
}
#endif

// Win32 constants and macros
#define CP_ACP 0
#define CP_MACCP 2
#define CP_OEMCP 1
#define CP_UTF8 65001
#define CP_UTF7 65000
#define CP_UTF16 1200
#define CP_UTF16LE 1200
#define CP_UTF16BE 1201
#define CP_SYMBOL 42
#define WC_NO_BEST_FIT_CHARS 0x400
#define MB_ERR_INVALID_CHARS 0x8
#define WC_ERR_INVALID_CHARS 0x80

#define LOCALE_USER_DEFAULT 0x0400
#define LOCALE_SYSTEM_DEFAULT 0x0800
#define LOCALE_INVARIANT 0x007F
#define LOCALE_STHOUSAND 0x000F
#define LOCALE_SDECIMAL 0x000E
#define CT_CTYPE1 1
#define CT_CTYPE2 2
#define CT_CTYPE3 3
#define C1_UPPER 0x0001
#define C1_LOWER 0x0002
#define C1_DIGIT 0x0004
#define C1_SPACE 0x0008
#define C1_PUNCT 0x0010
#define C1_CNTRL 0x0020
#define C1_ALPHA 0x0100
#define C2_LEFTTORIGHT 0x0001
#define C2_RIGHTTOLEFT 0x0002
#define C2_ARABICNUMBER 0x0006
#define C2_EUROPENUMBER 0x0009
#define C2_COMMONSEPARATORS 0x0004

#define GENERIC_READ 0x80000000
#define GENERIC_WRITE 0x40000000
#define GENERIC_EXECUTE 0x20000000
#define GENERIC_ALL 0x10000000
#define FILE_SHARE_READ 0x1
#define FILE_SHARE_WRITE 0x2
#define FILE_SHARE_DELETE 0x4
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define FILE_ATTRIBUTE_READONLY 0x1
#define FILE_ATTRIBUTE_HIDDEN 0x2
#define FILE_ATTRIBUTE_SYSTEM 0x4
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_ARCHIVE 0x20
#define FILE_ATTRIBUTE_DEVICE 0x40
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_ATTRIBUTE_TEMPORARY 0x100
#define FILE_ATTRIBUTE_REPARSE_POINT 0x400
#define FILE_ATTRIBUTE_OFFLINE 0x1000
#define FILE_FLAG_OVERLAPPED 0x40000000
#define FILE_FLAG_RANDOM_ACCESS 0x10000000
#define FILE_FLAG_SEQUENTIAL_SCAN 0x08000000
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2
#define INVALID_SET_FILE_POINTER ((DWORD)0xFFFFFFFF)
#define FILE_TYPE_UNKNOWN 0
#define FILE_TYPE_DISK 1
#define FILE_TYPE_CHAR 2
#define FILE_TYPE_PIPE 3
#define FILE_TYPE_REMOTE 0x8000
#define STD_INPUT_HANDLE ((DWORD) - 10)
#define STD_OUTPUT_HANDLE ((DWORD) - 11)
#define STD_ERROR_HANDLE ((DWORD) - 12)
#define PAGE_READONLY 0x02
#define PAGE_READWRITE 0x04
#define FILE_MAP_READ 0x0004
#define FILE_MAP_WRITE 0x0002
#define FILE_MAP_ALL_ACCESS 0xF001F
#define MEM_COMMIT 0x1000
#define MEM_RESERVE 0x2000
#define MEM_RELEASE 0x8000
#define MEM_DECOMMIT 0x4000
#define MEM_LARGE_PAGES 0x20000000
#define PAGE_NOACCESS 0x01
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 0x102
#define WAIT_FAILED ((DWORD)0xFFFFFFFF)
#define INFINITE 0xFFFFFFFF
#define MAXDWORD 0xFFFFFFFF
#define ERROR_SUCCESS 0
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_PATH_NOT_FOUND 3
#define ERROR_ACCESS_DENIED 5
#define ERROR_INVALID_HANDLE 6
#define ERROR_NO_MORE_FILES 18
#define ERROR_ALREADY_EXISTS 183
#define ERROR_NOT_FOUND 1168
#define ERROR_CANCELLED 1223
#define ERROR_BUFFER_OVERFLOW 111
#define ERROR_INSUFFICIENT_BUFFER 122
#define ERROR_MORE_DATA 234
#define URLZONE_LOCAL_MACHINE 0
#define URLZONE_INTRANET 1
#define URLZONE_TRUSTED 2
#define URLZONE_INTERNET 3
#define URLZONE_UNTRUSTED 4

#define BI_RGB 0
#define BI_RLE8 1
#define BI_RLE4 2
#define BI_BITFIELDS 3
#define DIB_RGB_COLORS 0
#define SRCCOPY 0x00CC0020
#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define SM_CXVSCROLL 2
#define SM_CYHSCROLL 3
#define SM_CYCAPTION 4
#define SM_CYBORDER 6
#define SM_CXHSCROLL 21
#define SM_CYVSCROLL 20
#define SM_CXICON 11
#define SM_CYICON 12
#define SM_CXSMICON 49
#define SM_CYSMICON 50
#define SM_CYEDGE 17
#define SM_CXFRAME 32
#define SM_CYFRAME 33
#define SM_CXDRAG 68
#define SM_CYDRAG 69

typedef struct {
    BITMAP dsBm;
    BITMAPINFOHEADER dsBmih;
    DWORD dsBitfields[3];
    HANDLE dshSection;
    DWORD dsOffset;
} DIBSECTION;
typedef DIBSECTION* LPDIBSECTION;

#define RGB(r, g, b) ((COLORREF)(((BYTE)(r) | ((WORD)((BYTE)(g)) << 8)) | (((DWORD)(BYTE)(b)) << 16)))
#define GetRValue(rgb) ((BYTE)(rgb))
#define GetGValue(rgb) ((BYTE)(((WORD)(rgb)) >> 8))
#define GetBValue(rgb) ((BYTE)((rgb) >> 16))
#define RGBA(r, g, b, a) \
    (((DWORD)(BYTE)(r)) | (((DWORD)(BYTE)(g)) << 8) | (((DWORD)(BYTE)(b)) << 16) | (((DWORD)(BYTE)(a)) << 24))
#define LOWORD(l) ((WORD)(((uintptr_t)(l)) & 0xffff))
#define HIWORD(l) ((WORD)((((uintptr_t)(l)) >> 16) & 0xffff))
#define LOBYTE(w) ((BYTE)(((uintptr_t)(w)) & 0xff))
#define HIBYTE(w) ((BYTE)((((uintptr_t)(w)) >> 8) & 0xff))
#define MAKEWORD(a, b) ((WORD)(((BYTE)(((uintptr_t)(a)) & 0xff)) | ((WORD)((BYTE)(((uintptr_t)(b)) & 0xff))) << 8))
#define MAKELONG(a, b) \
    ((LONG)(((WORD)(((uintptr_t)(a)) & 0xffff)) | ((DWORD)((WORD)(((uintptr_t)(b)) & 0xffff))) << 16))
#define MAKELPARAM(l, h) ((LPARAM)((DWORD)(l) | ((DWORD)(h) << 16)))
#define MAKELRESULT(l, h) ((LRESULT)((DWORD)(l) | ((DWORD)(h) << 16)))
#define MAKELONG_UNUSED 0
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define _countof(a) ARRAYSIZE(a)
#define UNREFERENCED_PARAMETER(p) (void)(p)
#define ZeroMemory(p, n) memset((p), 0, (n))
#define FillMemory(p, n, v) memset((p), (v), (n))
#define CopyMemory(d, s, n) memcpy((d), (s), (n))
#define MoveMemory(d, s, n) memmove((d), (s), (n))
#define SecureZeroMemory(p, n) memset((p), 0, (n))
#define GMEM_FIXED 0x0000
#define GMEM_MOVEABLE 0x0002
#define GMEM_ZEROINIT 0x0040
#define GlobalAlloc(flags, size) ((flags & GMEM_ZEROINIT) ? calloc(1, (size)) : malloc(size))
#define GlobalFree(p) free(p)
#define GlobalLock(p) (p)
#define GlobalUnlock(p) (true)
#define LocalAlloc(flags, size) malloc(size)
#define LocalFree(p) free(p)

#define DLL_PROCESS_ATTACH 1
#define DLL_PROCESS_DETACH 0
#define DLL_THREAD_ATTACH 2
#define DLL_THREAD_DETACH 3
#define DETACHED_PROCESS 0x00000008
#define CREATE_NO_WINDOW 0x08000000
#define CREATE_UNICODE_ENVIRONMENT 0x00000400
#define STARTF_USESTDHANDLES 0x00000100
#define STARTF_USESHOWWINDOW 0x00000001
#define SW_SHOW 5
#define SW_HIDE 0
#define SW_SHOWNORMAL 1
#define MB_OK 0
#define MB_ICONINFORMATION 0x40
#define MB_ICONERROR 0x10
#define MB_ICONWARNING 0x30
#define MB_YESNO 4
#define MB_TOPMOST 0x40000
#define IDOK 1
#define IDCANCEL 2
#define IDYES 6
#define IDNO 7
#define WM_GETFONT 0x0031
#define WM_GETTEXT 0x000D
#define WM_GETTEXTLENGTH 0x000E
#define WM_SETTEXT 0x000C
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_CHAR 0x0102
#define WM_CLOSE 0x0010
#define WM_DESTROY 0x0002
#define WM_PAINT 0x000F
#define WM_SIZE 0x0005
#define WM_TIMER 0x0113
#define WM_COMMAND 0x0111
#define WM_NOTIFY 0x004E
#define WM_DROPFILES 0x0233
#define WM_MOUSEWHEEL 0x020A
#define WM_MOUSEMOVE 0x0200
#define WM_LBUTTONDOWN 0x0201
#define WM_LBUTTONUP 0x0202
#define WM_RBUTTONDOWN 0x0204
#define WM_RBUTTONUP 0x0205
#define WM_MBUTTONDOWN 0x0207
#define WM_MBUTTONUP 0x0208
#define WM_SETCURSOR 0x0020
#define WM_KILLFOCUS 0x0008
#define WM_SETFOCUS 0x0007
#define WM_MOUSEACTIVATE 0x0021
#define WM_CAPTURECHANGED 0x0215
#define WM_CONTEXTMENU 0x007B
#define WM_COPY 0x0301
#define WM_PASTE 0x0302
#define WM_CUT 0x0300
#define WM_ERASEBKGND 0x0014
#define WM_GETMINMAXINFO 0x0024
#define WM_NCCALCSIZE 0x0083
#define WM_NCHITTEST 0x0084
#define WM_NCLBUTTONDOWN 0x00A1
#define WM_NCACTIVATE 0x0086
#define WM_ACTIVATE 0x0006
#define WM_SETFONT 0x0030
#define WM_USER 0x0400
#define EM_SETSEL 0x00B1
#define EM_REPLACESEL 0x00C2
#define EM_SCROLLCARET 0x00B7
#define EM_GETSEL 0x00B0
#define CB_ADDSTRING 0x0143
#define CB_SETCURSEL 0x014E
#define CB_GETCURSEL 0x0147
#define LB_ADDSTRING 0x0180
#define LB_INSERTSTRING 0x0181
#define LB_DELETESTRING 0x0182
#define LB_RESETCONTENT 0x0184
#define LB_SETCURSEL 0x0186
#define LB_GETCURSEL 0x0188
#define LB_GETCOUNT 0x018B
#define LB_GETTEXT 0x0189
#define LB_GETTEXTLEN 0x018A
#define LB_SETTOPINDEX 0x0197
#define LB_GETTOPINDEX 0x018E
#define MB_ICONQUESTION 0x20
#define HWND_DESKTOP ((HWND)0)
#define PM_NOREMOVE 0x0000
#define PM_REMOVE 0x0001
#define PM_QS_SENDMESSAGE 0x00400000
#define MOVEFILE_REPLACE_EXISTING 0x1
#define MOVEFILE_COPY_ALLOWED 0x2
#define MOVEFILE_WRITE_THROUGH 0x8
#define SPI_GETCLIENTAREAANIMATION 0x1042
#define SM_REMOTESESSION 0x1000
#define PS_SOLID 0
#define HALFTONE 4
#define AC_SRC_OVER 0x00
#define AC_SRC_ALPHA 0x01
#define ERROR 0
#define TRANSPARENT 1
#define OPAQUE 2
#define DT_LEFT 0x0000
#define DT_CENTER 0x0001
#define DT_RIGHT 0x0002
#define DT_WORDBREAK 0x0010
#define DT_EDITCONTROL 0x2000
#define DT_NOPREFIX 0x0800
#define DEFAULT_CHARSET 1
#define SYMBOL_CHARSET 2
#define SHIFTJIS_CHARSET 128
#define HANGUL_CHARSET 129
#define JOHAB_CHARSET 130
#define GB2312_CHARSET 134
#define CHINESEBIG5_CHARSET 136
#define FW_DONTCARE 0
#define FW_THIN 100
#define FW_EXTRALIGHT 200
#define FW_LIGHT 300
#define FW_NORMAL 400
#define FW_MEDIUM 500
#define FW_SEMIBOLD 600
#define FW_BOLD 700
#define FW_EXTRABOLD 800
#define FW_HEAVY 900
#define OUT_DEFAULT_PRECIS 0
#define CLIP_DEFAULT_PRECIS 0
#define DEFAULT_QUALITY 0
#define CLEARTYPE_QUALITY 5
#define DEFAULT_PITCH 0
#define FIXED_PITCH 1
#define VARIABLE_PITCH 2
#define FF_DONTCARE 0
#define TRUETYPE_FONTTYPE 0x0004
#define FVIRTKEY 0x01
#define FNOINVERT 0x02
#define FSHIFT 0x04
#define FCONTROL 0x08
#define FALT 0x10
#define MessageBoxW(hwnd, text, caption, type) (IDOK)
#define MessageBoxA(hwnd, text, caption, type) (IDOK)
#define MessageBox MessageBoxA
#define GetLastError() 0
#define SetLastError(e) ((void)0)
#define OutputDebugStringA(s) ((void)(s))
#define OutputDebugStringW(s) ((void)(s))
#define OutputDebugString OutputDebugStringA
#define IsDebuggerPresent() 0

// declarations of Win32 API subset implemented in macos/compat + macos/platform
#if defined(__cplusplus)
extern "C" {
#endif

LONG InterlockedIncrement(volatile LONG* v);
LONG InterlockedDecrement(volatile LONG* v);
LONG InterlockedExchange(volatile LONG* target, LONG value);
LONG InterlockedExchangeAdd(volatile LONG* target, LONG value);
LONG InterlockedAdd(volatile LONG* target, LONG value);
LONG InterlockedOr(volatile LONG* target, LONG value);
LONG InterlockedAnd(volatile LONG* target, LONG value);
LONG InterlockedCompareExchange(volatile LONG* target, LONG exchange, LONG comparand);
LONGLONG InterlockedIncrement64(volatile LONGLONG* v);
LONGLONG InterlockedDecrement64(volatile LONGLONG* v);
LONGLONG InterlockedExchangeAdd64(volatile LONGLONG* target, LONGLONG value);
LONGLONG InterlockedCompareExchange64(volatile LONGLONG* target, LONGLONG exchange, LONGLONG comparand);
DWORD GetTickCount(void);
ULONGLONG GetTickCount64(void);
void Sleep(DWORD ms);
BOOL QueryPerformanceCounter(LARGE_INTEGER* lpPerformanceCount);
BOOL QueryPerformanceFrequency(LARGE_INTEGER* lpFrequency);
void GetSystemTime(SYSTEMTIME* st);
void GetLocalTime(SYSTEMTIME* st);
void GetSystemTimeAsFileTime(FILETIME* ft);
BOOL FileTimeToSystemTime(const FILETIME* ft, SYSTEMTIME* st);
BOOL SystemTimeToFileTime(const SYSTEMTIME* st, FILETIME* ft);
BOOL FileTimeToLocalFileTime(const FILETIME* ft, FILETIME* lft);
BOOL LocalFileTimeToFileTime(const FILETIME* lft, FILETIME* ft);
LONG CompareFileTime(const FILETIME* a, const FILETIME* b);
BOOL FileTimeToDosDateTime(const FILETIME* ft, WORD* fatDate, WORD* fatTime);
BOOL DosDateTimeToFileTime(WORD fatDate, WORD fatTime, FILETIME* ft);
DWORD GetCurrentThreadId(void);
DWORD GetCurrentProcessId(void);
HANDLE GetCurrentProcess(void);
HANDLE GetCurrentThread(void);
HANDLE CreateThread(void* attr, size_t stackSize, DWORD(WINAPI* start)(LPVOID), LPVOID param, DWORD flags,
                    DWORD* threadId);
BOOL CloseHandle(HANDLE h);
void InitializeCriticalSection(CRITICAL_SECTION* cs);
void InitializeCriticalSectionEx(CRITICAL_SECTION* cs, DWORD spin, DWORD flags);
void DeleteCriticalSection(CRITICAL_SECTION* cs);
void EnterCriticalSection(CRITICAL_SECTION* cs);
void LeaveCriticalSection(CRITICAL_SECTION* cs);
BOOL TryEnterCriticalSection(CRITICAL_SECTION* cs);
void InitializeSRWLock(SRWLOCK* lock);
void AcquireSRWLockExclusive(SRWLOCK* lock);
void ReleaseSRWLockExclusive(SRWLOCK* lock);
void AcquireSRWLockShared(SRWLOCK* lock);
void ReleaseSRWLockShared(SRWLOCK* lock);
void InitializeConditionVariable(CONDITION_VARIABLE* cv);
void WakeConditionVariable(CONDITION_VARIABLE* cv);
void WakeAllConditionVariable(CONDITION_VARIABLE* cv);
BOOL SleepConditionVariableCS(CONDITION_VARIABLE* cv, CRITICAL_SECTION* cs, DWORD ms);
BOOL SleepConditionVariableSRW(CONDITION_VARIABLE* cv, SRWLOCK* lock, DWORD ms, ULONG flags);
HANDLE CreateEventW(void* attr, BOOL manualReset, BOOL initialState, const WCHAR* name);
HANDLE CreateEventA(void* attr, BOOL manualReset, BOOL initialState, const char* name);
BOOL SetEvent(HANDLE h);
BOOL ResetEvent(HANDLE h);
DWORD WaitForSingleObject(HANDLE h, DWORD ms);
DWORD WaitForMultipleObjects(DWORD count, const HANDLE* handles, BOOL waitAll, DWORD ms);
int MultiByteToWideChar(UINT codePage, DWORD flags, const char* src, int srcLen, WCHAR* dst, int dstLen);
int WideCharToMultiByte(UINT codePage, DWORD flags, const WCHAR* src, int srcLen, char* dst, int dstLen,
                        const char* defaultChar, BOOL* usedDefaultChar);
DWORD CharLowerW(LPWSTR s);
DWORD CharUpperW(LPWSTR s);
DWORD CharLowerBuffW(LPWSTR s, DWORD len);
DWORD CharUpperBuffW(LPWSTR s, DWORD len);
DWORD CharLowerA(LPSTR s);
DWORD CharUpperA(LPSTR s);
int GetLocaleInfoW(LCID locale, LCTYPE type, WCHAR* buf, int cchData);
BOOL GetStringTypeExW(LCID locale, DWORD type, const WCHAR* src, int cchSrc, WORD* charType);
int lstrlenA(const char* s);
int lstrlenW(const WCHAR* s);
LPSTR lstrcpyA(LPSTR dst, LPCSTR src);
LPWSTR lstrcpyW(LPWSTR dst, LPCWSTR src);
LPWSTR lstrcpynW(LPWSTR dst, LPCWSTR src, int maxLen);
int lstrcmpA(LPCSTR a, LPCSTR b);
int lstrcmpiA(LPCSTR a, LPCSTR b);
int lstrcmpW(LPCWSTR a, LPCWSTR b);
int lstrcmpiW(LPCWSTR a, LPCWSTR b);
LPWSTR lstrcatW(LPWSTR dst, LPCWSTR src);
LPWSTR* CommandLineToArgvW(const WCHAR* cmdLine, int* argc);

LPSTR lstrcatA(LPSTR dst, LPCSTR src);

HANDLE CreateFileW(const WCHAR* path, DWORD access, DWORD share, void* sec, DWORD disposition, DWORD flags,
                   HANDLE templateFile);
HANDLE CreateFileA(const char* path, DWORD access, DWORD share, void* sec, DWORD disposition, DWORD flags,
                   HANDLE templateFile);
BOOL ReadFile(HANDLE h, void* buf, DWORD toRead, DWORD* read, void* overlapped);
BOOL WriteFile(HANDLE h, const void* buf, DWORD toWrite, DWORD* written, void* overlapped);
DWORD GetFileSize(HANDLE h, DWORD* highOut);
BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER* size);
DWORD SetFilePointer(HANDLE h, LONG distance, LONG* high, DWORD method);
BOOL SetFilePointerEx(HANDLE h, LARGE_INTEGER distance, LARGE_INTEGER* newPos, DWORD method);
DWORD GetFileAttributesW(const WCHAR* path);
BOOL GetFileAttributesExW(const WCHAR* path, int level, WIN32_FILE_ATTRIBUTE_DATA* data);
BOOL SetFileAttributesW(const WCHAR* path, DWORD attrs);
BOOL DeleteFileW(const WCHAR* path);
BOOL DeleteFileA(const char* path);
BOOL MoveFileW(const WCHAR* src, const WCHAR* dst);
BOOL MoveFileExW(const WCHAR* src, const WCHAR* dst, DWORD flags);
BOOL CopyFileW(const WCHAR* src, const WCHAR* dst, BOOL failIfExists);
BOOL CreateDirectoryW(const WCHAR* path, void* sec);
BOOL RemoveDirectoryW(const WCHAR* path);
BOOL CreateDirectoryA(const char* path, void* sec);
BOOL RemoveDirectoryA(const char* path);
HANDLE FindFirstFileW(const WCHAR* pattern, WIN32_FIND_DATAW* data);
BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW* data);
BOOL FindClose(HANDLE h);
DWORD GetFullPathNameW(const WCHAR* file, DWORD bufLen, WCHAR* buf, WCHAR** partOut);
DWORD GetCurrentDirectoryW(DWORD bufLen, WCHAR* buf);
DWORD GetModuleFileNameW(HMODULE mod, WCHAR* buf, DWORD bufLen);
DWORD GetModuleFileNameA(HMODULE mod, char* buf, DWORD bufLen);
DWORD GetTempPathW(DWORD bufLen, WCHAR* buf);
HMODULE LoadLibraryW(const WCHAR* path);
HMODULE LoadLibraryA(const char* path);
HMODULE LoadLibraryExW(const WCHAR* path, HANDLE file, DWORD flags);
void* GetProcAddress(HMODULE mod, const char* name);
BOOL FreeLibrary(HMODULE mod);

#define LOAD_WITH_ALTERED_SEARCH_PATH 0x00000008
#define ERROR_PROC_NOT_FOUND 127
#define ERROR_DLL_INIT_FAILED 1114
#define WT_EXECUTEDEFAULT 0x00000000
typedef void (*WAITORTIMERCALLBACK)(void* parameter, BOOLEAN timerOrWaitFired);
BOOL CreateTimerQueueTimer(HANDLE* newTimer, HANDLE timerQueue, WAITORTIMERCALLBACK callback, void* parameter,
                           DWORD dueTime, DWORD period, ULONG flags);
BOOL DeleteTimerQueueTimer(HANDLE timerQueue, HANDLE timer, HANDLE completionEvent);
int GetSystemMetrics(int idx);
HDC GetDC(HWND hwnd);
HDC GetWindowDC(HWND hwnd);
int ReleaseDC(HWND hwnd, HDC hdc);
HDC CreateCompatibleDC(HDC hdc);
BOOL DeleteDC(HDC hdc);
HGDIOBJ SelectObject(HDC hdc, HGDIOBJ obj);
BOOL DeleteObject(HGDIOBJ obj);
HBITMAP CreateCompatibleBitmap(HDC hdc, int cx, int cy);
HBITMAP CreateDIBSection(HDC hdc, const void* bmi, UINT usage, void** bits, HANDLE section, DWORD offset);
HRESULT CoInitialize(void* reserved);
void CoUninitialize(void);
HRESULT OleInitialize(void* reserved);
void OleUninitialize(void);
BOOL GetClientRect(HWND hwnd, RECT* rect);
int GetObject(HGDIOBJ obj, int size, void* out);
int SetDIBColorTable(HDC hdc, UINT start, UINT count, const void* colors);
BOOL BitBlt(HDC dst, int x, int y, int cx, int cy, HDC src, int sx, int sy, DWORD rop);
int GetDIBits(HDC hdc, HBITMAP hbm, UINT start, UINT lines, void* bits, BITMAPINFO* bmi, UINT usage);
DWORD GetWindowsDirectoryW(WCHAR* buf, UINT size);
UINT GetACP(void);
UINT GetOEMCP(void);
BOOL GetWindowRect(HWND hwnd, RECT* rect);
BOOL IsWindow(HWND hwnd);
LRESULT SendMessageW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
BOOL PostMessageW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
BOOL InitOnceExecuteOnce(PINIT_ONCE once, PINIT_ONCE_FN fn, PVOID param, PVOID* context);
HWND GetForegroundWindow(void);
BOOL IsWindowVisible(HWND hwnd);
BOOL InvalidateRect(HWND hwnd, const RECT* rect, BOOL erase);
UINT_PTR SetTimer(HWND hwnd, UINT_PTR id, UINT elapse, void* proc);
BOOL SystemParametersInfoW(UINT action, UINT param, void* vparam, UINT winini);
BOOL PeekMessageW(MSG* msg, HWND hwnd, UINT msgFilterMin, UINT msgFilterMax, UINT removeMsg);
BOOL PeekMessageA(MSG* msg, HWND hwnd, UINT msgFilterMin, UINT msgFilterMax, UINT removeMsg);
HANDLE CreateSemaphoreW(void* attr, LONG initial, LONG max, const WCHAR* name);
BOOL ReleaseSemaphore(HANDLE sem, LONG release, LONG* previous);
HFONT CreateFontW(int cHeight, int cWidth, int cEscapement, int cOrientation, int cWeight, DWORD bItalic,
                  DWORD bUnderline, DWORD bStrikeOut, DWORD iCharSet, DWORD iOutPrecision, DWORD iClipPrecision,
                  DWORD iQuality, DWORD iPitchAndFamily, const WCHAR* pszFaceName);
HFONT CreateFontIndirectW(const LOGFONTW* lf);
int GetTextFaceW(HDC hdc, int count, WCHAR* name);
HPEN CreatePen(int style, int width, COLORREF color);
HBRUSH CreateSolidBrush(COLORREF color);
int SetStretchBltMode(HDC hdc, int mode);
int SetBkMode(HDC hdc, int mode);
COLORREF SetTextColor(HDC hdc, COLORREF color);
BOOL SetViewportOrgEx(HDC hdc, int x, int y, POINT* old);
int DrawTextW(HDC hdc, const WCHAR* text, int count, RECT* rect, UINT format);
int GetClipBox(HDC hdc, RECT* rect);
BOOL AlphaBlend(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, int sw, int sh, void* blend);
BOOL GdiAlphaBlend(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, int sw, int sh, void* blend);
BOOL IsCharAlphaNumericW(WCHAR c);
BOOL IsCharAlphaNumericA(char c);
BOOL IsCharAlphaW(WCHAR c);
BOOL IsCharLowerW(WCHAR c);
BOOL IsCharUpperW(WCHAR c);
#define GetObjectW GetObject
#define CreateFont CreateFontW
#define CreateFontIndirect CreateFontIndirectW
#define GetTextFace GetTextFaceW
#define IsCharAlphaNumeric IsCharAlphaNumericW
#define PeekMessage PeekMessageW
#define IsCharAlpha IsCharAlphaW
#define IsCharLower IsCharLowerW
#define IsCharUpper IsCharUpperW
#define DeleteFont(f) DeleteObject(f)
#define DeletePen(p) DeleteObject(p)

HANDLE CreateFileMappingW(HANDLE file, void* sec, DWORD protect, DWORD maxHigh, DWORD maxLow, const WCHAR* name);
HANDLE CreateFileMappingA(HANDLE file, void* sec, DWORD protect, DWORD maxHigh, DWORD maxLow, const char* name);
#define CreateFileMapping CreateFileMappingW
#define MessageBox MessageBoxW
#define lstrlen lstrlenW
#define lstrcpy lstrcpyW
#define lstrcmp lstrcmpW
#define lstrcmpi lstrcmpiW
#define lstrcat lstrcatW
#define CharLower CharLowerW
#define CharUpper CharUpperW
void* MapViewOfFile(HANDLE mapping, DWORD access, DWORD offHigh, DWORD offLow, size_t toMap);
BOOL UnmapViewOfFile(const void* addr);
HANDLE OpenFileMappingW(DWORD access, BOOL inherit, const WCHAR* name);

void* VirtualAlloc(void* addr, size_t size, DWORD type, DWORD protect);
BOOL VirtualFree(void* addr, size_t size, DWORD type);
SIZE_T GetLargePageMinimum(void);

void GetSystemInfo(SYSTEM_INFO* info);
DWORD GetEnvironmentVariableW(const WCHAR* name, WCHAR* buf, DWORD size);
DWORD GetEnvironmentVariableA(const char* name, char* buf, DWORD size);
BOOL SetEnvironmentVariableW(const WCHAR* name, const WCHAR* value);
DWORD GetTempPathA(DWORD bufLen, char* buf);

#if defined(__cplusplus)
}
#endif

#if defined(__cplusplus)
inline int _dupenv_s(char** out, size_t* len, const char* name) {
    if (!out) return EINVAL;
    const char* v = getenv(name);
    *out = nullptr;
    if (len) *len = 0;
    if (!v) return 0;
    size_t n = strlen(v);
    char* copy = (char*)malloc(n + 1);
    if (!copy) return ENOMEM;
    memcpy(copy, v, n + 1);
    *out = copy;
    if (len) *len = n;
    return 0;
}

inline int MacVsprintf_s(char* buf, size_t size, const char* fmt, va_list ap) {
    return vsnprintf(buf, size, fmt, ap);
}

inline int sprintf_s(char* buf, size_t size, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return r;
}

template <size_t N>
inline int sprintf_s(char (&buf)[N], const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, N, fmt, ap);
    va_end(ap);
    return r;
}

inline int strncpy_s(char* dst, size_t dstSize, const char* src, size_t count) {
    if (!dst || dstSize == 0) return -1;
    if (!src) {
        dst[0] = 0;
        return 0;
    }
    size_t n = count == (size_t)-1 ? strlen(src) : count;
    if (n >= dstSize) n = dstSize - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
    return 0;
}

inline int strncat_s(char* dst, size_t dstSize, const char* src, size_t count) {
    if (!dst || dstSize == 0) return -1;
    size_t cur = strlen(dst);
    if (!src || cur >= dstSize - 1) return 0;
    size_t n = count == (size_t)-1 ? strlen(src) : count;
    if (cur + n >= dstSize) n = dstSize - 1 - cur;
    memcpy(dst + cur, src, n);
    dst[cur + n] = 0;
    return 0;
}

inline char* _strdup(const char* s) {
    return strdup(s);
}
inline int _stricmp(const char* a, const char* b) {
    return strcasecmp(a, b);
}
inline int _strnicmp(const char* a, const char* b, size_t n) {
    return strncasecmp(a, b, n);
}
inline void DebugBreak() {
    __builtin_trap();
}
inline int gmtime_s(struct tm* tm, const time_t* time) {
    return gmtime_r(time, tm) ? 0 : EINVAL;
}
inline int localtime_s(struct tm* tm, const time_t* time) {
    return localtime_r(time, tm) ? 0 : EINVAL;
}
#endif

#ifndef __fallthrough
#define __fallthrough [[fallthrough]]
#endif

#define WAVE_FORMAT_PCM 1

typedef struct {
    unsigned short wFormatTag;
    unsigned short nChannels;
    unsigned int nSamplesPerSec;
    unsigned int nAvgBytesPerSec;
    unsigned short nBlockAlign;
    unsigned short wBitsPerSample;
    unsigned short cbSize;
} WAVEFORMATEX;

typedef struct {
    unsigned long dwLowDateTime;
    unsigned long dwHighDateTime;
} VARIANT_COMMON_unused;

typedef struct {
    uint16_t vt;
    uint16_t wReserved1;
    uint16_t wReserved2;
    uint16_t wReserved3;
    union {
        int8_t bVal;
        int16_t iVal;
        int32_t lVal;
        uint16_t uiVal;
        uint32_t ulVal;
        int64_t llVal;
        uint64_t ullVal;
        float fltVal;
        double dblVal;
        uint16_t boolVal;
        int32_t scode;
        void* byref;
        WCHAR* bstrVal;
        void* pvRecord;
    };
} VARIANT;

typedef struct {
    int32_t lVal;
} VARIANT_UNUSED_ALIAS;

DECLARE_HANDLE(HTREEITEM);
DECLARE_HANDLE(HDSA);

typedef struct {
    UINT cbSize;
    DWORD dwMask;
    int iImage;
    BYTE fsState;
    BYTE fsStyle;
    WORD cx;
    void* lParam;
    WCHAR* pszText;
    int cchText;
} TBBUTTONINFO;

typedef struct {
    UINT cbSize;
    DWORD dwMask;
    DWORD dwStyle;
    DWORD cyHeight;
    int nRows;
    DWORD dwFlags;
} TBMETRICS;

typedef struct {
    DWORD cbSize;
    RECT rcItem;
    RECT rcButton;
    DWORD stateButton;
    HWND hwndCombo;
    HWND hwndItem;
    HWND hwndList;
} COMBOBOXINFO;

typedef struct {
    SHORT x;
    SHORT y;
} POINTS;

typedef struct {
    UINT cbSize;
    UINT fMask;
    int nMin;
    int nMax;
    UINT nPage;
    int nPos;
    int nTrackPos;
} SCROLLINFO;
typedef SCROLLINFO* LPSCROLLINFO;

typedef struct {
    UINT CtlType;
    UINT CtlID;
    UINT itemID;
    UINT itemAction;
    UINT itemState;
    HWND hwndItem;
    HDC hDC;
    RECT rcItem;
    ULONG_PTR itemData;
} DRAWITEMSTRUCT;

typedef struct {
    UINT CtlType;
    UINT CtlID;
    UINT itemID;
    UINT itemWidth;
    UINT itemHeight;
    ULONG_PTR itemData;
} MEASUREITEMSTRUCT;

typedef struct {
    UINT CtlType;
    UINT CtlID;
    UINT itemID1;
    UINT itemID2;
    ULONG_PTR itemData;
} DELETEITEMSTRUCT;

typedef struct {
    UINT CtlType;
    UINT CtlID;
    UINT itemID1;
    UINT itemID2;
    DWORD itemData1;
    DWORD itemData2;
    UINT dwLocaleId;
} COMPAREITEMSTRUCT;

typedef struct {
    HWND hwnd;
    UINT idFrom;
    UINT code;
} NMHDR;

typedef struct {
    NMHDR hdr;
    void* item;
} NMLINK;

typedef struct {
    NMHDR hdr;
} NMTBCUSTOMDRAW;

typedef struct {
    BYTE fVirt;
    WORD key;
    WORD cmd;
} ACCEL;
typedef ACCEL* LPACCEL;

typedef struct {
    BYTE BlendOp;
    BYTE BlendFlags;
    BYTE SourceConstantAlpha;
    BYTE AlphaFormat;
} BLENDFUNCTION;

#endif
