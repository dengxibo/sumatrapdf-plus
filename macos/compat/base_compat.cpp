#include "base_compat.h"

#include <dlfcn.h>
#include <dirent.h>
#include <fnmatch.h>
#include <iconv.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <unistd.h>

static_assert(sizeof(WCHAR) == 2, "WCHAR must be 16-bit; build with -fshort-wchar");

extern "C" {

size_t wcslen(const WCHAR* s) {
    const WCHAR* p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

WCHAR* wcscpy(WCHAR* dst, const WCHAR* src) {
    WCHAR* d = dst;
    while ((*d++ = *src++)) {
    }
    return dst;
}

WCHAR* wcsncpy(WCHAR* dst, const WCHAR* src, size_t n) {
    size_t i = 0;
    for (; i < n && src[i]; i++) dst[i] = src[i];
    for (; i < n; i++) dst[i] = 0;
    return dst;
}

WCHAR* wcscat(WCHAR* dst, const WCHAR* src) {
    WCHAR* d = dst + wcslen(dst);
    while ((*d++ = *src++)) {
    }
    return dst;
}

int wcscmp(const WCHAR* a, const WCHAR* b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (int)*a - (int)*b;
}

int wcsncmp(const WCHAR* a, const WCHAR* b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i] || !a[i]) return (int)a[i] - (int)b[i];
    }
    return 0;
}

WCHAR* wcschr(const WCHAR* s, WCHAR c) {
    for (;; s++) {
        if (*s == c) return (WCHAR*)s;
        if (!*s) return nullptr;
    }
}

WCHAR* wcsrchr(const WCHAR* s, WCHAR c) {
    const WCHAR* last = nullptr;
    for (;; s++) {
        if (*s == c) last = s;
        if (!*s) return (WCHAR*)last;
    }
}

WCHAR* wcsstr(const WCHAR* s, const WCHAR* sub) {
    if (!*sub) return (WCHAR*)s;
    for (; *s; s++) {
        const WCHAR* a = s;
        const WCHAR* b = sub;
        while (*a && *b && *a == *b) {
            a++;
            b++;
        }
        if (!*b) return (WCHAR*)s;
    }
    return nullptr;
}

WCHAR* wcspbrk(const WCHAR* s, const WCHAR* accept) {
    for (; *s; s++) {
        for (const WCHAR* a = accept; *a; a++) {
            if (*s == *a) return (WCHAR*)s;
        }
    }
    return nullptr;
}

size_t wcsspn(const WCHAR* s, const WCHAR* accept) {
    size_t n = 0;
    for (; s[n]; n++) {
        bool found = false;
        for (const WCHAR* a = accept; *a; a++) {
            if (s[n] == *a) {
                found = true;
                break;
            }
        }
        if (!found) break;
    }
    return n;
}

WCHAR* _wcsdup(const WCHAR* s) {
    size_t n = wcslen(s) + 1;
    WCHAR* res = (WCHAR*)malloc(n * sizeof(WCHAR));
    if (res) memcpy(res, s, n * sizeof(WCHAR));
    return res;
}

int _wcsicmp(const WCHAR* a, const WCHAR* b) {
    for (;; a++, b++) {
        WCHAR ca = (WCHAR)towlower(*a);
        WCHAR cb = (WCHAR)towlower(*b);
        if (ca != cb || !ca) return (int)ca - (int)cb;
    }
}

int _wcsnicmp(const WCHAR* a, const WCHAR* b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        WCHAR ca = (WCHAR)towlower(a[i]);
        WCHAR cb = (WCHAR)towlower(b[i]);
        if (ca != cb || !ca) return (int)ca - (int)cb;
    }
    return 0;
}

WCHAR* _wcsrev(WCHAR* s) {
    size_t n = wcslen(s);
    for (size_t i = 0; i < n / 2; i++) {
        WCHAR t = s[i];
        s[i] = s[n - 1 - i];
        s[n - 1 - i] = t;
    }
    return s;
}

WCHAR* _wcslwr(WCHAR* s) {
    for (WCHAR* p = s; *p; p++) *p = (WCHAR)towlower(*p);
    return s;
}

WCHAR* _wcsupr(WCHAR* s) {
    for (WCHAR* p = s; *p; p++) *p = (WCHAR)towupper(*p);
    return s;
}

unsigned long wcstoul(const WCHAR* s, WCHAR** end, int base) {
    while (iswspace(*s)) s++;
    bool neg = false;
    if (*s == '-') {
        neg = true;
        s++;
    } else if (*s == '+') {
        s++;
    }
    unsigned long val = 0;
    bool any = false;
    for (;; s++) {
        int d;
        WCHAR c = *s;
        if (c >= '0' && c <= '9')
            d = c - '0';
        else if (c >= 'a' && c <= 'z')
            d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'Z')
            d = c - 'A' + 10;
        else
            break;
        if (d >= base) break;
        val = val * (unsigned long)base + (unsigned long)d;
        any = true;
    }
    if (end) *end = (WCHAR*)(any ? s : s);
    return neg ? (unsigned long)(-(long)val) : val;
}

long wcstol(const WCHAR* s, WCHAR** end, int base) {
    return (long)wcstoul(s, end, base);
}

double wcstod(const WCHAR* s, WCHAR** end) {
    char buf[128];
    int i = 0;
    while (iswspace(*s)) s++;
    const WCHAR* start = s;
    while (*s && i < (int)sizeof(buf) - 1) {
        WCHAR c = *s;
        if ((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' || c == 'e' || c == 'E') {
            buf[i++] = (char)c;
            s++;
        } else {
            break;
        }
    }
    buf[i] = 0;
    char* ep = nullptr;
    double v = strtod(buf, &ep);
    if (end) *end = (WCHAR*)(start + (ep ? (ep - buf) : 0));
    return v;
}

int MultiByteToWideChar(UINT codePage, DWORD flags, const char* src, int srcLen, WCHAR* dst, int dstLen) {
    (void)flags;
    if (!src) return 0;
    if (srcLen == 0) return 0;
    int inLen = srcLen < 0 ? (int)strlen(src) + 1 : srcLen;
    if (codePage == CP_UTF16LE || codePage == CP_UTF16) {
        int units = inLen / 2;
        if (!dst || dstLen == 0) return units * 2;
        int out = 0;
        const uint16_t* u = (const uint16_t*)src;
        for (int i = 0; i < units && out < dstLen; i++) {
            uint32_t cp = u[i];
            if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < units) {
                uint16_t lo = u[i + 1];
                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    i++;
                }
            }
            dst[out++] = (WCHAR)cp;
        }
        return out;
    }
    bool utf8 =
        codePage == CP_UTF8 || codePage == CP_ACP || codePage == CP_OEMCP || codePage == 20127 || codePage == CP_MACCP;
    if (!utf8) {
        iconv_t cd = iconv_open("UTF-32LE", (codePage == 936 || codePage == 54936) ? "GBK" : "CP");
        if (cd == (iconv_t)-1) {
            cd = iconv_open("UTF-32LE", "CP1252");
        }
        if (cd != (iconv_t)-1) {
            char* inBuf = (char*)src;
            size_t inLeft = (size_t)inLen;
            size_t outCap = (size_t)inLen * 4 + 16;
            char* tmp = (char*)malloc(outCap);
            char* outBuf = tmp;
            size_t outLeft = outCap;
            iconv(cd, &inBuf, &inLeft, &outBuf, &outLeft);
            iconv_close(cd);
            int produced = (int)(outCap - outLeft) / 4;
            if (dst && dstLen > 0) {
                int n = produced < dstLen ? produced : dstLen;
                for (int k = 0; k < n; k++) {
                    uint32_t cp;
                    memcpy(&cp, tmp + k * 4, 4);
                    dst[k] = (WCHAR)cp;
                }
            }
            free(tmp);
            return produced;
        }
    }
    int out = 0;
    int i = 0;
    while (i < inLen) {
        unsigned char c = (unsigned char)src[i];
        uint32_t cp;
        int n = 0;
        if (c < 0x80) {
            cp = c;
            n = 1;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < inLen) {
            cp = ((uint32_t)(c & 0x1F) << 6) | ((unsigned char)src[i + 1] & 0x3F);
            n = 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < inLen) {
            cp = ((uint32_t)(c & 0x0F) << 12) | (((unsigned char)src[i + 1] & 0x3F) << 6) |
                 ((unsigned char)src[i + 2] & 0x3F);
            n = 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < inLen) {
            cp = ((uint32_t)(c & 0x07) << 18) | (((unsigned char)src[i + 1] & 0x3F) << 12) |
                 (((unsigned char)src[i + 2] & 0x3F) << 6) | ((unsigned char)src[i + 3] & 0x3F);
            n = 4;
        } else {
            cp = 0xFFFD;
            n = 1;
        }
        i += n;
        if (dst && out < dstLen) dst[out] = (WCHAR)cp;
        out++;
    }
    if (dst && dstLen > 0 && out > dstLen) out = dstLen;
    return out;
}

int WideCharToMultiByte(UINT codePage, DWORD flags, const WCHAR* src, int srcLen, char* dst, int dstLen,
                        const char* defaultChar, BOOL* usedDefaultChar) {
    (void)flags;
    (void)defaultChar;
    if (usedDefaultChar) *usedDefaultChar = FALSE;
    if (!src) return 0;
    if (srcLen == 0) return 0;
    bool nulTerminate = srcLen < 0;
    int wlen = nulTerminate ? (int)wcslen(src) + 1 : srcLen;
    if (codePage == CP_UTF16LE || codePage == CP_UTF16) {
        int cap = dstLen > 0 ? dstLen / 2 : 0;
        int out = 0;
        uint16_t* u = (uint16_t*)dst;
        for (int i = 0; i < wlen; i++) {
            uint32_t cp = (uint32_t)src[i];
            if (cp > 0xFFFF && u && out + 1 < cap) {
                cp -= 0x10000;
                u[out++] = (uint16_t)(0xD800 + (cp >> 10));
                u[out++] = (uint16_t)(0xDC00 + (cp & 0x3FF));
            } else if (cp <= 0xFFFF) {
                if (u && out < cap) u[out] = (uint16_t)cp;
                out++;
            }
        }
        return dst ? out * 2 : out * 2;
    }
    if (codePage != CP_UTF8 && codePage != CP_ACP && codePage != CP_OEMCP && codePage != 20127 &&
        codePage != CP_MACCP) {
        iconv_t cd = iconv_open((codePage == 936 || codePage == 54936) ? "GBK" : "CP", "UTF-32LE");
        if (cd == (iconv_t)-1) cd = iconv_open("CP1252", "UTF-32LE");
        if (cd != (iconv_t)-1) {
            uint32_t* wideTmp = (uint32_t*)malloc((size_t)wlen * sizeof(uint32_t));
            for (int k = 0; k < wlen; k++) wideTmp[k] = (uint32_t)src[k];
            char* inBuf = (char*)wideTmp;
            size_t inLeft = (size_t)wlen * sizeof(uint32_t);
            size_t outCap = (size_t)wlen * 4 + 16;
            char* tmp = (char*)malloc(outCap);
            char* outBuf = tmp;
            size_t outLeft = outCap;
            iconv(cd, &inBuf, &inLeft, &outBuf, &outLeft);
            iconv_close(cd);
            int produced = (int)(outCap - outLeft);
            int res = dst && dstLen > 0 ? (produced < dstLen ? produced : dstLen) : produced;
            if (dst && res > 0) memcpy(dst, tmp, (size_t)res);
            free(tmp);
            free(wideTmp);
            return res;
        }
    }
    int out = 0;
    for (int i = 0; i < wlen; i++) {
        uint32_t cp = (uint32_t)src[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < wlen) {
            uint16_t lo = (uint16_t)src[i + 1];
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                i++;
            }
        }
        char buf[4];
        int n;
        if (cp < 0x80) {
            buf[0] = (char)cp;
            n = 1;
        } else if (cp < 0x800) {
            buf[0] = (char)(0xC0 | (cp >> 6));
            buf[1] = (char)(0x80 | (cp & 0x3F));
            n = 2;
        } else if (cp < 0x10000) {
            buf[0] = (char)(0xE0 | (cp >> 12));
            buf[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
            buf[2] = (char)(0x80 | (cp & 0x3F));
            n = 3;
        } else {
            buf[0] = (char)(0xF0 | (cp >> 18));
            buf[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
            buf[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
            buf[3] = (char)(0x80 | (cp & 0x3F));
            n = 4;
        }
        for (int k = 0; k < n; k++) {
            if (dst && out < dstLen) dst[out] = buf[k];
            out++;
        }
    }
    if (dst && dstLen > 0 && out > dstLen) out = dstLen;
    return out;
}

DWORD CharLowerW(LPWSTR s) {
    uintptr_t v = (uintptr_t)s;
    if (v < 0x10000) return (DWORD)(uintptr_t)towlower((wint_t)v);
    for (LPWSTR p = s; *p; p++) *p = (WCHAR)towlower(*p);
    return (DWORD)(uintptr_t)s;
}

DWORD CharUpperW(LPWSTR s) {
    uintptr_t v = (uintptr_t)s;
    if (v < 0x10000) return (DWORD)(uintptr_t)towupper((wint_t)v);
    for (LPWSTR p = s; *p; p++) *p = (WCHAR)towupper(*p);
    return (DWORD)(uintptr_t)s;
}

DWORD CharLowerBuffW(LPWSTR s, DWORD len) {
    for (DWORD i = 0; i < len; i++) s[i] = (WCHAR)towlower(s[i]);
    return len;
}

DWORD CharUpperBuffW(LPWSTR s, DWORD len) {
    for (DWORD i = 0; i < len; i++) s[i] = (WCHAR)towupper(s[i]);
    return len;
}

DWORD CharLowerA(LPSTR s) {
    uintptr_t v = (uintptr_t)s;
    if (v < 0x100) return (DWORD)(uintptr_t)tolower((int)v);
    for (LPSTR p = s; *p; p++) *p = (char)tolower((unsigned char)*p);
    return (DWORD)(uintptr_t)s;
}

DWORD CharUpperA(LPSTR s) {
    uintptr_t v = (uintptr_t)s;
    if (v < 0x100) return (DWORD)(uintptr_t)toupper((int)v);
    for (LPSTR p = s; *p; p++) *p = (char)toupper((unsigned char)*p);
    return (DWORD)(uintptr_t)s;
}

int GetLocaleInfoW(LCID locale, LCTYPE type, WCHAR* buf, int cchData) {
    (void)locale;
    const WCHAR* val = nullptr;
    if (type == LOCALE_STHOUSAND)
        val = L",";
    else if (type == LOCALE_SDECIMAL)
        val = L".";
    else
        return 0;
    int len = (int)wcslen(val) + 1;
    if (!buf || cchData <= 0) return len;
    if (cchData < len) return 0;
    wcscpy(buf, val);
    return len;
}

BOOL GetStringTypeExW(LCID locale, DWORD type, const WCHAR* src, int cchSrc, WORD* charType) {
    (void)locale;
    if (!src || !charType) return FALSE;
    int len = cchSrc < 0 ? (int)wcslen(src) + 1 : cchSrc;
    for (int i = 0; i < len; i++) {
        WCHAR c = src[i];
        WORD t = 0;
        if (type == CT_CTYPE2) {
            t = C2_LEFTTORIGHT;
            if ((c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF))
                t = C2_RIGHTTOLEFT;
        } else {
            if (c >= 'A' && c <= 'Z') t |= C1_UPPER | C1_ALPHA;
            if (c >= 'a' && c <= 'z') t |= C1_LOWER | C1_ALPHA;
            if (c >= '0' && c <= '9') t |= C1_DIGIT;
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') t |= C1_SPACE;
            if (c < 32) t |= C1_CNTRL;
        }
        charType[i] = t;
    }
    return TRUE;
}

int lstrlenA(const char* s) {
    return s ? (int)strlen(s) : 0;
}
int lstrlenW(const WCHAR* s) {
    return s ? (int)wcslen(s) : 0;
}
LPSTR lstrcpyA(LPSTR dst, LPCSTR src) {
    return strcpy(dst, src);
}
LPWSTR lstrcpyW(LPWSTR dst, LPCWSTR src) {
    return wcscpy(dst, src);
}
LPWSTR lstrcpynW(LPWSTR dst, LPCWSTR src, int maxLen) {
    if (maxLen <= 0) return dst;
    int i = 0;
    for (; i < maxLen - 1 && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
    return dst;
}
int lstrcmpA(LPCSTR a, LPCSTR b) {
    return strcmp(a, b);
}
int lstrcmpiA(LPCSTR a, LPCSTR b) {
    return strcasecmp(a, b);
}
int lstrcmpW(LPCWSTR a, LPCWSTR b) {
    return wcscmp(a, b);
}
int lstrcmpiW(LPCWSTR a, LPCWSTR b) {
    return _wcsicmp(a, b);
}
LPWSTR lstrcatW(LPWSTR dst, LPCWSTR src) {
    return wcscat(dst, src);
}
LPSTR lstrcatA(LPSTR dst, LPCSTR src) {
    return strcat(dst, src);
}

LONG InterlockedIncrement(volatile LONG* v) {
    return __sync_add_and_fetch(v, 1);
}
LONG InterlockedDecrement(volatile LONG* v) {
    return __sync_sub_and_fetch(v, 1);
}
LONG InterlockedExchange(volatile LONG* target, LONG value) {
    return __sync_lock_test_and_set(target, value);
}
LONG InterlockedExchangeAdd(volatile LONG* target, LONG value) {
    return __sync_fetch_and_add(target, value);
}
LONG InterlockedAdd(volatile LONG* target, LONG value) {
    return __sync_add_and_fetch(target, value);
}
LONG InterlockedOr(volatile LONG* target, LONG value) {
    return __sync_fetch_and_or(target, value);
}
LONG InterlockedAnd(volatile LONG* target, LONG value) {
    return __sync_fetch_and_and(target, value);
}
LONG InterlockedCompareExchange(volatile LONG* target, LONG exchange, LONG comparand) {
    return __sync_val_compare_and_swap(target, comparand, exchange);
}
LONGLONG InterlockedIncrement64(volatile LONGLONG* v) {
    return __sync_add_and_fetch(v, 1);
}
LONGLONG InterlockedDecrement64(volatile LONGLONG* v) {
    return __sync_sub_and_fetch(v, 1);
}
LONGLONG InterlockedExchangeAdd64(volatile LONGLONG* target, LONGLONG value) {
    return __sync_fetch_and_add(target, value);
}
LONGLONG InterlockedCompareExchange64(volatile LONGLONG* target, LONGLONG exchange, LONGLONG comparand) {
    return __sync_val_compare_and_swap(target, comparand, exchange);
}

DWORD GetTickCount(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (DWORD)((uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000);
}

ULONGLONG GetTickCount64(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (ULONGLONG)ts.tv_sec * 1000 + (ULONGLONG)ts.tv_nsec / 1000000;
}

void Sleep(DWORD ms) {
    usleep((useconds_t)ms * 1000);
}

BOOL QueryPerformanceCounter(LARGE_INTEGER* out) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    out->QuadPart = (LONGLONG)ts.tv_sec * 1000000000LL + ts.tv_nsec;
    return TRUE;
}

BOOL QueryPerformanceFrequency(LARGE_INTEGER* out) {
    out->QuadPart = 1000000000LL;
    return TRUE;
}

void GetSystemTime(SYSTEMTIME* st) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm;
    gmtime_r(&ts.tv_sec, &tm);
    st->wYear = (WORD)(tm.tm_year + 1900);
    st->wMonth = (WORD)(tm.tm_mon + 1);
    st->wDayOfWeek = (WORD)tm.tm_wday;
    st->wDay = (WORD)tm.tm_mday;
    st->wHour = (WORD)tm.tm_hour;
    st->wMinute = (WORD)tm.tm_min;
    st->wSecond = (WORD)tm.tm_sec;
    st->wMilliseconds = (WORD)(ts.tv_nsec / 1000000);
}

void GetLocalTime(SYSTEMTIME* st) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm;
    localtime_r(&ts.tv_sec, &tm);
    st->wYear = (WORD)(tm.tm_year + 1900);
    st->wMonth = (WORD)(tm.tm_mon + 1);
    st->wDayOfWeek = (WORD)tm.tm_wday;
    st->wDay = (WORD)tm.tm_mday;
    st->wHour = (WORD)tm.tm_hour;
    st->wMinute = (WORD)tm.tm_min;
    st->wSecond = (WORD)tm.tm_sec;
    st->wMilliseconds = (WORD)(ts.tv_nsec / 1000000);
}

void GetSystemTimeAsFileTime(FILETIME* ft) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    uint64_t v = ((uint64_t)ts.tv_sec + 11644473600ULL) * 10000000ULL + (uint64_t)ts.tv_nsec / 100;
    ft->dwLowDateTime = (DWORD)(v & 0xFFFFFFFF);
    ft->dwHighDateTime = (DWORD)(v >> 32);
}

BOOL FileTimeToSystemTime(const FILETIME* ft, SYSTEMTIME* st) {
    uint64_t v = ((uint64_t)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
    time_t secs = (time_t)(v / 10000000ULL) - 11644473600LL;
    struct tm tm;
    gmtime_r(&secs, &tm);
    st->wYear = (WORD)(tm.tm_year + 1900);
    st->wMonth = (WORD)(tm.tm_mon + 1);
    st->wDayOfWeek = (WORD)tm.tm_wday;
    st->wDay = (WORD)tm.tm_mday;
    st->wHour = (WORD)tm.tm_hour;
    st->wMinute = (WORD)tm.tm_min;
    st->wSecond = (WORD)tm.tm_sec;
    st->wMilliseconds = (WORD)((v % 10000000ULL) / 10000ULL);
    return TRUE;
}

BOOL SystemTimeToFileTime(const SYSTEMTIME* st, FILETIME* ft) {
    struct tm tm = {};
    tm.tm_year = st->wYear - 1900;
    tm.tm_mon = st->wMonth - 1;
    tm.tm_mday = st->wDay;
    tm.tm_hour = st->wHour;
    tm.tm_min = st->wMinute;
    tm.tm_sec = st->wSecond;
    time_t secs = timegm(&tm);
    uint64_t v = ((uint64_t)secs + 11644473600ULL) * 10000000ULL + (uint64_t)st->wMilliseconds * 10000ULL;
    ft->dwLowDateTime = (DWORD)(v & 0xFFFFFFFF);
    ft->dwHighDateTime = (DWORD)(v >> 32);
    return TRUE;
}

BOOL FileTimeToLocalFileTime(const FILETIME* ft, FILETIME* lft) {
    uint64_t v = ((uint64_t)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
    time_t secs = (time_t)(v / 10000000ULL) - 11644473600LL;
    struct tm tm;
    localtime_r(&secs, &tm);
    time_t local = timegm(&tm);
    int64_t off = (int64_t)local - (int64_t)secs;
    uint64_t lv = v + (uint64_t)(off * 10000000LL);
    lft->dwLowDateTime = (DWORD)(lv & 0xFFFFFFFF);
    lft->dwHighDateTime = (DWORD)(lv >> 32);
    return TRUE;
}

BOOL LocalFileTimeToFileTime(const FILETIME* lft, FILETIME* ft) {
    uint64_t v = ((uint64_t)lft->dwHighDateTime << 32) | lft->dwLowDateTime;
    time_t secs = (time_t)(v / 10000000ULL) - 11644473600LL;
    struct tm tm;
    gmtime_r(&secs, &tm);
    time_t local = mktime(&tm);
    int64_t off = (int64_t)secs - (int64_t)local;
    uint64_t lv = v + (uint64_t)(off * 10000000LL);
    ft->dwLowDateTime = (DWORD)(lv & 0xFFFFFFFF);
    ft->dwHighDateTime = (DWORD)(lv >> 32);
    return TRUE;
}

LONG CompareFileTime(const FILETIME* a, const FILETIME* b) {
    if (a->dwHighDateTime != b->dwHighDateTime) return a->dwHighDateTime < b->dwHighDateTime ? -1 : 1;
    if (a->dwLowDateTime != b->dwLowDateTime) return a->dwLowDateTime < b->dwLowDateTime ? -1 : 1;
    return 0;
}

BOOL FileTimeToDosDateTime(const FILETIME* ft, WORD* fatDate, WORD* fatTime) {
    SYSTEMTIME st;
    FileTimeToSystemTime(ft, &st);
    if (fatDate) *fatDate = (WORD)(((st.wYear - 1980) << 9) | (st.wMonth << 5) | st.wDay);
    if (fatTime) *fatTime = (WORD)((st.wHour << 11) | (st.wMinute << 5) | (st.wSecond / 2));
    return TRUE;
}

BOOL DosDateTimeToFileTime(WORD fatDate, WORD fatTime, FILETIME* ft) {
    SYSTEMTIME st = {};
    st.wYear = (WORD)((fatDate >> 9) + 1980);
    st.wMonth = (WORD)((fatDate >> 5) & 0xF);
    st.wDay = (WORD)(fatDate & 0x1F);
    st.wHour = (WORD)(fatTime >> 11);
    st.wMinute = (WORD)((fatTime >> 5) & 0x3F);
    st.wSecond = (WORD)((fatTime & 0x1F) * 2);
    return SystemTimeToFileTime(&st, ft);
}

DWORD GetCurrentThreadId(void) {
    return (DWORD)(uintptr_t)pthread_self();
}
DWORD GetCurrentProcessId(void) {
    return (DWORD)getpid();
}
HANDLE GetCurrentProcess(void) {
    return (HANDLE)(intptr_t)-1;
}
HANDLE GetCurrentThread(void) {
    return (HANDLE)(intptr_t)-2;
}

struct MacHandle {
    int kind;
    int fd;
    int signalled;
    int manual;
    int closed;
    int finished;
    int joined;
    int refs;
    pthread_t thread;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    DIR* dir;
    char* pattern;
    char* findDir;
    WIN32_FIND_DATAW findData;
    int findStarted;
    size_t mapSize;
    LONG semCount;
    LONG semMax;
};

enum {
    kHandleFile = 1,
    kHandleEvent = 2,
    kHandleThread = 3,
    kHandleMapping = 4,
    kHandleSemaphore = 5
};

static MacHandle* NewHandle(int kind) {
    MacHandle* h = (MacHandle*)calloc(1, sizeof(MacHandle));
    h->kind = kind;
    h->fd = -1;
    h->refs = 1;
    return h;
}

static bool IsHandleValid(HANDLE h) {
    return h && h != INVALID_HANDLE_VALUE && h != GetCurrentProcess() && h != GetCurrentThread();
}

BOOL IsValidHandle(HANDLE h) {
    return IsHandleValid(h);
}

static void ReleaseMacHandle(MacHandle* mh) {
    if (__atomic_sub_fetch(&mh->refs, 1, __ATOMIC_ACQ_REL) != 0) {
        return;
    }
    if (mh->kind == kHandleEvent || mh->kind == kHandleSemaphore || mh->kind == kHandleThread) {
        pthread_cond_destroy(&mh->cond);
        pthread_mutex_destroy(&mh->mutex);
    }
    if (mh->dir) closedir(mh->dir);
    free(mh->pattern);
    free(mh->findDir);
    free(mh);
}

BOOL CloseHandle(HANDLE h) {
    if (!IsHandleValid(h)) return FALSE;
    MacHandle* mh = (MacHandle*)h;
    if (mh->kind == kHandleFile || mh->kind == kHandleMapping) {
        if (mh->fd >= 0) close(mh->fd);
    } else if (mh->kind == kHandleThread) {
        if (!mh->joined) {
            pthread_detach(mh->thread);
        }
    }
    ReleaseMacHandle(mh);
    return TRUE;
}

struct ThreadStartData {
    DWORD(WINAPI* start)(LPVOID);
    LPVOID param;
    MacHandle* handle;
};

static void* ThreadEntry(void* arg) {
    ThreadStartData* d = (ThreadStartData*)arg;
    d->start(d->param);
    MacHandle* h = d->handle;
    pthread_mutex_lock(&h->mutex);
    h->finished = 1;
    pthread_cond_broadcast(&h->cond);
    pthread_mutex_unlock(&h->mutex);
    ReleaseMacHandle(h);
    free(d);
    return nullptr;
}

HANDLE CreateThread(void* attr, size_t stackSize, DWORD(WINAPI* start)(LPVOID), LPVOID param, DWORD flags,
                    DWORD* threadId) {
    (void)attr;
    (void)flags;
    MacHandle* h = NewHandle(kHandleThread);
    pthread_mutex_init(&h->mutex, nullptr);
    pthread_cond_init(&h->cond, nullptr);
    // The running thread holds its own reference so CloseHandle on a live
    // thread handle can't free state ThreadEntry still needs.
    h->refs = 2;
    ThreadStartData* d = (ThreadStartData*)malloc(sizeof(ThreadStartData));
    d->start = start;
    d->param = param;
    d->handle = h;
    pthread_attr_t pa;
    pthread_attr_init(&pa);
    if (stackSize > 0) pthread_attr_setstacksize(&pa, stackSize);
    int r = pthread_create(&h->thread, &pa, ThreadEntry, d);
    pthread_attr_destroy(&pa);
    if (r != 0) {
        free(d);
        pthread_cond_destroy(&h->cond);
        pthread_mutex_destroy(&h->mutex);
        free(h);
        return nullptr;
    }
    if (threadId) *threadId = (DWORD)(uintptr_t)h->thread;
    return (HANDLE)h;
}

static void InitRecursiveMutex(pthread_mutex_t* mutex) {
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(mutex, &attr);
    pthread_mutexattr_destroy(&attr);
}

void InitializeCriticalSection(CRITICAL_SECTION* cs) {
    InitRecursiveMutex(&cs->mutex);
}
void InitializeCriticalSectionEx(CRITICAL_SECTION* cs, DWORD spin, DWORD flags) {
    (void)spin;
    (void)flags;
    InitRecursiveMutex(&cs->mutex);
}
void DeleteCriticalSection(CRITICAL_SECTION* cs) {
    pthread_mutex_destroy(&cs->mutex);
}
void EnterCriticalSection(CRITICAL_SECTION* cs) {
    pthread_mutex_lock(&cs->mutex);
}
void LeaveCriticalSection(CRITICAL_SECTION* cs) {
    pthread_mutex_unlock(&cs->mutex);
}
BOOL TryEnterCriticalSection(CRITICAL_SECTION* cs) {
    return pthread_mutex_trylock(&cs->mutex) == 0;
}
static pthread_mutex_t gSRWLockAllocMutex = PTHREAD_MUTEX_INITIALIZER;

static pthread_mutex_t* GetSRWLockMutex(SRWLOCK* lock) {
    pthread_mutex_t* m = (pthread_mutex_t*)__atomic_load_n(&lock->ptr, __ATOMIC_ACQUIRE);
    if (m) return m;
    pthread_mutex_lock(&gSRWLockAllocMutex);
    m = (pthread_mutex_t*)lock->ptr;
    if (!m) {
        m = (pthread_mutex_t*)malloc(sizeof(pthread_mutex_t));
        pthread_mutex_init(m, nullptr);
        __atomic_store_n(&lock->ptr, m, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&gSRWLockAllocMutex);
    return m;
}
void InitializeSRWLock(SRWLOCK* lock) {
    lock->ptr = nullptr;
}
void AcquireSRWLockExclusive(SRWLOCK* lock) {
    pthread_mutex_lock(GetSRWLockMutex(lock));
}
void ReleaseSRWLockExclusive(SRWLOCK* lock) {
    pthread_mutex_unlock((pthread_mutex_t*)lock->ptr);
}
void AcquireSRWLockShared(SRWLOCK* lock) {
    pthread_mutex_lock(GetSRWLockMutex(lock));
}
void ReleaseSRWLockShared(SRWLOCK* lock) {
    pthread_mutex_unlock((pthread_mutex_t*)lock->ptr);
}
void InitializeConditionVariable(CONDITION_VARIABLE* cv) {
    pthread_cond_init(&cv->cond, nullptr);
    pthread_mutex_init(&cv->mutex, nullptr);
    cv->signaled = 0;
}
void WakeConditionVariable(CONDITION_VARIABLE* cv) {
    pthread_cond_signal(&cv->cond);
}
void WakeAllConditionVariable(CONDITION_VARIABLE* cv) {
    pthread_cond_broadcast(&cv->cond);
}
BOOL SleepConditionVariableCS(CONDITION_VARIABLE* cv, CRITICAL_SECTION* cs, DWORD ms) {
    struct timespec ts;
    if (ms == INFINITE) {
        pthread_cond_wait(&cv->cond, &cs->mutex);
        return TRUE;
    }
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += ms / 1000;
    ts.tv_nsec += (ms % 1000) * 1000000;
    if (ts.tv_nsec >= 1000000000) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000;
    }
    return pthread_cond_timedwait(&cv->cond, &cs->mutex, &ts) == 0;
}
BOOL SleepConditionVariableSRW(CONDITION_VARIABLE* cv, SRWLOCK* lock, DWORD ms, ULONG flags) {
    (void)flags;
    pthread_mutex_t* m = GetSRWLockMutex(lock);
    struct timespec ts;
    if (ms == INFINITE) {
        pthread_cond_wait(&cv->cond, m);
        return TRUE;
    }
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += ms / 1000;
    ts.tv_nsec += (ms % 1000) * 1000000;
    if (ts.tv_nsec >= 1000000000) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000;
    }
    return pthread_cond_timedwait(&cv->cond, m, &ts) == 0;
}

HANDLE CreateEventW(void* attr, BOOL manualReset, BOOL initialState, const WCHAR* name) {
    (void)attr;
    (void)name;
    MacHandle* h = NewHandle(kHandleEvent);
    pthread_mutex_init(&h->mutex, nullptr);
    pthread_cond_init(&h->cond, nullptr);
    h->manual = manualReset;
    h->signalled = initialState;
    return (HANDLE)h;
}
HANDLE CreateEventA(void* attr, BOOL manualReset, BOOL initialState, const char* name) {
    return CreateEventW(attr, manualReset, initialState, nullptr);
}
BOOL SetEvent(HANDLE h) {
    if (!IsHandleValid(h)) return FALSE;
    MacHandle* mh = (MacHandle*)h;
    pthread_mutex_lock(&mh->mutex);
    mh->signalled = 1;
    pthread_cond_broadcast(&mh->cond);
    pthread_mutex_unlock(&mh->mutex);
    return TRUE;
}
BOOL ResetEvent(HANDLE h) {
    if (!IsHandleValid(h)) return FALSE;
    MacHandle* mh = (MacHandle*)h;
    pthread_mutex_lock(&mh->mutex);
    mh->signalled = 0;
    pthread_mutex_unlock(&mh->mutex);
    return TRUE;
}
HANDLE CreateSemaphoreW(void* attr, LONG initial, LONG max, const WCHAR* name) {
    (void)attr;
    (void)name;
    MacHandle* h = NewHandle(kHandleSemaphore);
    pthread_mutex_init(&h->mutex, nullptr);
    pthread_cond_init(&h->cond, nullptr);
    h->semCount = initial;
    h->semMax = max;
    return (HANDLE)h;
}

BOOL ReleaseSemaphore(HANDLE sem, LONG release, LONG* previous) {
    if (!IsHandleValid(sem)) return FALSE;
    MacHandle* mh = (MacHandle*)sem;
    if (mh->kind != kHandleSemaphore) return FALSE;
    pthread_mutex_lock(&mh->mutex);
    if (previous) *previous = mh->semCount;
    mh->semCount += release;
    if (mh->semCount > mh->semMax) mh->semCount = mh->semMax;
    pthread_cond_broadcast(&mh->cond);
    pthread_mutex_unlock(&mh->mutex);
    return TRUE;
}

static bool WaitThreadHandle(MacHandle* mh, DWORD ms) {
    struct timespec deadline{};
    bool hasDeadline = ms != INFINITE;
    if (hasDeadline) {
        clock_gettime(CLOCK_REALTIME, &deadline);
        deadline.tv_sec += ms / 1000;
        deadline.tv_nsec += (ms % 1000) * 1000000;
        if (deadline.tv_nsec >= 1000000000) {
            deadline.tv_sec++;
            deadline.tv_nsec -= 1000000000;
        }
    }
    pthread_mutex_lock(&mh->mutex);
    while (!mh->finished) {
        if (hasDeadline) {
            if (pthread_cond_timedwait(&mh->cond, &mh->mutex, &deadline) != 0) {
                bool done = mh->finished != 0;
                pthread_mutex_unlock(&mh->mutex);
                return done;
            }
        } else {
            pthread_cond_wait(&mh->cond, &mh->mutex);
        }
    }
    pthread_mutex_unlock(&mh->mutex);
    if (!mh->joined) {
        pthread_join(mh->thread, nullptr);
        mh->joined = 1;
    }
    return true;
}

DWORD WaitForSingleObject(HANDLE h, DWORD ms) {
    if (!IsHandleValid(h)) return WAIT_FAILED;
    MacHandle* mh = (MacHandle*)h;
    if (mh->kind == kHandleThread) {
        return WaitThreadHandle(mh, ms) ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    }
    if (mh->kind == kHandleSemaphore) {
        pthread_mutex_lock(&mh->mutex);
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        if (ms != INFINITE) {
            ts.tv_sec += ms / 1000;
            ts.tv_nsec += (ms % 1000) * 1000000;
            if (ts.tv_nsec >= 1000000000) {
                ts.tv_sec++;
                ts.tv_nsec -= 1000000000;
            }
        }
        while (mh->semCount <= 0) {
            int r = ms == INFINITE ? pthread_cond_wait(&mh->cond, &mh->mutex)
                                   : pthread_cond_timedwait(&mh->cond, &mh->mutex, &ts);
            if (r != 0) {
                pthread_mutex_unlock(&mh->mutex);
                return WAIT_TIMEOUT;
            }
        }
        mh->semCount--;
        pthread_mutex_unlock(&mh->mutex);
        return WAIT_OBJECT_0;
    }
    pthread_mutex_lock(&mh->mutex);
    if (ms == INFINITE) {
        while (!mh->signalled) pthread_cond_wait(&mh->cond, &mh->mutex);
    } else {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += ms / 1000;
        ts.tv_nsec += (ms % 1000) * 1000000;
        if (ts.tv_nsec >= 1000000000) {
            ts.tv_sec++;
            ts.tv_nsec -= 1000000000;
        }
        while (!mh->signalled) {
            if (pthread_cond_timedwait(&mh->cond, &mh->mutex, &ts) != 0) {
                pthread_mutex_unlock(&mh->mutex);
                return WAIT_TIMEOUT;
            }
        }
    }
    if (!mh->manual) mh->signalled = 0;
    pthread_mutex_unlock(&mh->mutex);
    return WAIT_OBJECT_0;
}
static bool HandleIsSignalled(MacHandle* mh) {
    if (mh->kind == kHandleThread) {
        pthread_mutex_lock(&mh->mutex);
        bool done = mh->finished != 0;
        pthread_mutex_unlock(&mh->mutex);
        return done;
    }
    pthread_mutex_lock(&mh->mutex);
    bool ok = mh->kind == kHandleSemaphore ? mh->semCount > 0 : mh->signalled != 0;
    pthread_mutex_unlock(&mh->mutex);
    return ok;
}

static void ConsumeHandleSignal(MacHandle* mh) {
    if (mh->kind == kHandleThread) {
        WaitThreadHandle(mh, INFINITE);
        return;
    }
    pthread_mutex_lock(&mh->mutex);
    if (mh->kind == kHandleSemaphore) {
        if (mh->semCount > 0) mh->semCount--;
    } else if (!mh->manual) {
        mh->signalled = 0;
    }
    pthread_mutex_unlock(&mh->mutex);
}

DWORD WaitForMultipleObjects(DWORD count, const HANDLE* handles, BOOL waitAll, DWORD ms) {
    if (!handles || count == 0 || count > 64) return WAIT_FAILED;
    for (DWORD i = 0; i < count; i++) {
        if (!IsHandleValid(handles[i])) return WAIT_FAILED;
    }
    struct timespec deadline{};
    bool hasDeadline = ms != INFINITE;
    if (hasDeadline) {
        clock_gettime(CLOCK_REALTIME, &deadline);
        deadline.tv_sec += ms / 1000;
        deadline.tv_nsec += (ms % 1000) * 1000000;
        if (deadline.tv_nsec >= 1000000000) {
            deadline.tv_sec++;
            deadline.tv_nsec -= 1000000000;
        }
    }
    if (waitAll) {
        for (DWORD i = 0; i < count; i++) {
            MacHandle* mh = (MacHandle*)handles[i];
            DWORD remaining = INFINITE;
            if (hasDeadline) {
                struct timespec now{};
                clock_gettime(CLOCK_REALTIME, &now);
                long long remMs = (long long)(deadline.tv_sec - now.tv_sec) * 1000 +
                                  (deadline.tv_nsec - now.tv_nsec) / 1000000;
                if (remMs < 0) remMs = 0;
                remaining = (DWORD)remMs;
            }
            if (mh->kind == kHandleThread) {
                if (!WaitThreadHandle(mh, remaining)) return WAIT_TIMEOUT;
            } else {
                for (;;) {
                    if (HandleIsSignalled(mh)) {
                        ConsumeHandleSignal(mh);
                        break;
                    }
                    if (hasDeadline && remaining == 0) return WAIT_TIMEOUT;
                    usleep(1000);
                    if (hasDeadline) {
                        struct timespec now{};
                        clock_gettime(CLOCK_REALTIME, &now);
                        long long remMs = (long long)(deadline.tv_sec - now.tv_sec) * 1000 +
                                          (deadline.tv_nsec - now.tv_nsec) / 1000000;
                        remaining = remMs > 0 ? (DWORD)remMs : 0;
                    }
                }
            }
        }
        return WAIT_OBJECT_0;
    }
    for (;;) {
        for (DWORD i = 0; i < count; i++) {
            MacHandle* mh = (MacHandle*)handles[i];
            if (HandleIsSignalled(mh)) {
                ConsumeHandleSignal(mh);
                return WAIT_OBJECT_0 + i;
            }
        }
        if (hasDeadline) {
            struct timespec now{};
            clock_gettime(CLOCK_REALTIME, &now);
            if (now.tv_sec > deadline.tv_sec ||
                (now.tv_sec == deadline.tv_sec && now.tv_nsec >= deadline.tv_nsec)) {
                return WAIT_TIMEOUT;
            }
        }
        usleep(2000);
    }
}

static char* WideToUtf8Alloc(const WCHAR* s) {
    if (!s) return nullptr;
    int cb = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    if (cb <= 0) return nullptr;
    char* res = (char*)malloc((size_t)cb);
    WideCharToMultiByte(CP_UTF8, 0, s, -1, res, cb, nullptr, nullptr);
    return res;
}

static WCHAR* Utf8ToWideAlloc(const char* s) {
    if (!s) return nullptr;
    int cch = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (cch <= 0) return nullptr;
    WCHAR* res = (WCHAR*)malloc((size_t)cch * sizeof(WCHAR));
    MultiByteToWideChar(CP_UTF8, 0, s, -1, res, cch);
    return res;
}

HANDLE CreateFileW(const WCHAR* wpath, DWORD access, DWORD share, void* sec, DWORD disposition, DWORD flags,
                   HANDLE templateFile) {
    (void)share;
    (void)sec;
    (void)flags;
    (void)templateFile;
    char* path = WideToUtf8Alloc(wpath);
    if (!path) return INVALID_HANDLE_VALUE;
    int oflags = 0;
    if ((access & GENERIC_READ) && (access & GENERIC_WRITE))
        oflags = O_RDWR;
    else if (access & GENERIC_WRITE)
        oflags = O_WRONLY;
    else
        oflags = O_RDONLY;
    if (disposition == CREATE_ALWAYS) {
        oflags |= O_CREAT | O_TRUNC;
    } else if (disposition == CREATE_NEW) {
        oflags |= O_CREAT | O_EXCL;
    } else if (disposition == OPEN_ALWAYS) {
        oflags |= O_CREAT;
    } else if (disposition == TRUNCATE_EXISTING) {
        oflags |= O_TRUNC;
    }
    int fd = open(path, oflags, 0666);
    free(path);
    if (fd < 0) return INVALID_HANDLE_VALUE;
    MacHandle* h = NewHandle(kHandleFile);
    h->fd = fd;
    return (HANDLE)h;
}

HANDLE CreateFileA(const char* path, DWORD access, DWORD share, void* sec, DWORD disposition, DWORD flags,
                   HANDLE templateFile) {
    WCHAR* wpath = Utf8ToWideAlloc(path);
    HANDLE h = CreateFileW(wpath, access, share, sec, disposition, flags, templateFile);
    free(wpath);
    return h;
}

BOOL ReadFile(HANDLE h, void* buf, DWORD toRead, DWORD* readOut, void* overlapped) {
    (void)overlapped;
    if (!IsHandleValid(h)) return FALSE;
    MacHandle* mh = (MacHandle*)h;
    if (mh->kind != kHandleFile) return FALSE;
    ssize_t r = ::read(mh->fd, buf, toRead);
    if (r < 0) {
        if (readOut) *readOut = 0;
        return FALSE;
    }
    if (readOut) *readOut = (DWORD)r;
    return TRUE;
}

BOOL WriteFile(HANDLE h, const void* buf, DWORD toWrite, DWORD* written, void* overlapped) {
    (void)overlapped;
    if (!IsHandleValid(h)) return FALSE;
    MacHandle* mh = (MacHandle*)h;
    if (mh->kind != kHandleFile) return FALSE;
    ssize_t w = write(mh->fd, buf, toWrite);
    if (w < 0) {
        if (written) *written = 0;
        return FALSE;
    }
    if (written) *written = (DWORD)w;
    return TRUE;
}

DWORD GetFileSize(HANDLE h, DWORD* highOut) {
    if (!IsHandleValid(h)) return INVALID_FILE_SIZE;
    MacHandle* mh = (MacHandle*)h;
    struct stat st;
    if (mh->kind != kHandleFile || fstat(mh->fd, &st) != 0) return INVALID_FILE_SIZE;
    if (highOut) *highOut = (DWORD)(((uint64_t)st.st_size) >> 32);
    return (DWORD)(((uint64_t)st.st_size) & 0xFFFFFFFF);
}

BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER* size) {
    if (!IsHandleValid(h) || !size) return FALSE;
    MacHandle* mh = (MacHandle*)h;
    struct stat st;
    if (mh->kind != kHandleFile || fstat(mh->fd, &st) != 0) return FALSE;
    size->QuadPart = (LONGLONG)st.st_size;
    return TRUE;
}

DWORD SetFilePointer(HANDLE h, LONG distance, LONG* high, DWORD method) {
    if (!IsHandleValid(h)) return INVALID_SET_FILE_POINTER;
    MacHandle* mh = (MacHandle*)h;
    off_t off = lseek(mh->fd, distance, (int)method);
    if (off < 0) return INVALID_SET_FILE_POINTER;
    if (high) *high = (LONG)((uint64_t)off >> 32);
    return (DWORD)(off & 0xFFFFFFFF);
}

BOOL SetFilePointerEx(HANDLE h, LARGE_INTEGER distance, LARGE_INTEGER* newPos, DWORD method) {
    if (!IsHandleValid(h)) return FALSE;
    MacHandle* mh = (MacHandle*)h;
    off_t off = lseek(mh->fd, (off_t)distance.QuadPart, (int)method);
    if (off < 0) return FALSE;
    if (newPos) newPos->QuadPart = (LONGLONG)off;
    return TRUE;
}

DWORD GetFileAttributesW(const WCHAR* wpath) {
    char* path = WideToUtf8Alloc(wpath);
    if (!path) return INVALID_FILE_ATTRIBUTES;
    struct stat st;
    int r = stat(path, &st);
    free(path);
    if (r != 0) return INVALID_FILE_ATTRIBUTES;
    DWORD attrs = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    if (!(st.st_mode & S_IWUSR)) attrs |= FILE_ATTRIBUTE_READONLY;
    return attrs;
}

BOOL GetFileAttributesExW(const WCHAR* path, int level, WIN32_FILE_ATTRIBUTE_DATA* data) {
    (void)level;
    if (!data) return FALSE;
    char* p = WideToUtf8Alloc(path);
    if (!p) return FALSE;
    struct stat st;
    int r = stat(p, &st);
    free(p);
    if (r != 0) return FALSE;
    memset(data, 0, sizeof(*data));
    data->dwFileAttributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    uint64_t mtime =
        (uint64_t)(st.st_mtimespec.tv_sec + 11644473600LL) * 10000000ULL + (uint64_t)st.st_mtimespec.tv_nsec / 100;
    data->ftLastWriteTime.dwLowDateTime = (DWORD)(mtime & 0xFFFFFFFF);
    data->ftLastWriteTime.dwHighDateTime = (DWORD)(mtime >> 32);
    data->nFileSizeHigh = (DWORD)(((uint64_t)st.st_size) >> 32);
    data->nFileSizeLow = (DWORD)(((uint64_t)st.st_size) & 0xFFFFFFFF);
    return TRUE;
}

BOOL SetFileAttributesW(const WCHAR* path, DWORD attrs) {
    (void)path;
    (void)attrs;
    return TRUE;
}

BOOL DeleteFileW(const WCHAR* path) {
    char* p = WideToUtf8Alloc(path);
    if (!p) return FALSE;
    int r = unlink(p);
    free(p);
    return r == 0;
}
BOOL DeleteFileA(const char* path) {
    return unlink(path) == 0;
}
BOOL MoveFileW(const WCHAR* src, const WCHAR* dst) {
    return MoveFileExW(src, dst, 0);
}
BOOL MoveFileExW(const WCHAR* src, const WCHAR* dst, DWORD flags) {
    (void)flags;
    char* s = WideToUtf8Alloc(src);
    char* d = WideToUtf8Alloc(dst);
    int r = rename(s, d);
    free(s);
    free(d);
    return r == 0;
}
BOOL CopyFileW(const WCHAR* src, const WCHAR* dst, BOOL failIfExists) {
    (void)failIfExists;
    char* s = WideToUtf8Alloc(src);
    char* d = WideToUtf8Alloc(dst);
    HANDLE in = CreateFileA(s, GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    HANDLE out = CreateFileA(d, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    char buf[65536];
    DWORD n = 0;
    BOOL ok = in != INVALID_HANDLE_VALUE && out != INVALID_HANDLE_VALUE;
    while (ok && ReadFile(in, buf, sizeof(buf), &n, nullptr) && n > 0) {
        DWORD w = 0;
        ok = WriteFile(out, buf, n, &w, nullptr) && w == n;
    }
    if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    free(s);
    free(d);
    return ok;
}
BOOL CreateDirectoryW(const WCHAR* path, void* sec) {
    (void)sec;
    char* p = WideToUtf8Alloc(path);
    if (!p) return FALSE;
    int r = mkdir(p, 0777);
    free(p);
    return r == 0;
}
BOOL CreateDirectoryA(const char* path, void* sec) {
    (void)sec;
    return mkdir(path, 0777) == 0;
}
BOOL RemoveDirectoryW(const WCHAR* path) {
    char* p = WideToUtf8Alloc(path);
    if (!p) return FALSE;
    int r = rmdir(p);
    free(p);
    return r == 0;
}
BOOL RemoveDirectoryA(const char* path) {
    return rmdir(path) == 0;
}

HANDLE FindFirstFileW(const WCHAR* pattern, WIN32_FIND_DATAW* data) {
    char* p = WideToUtf8Alloc(pattern);
    if (!p) return INVALID_HANDLE_VALUE;
    char* slash = strrchr(p, '/');
    char* dirPath = nullptr;
    char* pat = nullptr;
    if (slash) {
        size_t n = (size_t)(slash - p);
        dirPath = (char*)malloc(n + 2);
        memcpy(dirPath, p, n);
        dirPath[n] = 0;
        if (n == 0) strcpy(dirPath, "/");
        pat = strdup(slash + 1);
    } else {
        dirPath = strdup(".");
        pat = strdup(p);
    }
    free(p);
    DIR* dir = opendir(dirPath);
    if (!dir) {
        free(dirPath);
        free(pat);
        return INVALID_HANDLE_VALUE;
    }
    MacHandle* h = NewHandle(kHandleFile);
    h->dir = dir;
    h->pattern = pat;
    h->findDir = dirPath;
    h->findStarted = 0;
    if (!FindNextFileW((HANDLE)h, data)) {
        CloseHandle((HANDLE)h);
        return INVALID_HANDLE_VALUE;
    }
    return (HANDLE)h;
}

BOOL FindNextFileW(HANDLE handle, WIN32_FIND_DATAW* data) {
    if (!IsHandleValid(handle)) return FALSE;
    MacHandle* h = (MacHandle*)handle;
    if (!h->dir) return FALSE;
    struct dirent* e;
    while ((e = readdir(h->dir)) != nullptr) {
        if (h->pattern && strcmp(h->pattern, "*") != 0 && strcmp(h->pattern, "*.*") != 0) {
            if (fnmatch(h->pattern, e->d_name, 0) != 0) continue;
        }
        memset(data, 0, sizeof(*data));
        WCHAR* wname = Utf8ToWideAlloc(e->d_name);
        if (wname) {
            lstrcpynW(data->cFileName, wname, MAX_PATH);
            free(wname);
        }
        char full[4096];
        snprintf(full, sizeof(full), "%s/%s", h->findDir ? h->findDir : ".", e->d_name);
        struct stat st;
        if (stat(full, &st) == 0) {
            data->dwFileAttributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
            data->nFileSizeHigh = (DWORD)(((uint64_t)st.st_size) >> 32);
            data->nFileSizeLow = (DWORD)(((uint64_t)st.st_size) & 0xFFFFFFFF);
        }
        return TRUE;
    }
    return FALSE;
}

BOOL FindClose(HANDLE h) {
    return CloseHandle(h);
}

DWORD GetFullPathNameW(const WCHAR* file, DWORD bufLen, WCHAR* buf, WCHAR** partOut) {
    char* p = WideToUtf8Alloc(file);
    char resolved[PATH_MAX];
    if (p && realpath(p, resolved)) {
        free(p);
        p = strdup(resolved);
    }
    if (!p) return 0;
    WCHAR* w = Utf8ToWideAlloc(p);
    free(p);
    if (!w) return 0;
    int len = (int)wcslen(w);
    if (buf && bufLen > 0) {
        lstrcpynW(buf, w, (int)bufLen);
        if (partOut) {
            const WCHAR* last = wcsrchr(buf, '/');
            *partOut = last ? (WCHAR*)(last + 1) : buf;
        }
    }
    free(w);
    return (DWORD)len;
}

DWORD GetCurrentDirectoryW(DWORD bufLen, WCHAR* buf) {
    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof(cwd))) return 0;
    WCHAR* w = Utf8ToWideAlloc(cwd);
    if (!w) return 0;
    int len = (int)wcslen(w);
    if (buf && bufLen > 0) lstrcpynW(buf, w, (int)bufLen);
    free(w);
    return (DWORD)len;
}

DWORD GetModuleFileNameW(HMODULE mod, WCHAR* buf, DWORD bufLen) {
    (void)mod;
    char path[PATH_MAX];
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0) return 0;
    WCHAR* w = Utf8ToWideAlloc(path);
    if (!w) return 0;
    int len = (int)wcslen(w);
    if (buf && bufLen > 0) lstrcpynW(buf, w, (int)bufLen);
    free(w);
    return (DWORD)len;
}

DWORD GetModuleFileNameA(HMODULE mod, char* buf, DWORD bufLen) {
    (void)mod;
    char path[PATH_MAX];
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0) return 0;
    int len = (int)strlen(path);
    if (buf && bufLen > 0) {
        strncpy(buf, path, bufLen - 1);
        buf[bufLen - 1] = 0;
    }
    return (DWORD)len;
}

DWORD GetWindowsDirectoryW(WCHAR* buf, UINT size) {
    const WCHAR* dir = L"/System";
    if (buf && size > 0) lstrcpynW(buf, dir, (int)size);
    return (DWORD)wcslen(dir);
}

DWORD GetTempPathW(DWORD bufLen, WCHAR* buf) {
    const char* tmp = getenv("TMPDIR");
    if (!tmp) tmp = "/tmp/";
    WCHAR* w = Utf8ToWideAlloc(tmp);
    if (!w) return 0;
    int len = (int)wcslen(w);
    if (buf && bufLen > 0) lstrcpynW(buf, w, (int)bufLen);
    free(w);
    return (DWORD)len;
}

DWORD GetTempPathA(DWORD bufLen, char* buf) {
    const char* tmp = getenv("TMPDIR");
    if (!tmp) tmp = "/tmp/";
    int len = (int)strlen(tmp);
    if (buf && bufLen > 0) {
        strncpy(buf, tmp, bufLen - 1);
        buf[bufLen - 1] = 0;
    }
    return (DWORD)len;
}

HMODULE LoadLibraryW(const WCHAR* path) {
    char* p = WideToUtf8Alloc(path);
    if (!p) return nullptr;
    void* h = dlopen(p, RTLD_LAZY | RTLD_LOCAL);
    free(p);
    return (HMODULE)h;
}

HMODULE LoadLibraryA(const char* path) {
    void* h = dlopen(path, RTLD_LAZY | RTLD_LOCAL);
    return (HMODULE)h;
}

HMODULE LoadLibraryExW(const WCHAR* path, HANDLE file, DWORD flags) {
    (void)file;
    (void)flags;
    if (!path) return nullptr;
    char buf[2048]{};
    int n = WideCharToMultiByte(CP_UTF8, 0, path, -1, buf, (int)sizeof(buf), nullptr, nullptr);
    if (n <= 0) return nullptr;
    return (HMODULE)dlopen(buf, RTLD_LAZY | RTLD_LOCAL);
}

struct MacTimerEntry {
    pthread_t thread;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    WAITORTIMERCALLBACK callback;
    void* parameter;
    DWORD dueMs;
    DWORD periodMs;
    bool stop;
    bool started;
};

static void* MacTimerThread(void* arg) {
    MacTimerEntry* e = (MacTimerEntry*)arg;
    pthread_mutex_lock(&e->mutex);
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += (time_t)(e->dueMs / 1000);
    ts.tv_nsec += (long)(e->dueMs % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000L;
    }
    while (!e->stop) {
        int rc = pthread_cond_timedwait(&e->cond, &e->mutex, &ts);
        if (e->stop) break;
        if (rc == ETIMEDOUT) {
            WAITORTIMERCALLBACK cb = e->callback;
            void* param = e->parameter;
            pthread_mutex_unlock(&e->mutex);
            if (cb) cb(param, TRUE);
            pthread_mutex_lock(&e->mutex);
            if (e->periodMs == 0) break;
            struct timespec next;
            clock_gettime(CLOCK_REALTIME, &next);
            next.tv_sec += (time_t)(e->periodMs / 1000);
            next.tv_nsec += (long)(e->periodMs % 1000) * 1000000L;
            if (next.tv_nsec >= 1000000000L) {
                next.tv_sec++;
                next.tv_nsec -= 1000000000L;
            }
            ts = next;
        }
    }
    pthread_mutex_unlock(&e->mutex);
    return nullptr;
}

BOOL CreateTimerQueueTimer(HANDLE* newTimer, HANDLE timerQueue, WAITORTIMERCALLBACK callback, void* parameter,
                           DWORD dueTime, DWORD period, ULONG flags) {
    (void)timerQueue;
    (void)flags;
    if (!newTimer) return FALSE;
    *newTimer = nullptr;
    MacTimerEntry* e = (MacTimerEntry*)calloc(1, sizeof(MacTimerEntry));
    if (!e) return FALSE;
    pthread_mutex_init(&e->mutex, nullptr);
    pthread_cond_init(&e->cond, nullptr);
    e->callback = callback;
    e->parameter = parameter;
    e->dueMs = dueTime;
    e->periodMs = period;
    if (pthread_create(&e->thread, nullptr, MacTimerThread, e) != 0) {
        free(e);
        return FALSE;
    }
    e->started = true;
    *newTimer = (HANDLE)e;
    return TRUE;
}

BOOL DeleteTimerQueueTimer(HANDLE timerQueue, HANDLE timer, HANDLE completionEvent) {
    (void)timerQueue;
    (void)completionEvent;
    if (!timer) return TRUE;
    MacTimerEntry* e = (MacTimerEntry*)timer;
    pthread_mutex_lock(&e->mutex);
    e->stop = true;
    pthread_cond_signal(&e->cond);
    pthread_mutex_unlock(&e->mutex);
    if (e->started) pthread_join(e->thread, nullptr);
    pthread_mutex_destroy(&e->mutex);
    pthread_cond_destroy(&e->cond);
    free(e);
    return TRUE;
}

void* GetProcAddress(HMODULE mod, const char* name) {
    return dlsym((void*)mod, name);
}

BOOL FreeLibrary(HMODULE mod) {
    return dlclose((void*)mod) == 0;
}

int GetSystemMetrics(int idx) {
    (void)idx;
    return 0;
}

HANDLE CreateFileMappingW(HANDLE file, void* sec, DWORD protect, DWORD maxHigh, DWORD maxLow, const WCHAR* name) {
    (void)sec;
    (void)protect;
    (void)maxHigh;
    (void)maxLow;
    (void)name;
    if (!IsHandleValid(file)) return nullptr;
    MacHandle* fh = (MacHandle*)file;
    MacHandle* mh = NewHandle(kHandleMapping);
    mh->fd = dup(fh->fd);
    return (HANDLE)mh;
}
HANDLE CreateFileMappingA(HANDLE file, void* sec, DWORD protect, DWORD maxHigh, DWORD maxLow, const char* name) {
    return CreateFileMappingW(file, sec, protect, maxHigh, maxLow, nullptr);
}
void* MapViewOfFile(HANDLE mapping, DWORD access, DWORD offHigh, DWORD offLow, size_t toMap) {
    (void)access;
    if (!IsHandleValid(mapping)) return nullptr;
    MacHandle* mh = (MacHandle*)mapping;
    struct stat st;
    if (fstat(mh->fd, &st) != 0) return nullptr;
    size_t size = toMap ? toMap : (size_t)st.st_size;
    if (size == 0) return nullptr;
    uint64_t off = ((uint64_t)offHigh << 32) | offLow;
    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE, mh->fd, (off_t)off);
    if (p == MAP_FAILED) return nullptr;
    return p;
}
BOOL UnmapViewOfFile(const void* addr) {
    if (!addr) return FALSE;
    return TRUE;
}
HANDLE OpenFileMappingW(DWORD access, BOOL inherit, const WCHAR* name) {
    (void)access;
    (void)inherit;
    (void)name;
    return nullptr;
}

void* VirtualAlloc(void* addr, size_t size, DWORD type, DWORD protect) {
    (void)protect;
    if (type & MEM_COMMIT && addr) {
        uintptr_t a = (uintptr_t)addr & ~(uintptr_t)4095;
        size_t len = ((uintptr_t)addr + size + 4095) & ~(uintptr_t)4095 - a;
        int r = mprotect((void*)a, len, PROT_READ | PROT_WRITE);
        return r == 0 ? addr : nullptr;
    }
    if (type & MEM_RESERVE) {
        void* p = mmap(nullptr, size, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
        return p == MAP_FAILED ? nullptr : p;
    }
    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    return p == MAP_FAILED ? nullptr : p;
}

BOOL VirtualFree(void* addr, size_t size, DWORD type) {
    (void)size;
    if (type & MEM_RELEASE) {
        munmap(addr, size);
        return TRUE;
    }
    return TRUE;
}

SIZE_T GetLargePageMinimum(void) {
    return 2 * 1024 * 1024;
}

void GetSystemInfo(SYSTEM_INFO* info) {
    memset(info, 0, sizeof(*info));
    info->dwPageSize = 4096;
    info->dwAllocationGranularity = 4096;
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    info->dwNumberOfProcessors = (DWORD)(n > 0 ? n : 1);
    info->wProcessorArchitecture = 12;
}

DWORD GetEnvironmentVariableW(const WCHAR* name, WCHAR* buf, DWORD size) {
    char* n = WideToUtf8Alloc(name);
    if (!n) return 0;
    const char* v = getenv(n);
    free(n);
    if (!v) return 0;
    int len = (int)strlen(v);
    if (buf && size > 0) {
        WCHAR* w = Utf8ToWideAlloc(v);
        lstrcpynW(buf, w, (int)size);
        free(w);
    }
    return (DWORD)len;
}

DWORD GetEnvironmentVariableA(const char* name, char* buf, DWORD size) {
    const char* v = getenv(name);
    if (!v) return 0;
    int len = (int)strlen(v);
    if (buf && size > 0) {
        strncpy(buf, v, size - 1);
        buf[size - 1] = 0;
    }
    return (DWORD)len;
}

BOOL SetEnvironmentVariableW(const WCHAR* name, const WCHAR* value) {
    (void)name;
    (void)value;
    return FALSE;
}

const GUID IID_IUnknown = {0x00000000, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
const GUID IID_ISequentialStream = {0x0c733a30, 0x2a1c, 0x11ce, {0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d}};
const GUID IID_IStream = {0x0000000c, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

class MemoryStream : public IStream {
    unsigned char* data;
    size_t len;
    size_t cap;
    size_t pos;
    LONG refCount;
    bool owned;

  public:
    MemoryStream(unsigned char* d, size_t n, bool own) : data(d), len(n), cap(n), pos(0), refCount(1), owned(own) {}
    ~MemoryStream() override {
        if (owned) free(data);
    }
    HRESULT QueryInterface(REFIID riid, void** ppv) override {
        *ppv = this;
        AddRef();
        return S_OK;
    }
    ULONG AddRef() override { return (ULONG)InterlockedIncrement(&refCount); }
    ULONG Release() override {
        LONG n = InterlockedDecrement(&refCount);
        if (n == 0) delete this;
        return (ULONG)n;
    }
    HRESULT Read(void* pv, ULONG cb, ULONG* read) override {
        size_t avail = pos < len ? len - pos : 0;
        size_t n = cb < avail ? cb : avail;
        if (n > 0) memcpy(pv, data + pos, n);
        pos += n;
        if (read) *read = (ULONG)n;
        return S_OK;
    }
    HRESULT Write(const void* pv, ULONG cb, ULONG* written) override {
        if (pos + cb > cap) {
            size_t newCap = (pos + cb) * 2 + 256;
            data = (unsigned char*)realloc(data, newCap);
            cap = newCap;
            owned = true;
        }
        memcpy(data + pos, pv, cb);
        pos += cb;
        if (pos > len) len = pos;
        if (written) *written = cb;
        return S_OK;
    }
    HRESULT Seek(LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER* newPos) override {
        int64_t base = origin == FILE_BEGIN ? 0 : (origin == FILE_CURRENT ? (int64_t)pos : (int64_t)len);
        int64_t np = base + move.QuadPart;
        if (np < 0) return E_FAIL;
        pos = (size_t)np;
        if (newPos) newPos->QuadPart = (ULONGLONG)pos;
        return S_OK;
    }
    HRESULT SetSize(ULARGE_INTEGER newSize) override {
        len = (size_t)newSize.QuadPart;
        return S_OK;
    }
    HRESULT CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override { return E_NOTIMPL; }
    HRESULT Commit(DWORD) override { return S_OK; }
    HRESULT Revert() override { return S_OK; }
    HRESULT LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT Stat(STATSTG* st, DWORD) override {
        if (!st) return E_INVALIDARG;
        memset(st, 0, sizeof(*st));
        st->cbSize.QuadPart = (ULONGLONG)len;
        return S_OK;
    }
    HRESULT Clone(IStream**) override { return E_NOTIMPL; }
};

HRESULT CreateStreamOnHGlobal(HGLOBAL hGlobal, BOOL fDeleteOnRelease, IStream** ppstm) {
    if (!ppstm) return E_INVALIDARG;
    unsigned char* data = (unsigned char*)hGlobal;
    size_t len = 0;
    if (data) {
        HGLOBAL* header = (HGLOBAL*)data;
        if (hGlobal == nullptr) {
            data = nullptr;
        } else {
            len = 0;
            (void)header;
        }
    }
    *ppstm = new MemoryStream(data, len, fDeleteOnRelease != FALSE);
    return S_OK;
}

HRESULT QISearch(void* pv, const QITAB* pqit, REFIID riid, void** ppv) {
    (void)pqit;
    if (!pv || !ppv) return E_INVALIDARG;
    IUnknown* unk = (IUnknown*)pv;
    unk->AddRef();
    *ppv = pv;
    return S_OK;
}

HRESULT CoCreateInstance(REFCLSID clsid, IUnknown* outer, DWORD clsctx, REFIID riid, void** ppv) {
    (void)clsid;
    (void)outer;
    (void)clsctx;
    (void)riid;
    if (ppv) *ppv = nullptr;
    return E_NOTIMPL;
}

LPWSTR* CommandLineToArgvW(const WCHAR* cmdLine, int* argcOut) {
    if (!cmdLine || !argcOut) return nullptr;
    int cap = 16;
    int argc = 0;
    WCHAR** argv = (WCHAR**)malloc(sizeof(WCHAR*) * cap);
    const WCHAR* p = cmdLine;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const WCHAR* start = p;
        bool inQuote = false;
        while (*p) {
            if (*p == '"') {
                inQuote = !inQuote;
                p++;
            } else if (!inQuote && (*p == ' ' || *p == '\t')) {
                break;
            } else {
                p++;
            }
        }
        int n = (int)(p - start);
        WCHAR* arg = (WCHAR*)malloc(sizeof(WCHAR) * (n + 1));
        memcpy(arg, start, sizeof(WCHAR) * n);
        arg[n] = 0;
        if (argc + 1 >= cap) {
            cap *= 2;
            argv = (WCHAR**)realloc(argv, sizeof(WCHAR*) * cap);
        }
        argv[argc++] = arg;
    }
    *argcOut = argc;
    return argv;
}

BOOL InitOnceExecuteOnce(PINIT_ONCE once, PINIT_ONCE_FN fn, PVOID param, PVOID* context) {
    static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    if (!once || !fn) return FALSE;
    pthread_mutex_lock(&mutex);
    if (!once->done) {
        fn(once, param, context);
        once->done = 1;
    }
    pthread_mutex_unlock(&mutex);
    return TRUE;
}

BOOL IsCharAlphaNumericW(WCHAR c) {
    if (c >= L'0' && c <= L'9') return TRUE;
    if (c >= L'A' && c <= L'Z') return TRUE;
    if (c >= L'a' && c <= L'z') return TRUE;
    if (c >= 0x00C0 && c < 0x3000) return TRUE;
    if (c >= 0x4E00 && c <= 0x9FFF) return TRUE;
    return FALSE;
}

BOOL IsCharAlphaNumericA(char c) {
    return IsCharAlphaNumericW((WCHAR)(unsigned char)c);
}

BOOL IsCharAlphaW(WCHAR c) {
    return IsCharAlphaNumericW(c) && !(c >= L'0' && c <= L'9');
}

BOOL IsCharLowerW(WCHAR c) {
    return c >= L'a' && c <= L'z';
}

BOOL IsCharUpperW(WCHAR c) {
    return c >= L'A' && c <= L'Z';
}

BOOL PeekMessageW(MSG* msg, HWND hwnd, UINT msgFilterMin, UINT msgFilterMax, UINT removeMsg) {
    (void)msg;
    (void)hwnd;
    (void)msgFilterMin;
    (void)msgFilterMax;
    (void)removeMsg;
    return FALSE;
}

BOOL PeekMessageA(MSG* msg, HWND hwnd, UINT msgFilterMin, UINT msgFilterMax, UINT removeMsg) {
    return PeekMessageW(msg, hwnd, msgFilterMin, msgFilterMax, removeMsg);
}

HWND GetForegroundWindow(void) {
    return nullptr;
}

BOOL IsWindowVisible(HWND hwnd) {
    (void)hwnd;
    return FALSE;
}

BOOL InvalidateRect(HWND hwnd, const RECT* rect, BOOL erase) {
    (void)hwnd;
    (void)rect;
    (void)erase;
    return TRUE;
}

UINT_PTR SetTimer(HWND hwnd, UINT_PTR id, UINT elapse, void* proc) {
    (void)hwnd;
    (void)elapse;
    (void)proc;
    return id;
}

BOOL SystemParametersInfoW(UINT action, UINT param, void* vparam, UINT winini) {
    (void)param;
    (void)winini;
    if (action == SPI_GETCLIENTAREAANIMATION && vparam) {
        *(BOOL*)vparam = TRUE;
        return TRUE;
    }
    return FALSE;
}

} // extern "C"
