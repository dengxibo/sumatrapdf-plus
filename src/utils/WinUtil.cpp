/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

#include "utils/BaseUtil.h"
#include "utils/Dpi.h"
#include "utils/BitManip.h"
#include "utils/FileUtil.h"
#include "utils/WinDynCalls.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"

#include <wintrust.h>
#include <softpub.h>
#include <WinCrypt.h>
#include <bitset>
#include <intrin.h>
#include <mlang.h>
#ifdef __GNUC__
// mingw needs explicit UUID declaration for IMultiLanguage2
__CRT_UUID_DECL(IMultiLanguage2, 0xDCCFC164, 0x2B38, 0x11D2, 0xB7, 0xEC, 0x00, 0xC0, 0x4F, 0x8F, 0x5D, 0x9A)
#endif

#include "utils/Log.h"

static LONG gSubclassId = 0;

UINT_PTR NextSubclassId() {
    LONG res = InterlockedIncrement(&gSubclassId);
    return (UINT_PTR)res;
}

bool ToBool(BOOL b) {
    return b ? true : false;
}

Size BlittableBitmap::GetSize() {
    return size;
}

// approximate size, we assume 4 bytes per pixel and don't count stride
i64 BlittableBitmapByteSize(BlittableBitmap* bmp) {
    if (!bmp) {
        return 0;
    }
    Size s = bmp->GetSize();
    i64 res = i64(s.dx) * i64(s.dy) * i64(4);
    return res;
}

RenderedBitmap::RenderedBitmap(HBITMAP hbmp, Size size, HANDLE hMap) {
    this->hbmp = hbmp;
    this->hMap = hMap;
    this->size = size;
}

RenderedBitmap::~RenderedBitmap() {
    if (IsValidHandle(hbmp)) {
        DeleteObject(hbmp);
    }
    if (IsValidHandle(hMap)) {
        CloseHandle(hMap);
    }
}

RenderedBitmap* RenderedBitmap::Clone() const {
    HBITMAP hbmp2 = (HBITMAP)CopyImage(hbmp, IMAGE_BITMAP, size.dx, size.dy, 0);
    return new RenderedBitmap(hbmp2, size);
}

bool RenderedBitmap::IsValid() {
    return hbmp != nullptr;
}

// render the bitmap into the target rectangle (streching and skewing as requird)
bool RenderedBitmap::Blit(HDC hdc, Rect target) {
    return BlitHBITMAP(hbmp, hdc, target);
}

// callers must not delete this (use Clone if you have to modify it)
HBITMAP RenderedBitmap::GetBitmap() const {
    return hbmp;
}

void EditSelectAll(HWND hwnd) {
    Edit_SetSel(hwnd, 0, -1);
}

int EditIdealDy(HWND hwnd, bool hasBorder, int lines) {
    ReportIf(lines < 1);
    ReportIf(lines > 256);

    HFONT hfont = HwndGetFont(hwnd);
    Size s1 = HwndMeasureText(hwnd, "Minimal", hfont);
    // logf("Edit::GetIdealSize: s1.dx=%d, s2.dy=%d\n", (int)s1.cx, (int)s1.cy);
    char* txt = HwndGetTextTemp(hwnd);
    Size s2 = HwndMeasureText(hwnd, txt, hfont);
    int dy = std::min(s1.dy, s2.dy);
    if (dy == 0) {
        dy = std::max(s1.dy, s2.dy);
    }
    dy = dy * lines;
    if (hasBorder) {
        dy += DpiScale(hwnd, 8);
    }
    // logf("Edit::GetIdealSize(): dx=%d, dy=%d\n", int(res.cx), int(res.cy));
    return dy;
}

// HWND should be Edit control
// Should be called after user types Ctrl + Backspace to
// delete word backwards from current cursor position
void EditImplementCtrlBack(HWND hwnd) {
    // we calc selection in WCHAR space because it's easier
    WCHAR* text = HwndGetTextWTemp(hwnd);
    int selStart = LOWORD(Edit_GetSel(hwnd)), selEnd = selStart;
    // remove the rectangle produced by Ctrl+Backspace
    if (selStart > 0 && text[selStart - 1] == '\x7F') {
        memmove(text + selStart - 1, text + selStart, str::Len(text + selStart - 1) * sizeof(WCHAR));
        TempStr s = ToUtf8Temp(text);
        HwndSetText(hwnd, s);
        selStart = selEnd = selStart - 1;
    }
    // remove the previous word (and any spacing after it)
    for (; selStart > 0 && str::IsWs(text[selStart - 1]); selStart--) {
        ;
    }
    for (; selStart > 0 && !str::IsWs(text[selStart - 1]); selStart--) {
        ;
    }
    Edit_SetSel(hwnd, selStart, selEnd);
    SendMessageW(hwnd, WM_CLEAR, 0, 0); // delete selected text
}

bool EditDeleteChar(HWND hwnd, bool beforeCursor) {
    DWORD selection = Edit_GetSel(hwnd);
    DWORD start = LOWORD(selection);
    DWORD end = HIWORD(selection);
    if (start == end) {
        WCHAR* text = HwndGetTextWTemp(hwnd);
        int textLen = (int)str::Len(text);
        if (beforeCursor) {
            if (start == 0) {
                return true;
            }
            start--;
            if (start > 0 && IS_LOW_SURROGATE(text[start]) && IS_HIGH_SURROGATE(text[start - 1])) {
                start--;
            } else if (start > 0 && text[start] == '\n' && text[start - 1] == '\r') {
                start--;
            }
        } else {
            if ((int)end >= textLen) {
                return true;
            }
            end++;
            if ((int)end < textLen && IS_HIGH_SURROGATE(text[end - 1]) && IS_LOW_SURROGATE(text[end])) {
                end++;
            } else if ((int)end < textLen && text[end - 1] == '\r' && text[end] == '\n') {
                end++;
            }
        }
        Edit_SetSel(hwnd, start, end);
    }
    SendMessageW(hwnd, EM_REPLACESEL, TRUE, (LPARAM)L"");
    return true;
}

void ListBox_AppendString_NoSort(HWND hwnd, const WCHAR* txt) {
    ListBox_InsertString(hwnd, -1, txt);
}

// https://learn.microsoft.com/en-us/windows/win32/controls/lb-gettopindex
int ListBoxGetTopIndex(HWND hwnd) {
    auto res = ListBox_GetTopIndex(hwnd);
    return res;
}

// https://learn.microsoft.com/en-us/windows/win32/controls/lb-settopindex
bool ListBoxSetTopIndex(HWND hwnd, int idx) {
    auto res = ListBox_SetTopIndex(hwnd, idx);
    return res != LB_ERR;
}

void InitAllCommonControls() {
    INITCOMMONCONTROLSEX cex{};
    cex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    cex.dwICC = ICC_WIN95_CLASSES | ICC_DATE_CLASSES | ICC_USEREX_CLASSES | ICC_COOL_CLASSES;
    InitCommonControlsEx(&cex);
}

void FillWndClassEx(WNDCLASSEX& wcex, const WCHAR* clsName, WNDPROC wndproc) {
    ZeroMemory(&wcex, sizeof(WNDCLASSEX));
    wcex.cbSize = sizeof(WNDCLASSEX);
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.hInstance = GetModuleHandle(nullptr);
    wcex.hCursor = GetCachedCursor(IDC_ARROW);
    wcex.lpszClassName = clsName;
    wcex.lpfnWndProc = wndproc;
}

RECT ClientRECT(HWND hwnd) {
    RECT r;
    ::GetClientRect(hwnd, &r);
    return r;
}

Rect ClientRect(HWND hwnd) {
    RECT rc{};
    ::GetClientRect(hwnd, &rc);
    return Rect(rc);
}

Rect WindowRect(HWND hwnd) {
    RECT rc{};
    GetWindowRect(hwnd, &rc);
    return Rect(rc);
}

// Visible frame bounds (excludes DWM invisible resize/shadow border). Falls back to WindowRect.
Rect WindowVisibleRect(HWND hwnd) {
    RECT rc{};
    if (SUCCEEDED(dwm::GetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rc, sizeof(rc)))) {
        return Rect(rc);
    }
    return WindowRect(hwnd);
}

Rect MapRectToWindow(Rect rect, HWND hwndFrom, HWND hwndTo) {
    RECT rc = ToRECT(rect);
    MapWindowPoints(hwndFrom, hwndTo, (LPPOINT)&rc, 2);
    return ToRect(rc);
}

Rect MapLtrClientRectToScreen(HWND hwnd, Rect r) {
    RECT rc = ToRECT(r);
    if (HwndIsRtl(hwnd)) {
        RECT cr{};
        GetClientRect(hwnd, &cr);
        int w = cr.right;
        int left = w - rc.right;
        int right = w - rc.left;
        rc.left = left;
        rc.right = right;
    }
    MapWindowPoints(hwnd, nullptr, (POINT*)&rc, 2);
    return ToRect(rc);
}

int MapWindowPoints(HWND hwndFrom, HWND hwndTo, Point* points, int nPoints) {
    ReportIf(nPoints > 64);
    POINT pnts[64];
    for (int i = 0; i < nPoints; i++) {
        pnts[i].x = points[i].x;
        pnts[i].y = points[i].y;
    }
    int res = MapWindowPoints(hwndFrom, hwndTo, &pnts[0], (uint)nPoints);
    for (int i = 0; i < nPoints; i++) {
        points[i].x = pnts[i].x;
        points[i].y = pnts[i].y;
    }
    return res;
}

void HwndScreenToClient(HWND hwnd, Point& p) {
    POINT pt = {p.x, p.y};
    ScreenToClient(hwnd, &pt);
    p.x = pt.x;
    p.y = pt.y;
}

// move window to top of Z order (i.e. make it visible to the user)
// but without activation (i.e. capturing focus)
void HwndMakeVisible(HWND hwnd) {
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
}

void HwndSetOwner(HWND hwnd, HWND owner) {
    if (!hwnd || !owner || !IsWindow(hwnd) || !IsWindow(owner)) {
        return;
    }
    if (GetWindow(hwnd, GW_OWNER) == owner) {
        return;
    }
    SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, (LONG_PTR)owner);
}

void MoveWindow(HWND hwnd, Rect rect) {
    MoveWindow(hwnd, rect.x, rect.y, rect.dx, rect.dy, TRUE);
}

void MoveWindow(HWND hwnd, RECT* r) {
    MoveWindow(hwnd, r->left, r->top, RectDx(*r), RectDy(*r), TRUE);
}

bool GetOsVersion(OSVERSIONINFOEX& ver) {
    ZeroMemory(&ver, sizeof(ver));
    ver.dwOSVersionInfoSize = sizeof(ver);
#pragma warning(push)
#pragma warning(disable : 4996)  // 'GetVersionEx': was declared deprecated
#pragma warning(disable : 28159) // Consider using 'IsWindows*' instead of 'GetVersionExW'
    // see: https://msdn.microsoft.com/en-us/library/windows/desktop/dn424972(v=vs.85).aspx
    // starting with Windows 8.1, GetVersionEx will report a wrong version number
    // unless the OS's GUID has been explicitly added to the compatibility manifest
    BOOL ok = GetVersionEx((OSVERSIONINFO*)&ver); // NOLINT
#pragma warning(pop)
    return !!ok;
}

TempStr OsNameFromVerTemp(const OSVERSIONINFOEX& ver) {
    if (VER_PLATFORM_WIN32_NT != ver.dwPlatformId) {
        return str::DupTemp("9x");
    }
    if (ver.dwMajorVersion == 6 && ver.dwMinorVersion == 3) {
        return str::DupTemp("8.1"); // or Server 2012 R2
    }
    if (ver.dwMajorVersion == 6 && ver.dwMinorVersion == 2) {
        return str::DupTemp("8"); // or Server 2012
    }
    if (ver.dwMajorVersion == 6 && ver.dwMinorVersion == 1) {
        return str::DupTemp("7"); // or Server 2008 R2
    }
    if (ver.dwMajorVersion == 6 && ver.dwMinorVersion == 0) {
        return str::DupTemp("Vista"); // or Server 2008
    }
    if (ver.dwMajorVersion == 5 && ver.dwMinorVersion == 2) {
        return str::DupTemp("Server 2003");
    }
    if (ver.dwMajorVersion == 5 && ver.dwMinorVersion == 1) {
        return str::DupTemp("XP");
    }
    if (ver.dwMajorVersion == 5 && ver.dwMinorVersion == 0) {
        return str::DupTemp("2000");
    }
    if (ver.dwMajorVersion == 10) {
        // ver.dwMinorVersion seems to always be 0
        int buildNo = (int)(ver.dwBuildNumber & 0xFFFF);
        return str::FormatTemp("10.%d", buildNo);
    }

    // either a newer or an older NT version, neither of which we support
    return str::FormatTemp("NT %u.%u", ver.dwMajorVersion, ver.dwMinorVersion);
}

TempStr GetWindowsVerTemp() {
    OSVERSIONINFOEX ver{};
    ver.dwOSVersionInfoSize = sizeof(ver);
#pragma warning(push)
#pragma warning(disable : 4996)  // 'GetVersionEx': was declared deprecated
#pragma warning(disable : 28159) // Consider using 'IsWindows*' instead of 'GetVersionExW'
    // see: https://msdn.microsoft.com/en-us/library/windows/desktop/dn424972(v=vs.85).aspx
    // starting with Windows 8.1, GetVersionEx will report a wrong version number
    // unless the OS's GUID has been explicitly added to the compatibility manifest
    BOOL ok = GetVersionExW((OSVERSIONINFO*)&ver); // NOLINT
#pragma warning(pop)
    if (!ok) {
        return str::DupTemp("uknown");
    }
    return OsNameFromVerTemp(ver);
}

// returns nullptr if not set
TempStr GetEnvVariableTemp(const char* name) {
    WCHAR bufStatic[256];
    WCHAR* buf = &bufStatic[0];
    DWORD cchBufSize = dimof(bufStatic);
    TempWStr nameW = ToWStrTemp(name);
    DWORD res = GetEnvironmentVariableW(nameW, buf, cchBufSize);
    if (res == 0) {
        // env variable doesn't exist
        return nullptr;
    }
    if (res >= cchBufSize) {
        // buffer was too small
        cchBufSize = res + 4; // +4 jic
        buf = AllocArrayTemp<WCHAR>(cchBufSize);
        res = GetEnvironmentVariableW(nameW, buf, cchBufSize);
        ReportIf(res == 0 || res > cchBufSize);
    }
    return ToUtf8Temp(buf);
}

bool IsProcess64() {
    return 8 == sizeof(void*);
}

bool IsProcess32() {
    return 4 == sizeof(void*);
}

// https://learn.microsoft.com/en-us/windows/win32/api/wow64apiset/nf-wow64apiset-iswow64process
bool IsRunningInWow64() {
    if (IsProcess64()) {
        // only 32-bit build can run under wow
        return false;
    }
    BOOL isWow = FALSE;
    if (DynIsWow64Process && DynIsWow64Process(GetCurrentProcess(), &isWow)) {
        return isWow == TRUE;
    }
    return false;
}

// return true if running on a 64-bit OS
bool IsOs64() {
    // 64-bit processes can only run on a 64-bit OS,
    // 32-bit processes run on a 64-bit OS under WOW64
    return IsProcess64() || IsRunningInWow64();
}

bool IsArmBuild() {
    return IS_ARM_64 == 1;
}

// return true if OS and our process have the same arch (i.e. both are 32bit
// or both are 64bit)
bool IsProcessAndOsArchSame() {
    return IsProcess64() == IsOs64();
}

TempStr GetLastErrorStrTemp(DWORD err) {
    if (err == 0) {
        err = GetLastError();
    }
    if (err == 0) {
        return str::DupTemp("");
    }
    if (err == ERROR_INTERNET_EXTENDED_ERROR) {
        char buf[4096]{};
        DWORD bufSize = dimof(buf) - 1;
        // TODO: ignoring a case where buffer is too small. 4 kB should be enough for everybody
        InternetGetLastResponseInfoA(&err, buf, &bufSize);
        buf[4095] = 0;
        return str::DupTemp(buf);
    }
    char* msgBuf = nullptr;
    DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    DWORD lang = MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT);
    DWORD ferr = FormatMessageA(flags, nullptr, err, lang, (LPSTR)&msgBuf, 0, nullptr);
    if (!ferr || !msgBuf) {
        return str::DupTemp("");
    }
    auto res = str::DupTemp(msgBuf);
    LocalFree(msgBuf);
    return res;
}

void LogLastError(DWORD err) {
    TempStr msg = GetLastErrorStrTemp(err);
    if (msg == nullptr) {
        msg = (TempStr) "";
    }
    str::TrimWSInPlace(msg, str::TrimOpt::Both);
    logf("LogLastError: 0x%x (%d) '%s'\n", (int)err, (int)err, msg);
}

void DbgOutLastError(DWORD err) {
    TempStr msg = GetLastErrorStrTemp(err);
    OutputDebugStringA(msg);
}

// return true if a given registry key (path) exists
bool RegKeyExists(HKEY hkey, const char* keyName) {
    HKEY hKey;
    WCHAR* keyNameW = ToWStrTemp(keyName);
    LONG res = RegOpenKeyW(hkey, keyNameW, &hKey);
    if (ERROR_SUCCESS == res) {
        RegCloseKey(hKey);
        return true;
    }

    // return true for key that exists even if it's not
    // accessible by us
    return ERROR_ACCESS_DENIED == res;
}

char* ReadRegStrTemp(HKEY hkey, const char* keyName, const char* valName) {
    if (!hkey) {
        return nullptr;
    }
    WCHAR* keyNameW = ToWStrTemp(keyName);
    WCHAR* valNameW = ToWStrTemp(valName);
    WCHAR* val = nullptr;
    REGSAM access = KEY_READ;
    HKEY hKey;
TryAgainWOW64:
    LONG res = RegOpenKeyEx(hkey, keyNameW, 0, access, &hKey);
    if (ERROR_SUCCESS == res) {
        DWORD valLen;
        res = RegQueryValueEx(hKey, valNameW, nullptr, nullptr, nullptr, &valLen);
        if (ERROR_SUCCESS == res) {
            val = AllocArray<WCHAR>(valLen / sizeof(WCHAR) + 1);
            res = RegQueryValueEx(hKey, valNameW, nullptr, nullptr, (LPBYTE)val, &valLen);
            if (ERROR_SUCCESS != res) {
                str::FreePtr(&val);
            }
        }
        RegCloseKey(hKey);
    }
    if (ERROR_FILE_NOT_FOUND == res && HKEY_LOCAL_MACHINE == hkey && KEY_READ == access) {
// try the (non-)64-bit key as well, as HKLM\Software is not shared between 32-bit and
// 64-bit applications per http://msdn.microsoft.com/en-us/library/aa384253(v=vs.85).aspx
#ifdef _WIN64
        access = KEY_READ | KEY_WOW64_32KEY;
#else
        access = KEY_READ | KEY_WOW64_64KEY;
#endif
        goto TryAgainWOW64;
    }
    char* resv = ToUtf8Temp(val);
    str::Free(val);
    return resv;
}

char* LoggedReadRegStrTemp(HKEY hkey, const char* keyName, const char* valName) {
    auto res = ReadRegStrTemp(hkey, keyName, valName);
    logf("ReadRegStrTemp(%s, %s, %s) => '%s'\n", RegKeyNameTemp(hkey), keyName, valName, res);
    return res;
}

char* ReadRegStr2Temp(const char* keyName, const char* valName) {
    char* res = ReadRegStrTemp(HKEY_LOCAL_MACHINE, keyName, valName);
    if (!res) {
        res = ReadRegStrTemp(HKEY_CURRENT_USER, keyName, valName);
    }
    return res;
}

char* LoggedReadRegStr2Temp(const char* keyName, const char* valName) {
    char* res = LoggedReadRegStrTemp(HKEY_LOCAL_MACHINE, keyName, valName);
    if (!res) {
        res = LoggedReadRegStrTemp(HKEY_CURRENT_USER, keyName, valName);
    }
    return res;
}

bool WriteRegStr(HKEY hkey, const char* keyName, const char* valName, const char* value) {
    WCHAR* keyNameW = ToWStrTemp(keyName);
    WCHAR* valNameW = ToWStrTemp(valName);
    WCHAR* valueW = ToWStrTemp(value);

    DWORD cbData = (DWORD)(str::Len(valueW) + 1) * sizeof(WCHAR);
    LSTATUS res = SHSetValueW(hkey, keyNameW, valNameW, REG_SZ, (const void*)valueW, cbData);
    return ERROR_SUCCESS == res;
}

bool LoggedWriteRegStr(HKEY hkey, const char* keyName, const char* valName, const char* value) {
    WCHAR* keyNameW = ToWStrTemp(keyName);
    WCHAR* valNameW = ToWStrTemp(valName);
    WCHAR* valueW = ToWStrTemp(value);

    DWORD cbData = (DWORD)(str::Len(valueW) + 1) * sizeof(WCHAR);
    LSTATUS res = SHSetValueW(hkey, keyNameW, valNameW, REG_SZ, (const void*)valueW, cbData);
    if (res != ERROR_SUCCESS) {
        logf("WriteRegStr(%s, %s, %s, %s) failed with '%d'\n", RegKeyNameTemp(hkey), keyName, valName, value, res);
        LogLastError();
        return false;
    }
    logf("WriteRegStr(%s, %s, %s, %s) ok!\n", RegKeyNameTemp(hkey), keyName, valName, value);
    return true;
}

bool ReadRegDWORD(HKEY hkey, const char* keyName, const char* valName, DWORD& value) {
    WCHAR* keyNameW = ToWStrTemp(keyName);
    WCHAR* valNameW = ToWStrTemp(valName);
    DWORD size = sizeof(DWORD);
    LSTATUS res = SHGetValue(hkey, keyNameW, valNameW, nullptr, &value, &size);
    return ERROR_SUCCESS == res && sizeof(DWORD) == size;
}

bool WriteRegDWORD(HKEY hkey, const char* keyName, const char* valName, DWORD value) {
    WCHAR* keyNameW = ToWStrTemp(keyName);
    WCHAR* valNameW = ToWStrTemp(valName);
    LSTATUS res = SHSetValueW(hkey, keyNameW, valNameW, REG_DWORD, (const void*)&value, sizeof(DWORD));
    return ERROR_SUCCESS == res;
}

bool LoggedWriteRegDWORD(HKEY hkey, const char* keyName, const char* valName, DWORD value) {
    WCHAR* keyNameW = ToWStrTemp(keyName);
    WCHAR* valNameW = ToWStrTemp(valName);
    LSTATUS res = SHSetValueW(hkey, keyNameW, valNameW, REG_DWORD, (const void*)&value, sizeof(DWORD));
    if (res != ERROR_SUCCESS) {
        logf("WriteRegDWORD(%s, %s, %s, %d) failed with '%d'\n", RegKeyNameTemp(hkey), keyName, valName, (int)value,
             res);
        LogLastError();
        return false;
    }
    logf("WriteRegDWORD(%s, %s, %s, %d) => ok'\n", RegKeyNameTemp(hkey), keyName, valName, (int)value);
    return true;
}

bool LoggedWriteRegNone(HKEY hkey, const char* key, const char* valName) {
    WCHAR* keyW = ToWStrTemp(key);
    WCHAR* valNameW = ToWStrTemp(valName);
    LSTATUS res = SHSetValueW(hkey, keyW, valNameW, REG_NONE, nullptr, 0);
    logf("LoggedWriteRegNone(%s, %s, %s) => '%d'\n", RegKeyNameTemp(hkey), key, valName, res);
    return (ERROR_SUCCESS == res);
}

bool CreateRegKey(HKEY hkey, const char* keyName) {
    WCHAR* keyNameW = ToWStrTemp(keyName);
    HKEY hKey;
    LSTATUS res = RegCreateKeyExW(hkey, keyNameW, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr);
    if (res != ERROR_SUCCESS) {
        return false;
    }
    RegCloseKey(hKey);
    return true;
}

const char* RegKeyNameTemp(HKEY key) {
    if (key == HKEY_LOCAL_MACHINE) {
        return "HKEY_LOCAL_MACHINE";
    }
    if (key == HKEY_CURRENT_USER) {
        return "HKEY_CURRENT_USER";
    }
    if (key == HKEY_CLASSES_ROOT) {
        return "HKEY_CLASSES_ROOT";
    }
    return "RegKeyName: unknown key";
}

const char* RegKeyNameWTemp(HKEY key) {
    auto k = RegKeyNameTemp(key);
    return str::Dup(k);
}

static void ResetRegKeyAcl(HKEY hkey, const char* keyName) {
    WCHAR* keyNameW = ToWStrTemp(keyName);
    HKEY hKey;
    LONG res = RegOpenKeyEx(hkey, keyNameW, 0, WRITE_DAC, &hKey);
    if (ERROR_SUCCESS != res) {
        return;
    }
    SECURITY_DESCRIPTOR secdesc;
    InitializeSecurityDescriptor(&secdesc, SECURITY_DESCRIPTOR_REVISION);

#pragma warning(push)
#pragma warning(disable : 6248)
    // "Setting a SECURITY_DESCRIPTOR's DACL to nullptr will result in an unprotected object"
    // https://docs.microsoft.com/en-us/cpp/code-quality/c6248?view=msvc-170
    SetSecurityDescriptorDacl(&secdesc, TRUE, nullptr, TRUE);
#pragma warning(pop)

    RegSetKeySecurity(hKey, DACL_SECURITY_INFORMATION, &secdesc);
    RegCloseKey(hKey);
}

bool DeleteRegKey(HKEY hkey, const char* keyName, bool resetACLFirst) {
    if (resetACLFirst) {
        ResetRegKeyAcl(hkey, keyName);
    }
    WCHAR* keyNameW = ToWStrTemp(keyName);
    LSTATUS res = SHDeleteKeyW(hkey, keyNameW);
    return ERROR_SUCCESS == res || ERROR_FILE_NOT_FOUND == res;
}

bool LoggedDeleteRegKey(HKEY hkey, const char* keyName, bool resetACLFirst) {
    if (resetACLFirst) {
        ResetRegKeyAcl(hkey, keyName);
    }
    WCHAR* keyNameW = ToWStrTemp(keyName);
    LSTATUS res = SHDeleteKeyW(hkey, keyNameW);
    logf("LoggedDeleteRegKey(%s, %s, %d) => %d\n", RegKeyNameWTemp(hkey), keyName, resetACLFirst, res);
    bool ok = (ERROR_SUCCESS == res) || (ERROR_FILE_NOT_FOUND == res);
    if (!ok) {
        LogLastError(res);
    }
    return ok;
}

bool DeleteRegValue(HKEY hkey, const char* keyName, const char* value) {
    WCHAR* keyNameW = ToWStrTemp(keyName);
    WCHAR* valueW = ToWStrTemp(value);

    auto res = SHDeleteValueW(hkey, keyNameW, valueW);
    return res == ERROR_SUCCESS;
}

bool LoggedDeleteRegValue(HKEY hkey, const char* keyName, const char* valName) {
    WCHAR* keyNameW = ToWStrTemp(keyName);
    WCHAR* valNameW = ToWStrTemp(valName);

    auto res = SHDeleteValueW(hkey, keyNameW, valNameW);
    bool ok = (ERROR_SUCCESS == res) || (ERROR_FILE_NOT_FOUND == res);
    logf("LoggedDeleteRegValue(%s, %s, %s) => %d\n", RegKeyNameWTemp(hkey), keyName, valName, res);
    if (!ok) {
        LogLastError(res);
    }
    return ok;
}

HRESULT CLSIDFromString(const char* lpsz, LPCLSID pclsid) {
    TempWStr ws = ToWStrTemp(lpsz);
    return CLSIDFromString(ws, pclsid);
}

TempStr GetSpecialFolderTemp(int csidl, bool createIfMissing) {
    if (createIfMissing) {
        csidl = csidl | CSIDL_FLAG_CREATE;
    }
    WCHAR path[MAX_PATH]{};
    HRESULT res = SHGetFolderPathW(nullptr, csidl, nullptr, 0, path);
    if (S_OK != res) {
        return nullptr;
    }
    return ToUtf8Temp(path);
}

// temp directory
TempStr GetTempDirTemp() {
    WCHAR dir[MAX_PATH] = {};
#if 0 // TODO: only available in 20348, not yet present in SDK
    DWORD cch = 0;
    if (DynGetTempPath2W) {
        cch = DynGetTempPath2W(dimof(dir), dir);
    }
    if (cch == 0) {
        cch = GetTempPathW(dimof(dir), dir);
    }
#else
    DWORD cch = GetTempPathW(dimof(dir), dir);
#endif
    if (cch == 0) {
        return {};
    }
    // TODO: should handle this
    ReportIf(cch >= dimof(dir));
    return ToUtf8Temp(dir, cch);
}

void DisableDataExecution() {
    // first try the documented SetProcessDEPPolicy
    if (DynSetProcessDEPPolicy) {
        DynSetProcessDEPPolicy(PROCESS_DEP_ENABLE);
        return;
    }

    // now try undocumented NtSetInformationProcess
    if (DynNtSetInformationProcess) {
        DWORD depMode = MEM_EXECUTE_OPTION_DISABLE | MEM_EXECUTE_OPTION_DISABLE_ATL;
        HANDLE p = GetCurrentProcess();
        DynNtSetInformationProcess(p, PROCESS_EXECUTE_FLAGS, &depMode, sizeof(depMode));
    }
}

enum class ConsoleRedirectStatus {
    NotRedirected,
    RedirectedToExistingConsole,
    RedirectedToAllocatedConsole,
};

static ConsoleRedirectStatus gConsoleRedirectStatus{ConsoleRedirectStatus::NotRedirected};

// https://www.tillett.info/2013/05/13/how-to-create-a-windows-program-that-works-as-both-as-a-gui-and-console-application/
// TODO: see if https://github.com/apenwarr/fixconsole/blob/master/fixconsole_windows.go would improve things
static void redirectIOToConsole() {
    FILE* con{nullptr};
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h != INVALID_HANDLE_VALUE) {
        freopen_s(&con, "CONOUT$", "w", stdout);
        // make them unbuffered
        setvbuf(stdout, nullptr, _IONBF, 0);
    }
    h = GetStdHandle(STD_ERROR_HANDLE);
    if (h != INVALID_HANDLE_VALUE) {
        freopen_s(&con, "CONOUT$", "w", stderr);
        setvbuf(stderr, nullptr, _IONBF, 0);
    }
#if 0 // probably don't need stdin
    freopen_s(&con, "CONIN$", "r", stdin);
    setvbuf(stdin, nullptr, _IONBF, 0);
#endif
}

bool RedirectIOToExistingConsole() {
    if (gConsoleRedirectStatus != ConsoleRedirectStatus::NotRedirected) {
        return true;
    }
    BOOL ok = AttachConsole(ATTACH_PARENT_PROCESS);
    if (!ok) {
        return false;
    }
    gConsoleRedirectStatus = ConsoleRedirectStatus::RedirectedToExistingConsole;
    redirectIOToConsole();
    return true;
}
// returns true if had to allocate new console (i.e. show console window)
// false if redirected to existing console, which means it was launched from a shell
// TODO: also detect redirected i/o as described in
// https://github.com/apenwarr/fixconsole/blob/master/fixconsole_windows.go
bool RedirectIOToConsole() {
    if (gConsoleRedirectStatus != ConsoleRedirectStatus::NotRedirected) {
        return gConsoleRedirectStatus == ConsoleRedirectStatus::RedirectedToAllocatedConsole;
    }

    // first we try to attach to the console of the parent process
    // which could be a cmd shell. If that succeeds, we'll print to
    // shell's console like non-gui program
    // if that fails, assume we were not launched from a shell and
    // will allocate a console of our own
    // TODO: this is not perfect because after Sumatra finishes,
    // the cursor is not at end of text. Could be unsolvable
    gConsoleRedirectStatus = ConsoleRedirectStatus::RedirectedToExistingConsole;
    BOOL ok = AttachConsole(ATTACH_PARENT_PROCESS);
    if (!ok) {
        AllocConsole();
        gConsoleRedirectStatus = ConsoleRedirectStatus::RedirectedToAllocatedConsole;
        // make buffer big enough to allow scrolling
        CONSOLE_SCREEN_BUFFER_INFO coninfo;
        GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &coninfo);
        coninfo.dwSize.Y = 500;
        SetConsoleScreenBufferSize(GetStdHandle(STD_OUTPUT_HANDLE), coninfo.dwSize);
    }
    redirectIOToConsole();
    return gConsoleRedirectStatus == ConsoleRedirectStatus::RedirectedToAllocatedConsole;
}

static void SendEnterKeyToConsole() {
    INPUT ip;
    // Set up a generic keyboard event.
    ip.type = INPUT_KEYBOARD;
    ip.ki.wScan = 0; // hardware scan code for key
    ip.ki.time = 0;
    ip.ki.dwExtraInfo = 0;

    // Send the "Enter" key
    ip.ki.wVk = 0x0D;  // virtual-key code for the "Enter" key
    ip.ki.dwFlags = 0; // 0 for key press
    SendInput(1, &ip, sizeof(INPUT));

    // Release the "Enter" key
    ip.ki.dwFlags = KEYEVENTF_KEYUP; // KEYEVENTF_KEYUP for key release
    SendInput(1, &ip, sizeof(INPUT));
}

void HandleRedirectedConsoleOnShutdown() {
    switch (gConsoleRedirectStatus) {
        case ConsoleRedirectStatus::NotRedirected:
            return;
        case ConsoleRedirectStatus::RedirectedToAllocatedConsole:
            // wait for user to press any key to close the console window
            system("pause");
            break;
        case ConsoleRedirectStatus::RedirectedToExistingConsole:
            // simulate releasing console. the cursor still doesn't show up
            // at the end of output, but it's better than nothing
            SendEnterKeyToConsole();
            break;
    }
}

WCHAR* GetSelfExePathW() {
    WCHAR buf[MAX_PATH + 2]{};
    DWORD nChars = dimof(buf) - 1;
    auto h = GetInstance();
    // TODO: GetModuleFileNameW() truncates if too big but doesn't return the needed size
    GetModuleFileNameW(h, buf, nChars);
    return str::Dup(buf);
}

// Return the full exe path of my own executable
TempStr GetSelfExePathTemp() {
    WCHAR buf[MAX_PATH + 2]{};
    DWORD nChars = dimof(buf) - 1;
    auto h = GetInstance();
    // TODO: GetModuleFileNameW() truncates if too big but doesn't return the needed size
    GetModuleFileNameW(h, buf, nChars);
    return ToUtf8Temp(buf);
}

// Return directory where our executable is located
TempStr GetSelfExeDirTemp() {
    TempStr path = GetSelfExePathTemp();
    return path::GetDirTemp(path);
}

void ChangeCurrDirToDocuments() {
    TempStr dir = GetSpecialFolderTemp(CSIDL_MYDOCUMENTS);
    WCHAR* dirW = ToWStrTemp(dir);
    SetCurrentDirectoryW(dirW);
}

static ULARGE_INTEGER FileTimeToLargeInteger(const FILETIME& ft) {
    ULARGE_INTEGER res;
    res.LowPart = ft.dwLowDateTime;
    res.HighPart = ft.dwHighDateTime;
    return res;
}

/* Return <ft1> - <ft2> in seconds */
int FileTimeDiffInSecs(const FILETIME& ft1, const FILETIME& ft2) {
    ULARGE_INTEGER t1 = FileTimeToLargeInteger(ft1);
    ULARGE_INTEGER t2 = FileTimeToLargeInteger(ft2);
    // diff is in 100 nanoseconds
    LONGLONG diff = t1.QuadPart - t2.QuadPart;
    diff = diff / (LONGLONG)10000000L;
    return (int)diff;
}

char* ResolveLnkTemp(const char* path) {
    WCHAR* pathW = ToWStr(path);
    ScopedMem<OLECHAR> olePath(pathW);
    if (!olePath) {
        return nullptr;
    }

    ScopedComPtr<IShellLink> lnk;
    if (!lnk.Create(CLSID_ShellLink)) {
        return nullptr;
    }

    ScopedComQIPtr<IPersistFile> file(lnk);
    if (!file) {
        return nullptr;
    }

    HRESULT hRes = file->Load(olePath, STGM_READ);
    if (FAILED(hRes)) {
        return nullptr;
    }

    hRes = lnk->Resolve(nullptr, SLR_UPDATE);
    if (FAILED(hRes)) {
        return nullptr;
    }

    WCHAR newPath[MAX_PATH]{};
    hRes = lnk->GetPath(newPath, MAX_PATH, nullptr, 0);
    if (FAILED(hRes)) {
        return nullptr;
    }

    return ToUtf8Temp(newPath);
}

bool CreateShortcut(const char* shortcutPath, const char* exePath, const char* args, const char* description,
                    int iconIndex) {
    TempWStr ws;
    ScopedCom com;

    ScopedComPtr<IShellLink> lnk;
    if (!lnk.Create(CLSID_ShellLink)) {
        return false;
    }

    ScopedComQIPtr<IPersistFile> file(lnk);
    if (!file) {
        return false;
    }

    ws = ToWStrTemp(exePath);
    HRESULT hr = lnk->SetPath(ws);
    if (FAILED(hr)) {
        return false;
    }

    lnk->SetWorkingDirectory(path::GetDirTemp(ws));
    // lnk->SetShowCmd(SW_SHOWNORMAL);
    // lnk->SetHotkey(0);
    lnk->SetIconLocation(ws, iconIndex);
    if (args) {
        ws = ToWStrTemp(args);
        lnk->SetArguments(ws);
    }
    if (description) {
        ws = ToWStrTemp(description);
        lnk->SetDescription(ws);
    }

    ws = ToWStrTemp(shortcutPath);
    hr = file->Save(ws, TRUE);
    return SUCCEEDED(hr);
}

/* adapted from http://blogs.msdn.com/oldnewthing/archive/2004/09/20/231739.aspx */
IDataObject* GetDataObjectForFile(const char* filePath, HWND hwnd) {
    ScopedComPtr<IShellFolder> pDesktopFolder;
    HRESULT hr = SHGetDesktopFolder(&pDesktopFolder);
    if (FAILED(hr)) {
        return nullptr;
    }

    WCHAR* lpWPath = ToWStrTemp(filePath);
    LPITEMIDLIST pidl;
    hr = pDesktopFolder->ParseDisplayName(nullptr, nullptr, lpWPath, nullptr, &pidl, nullptr);
    if (FAILED(hr)) {
        return nullptr;
    }
    ScopedComPtr<IShellFolder> pShellFolder;
    LPCITEMIDLIST pidlChild;
    hr = SHBindToParent(pidl, IID_IShellFolder, (void**)&pShellFolder, &pidlChild);
    CoTaskMemFree(pidl);
    if (FAILED(hr)) {
        return nullptr;
    }
    IDataObject* pDataObject = nullptr;
    hr = pShellFolder->GetUIObjectOf(hwnd, 1, &pidlChild, IID_IDataObject, nullptr, (void**)&pDataObject);
    if (FAILED(hr)) {
        return nullptr;
    }
    return pDataObject;
}

bool IsKeyPressed(int key) {
    SHORT state = GetKeyState(key);
    SHORT isDown = state & 0x8000;
    return isDown != 0;
}

bool IsShiftPressed() {
    return IsKeyPressed(VK_SHIFT);
}

bool IsAltPressed() {
    return IsKeyPressed(VK_MENU);
}

bool IsCtrlPressed() {
    return IsKeyPressed(VK_CONTROL);
}

#if 0
// The result value contains major and minor version in the high resp. the low WORD
DWORD GetFileVersion(const WCHAR* path) {
    DWORD fileVersion = 0;
    DWORD size = GetFileVersionInfoSize(path, nullptr);
    ScopedMem<void> versionInfo(malloc(size));

    if (versionInfo && GetFileVersionInfo(path, 0, size, versionInfo)) {
        VS_FIXEDFILEINFO* fileInfo;
        uint len;
        if (VerQueryValue(versionInfo, L"\\", (LPVOID*)&fileInfo, &len)) {
            fileVersion = fileInfo->dwFileVersionMS;
        }
    }

    return fileVersion;
}
#endif

bool LaunchFileShell(const char* path, const char* params, const char* verb, bool hidden) {
    if (str::IsEmpty(path)) {
        return false;
    }

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = ToWStrTemp(verb);
    sei.lpFile = ToWStrTemp(path);
    sei.lpParameters = ToWStrTemp(params);
    sei.nShow = hidden ? SW_HIDE : SW_SHOWNORMAL;
    BOOL ok = ShellExecuteExW(&sei);
    if (!ok) {
        DWORD err = GetLastError();
        logf("LaunchFile: ShellExecuteExW path: '%s' params: '%s' verb: '%s'\n", path, params, verb);
        LogLastError(err);
        return false;
    }
    logf("LaunchFileShell: launched '%s'\n", path);
    return true;
}

bool LaunchBrowser(const char* url) {
    return LaunchFileShell(url, nullptr, "open");
}

static BrowserChatUiTaskRunner gBrowserChatUiTaskRunner = nullptr;

void SetBrowserChatUiTaskRunner(BrowserChatUiTaskRunner runner) {
    gBrowserChatUiTaskRunner = runner;
}

void RunBrowserChatUiTask(BrowserChatUiTaskFn fn, void* ctx) {
    if (gBrowserChatUiTaskRunner) {
        gBrowserChatUiTaskRunner(fn, ctx);
        return;
    }
    fn(ctx);
}

constexpr int kBrowserReuseMax = 8;

static char* gBrowserReuseKeys[kBrowserReuseMax];
static HWND gBrowserReuseHwnds[kBrowserReuseMax];

static bool IsBrowserTopLevelWindow(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd)) {
        return false;
    }
    WCHAR cls[64]{};
    if (!GetClassNameW(hwnd, cls, dimof(cls))) {
        return false;
    }
    return str::Eq(cls, L"Chrome_WidgetWin_1") || str::Eq(cls, L"MozillaWindowClass");
}

static TempStr BrowserReuseKeyFromUrlTemp(const char* url) {
    if (!url) {
        return nullptr;
    }
    const char* end = url + str::Len(url);
    const char* q = str::FindChar(url, '?');
    const char* h = str::FindChar(url, '#');
    if (q && q < end) {
        end = q;
    } else if (h && h < end) {
        end = h;
    }
    return str::DupTemp(url, end - url);
}

static TempStr HostFromUrlTemp(const char* url) {
    const char* start = str::Find(url, "://");
    start = start ? start + 3 : url;
    const char* end = start;
    while (*end && *end != '/' && *end != '?' && *end != '#') {
        end++;
    }
    TempStr host = str::DupTemp(start, end - start);
    if (str::StartsWith(host, "www.")) {
        return host + 4;
    }
    return host;
}

static HWND FindStoredBrowserHwnd(const char* key) {
    if (!key) {
        return nullptr;
    }
    for (int i = 0; i < kBrowserReuseMax; i++) {
        if (gBrowserReuseKeys[i] && str::Eq(gBrowserReuseKeys[i], key) &&
            IsBrowserTopLevelWindow(gBrowserReuseHwnds[i])) {
            return gBrowserReuseHwnds[i];
        }
    }
    return nullptr;
}

static bool BrowserWindowTitleMatchesHost(HWND hwnd, const char* host) {
    if (!hwnd || !host) {
        return false;
    }
    WCHAR title[512]{};
    GetWindowTextW(hwnd, title, dimof(title));
    return str::FindI(ToUtf8Temp(title), host) != nullptr;
}

static bool BrowserWindowMatchesService(HWND hwnd, const char* reuseKey, const char* host) {
    if (BrowserWindowTitleMatchesHost(hwnd, host)) {
        return true;
    }
    WCHAR title[512]{};
    GetWindowTextW(hwnd, title, dimof(title));
    TempStr titleA = ToUtf8Temp(title);
    if (str::Find(reuseKey, "doubao.com")) {
        return str::Find(titleA, "豆包") != nullptr || str::FindI(titleA, "doubao") != nullptr;
    }
    if (str::Find(reuseKey, "deepseek.com")) {
        return str::FindI(titleA, "deepseek") != nullptr;
    }
    if (str::Find(reuseKey, "chatgpt.com") || str::Find(reuseKey, "openai.com")) {
        return str::FindI(titleA, "chatgpt") != nullptr || str::FindI(titleA, "openai") != nullptr;
    }
    return false;
}

struct FindBrowserByServiceCtx {
    const char* reuseKey = nullptr;
    const char* host = nullptr;
    HWND hwnd = nullptr;
};

static BOOL CALLBACK FindBrowserByServiceEnumProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = (FindBrowserByServiceCtx*)lParam;
    if (!IsBrowserTopLevelWindow(hwnd)) {
        return TRUE;
    }
    if (BrowserWindowMatchesService(hwnd, ctx->reuseKey, ctx->host)) {
        ctx->hwnd = hwnd;
        return FALSE;
    }
    return TRUE;
}

static HWND FindBrowserWindowForService(const char* reuseKey, const char* host) {
    FindBrowserByServiceCtx ctx{reuseKey, host, nullptr};
    EnumWindows(FindBrowserByServiceEnumProc, (LPARAM)&ctx);
    return ctx.hwnd;
}

static void StoreBrowserReuseHwnd(const char* key, HWND hwnd) {
    if (!key || !IsBrowserTopLevelWindow(hwnd)) {
        return;
    }
    int freeSlot = -1;
    for (int i = 0; i < kBrowserReuseMax; i++) {
        if (gBrowserReuseKeys[i] && str::Eq(gBrowserReuseKeys[i], key)) {
            gBrowserReuseHwnds[i] = hwnd;
            return;
        }
        if (!gBrowserReuseKeys[i] && freeSlot < 0) {
            freeSlot = i;
        }
    }
    if (freeSlot < 0) {
        freeSlot = 0;
        str::FreePtr(&gBrowserReuseKeys[freeSlot]);
    }
    gBrowserReuseKeys[freeSlot] = str::Dup(key);
    gBrowserReuseHwnds[freeSlot] = hwnd;
}

static void SendKey(UINT vk, bool down) {
    INPUT ip{};
    ip.type = INPUT_KEYBOARD;
    ip.ki.wVk = (WORD)vk;
    ip.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    SendInput(1, &ip, sizeof(INPUT));
}

static void SendCtrlKey(UINT vk) {
    SendKey(VK_LCONTROL, true);
    Sleep(30);
    SendKey(vk, true);
    Sleep(30);
    SendKey(vk, false);
    Sleep(30);
    SendKey(VK_LCONTROL, false);
}

static void SendPasteKeystrokes() {
    SendCtrlKey('V');
}

static void SendSubmitKeystrokes() {
    INPUT inputs[2]{};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_RETURN;
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = VK_RETURN;
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, sizeof(INPUT));
}

static void DismissBrowserChromeFocusBeforePaste() {
    SendKey(VK_ESCAPE, true);
    SendKey(VK_ESCAPE, false);
    Sleep(80);
}

static void SwitchToThisWindow(HWND hwnd) {
    using Fn = void(WINAPI*)(HWND, BOOL);
    static Fn fn = (Fn)GetProcAddress(GetModuleHandleW(L"user32"), "SwitchToThisWindow");
    if (fn) {
        fn(hwnd, TRUE);
    }
}

static void FocusBrowserWindowForSubmit(HWND hwnd) {
    if (!hwnd) {
        return;
    }
    DWORD pid = 0;
    DWORD browserTid = GetWindowThreadProcessId(hwnd, &pid);
    if (pid) {
        AllowSetForegroundWindow(pid);
    }
    if (IsIconic(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
    }
    DWORD ourTid = GetCurrentThreadId();
    bool attached = browserTid && browserTid != ourTid && AttachThreadInput(ourTid, browserTid, TRUE) != 0;
    SwitchToThisWindow(hwnd);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    if (attached) {
        AttachThreadInput(ourTid, browserTid, FALSE);
    }
}

static TempStr GetClipboardTextTemp() {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        return nullptr;
    }
    if (!OpenClipboard(nullptr)) {
        return nullptr;
    }
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (!h) {
        CloseClipboard();
        return nullptr;
    }
    WCHAR* w = (WCHAR*)GlobalLock(h);
    TempStr res = ToUtf8Temp(w);
    GlobalUnlock(h);
    CloseClipboard();
    return res;
}

static bool NavigateBrowserWindowToUrl(HWND hwnd, const char* url) {
    if (!hwnd || !url) {
        return false;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid) {
        AllowSetForegroundWindow(pid);
    }

    if (IsIconic(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
    }
    SetForegroundWindow(hwnd);
    Sleep(80);

    TempStr prevClipboard = GetClipboardTextTemp();
    bool copied = CopyTextToClipboard(url);
    if (!copied) {
        return false;
    }

    SendCtrlKey('L');
    Sleep(50);
    SendCtrlKey('V');
    Sleep(50);
    SendKey(VK_RETURN, true);
    SendKey(VK_RETURN, false);

    if (prevClipboard) {
        CopyTextToClipboard(prevClipboard);
    }
    return true;
}

static bool FocusBrowserWindow(HWND hwnd) {
    if (!hwnd) {
        return false;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid) {
        AllowSetForegroundWindow(pid);
    }

    if (IsIconic(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
    }
    SetForegroundWindow(hwnd);
    return true;
}

static void SendMouseClickScreen(int x, int y) {
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    if (screenW <= 1 || screenH <= 1) {
        return;
    }

    INPUT inputs[3]{};
    inputs[0].type = INPUT_MOUSE;
    inputs[0].mi.dx = (LONG)((x * 65535.0) / (screenW - 1));
    inputs[0].mi.dy = (LONG)((y * 65535.0) / (screenH - 1));
    inputs[0].mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_MOVE;
    inputs[1].type = INPUT_MOUSE;
    inputs[1].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    inputs[2].type = INPUT_MOUSE;
    inputs[2].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(3, inputs, sizeof(INPUT));
}

static int BrowserMainPaneSidebarDx(HWND hwnd, int clientW) {
    int sidebar = DpiScale(hwnd, 260);
    int minSidebar = DpiScale(hwnd, 200);
    if (sidebar < minSidebar) {
        sidebar = minSidebar;
    }
    int sidebarPercent = clientW * 18 / 100;
    if (sidebar < sidebarPercent) {
        sidebar = sidebarPercent;
    }
    if (sidebar > clientW / 2) {
        sidebar = clientW / 2;
    }
    return sidebar;
}

static bool BrowserClientScreenRect(HWND hwnd, POINT* topLeft, int* w, int* h) {
    RECT cr;
    if (!GetClientRect(hwnd, &cr)) {
        return false;
    }
    *topLeft = {cr.left, cr.top};
    POINT bottomRight = {cr.right, cr.bottom};
    ClientToScreen(hwnd, topLeft);
    ClientToScreen(hwnd, &bottomRight);
    *w = bottomRight.x - topLeft->x;
    *h = bottomRight.y - topLeft->y;
    return *w > 0 && *h > 0;
}

static void ClickBrowserMainPaneAt(HWND hwnd, int yPercent, const char* logTag, bool doubleClick) {
    POINT topLeft;
    int w = 0;
    int h = 0;
    if (!BrowserClientScreenRect(hwnd, &topLeft, &w, &h)) {
        return;
    }
    int sidebar = BrowserMainPaneSidebarDx(hwnd, w);
    int mainW = w - sidebar;
    if (mainW <= 0) {
        return;
    }
    int x = topLeft.x + sidebar + mainW / 2;
    int y = topLeft.y + h * yPercent / 100;
    logf("ClickBrowserMainPaneAt(%s): client %dx%d sidebar %d click (%d,%d)\n", logTag, w, h, sidebar, x, y);
    SendMouseClickScreen(x, y);
    if (doubleClick) {
        Sleep(80);
        SendMouseClickScreen(x, y);
    }
}

static void ClickBrowserBottomMainPaneInput(HWND hwnd, const char* logTag) {
    POINT topLeft;
    int w = 0;
    int h = 0;
    if (!BrowserClientScreenRect(hwnd, &topLeft, &w, &h)) {
        return;
    }
    int sidebar = BrowserMainPaneSidebarDx(hwnd, w);
    int mainW = w - sidebar;
    if (mainW <= 0) {
        return;
    }
    int x = topLeft.x + sidebar + mainW / 2;
    int y = topLeft.y + h - DpiScale(hwnd, 90);
    logf("ClickBrowserBottomMainPaneInput(%s): client %dx%d sidebar %d click (%d,%d)\n", logTag, w, h, sidebar, x, y);
    SendMouseClickScreen(x, y);
    Sleep(80);
    SendMouseClickScreen(x, y);
}

static bool IsChatGptUrl(const char* url) {
    return url && (str::Find(url, "chatgpt.com") || str::Find(url, "openai.com"));
}

static bool IsDeepSeekUrl(const char* url) {
    return url && str::Find(url, "deepseek.com");
}

static bool IsDoubaoUrl(const char* url) {
    return url && str::Find(url, "doubao.com");
}

// DeepSeek empty chat centers the input; Doubao (including cold start) uses the bottom bar.
static void ClickBrowserChatInputTarget(HWND hwnd, bool useCenteredInput, const char* url) {
    if (useCenteredInput) {
        if (IsChatGptUrl(url)) {
            ClickBrowserMainPaneAt(hwnd, 51, "ChatGPT", true);
        } else if (IsDeepSeekUrl(url)) {
            ClickBrowserMainPaneAt(hwnd, 52, "DeepSeek", true);
        } else {
            ClickBrowserMainPaneAt(hwnd, 54, "centered", true);
        }
    } else {
        const char* tag = "bottom";
        if (IsDoubaoUrl(url)) {
            tag = "Doubao";
        } else if (IsDeepSeekUrl(url)) {
            tag = "DeepSeek";
        } else if (IsChatGptUrl(url)) {
            tag = "ChatGPT";
        }
        ClickBrowserBottomMainPaneInput(hwnd, tag);
    }
}

// ChatGPT home/new-chat shows a centered "Ask anything" box; ongoing chats use the bottom bar.
static bool BrowserTitleLooksLikeChatGptHome(const char* titleA) {
    if (!titleA || !*titleA) {
        return true;
    }
    if (str::EqI(titleA, "ChatGPT")) {
        return true;
    }
    if (str::StartsWithI(titleA, "ChatGPT and ")) {
        return true;
    }
    if (str::StartsWithI(titleA, "ChatGPT - ")) {
        const char* suffix = titleA + 10;
        if (str::FindI(suffix, "Microsoft Edge") || str::FindI(suffix, "Google Chrome") ||
            str::FindI(suffix, "Brave") || str::FindI(suffix, "Firefox") || str::EqI(suffix, "Personal")) {
            return true;
        }
    }
    if (str::EndsWithI(titleA, " - ChatGPT")) {
        return false;
    }
    if (str::FindI(titleA, "ChatGPT")) {
        return false;
    }
    return false;
}

static bool BrowserWindowOnChatGptHomePage(HWND hwnd) {
    if (!hwnd) {
        return false;
    }
    WCHAR titleW[512]{};
    GetWindowTextW(hwnd, titleW, dimof(titleW));
    return BrowserTitleLooksLikeChatGptHome(ToUtf8Temp(titleW));
}

static bool ShouldUseCenteredChatInput(const char* url, HWND hwnd, bool waitForPageReady) {
    if (str::Find(url, "deepseek.com")) {
        return waitForPageReady;
    }
    if (!IsChatGptUrl(url)) {
        return false;
    }
    if (waitForPageReady) {
        return true;
    }
    if (!hwnd) {
        return true;
    }
    return BrowserWindowOnChatGptHomePage(hwnd);
}

static void SubmitBrowserChatInput(HWND browserHwnd) {
    FocusBrowserWindowForSubmit(browserHwnd);
    Sleep(80);
    SendSubmitKeystrokes();
}

struct AiChatPasteUiCtx {
    HWND browserHwnd;
    bool useCenteredInput;
    bool dismissChromeFocus;
    bool submit;
    bool inputReady;
    char* url;
};

static void ExecuteBrowserChatPasteSubmit(HWND browserHwnd, bool useCenteredInput, bool dismissChromeFocus, bool submit,
                                          const char* url, bool inputReady) {
    if (!browserHwnd) {
        return;
    }
    FocusBrowserWindowForSubmit(browserHwnd);
    if (dismissChromeFocus) {
        DismissBrowserChromeFocusBeforePaste();
    }
    ClickBrowserChatInputTarget(browserHwnd, useCenteredInput, url);
    if (inputReady) {
        Sleep(IsChatGptUrl(url) ? 200 : 120);
    } else {
        Sleep(IsChatGptUrl(url) ? 700 : 250);
    }
    FocusBrowserWindowForSubmit(browserHwnd);
    SendPasteKeystrokes();
    if (submit) {
        Sleep(IsChatGptUrl(url) ? 800 : 400);
        SubmitBrowserChatInput(browserHwnd);
    }
}

static void AiChatPasteSubmitUiTask(void* param) {
    auto* ctx = (AiChatPasteUiCtx*)param;
    if (!ctx) {
        return;
    }
    ExecuteBrowserChatPasteSubmit(ctx->browserHwnd, ctx->useCenteredInput, ctx->dismissChromeFocus, ctx->submit,
                                  ctx->url, ctx->inputReady);
    str::Free(ctx->url);
    free(ctx);
}

static void RunAiChatPasteSubmitOnUiThread(HWND browserHwnd, bool useCenteredInput, bool dismissChromeFocus,
                                           bool submit, const char* url, bool inputReady) {
    auto* ctx = (AiChatPasteUiCtx*)calloc(1, sizeof(AiChatPasteUiCtx));
    if (!ctx) {
        return;
    }
    ctx->browserHwnd = browserHwnd;
    ctx->dismissChromeFocus = dismissChromeFocus;
    ctx->useCenteredInput = useCenteredInput;
    ctx->submit = submit;
    ctx->inputReady = inputReady;
    ctx->url = str::Dup(url);
    RunBrowserChatUiTask(AiChatPasteSubmitUiTask, ctx);
}

struct AiChatPasteWaitCtx : AiChatPasteUiCtx {
    HANDLE done = nullptr;
};

static void AiChatPasteWaitUiTask(void* param) {
    auto* ctx = (AiChatPasteWaitCtx*)param;
    ExecuteBrowserChatPasteSubmit(ctx->browserHwnd, ctx->useCenteredInput, ctx->dismissChromeFocus, ctx->submit,
                                  ctx->url, ctx->inputReady);
    SetEvent(ctx->done);
}

static bool RunAiChatPasteSubmitAndWait(HWND browserHwnd, bool useCenteredInput, const char* url, DWORD timeoutMs) {
    auto* ctx = (AiChatPasteWaitCtx*)calloc(1, sizeof(AiChatPasteWaitCtx));
    if (!ctx) return false;
    ctx->browserHwnd = browserHwnd;
    ctx->useCenteredInput = useCenteredInput;
    ctx->url = str::Dup(url);
    ctx->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ctx->done || !ctx->url) {
        if (ctx->done) CloseHandle(ctx->done);
        str::Free(ctx->url);
        free(ctx);
        return false;
    }
    RunBrowserChatUiTask(AiChatPasteWaitUiTask, ctx);
    bool completed = WaitForSingleObject(ctx->done, timeoutMs) == WAIT_OBJECT_0;
    logf("AI TOC: refocus composer hwnd=%p foreground=%p completed=%d\n", browserHwnd, GetForegroundWindow(),
         completed);
    CloseHandle(ctx->done);
    str::Free(ctx->url);
    free(ctx);
    return completed;
}

bool PasteClipboardToBrowserChatInput(HWND browserHwnd, int delayBeforePasteMs) {
    if (!browserHwnd) {
        return false;
    }
    if (delayBeforePasteMs > 0) {
        Sleep((DWORD)delayBeforePasteMs);
    }
    RunAiChatPasteSubmitOnUiThread(browserHwnd, false, false, false, nullptr, true);
    return true;
}

bool PasteAndSubmitBrowserChatInput(HWND browserHwnd, int delayBeforePasteMs) {
    if (!browserHwnd) {
        return false;
    }
    if (delayBeforePasteMs > 0) {
        Sleep((DWORD)delayBeforePasteMs);
    }
    RunAiChatPasteSubmitOnUiThread(browserHwnd, false, false, true, nullptr, true);
    return true;
}

static bool BrowserTitleLooksLoading(const char* titleA) {
    if (!titleA || !*titleA) {
        return true;
    }
    if (str::FindI(titleA, "loading")) {
        return true;
    }
    if (str::Find(titleA, "加载")) {
        return true;
    }
    return false;
}

static bool BrowserTitleLooksLikeInactiveChat(const char* titleA) {
    if (!titleA || !*titleA) {
        return true;
    }
    if (str::FindI(titleA, "new tab")) {
        return true;
    }
    if (str::Find(titleA, "新建标签") || str::Find(titleA, "新标签页")) {
        return true;
    }
    if (str::EqI(titleA, "Microsoft Edge") || str::EqI(titleA, "Google Chrome")) {
        return true;
    }
    return false;
}

// Active tab is another site in a browser window we previously used for ChatGPT.
static bool BrowserTitleLooksLikeForeignBrowserTab(const char* titleA) {
    if (!titleA || !*titleA) {
        return false;
    }
    if (BrowserTitleLooksLikeInactiveChat(titleA)) {
        return true;
    }
    // Edge/Chrome append " - Profile - Browser" to normal site tabs, not to ChatGPT chats.
    if ((str::FindI(titleA, "Microsoft Edge") || str::FindI(titleA, "Google Chrome") ||
         str::FindI(titleA, "Mozilla Firefox") || str::FindI(titleA, "Brave")) &&
        !str::FindI(titleA, "ChatGPT") && !str::FindI(titleA, "OpenAI")) {
        return true;
    }
    static const char* siteMarkers[] = {
        "MSN",           "msn.com", "ifeng.com", "ifeng",     "凤凰",     "Sina",    "新浪",       "Baidu", "百度",
        "Google Search", "YouTube", "Wikipedia", "BBC",       "CNN",      "Reuters", "Fox News",   "Yahoo", "Reddit",
        "Twitter",       "X.com",   "Facebook",  "Instagram", "LinkedIn", "Bing",    "DuckDuckGo", nullptr,
    };
    for (int i = 0; siteMarkers[i]; i++) {
        if (str::FindI(titleA, siteMarkers[i])) {
            return true;
        }
    }
    if (str::FindI(titleA, ".com") || str::FindI(titleA, ".net") || str::FindI(titleA, ".cn")) {
        return true;
    }
    // News headlines are usually much longer than ChatGPT conversation titles.
    if (str::Len(titleA) > 72) {
        return true;
    }
    return false;
}

static bool BrowserWindowOnChatGptPage(HWND hwnd, const char* reuseKey, const char* host, const char* titleA) {
    if (!hwnd || BrowserTitleLooksLikeInactiveChat(titleA) || BrowserTitleLooksLoading(titleA)) {
        return false;
    }
    if (BrowserWindowMatchesService(hwnd, reuseKey, host)) {
        return true;
    }
    // Ongoing chats often use the conversation title only (no "ChatGPT" in the window title).
    if (FindStoredBrowserHwnd(reuseKey) != hwnd) {
        return false;
    }
    return !BrowserTitleLooksLikeForeignBrowserTab(titleA);
}

static bool BrowserWindowReadyForChat(const char* url, HWND hwnd, const char* reuseKey, const char* host,
                                      const char* titleA) {
    if (!IsBrowserTopLevelWindow(hwnd)) {
        return false;
    }
    if (IsChatGptUrl(url)) {
        return BrowserWindowOnChatGptPage(hwnd, reuseKey, host, titleA);
    }
    if (!BrowserWindowMatchesService(hwnd, reuseKey, host)) {
        return false;
    }
    return !BrowserTitleLooksLoading(titleA) && !BrowserTitleLooksLikeInactiveChat(titleA);
}

static int BrowserChatReadySettleMs(const char* url, const char* reuseKey) {
    if (reuseKey && str::Find(reuseKey, "doubao.com")) {
        return 600;
    }
    if (reuseKey && str::Find(reuseKey, "deepseek.com")) {
        return 400;
    }
    if (IsChatGptUrl(url)) {
        return 400;
    }
    return 0;
}

static bool WaitForBrowserChatReady(HWND hwnd, const char* url, const char* reuseKey, const char* host, int timeoutMs) {
    if (!hwnd) {
        return false;
    }

    int elapsed = 0;
    const int interval = 150;
    int stableCount = 0;
    AutoFreeStr lastTitle;

    while (elapsed < timeoutMs) {
        if (!IsBrowserTopLevelWindow(hwnd)) {
            stableCount = 0;
            lastTitle.Set(nullptr);
            Sleep(interval);
            elapsed += interval;
            continue;
        }

        WCHAR titleW[512]{};
        GetWindowTextW(hwnd, titleW, dimof(titleW));
        TempStr titleA = ToUtf8Temp(titleW);
        if (!BrowserWindowReadyForChat(url, hwnd, reuseKey, host, titleA)) {
            stableCount = 0;
            lastTitle.Set(nullptr);
            Sleep(interval);
            elapsed += interval;
            continue;
        }

        if (lastTitle && str::Eq(lastTitle, titleA)) {
            stableCount++;
            if (stableCount >= 2) {
                int settleMs = BrowserChatReadySettleMs(url, reuseKey);
                if (settleMs > 0) {
                    Sleep(settleMs);
                }
                return true;
            }
        } else {
            lastTitle.Set(str::Dup(titleA));
            stableCount = 1;
        }
        Sleep(interval);
        elapsed += interval;
    }

    if (!IsBrowserTopLevelWindow(hwnd)) {
        return false;
    }
    WCHAR titleW[512]{};
    GetWindowTextW(hwnd, titleW, dimof(titleW));
    return BrowserWindowReadyForChat(url, hwnd, reuseKey, host, ToUtf8Temp(titleW));
}

static HWND PollForBrowserWindowAfterLaunch(const char* reuseKey, const char* host, int timeoutMs);

static HWND WaitForBrowserChatPageReady(HWND browserHwnd, const char* url, bool alreadyNavigated) {
    if (str::IsEmpty(url)) {
        return nullptr;
    }
    TempStr reuseKey = BrowserReuseKeyFromUrlTemp(url);
    TempStr host = HostFromUrlTemp(url);
    if (!browserHwnd || !IsBrowserTopLevelWindow(browserHwnd) ||
        !BrowserWindowMatchesService(browserHwnd, reuseKey, host)) {
        browserHwnd = PollForBrowserWindowAfterLaunch(reuseKey, host, 30000);
    }
    if (!browserHwnd) {
        return nullptr;
    }
    if (IsChatGptUrl(url) && !alreadyNavigated) {
        WCHAR titleW[512]{};
        GetWindowTextW(browserHwnd, titleW, dimof(titleW));
        TempStr titleA = ToUtf8Temp(titleW);
        if (BrowserTitleLooksLikeInactiveChat(titleA) || BrowserTitleLooksLoading(titleA)) {
            NavigateBrowserWindowToUrl(browserHwnd, url);
            Sleep(800);
        }
    }
    if (!WaitForBrowserChatReady(browserHwnd, url, reuseKey, host, 30000)) {
        return nullptr;
    }
    // Edge tab-group titles stabilize before the ChatGPT SPA input is interactive.
    Sleep(IsChatGptUrl(url) ? 2500 : 1000);
    return browserHwnd;
}

bool PasteAndSubmitBrowserChatInputWhenReady(HWND browserHwnd, const char* url, bool waitForPageReady,
                                             bool dismissChromeFocus) {
    if (str::IsEmpty(url)) {
        return false;
    }
    TempStr reuseKey = BrowserReuseKeyFromUrlTemp(url);
    TempStr host = HostFromUrlTemp(url);
    if (waitForPageReady) {
        browserHwnd = WaitForBrowserChatPageReady(browserHwnd, url, dismissChromeFocus);
    } else if (IsChatGptUrl(url)) {
        if (!browserHwnd || !IsBrowserTopLevelWindow(browserHwnd)) {
            browserHwnd = PollForBrowserWindowAfterLaunch(reuseKey, host, 5000);
            if (browserHwnd) {
                WaitForBrowserChatReady(browserHwnd, url, reuseKey, host, 8000);
            }
        } else if (BrowserWindowOnChatGptHomePage(browserHwnd)) {
            // Reused empty home/new-chat: centered input is not ready for the ongoing-chat fast path.
            WaitForBrowserChatReady(browserHwnd, url, reuseKey, host, 3000);
        }
    } else if (!browserHwnd || !IsBrowserTopLevelWindow(browserHwnd)) {
        browserHwnd = PollForBrowserWindowAfterLaunch(reuseKey, host, 5000);
    }
    if (!browserHwnd) {
        return false;
    }
    bool onChatGptHome = IsChatGptUrl(url) && BrowserWindowOnChatGptHomePage(browserHwnd);
    bool inputReady = !waitForPageReady && IsBrowserTopLevelWindow(browserHwnd) && !onChatGptHome;
    bool useCenteredInput = ShouldUseCenteredChatInput(url, browserHwnd, waitForPageReady);
    bool dismissChrome = dismissChromeFocus;
    RunAiChatPasteSubmitOnUiThread(browserHwnd, useCenteredInput, dismissChrome, true, url, inputReady);
    return true;
}

static const char* kDoubaoChatUrl = "https://www.doubao.com/chat/";
static const char* kDeepSeekChatUrl = "https://chat.deepseek.com/";
static const char* kChatGptUrl = "https://chatgpt.com/";

static const char* AiChatServiceUrl(AiChatService service) {
    switch (service) {
        case AiChatService::Doubao:
            return kDoubaoChatUrl;
        case AiChatService::DeepSeek:
            return kDeepSeekChatUrl;
        case AiChatService::ChatGPT:
            return kChatGptUrl;
    }
    return nullptr;
}

static HWND PollForBrowserWindowAfterLaunch(const char* reuseKey, const char* host, int timeoutMs);

bool PasteAndSubmitAiChatWhenReady(AiChatService service, HWND browserHwnd, bool waitForPageReady,
                                   bool dismissChromeFocus) {
    const char* url = AiChatServiceUrl(service);
    if (!url) {
        return false;
    }
    return PasteAndSubmitBrowserChatInputWhenReady(browserHwnd, url, waitForPageReady, dismissChromeFocus);
}

// Blank/new chat titles put the product name first. Ongoing chats put a topic
// first ("hi! - 豆包 - …", "Something - DeepSeek - …", "Ask - ChatGPT").
static bool BrowserTitleLooksLikeBlankAiChat(const char* url, const char* titleA) {
    if (!titleA || !*titleA) {
        return true;
    }
    if (IsChatGptUrl(url)) {
        return BrowserTitleLooksLikeChatGptHome(titleA);
    }
    if (IsDoubaoUrl(url)) {
        return str::StartsWith(titleA, "豆包") || str::StartsWithI(titleA, "Doubao");
    }
    if (IsDeepSeekUrl(url)) {
        return str::StartsWithI(titleA, "DeepSeek");
    }
    return false;
}

bool WaitForAiChatTurn(HWND hwnd, int timeoutMs, int minWaitMs) {
    if (!hwnd) {
        return true;
    }
    if (timeoutMs < 1000) {
        timeoutMs = 1000;
    }
    if (minWaitMs < 0) {
        minWaitMs = 0;
    }
    if (minWaitMs > timeoutMs) {
        minWaitMs = timeoutMs;
    }
    WCHAR titleBefore[512]{};
    GetWindowTextW(hwnd, titleBefore, dimof(titleBefore));
    // The tab title often changes as soon as the user message is sent, before
    // the composer can take the next images. Hold at least minWaitMs.
    const int interval = 250;
    int elapsed = 0;
    bool sawChange = false;
    while (elapsed < timeoutMs) {
        Sleep(interval);
        elapsed += interval;
        WCHAR title[512]{};
        GetWindowTextW(hwnd, title, dimof(title));
        if (title[0] && !str::Eq(title, titleBefore)) {
            sawChange = true;
        }
        if (sawChange && elapsed >= minWaitMs) {
            Sleep(800);
            logf("AI TOC: chat turn ready after %d ms\n", elapsed + 800);
            return true;
        }
    }
    logf("AI TOC: chat turn timed out after %d ms; continuing\n", timeoutMs);
    return true;
}

// After the bootstrap "hi!", wait until the tab title leaves the blank/new-chat
// shape (or until a soft timeout). A fixed Sleep raced the model reply.
static bool WaitForAiChatBootstrapReply(HWND hwnd, const char* url, const WCHAR* titleBefore, int timeoutMs) {
    if (!hwnd || !url) {
        return false;
    }
    const int interval = 250;
    const int minWaitMs = 3000;
    int elapsed = 0;
    bool sawChange = false;
    while (elapsed < timeoutMs) {
        Sleep(interval);
        elapsed += interval;
        WCHAR title[512]{};
        GetWindowTextW(hwnd, title, dimof(title));
        if (titleBefore && title[0] && !str::Eq(title, titleBefore)) {
            sawChange = true;
        }
        TempStr titleA = ToUtf8Temp(title);
        bool blank = BrowserTitleLooksLikeBlankAiChat(url, titleA);
        if (elapsed >= minWaitMs && sawChange && !blank) {
            Sleep(800);
            logf("AI TOC: bootstrap reply ready after %d ms (title changed)\n", elapsed + 800);
            return true;
        }
        // Some builds keep a generic product title; once past a longer settle,
        // unblock so the real TOC paste can still proceed.
        if (elapsed >= 10000 && !blank) {
            Sleep(500);
            logf("AI TOC: bootstrap reply ready after %d ms (non-blank title)\n", elapsed + 500);
            return true;
        }
    }
    logf("AI TOC: bootstrap reply wait timed out after %d ms (changed=%d)\n", timeoutMs, (int)sawChange);
    // Soft-continue: better to attempt the real send than abort the whole flow.
    return true;
}

// Sacrificial white DIB for cold-start. Web chats often drop the first pasted
// image; burn that slot before the real TOC pages. Paste image alone first —
// Doubao/ChatGPT keep text when DIB+text share one clipboard paste.
static bool CopyAiChatDummyBootstrapImage() {
    constexpr int kW = 64;
    constexpr int kH = 64;
    size_t bytes = sizeof(BITMAPINFOHEADER) + (size_t)kW * kH * 4;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
    if (!mem) {
        return false;
    }
    bool transferred = false;
    defer {
        if (!transferred) {
            GlobalFree(mem);
        }
    };
    auto* info = (BITMAPINFO*)GlobalLock(mem);
    if (!info) {
        return false;
    }
    info->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info->bmiHeader.biWidth = kW;
    info->bmiHeader.biHeight = kH;
    info->bmiHeader.biPlanes = 1;
    info->bmiHeader.biBitCount = 32;
    info->bmiHeader.biCompression = BI_RGB;
    auto* pixels = (u8*)info + sizeof(BITMAPINFOHEADER);
    for (int i = 0; i < kW * kH; i++) {
        pixels[i * 4 + 0] = 255;
        pixels[i * 4 + 1] = 255;
        pixels[i * 4 + 2] = 255;
        pixels[i * 4 + 3] = 0;
    }
    GlobalUnlock(mem);
    if (!OpenClipboard(nullptr)) {
        return false;
    }
    EmptyClipboard();
    transferred = SetClipboardData(CF_DIB, mem) != nullptr;
    CloseClipboard();
    return transferred;
}

bool EnsureAiChatComposerReady(AiChatService service, HWND browserHwnd, bool forceColdBootstrap) {
    const char* url = AiChatServiceUrl(service);
    if (!url || !browserHwnd) {
        return false;
    }
    WCHAR titleW[512]{};
    GetWindowTextW(browserHwnd, titleW, dimof(titleW));
    TempStr titleA = ToUtf8Temp(titleW);
    bool blank = BrowserTitleLooksLikeBlankAiChat(url, titleA);
    if (!forceColdBootstrap && !blank) {
        logf("AI TOC: composer already warm (skip hi!)\n");
        return true;
    }
    logf("AI TOC: cold/blank composer bootstrap with dummy image then hi! (force=%d blank=%d)\n",
         (int)forceColdBootstrap, (int)blank);
    WCHAR titleBefore[512]{};
    GetWindowTextW(browserHwnd, titleBefore, dimof(titleBefore));
    // Same path as TOC pages: paste the image into the composer first (no
    // Enter), then paste "hi!" and submit so both land in one message.
    if (CopyAiChatDummyBootstrapImage()) {
        bool centered = ShouldUseCenteredChatInput(url, browserHwnd, forceColdBootstrap);
        if (RunAiChatPasteSubmitAndWait(browserHwnd, centered, url, forceColdBootstrap ? 15000 : 8000)) {
            Sleep(forceColdBootstrap ? 800 : 400);
            logf("AI TOC: dummy bootstrap image pasted\n");
        } else {
            logf("AI TOC: dummy bootstrap image paste timed out; continuing with hi!\n");
        }
    } else {
        logf("AI TOC: dummy bootstrap image clipboard failed; hi! text only\n");
    }
    if (!CopyTextToClipboard("hi!") || !PasteAndSubmitAiChatWhenReady(service, browserHwnd, forceColdBootstrap)) {
        return false;
    }
    return WaitForAiChatBootstrapReply(browserHwnd, url, titleBefore, 25000);
}

static bool CopyAiChatImage(const char* path, bool appendOnly = false) {
    // A shell file list (CF_HDROP) is not an image paste on every website.
    // Supply a DIB, as a screenshot paste does, with clipboard-owned storage.
    Gdiplus::Bitmap image(ToWStrTemp(path));
    if (image.GetLastStatus() != Gdiplus::Ok) return false;
    UINT width = image.GetWidth(), height = image.GetHeight();
    if (!width || !height || width > 10000 || height > 10000) return false;
    HBITMAP bitmap = nullptr;
    if (image.GetHBITMAP(Gdiplus::Color(255, 255, 255), &bitmap) != Gdiplus::Ok) return false;
    defer {
        DeleteObject(bitmap);
    };
    size_t bytes = sizeof(BITMAPINFOHEADER) + (size_t)width * height * 4;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
    if (!mem) return false;
    bool transferred = false;
    defer {
        if (!transferred) GlobalFree(mem);
    };
    auto* info = (BITMAPINFO*)GlobalLock(mem);
    if (!info) return false;
    info->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info->bmiHeader.biWidth = width;
    info->bmiHeader.biHeight = height;
    info->bmiHeader.biPlanes = 1;
    info->bmiHeader.biBitCount = 32;
    info->bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(nullptr);
    int lines = GetDIBits(dc, bitmap, 0, height, (u8*)info + sizeof(BITMAPINFOHEADER), info, DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    GlobalUnlock(mem);
    if (lines != (int)height || !OpenClipboard(nullptr)) return false;
    if (appendOnly || EmptyClipboard()) transferred = SetClipboardData(CF_DIB, mem) != nullptr;
    CloseClipboard();
    return transferred;
}

bool CopyAiChatPayloadToClipboard(const StrVec& paths, const char* prompt) {
    if (!CopyFilesToClipboard(paths)) return false;
    if (paths.Size() == 1 && !CopyAiChatImage(paths[0], true)) return false;
    if (!OpenClipboard(nullptr)) return false;
    bool ok = AppendTextToClipboard(prompt);
    CloseClipboard();
    return ok;
}

bool PasteAiChatFilesWhenReady(AiChatService service, HWND browserHwnd, bool waitForPageReady, const StrVec& paths) {
    const char* url = AiChatServiceUrl(service);
    if (!url || paths.IsEmpty()) {
        return false;
    }
    TempStr reuseKey = BrowserReuseKeyFromUrlTemp(url);
    TempStr host = HostFromUrlTemp(url);
    if (waitForPageReady) {
        browserHwnd = WaitForBrowserChatPageReady(browserHwnd, url, false);
    } else if (!browserHwnd || !IsBrowserTopLevelWindow(browserHwnd)) {
        browserHwnd = PollForBrowserWindowAfterLaunch(reuseKey, host, 5000);
    }
    if (!browserHwnd) {
        return false;
    }
    bool centered = ShouldUseCenteredChatInput(url, browserHwnd, waitForPageReady);
    // Chromium may turn a multi-file clipboard paste into one attachment. Put
    // every page on the clipboard and paste it separately, preserving source
    // order and allowing the web page to materialize each preview.
    for (int i = 0; i < paths.Size(); i++) {
        if (i > 0) {
            logf("AI TOC: reactivate browser after attachment %d hwnd=%p foreground=%p\n", i, browserHwnd,
                 GetForegroundWindow());
        }
        logf("AI TOC: image=%d set clipboard\n", i + 1);
        if (!CopyAiChatImage(paths[i])) {
            return false;
        }
        logf("AI TOC: image=%d paste begin hwnd=%p foreground=%p\n", i + 1, browserHwnd, GetForegroundWindow());
        if (!RunAiChatPasteSubmitAndWait(browserHwnd, centered && i == 0, url, waitForPageReady ? 15000 : 8000)) {
            return false;
        }
        logf("AI TOC: image=%d paste sent\n", i + 1);
        if (i == 0) {
            logf("AI TOC: first attachment bootstrap\n");
            Sleep(waitForPageReady ? 1500 : 500);
        } else {
            Sleep(500);
        }
    }
    return true;
}

struct AiChatPromptThreadCtx {
    AiChatService service;
    char* prompt;
};

static DWORD WINAPI AiChatPromptThreadProc(LPVOID param) {
    auto* ctx = (AiChatPromptThreadCtx*)param;
    if (!ctx) {
        return 0;
    }
    defer {
        str::Free(ctx->prompt);
        free(ctx);
    };

    bool reused = false;
    bool navigated = false;
    HWND browser = nullptr;
    if (!LaunchAiChatBrowser(ctx->service, &reused, &browser, &navigated)) {
        return 0;
    }
    if (!CopyTextToClipboard(ctx->prompt)) {
        return 0;
    }
    PasteAndSubmitAiChatWhenReady(ctx->service, browser, !reused, navigated);
    return 0;
}

void LaunchAiChatWithPromptAsync(AiChatService service, const char* prompt) {
    if (str::IsEmpty(prompt)) {
        return;
    }
    CopyTextToClipboard(prompt);
    auto* ctx = (AiChatPromptThreadCtx*)calloc(1, sizeof(AiChatPromptThreadCtx));
    if (!ctx) {
        return;
    }
    ctx->service = service;
    ctx->prompt = str::Dup(prompt);
    if (!ctx->prompt) {
        free(ctx);
        return;
    }
    HANDLE thread = CreateThread(nullptr, 0, AiChatPromptThreadProc, ctx, 0, nullptr);
    if (thread) {
        CloseHandle(thread);
    } else {
        str::Free(ctx->prompt);
        free(ctx);
    }
}

bool LaunchAiChatBrowser(AiChatService service, bool* reusedOut, HWND* browserHwndOut, bool* navigatedOut) {
    const char* url = AiChatServiceUrl(service);
    if (!url) {
        return false;
    }
    return LaunchBrowserWithReuse(url, false, reusedOut, browserHwndOut, navigatedOut);
}

static HWND PollForBrowserWindowAfterLaunch(const char* reuseKey, const char* host, int timeoutMs) {
    int elapsed = 0;
    const int interval = 100;
    while (elapsed <= timeoutMs) {
        HWND hwnd = FindBrowserWindowForService(reuseKey, host);
        if (hwnd) {
            return hwnd;
        }
        Sleep(interval);
        elapsed += interval;
    }
    return nullptr;
}

bool LaunchBrowserWithReuse(const char* url, bool navigateOnReuse, bool* reusedOut, HWND* browserHwndOut,
                            bool* navigatedOut) {
    if (reusedOut) {
        *reusedOut = false;
    }
    if (navigatedOut) {
        *navigatedOut = false;
    }
    if (browserHwndOut) {
        *browserHwndOut = nullptr;
    }
    if (str::IsEmpty(url)) {
        return false;
    }

    TempStr reuseKey = BrowserReuseKeyFromUrlTemp(url);
    TempStr host = HostFromUrlTemp(url);
    HWND hwnd = FindBrowserWindowForService(reuseKey, host);
    HWND storedHwnd = nullptr;
    if (!hwnd) {
        storedHwnd = FindStoredBrowserHwnd(reuseKey);
        hwnd = storedHwnd;
    }
    if (hwnd) {
        WCHAR titleW[512]{};
        GetWindowTextW(hwnd, titleW, dimof(titleW));
        TempStr titleA = ToUtf8Temp(titleW);
        bool onChatPage = false;
        if (IsChatGptUrl(url)) {
            onChatPage = BrowserWindowOnChatGptPage(hwnd, reuseKey, host, titleA);
        } else {
            onChatPage =
                BrowserWindowMatchesService(hwnd, reuseKey, host) && !BrowserTitleLooksLikeInactiveChat(titleA);
        }
        bool ok = false;
        bool reused = false;
        if (onChatPage && !navigateOnReuse) {
            ok = FocusBrowserWindow(hwnd);
            reused = ok;
        } else {
            ok = NavigateBrowserWindowToUrl(hwnd, url);
            reused = false;
            if (navigatedOut && ok) {
                *navigatedOut = true;
            }
        }
        if (ok) {
            StoreBrowserReuseHwnd(reuseKey, hwnd);
            if (reusedOut) {
                *reusedOut = reused;
            }
            if (browserHwndOut) {
                *browserHwndOut = hwnd;
            }
            return true;
        }
        if (storedHwnd) {
            hwnd = nullptr;
        }
    }

    if (!LaunchFileShell(url, nullptr, "open")) {
        return false;
    }

    hwnd = PollForBrowserWindowAfterLaunch(reuseKey, host, 30000);
    if (!hwnd) {
        return false;
    }
    {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid) {
            AllowSetForegroundWindow(pid);
        }
        StoreBrowserReuseHwnd(reuseKey, hwnd);
    }
    if (browserHwndOut) {
        *browserHwndOut = hwnd;
    }
    return true;
}

void OpenPathInDefaultFileManager(const char* path) {
    if (!path || !*path) {
        return;
    }

    // strip \\?\ prefix — shell APIs (ILCreateFromPath, explorer.exe) don't understand it
    if (str::StartsWith(path, "\\\\?\\")) {
        path = path + 4;
    }

    // Use SHOpenFolderAndSelectItems which respects the default file manager
    // (e.g. Directory Opus) instead of hardcoding explorer.exe
    TempWStr pathW = ToWStrTemp(path);
    PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(pathW);
    if (pidl) {
        SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
        ILFree(pidl);
        return;
    }

    // fallback to using explorer.exe
    WCHAR winDir[MAX_PATH]{};
    UINT len = GetWindowsDirectoryW(winDir, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return;
    TempStr explorer = ToUtf8Temp(winDir);
    explorer = path::JoinTemp(explorer, "explorer.exe");
    if (file::Exists(explorer)) return;
    TempStr args = str::FormatTemp("/select,\"%s\"", path);
    CreateProcessHelper(explorer, args);
}

HANDLE LaunchProcessWithCmdLine(const char* exe, const char* cmdLine) {
    PROCESS_INFORMATION pi = {nullptr};
    STARTUPINFOW si{};
    si.cb = sizeof(si);

    // first cmd-line argument should be the exe name
    TempStr cmd = str::FormatTemp("\"%s\" %s", exe, cmdLine);
    WCHAR* cmdLineW = ToWStrTemp(cmd);

    WCHAR* exeW = ToWStrTemp(exe);
    // note: cmdLineW is modified by CreateProcessW so must be writeable
    BOOL ok = CreateProcessW(exeW, cmdLineW, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
    if (!ok) {
        return nullptr;
    }

    CloseHandle(pi.hThread);
    return pi.hProcess;
}

// cmdLine must contain quoted exe path as first argument
HANDLE LaunchProcessInDir(const char* cmdLine, const char* currDir, DWORD flags) {
    PROCESS_INFORMATION pi = {nullptr};
    STARTUPINFOW si{};
    si.cb = sizeof(si);

    // CreateProcess() might modify cmd line argument, so make a copy
    // in case caller provides a read-only string
    WCHAR* cmdLineW = ToWStrTemp(cmdLine);
    WCHAR* dirW = ToWStrTemp(currDir);
    if (!CreateProcessW(nullptr, cmdLineW, nullptr, nullptr, FALSE, flags, nullptr, dirW, &si, &pi)) {
        return nullptr;
    }

    CloseHandle(pi.hThread);
    return pi.hProcess;
}

bool CreateProcessHelper(const char* exe, const char* args) {
    if (!args) {
        args = "";
    }
    TempStr cmd = str::FormatTemp("\"%s\" %s", exe, args);
    AutoCloseHandle process = LaunchProcessInDir(cmd);
    return process != nullptr;
}

// return true if the app is running in elevated (as admin)
// TODO: on Vista+ use GetTokenInformation:
// https://social.msdn.microsoft.com/Forums/vstudio/en-US/f64ff4cb-d21b-4d72-b513-fb8eb39f4a3a/how-to-determine-if-a-user-that-created-a-process-doesnt-belong-to-administrators-group
bool IsProcessRunningElevated() {
    PSID adminsGroup = nullptr;

    // Allocate and initialize a SID of the administrators group
    SID_IDENTIFIER_AUTHORITY NtAuthority = SECURITY_NT_AUTHORITY;
    DWORD sub1 = SECURITY_BUILTIN_DOMAIN_RID;
    DWORD sub2 = DOMAIN_ALIAS_RID_ADMINS;
    if (!AllocateAndInitializeSid(&NtAuthority, 2, sub1, sub2, 0, 0, 0, 0, 0, 0, &adminsGroup)) {
        return false;
    }

    // Determine whether the SID of administrators group is enabled in
    // the primary access token of the process
    BOOL isAdmin = FALSE;
    CheckTokenMembership(nullptr, adminsGroup, &isAdmin);
    FreeSid(adminsGroup);
    return tobool(isAdmin);
}

// returns the exe path of the parent process, or nullptr on failure
// if pidOut is not nullptr, it receives the parent process ID
TempStr GetParentProcessPath(DWORD* pidOut) {
    if (pidOut) {
        *pidOut = 0;
    }
    DWORD pid = GetCurrentProcessId();
    AutoCloseHandle snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (INVALID_HANDLE_VALUE == snap) {
        return nullptr;
    }
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    DWORD parentPid = 0;
    if (!Process32FirstW(snap, &pe)) {
        return nullptr;
    }
    do {
        if (pe.th32ProcessID == pid) {
            parentPid = pe.th32ParentProcessID;
            break;
        }
    } while (Process32NextW(snap, &pe));
    if (parentPid == 0) {
        return nullptr;
    }
    if (pidOut) {
        *pidOut = parentPid;
    }
    AutoCloseHandle hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, parentPid);
    if (!hProc.IsValid()) {
        return nullptr;
    }
    WCHAR path[MAX_PATH]{};
    DWORD pathLen = MAX_PATH;
    if (!QueryFullProcessImageNameW(hProc, 0, path, &pathLen)) {
        return nullptr;
    }
    return ToUtf8Temp(path);
}

// We assume that if OpenProcess() works, we are at the same or greater
// elevation level
// I tried to run IsProcessRunningElevated() on 2 processes but this didn't
// work if we're not elevated and other process is (because we can't OpenProcess())
bool CanTalkToProcess(DWORD procId) {
    BOOL inheritHandle = FALSE;
    HANDLE hProc = OpenProcess(PROCESS_QUERY_INFORMATION, inheritHandle, procId);
    if (hProc) {
        CloseHandle(hProc);
        return true;
    }
    return false;
}

static const DWORD groupsToCheck[] = {
    DOMAIN_ALIAS_RID_USERS,
    // every user belongs to the users group, hence users come before guests
    DOMAIN_ALIAS_RID_GUESTS,
    DOMAIN_ALIAS_RID_POWER_USERS,
    DOMAIN_ALIAS_RID_ADMINS,
};

// return true if the account has admin privileges
// https://github.com/kichik/nsis/blob/de09827b5b651b1d467c17be17bc7e5a98dae70f/Contrib/UserInfo/UserInfo.c#L70
static DWORD GetAccountTypeHelper(bool checkTokenForGroupDeny) {
    HANDLE hToken = nullptr;
    BOOL isMember = FALSE;
    DWORD highestGroup = 0;
    BOOL validTokenGroups = FALSE;
    TOKEN_GROUPS* ptg = NULL;
    DWORD cbTokenGroups;

    BOOL ok = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, FALSE, &hToken) ||
              OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken);
    if (!ok) {
        return false;
    }

    // Use "old school" membership check?
    if (!checkTokenForGroupDeny) {
        // We must query the size of the group information associated with
        // the token. Note that we expect a FALSE result from GetTokenInformation
        // because we've given it a NULL buffer. On exit cbTokenGroups will tell
        // the size of the group information.
        if (!GetTokenInformation(hToken, TokenGroups, NULL, 0, &cbTokenGroups) &&
            GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
            // Allocate buffer and ask for the group information again.
            // This may fail if an administrator has added this account
            // to an additional group between our first call to
            // GetTokenInformation and this one.
            ptg = (TOKEN_GROUPS*)GlobalAlloc(GPTR, cbTokenGroups);
            if (ptg && GetTokenInformation(hToken, TokenGroups, ptg, cbTokenGroups, &cbTokenGroups)) {
                validTokenGroups = TRUE;
            }
        }
    }

    SID_IDENTIFIER_AUTHORITY systemSid = {SECURITY_NT_AUTHORITY};
    if (validTokenGroups || checkTokenForGroupDeny) {
        PSID psid = nullptr;
        for (size_t i = 0; i < dimof(groupsToCheck); i++) {
            // Create a SID for the local group and then check if it exists in our token
            DWORD sub1 = SECURITY_BUILTIN_DOMAIN_RID;
            DWORD groupID = groupsToCheck[i];
            ok = AllocateAndInitializeSid(&systemSid, 2, sub1, groupID, 0, 0, 0, 0, 0, 0, &psid);
            if (!ok) {
                continue;
            }

            if (checkTokenForGroupDeny) {
                CheckTokenMembership(0, psid, &isMember);
            } else if (validTokenGroups) {
                isMember = FALSE;
                for (DWORD j = 0; !isMember && (j < ptg->GroupCount); j++) {
                    if (EqualSid(ptg->Groups[j].Sid, psid)) {
                        isMember = TRUE;
                    }
                }
            }
            if (isMember) {
                highestGroup = groupID;
            }
            FreeSid(psid);
        }
    }

    if (ptg) {
        GlobalFree(ptg);
    }
    CloseHandle(hToken);
    return highestGroup;
}

// Get highest account type based on current elevation level i.e. the
// account is admin (DOMAIN_ALIAS_RID_ADMINS) only if the user is running elevated
// see groupsToCheck for possible values
DWORD GetAccountType() {
    return GetAccountTypeHelper(true);
}

// Get highest account type of the user. Can return admin (DOMAIN_ALIAS_RID_ADMINS)
// when not running elevated but the account belong to administrator group
// see groupsToCheck for possible values
DWORD GetOriginalAccountType() {
    return GetAccountTypeHelper(false);
}

bool LaunchElevated(const char* path, const char* cmdline) {
    return LaunchFileShell(path, cmdline, "runas");
}

/* Ensure that the rectangle is at least partially in the work area on a
   monitor. The rectangle is shifted into the work area if necessary. */
Rect ShiftRectToWorkArea(Rect rect, HWND hwnd, bool bFully) {
    Rect monitor = GetWorkAreaRect(rect, hwnd);

    if (rect.y + rect.dy <= monitor.y || bFully && rect.y < monitor.y) {
        /* Rectangle is too far above work area */
        rect.Offset(0, monitor.y - rect.y);
    } else if (rect.y >= monitor.y + monitor.dy || bFully && rect.y + rect.dy > monitor.y + monitor.dy) {
        /* Rectangle is too far below */
        rect.Offset(0, monitor.y - rect.y + monitor.dy - rect.dy);
    }

    if (rect.x + rect.dx <= monitor.x || bFully && rect.x < monitor.x) {
        /* Too far left */
        rect.Offset(monitor.x - rect.x, 0);
    } else if (rect.x >= monitor.x + monitor.dx || bFully && rect.x + rect.dx > monitor.x + monitor.dx) {
        /* Too far right */
        rect.Offset(monitor.x - rect.x + monitor.dx - rect.dx, 0);
    }

    return rect;
}

void PositionOwnedPopupAtFrameRight(HWND hwndPopup, HWND hwndFrame, int y) {
    if (!hwndPopup || !hwndFrame || !IsWindow(hwndPopup) || !IsWindow(hwndFrame)) {
        return;
    }

    Rect mainVis = WindowVisibleRect(hwndFrame);
    Rect popWin = WindowRect(hwndPopup);
    if (popWin.IsEmpty()) {
        return;
    }
    Rect popVis = WindowVisibleRect(hwndPopup);
    int padL = popVis.x - popWin.x;
    int visWidth = popVis.dx > 0 ? popVis.dx : popWin.dx;

    Rect work = GetWorkAreaRect(mainVis, hwndFrame);
    int workRight = work.x + work.dx;
    int visX = mainVis.x + mainVis.dx - visWidth;
    if (visX + visWidth > workRight) {
        visX = workRight - visWidth;
    }
    if (visX < work.x) {
        visX = work.x;
    }

    Rect r{visX - padL, y, popWin.dx, popWin.dy};
    r = ShiftRectToWorkArea(r, hwndFrame, true);
    SetWindowPos(hwndPopup, HWND_TOP, r.x, r.y, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE);
}

// Limits size to max available work area (screen size - taskbar)
void LimitWindowSizeToScreen(HWND hwnd, SIZE& size) {
    HMONITOR hmon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    BOOL ok = GetMonitorInfo(hmon, &mi);
    if (!ok) {
        SystemParametersInfo(SPI_GETWORKAREA, 0, &mi.rcWork, 0);
    }
    int dx = RectDx(mi.rcWork);
    if (size.cx > dx) {
        size.cx = dx;
    }
    int dy = RectDy(mi.rcWork);
    if (size.cy > dy) {
        size.cy = dy;
    }
}

// If the window is off-screen (e.g. a monitor was disconnected),
// move it to the nearest visible monitor's work area.
void HwndEnsureVisible(HWND hwnd) {
    if (!hwnd) {
        return;
    }
    Rect rect = WindowRect(hwnd);
    if (rect.IsEmpty()) {
        return;
    }
    Rect shifted = ShiftRectToWorkArea(rect, nullptr, false);
    if (IsZoomed(hwnd)) {
        // for maximized windows, check if the window's non-maximized position
        // would be on a visible monitor; if not, move to primary and re-maximize
        WINDOWPLACEMENT wp{};
        wp.length = sizeof(wp);
        if (GetWindowPlacement(hwnd, &wp)) {
            Rect normal = ToRect(wp.rcNormalPosition);
            Rect normalShifted = ShiftRectToWorkArea(normal);
            if (normal != normalShifted) {
                wp.rcNormalPosition = ToRECT(normalShifted);
                SetWindowPlacement(hwnd, &wp);
            }
        }
        return;
    }
    if (rect == shifted) {
        return;
    }
    MoveWindow(hwnd, shifted);
}

// returns available area of the screen i.e. screen minus taskbar area
Rect GetWorkAreaRect(Rect rect, HWND hwnd) {
    RECT tmpRect = ToRECT(rect);
    HMONITOR hmon = MonitorFromRect(&tmpRect, MONITOR_DEFAULTTONEAREST);
    if (hwnd) {
        hmon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    BOOL ok = GetMonitorInfo(hmon, &mi);
    if (!ok) {
        SystemParametersInfo(SPI_GETWORKAREA, 0, &mi.rcWork, 0);
    }
    return ToRect(mi.rcWork);
}

// returns the dimensions the given window has to have in order to be a fullscreen window
Rect GetFullscreenRect(HWND hwnd) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
        return ToRect(mi.rcMonitor);
    }
    // fall back to the primary monitor
    return Rect(0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
}

// Tell Explorer this window is fullscreen so the taskbar goes below it.
void MarkShellFullscreenWindow(HWND hwnd, bool fullscreen) {
    if (!hwnd) {
        return;
    }
    ScopedComPtr<ITaskbarList2> tbl;
    if (!tbl.Create(CLSID_TaskbarList)) {
        return;
    }
    if (FAILED(tbl->HrInit())) {
        return;
    }
    tbl->MarkFullscreenWindow(hwnd, fullscreen);
}

// Cover leftover topmost tray widgets (Win11 volume HUD, Qt notify windows)
// without staying WS_EX_TOPMOST, which blocks Alt+Tab and unowned popups.
void CoverTopmostThenRelease(HWND hwnd) {
    if (!hwnd) {
        return;
    }
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static BOOL CALLBACK GetMonitorRectProc(HMONITOR, HDC, LPRECT rcMonitor, LPARAM data) {
    Rect* rcAll = (Rect*)data;
    *rcAll = rcAll->Union(ToRect(*rcMonitor));
    return TRUE;
}

// returns the smallest rectangle that covers the entire virtual screen (all monitors)
Rect GetVirtualScreenRect() {
    Rect result(0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    EnumDisplayMonitors(nullptr, nullptr, GetMonitorRectProc, (LPARAM)&result);
    return result;
}

void DrawRect(HDC hdc, const Rect& rect) {
    MoveToEx(hdc, rect.x, rect.y, nullptr);
    LineTo(hdc, rect.x + rect.dx - 1, rect.y);
    LineTo(hdc, rect.x + rect.dx - 1, rect.y + rect.dy - 1);
    LineTo(hdc, rect.x, rect.y + rect.dy - 1);
    LineTo(hdc, rect.x, rect.y);
}

void FillRect(HDC hdc, const Rect& rect, HBRUSH br) {
    RECT r = ToRECT(rect);
    FillRect(hdc, &r, br);
}

void FillRect(HDC hdc, const Rect& rect, COLORREF col) {
    AutoDeleteBrush br(CreateSolidBrush(col));
    RECT r = ToRECT(rect);
    FillRect(hdc, &r, br);
}

void DrawLine(HDC hdc, const Rect& rect) {
    MoveToEx(hdc, rect.x, rect.y, nullptr);
    LineTo(hdc, rect.x + rect.dx, rect.y + rect.dy);
}

// returns previously focused window
HWND HwndSetFocus(HWND hwnd) {
    return SetFocus(hwnd);
}

bool HwndIsFocused(HWND hwnd) {
    return GetFocus() == hwnd;
}

bool IsCursorOverWindow(HWND hwnd) {
    POINT pt;
    GetCursorPos(&pt);
    Rect rcWnd = WindowRect(hwnd);
    return rcWnd.Contains({pt.x, pt.y});
}

HWND HwndGetParent(HWND hwnd) {
    return ::GetParent(hwnd);
}

TempStr HwndGetClassName(HWND hwnd) {
    WCHAR buf[512] = {};
    int n = GetClassNameW(hwnd, buf, dimof(buf));
    ReportIf(n == 0);
    return ToUtf8Temp(buf);
}

Point HwndGetCursorPos(HWND hwnd) {
    POINT pt;
    if (!GetCursorPos(&pt)) {
        return {};
    }
    if (!ScreenToClient(hwnd, &pt)) {
        return {};
    }
    return {pt.x, pt.y};
}

Point& UnmirrorRtl(HWND hwnd, Point& p) {
    if (!HwndIsRtl(hwnd)) return p;
    RECT rc;
    GetClientRect(hwnd, &rc);
    p.x = rc.right - 1 - p.x;
    return p;
}

bool IsMouseOverRect(HWND hwnd, const Rect& r) {
    Point curPos = HwndGetCursorPos(hwnd);
    return r.Contains(curPos);
}

void CenterDialog(HWND hDlg, HWND hParent) {
    if (!hParent) {
        hParent = GetParent(hDlg);
    }

    Rect rcDialog = WindowRect(hDlg);
    int dlgDx = rcDialog.dx;
    int dlgDy = rcDialog.dy;

    // Prefer the monitor under the cursor (e.g. hamburger / popup menu click).
    // Centering only on the owner can leave the dialog on a stale/disconnected
    // display, and after TrackPopupMenu, DialogBox may not show it without an
    // explicit ShowWindow (owner disabled → beep, nothing visible).
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR hmon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (!hmon && hParent) {
        hmon = MonitorFromWindow(hParent, MONITOR_DEFAULTTONEAREST);
    }
    if (!hmon) {
        hmon = MonitorFromWindow(hDlg, MONITOR_DEFAULTTOPRIMARY);
    }

    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT work{};
    if (hmon && GetMonitorInfo(hmon, &mi)) {
        work = mi.rcWork;
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    }

    rcDialog.x = work.left + (work.right - work.left - dlgDx) / 2;
    rcDialog.y = work.top + (work.bottom - work.top - dlgDy) / 2;
    rcDialog.dx = dlgDx;
    rcDialog.dy = dlgDy;
    rcDialog = ShiftRectToWorkArea(rcDialog, nullptr, true);

    SetWindowPos(hDlg, HWND_TOP, rcDialog.x, rcDialog.y, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    ShowWindow(hDlg, SW_SHOWNORMAL);
    SetForegroundWindow(hDlg);
}

void SetDlgItemFont(HWND hDlg, int nIDDlgItem, HFONT fnt) {
    HWND hwnd = GetDlgItem(hDlg, nIDDlgItem);
    HwndSetFont(hwnd, fnt);
}

// Get the name of default printer or nullptr if not exists.
char* GetDefaultPrinterNameTemp() {
    WCHAR buf[512] = {};
    DWORD bufSize = dimof(buf);
    if (GetDefaultPrinter(buf, &bufSize)) {
        return ToUtf8Temp(buf);
    }
    return nullptr;
}

static bool CopyOrAppendTextToClipboard(const WCHAR* text, bool appendOnly) {
    if (!text) {
        return false;
    }

    if (!appendOnly) {
        if (!OpenClipboard(nullptr)) {
            return false;
        }
        EmptyClipboard();
    }

    int n = str::Leni(text) + 1;
    HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE, n * sizeof(WCHAR));
    if (handle) {
        WCHAR* globalText = (WCHAR*)GlobalLock(handle);
        if (globalText) {
            str::BufSet(globalText, n, text);
        }
        GlobalUnlock(handle);

        SetClipboardData(CF_UNICODETEXT, handle);
    }

    if (!appendOnly) {
        CloseClipboard();
    }

    return handle != nullptr;
}

static bool CopyOrAppendTextToClipboard(const char* s, bool appendOnly) {
    TempWStr ws = ToWStrTemp(s);
    return CopyOrAppendTextToClipboard(ws, appendOnly);
}

bool CopyTextToClipboard(const char* s) {
    return CopyOrAppendTextToClipboard(s, false);
}

bool AppendTextToClipboard(const char* s) {
    return CopyOrAppendTextToClipboard(s, true);
}

static bool SetClipboardImage(HBITMAP hbmp) {
    if (!hbmp) {
        return false;
    }
    BITMAP bmpInfo;
    GetObject(hbmp, sizeof(BITMAP), &bmpInfo);
    HANDLE h = nullptr;
    if (bmpInfo.bmBits != nullptr) {
        // GDI+ produced HBITMAPs are DIBs instead of DDBs which
        // aren't correctly handled by the clipboard, so create a
        // clipboard-safe clone
        ScopedGdiObj<HBITMAP> ddbBmp((HBITMAP)CopyImage(hbmp, IMAGE_BITMAP, bmpInfo.bmWidth, bmpInfo.bmHeight, 0));
        h = SetClipboardData(CF_BITMAP, ddbBmp);
    } else {
        h = SetClipboardData(CF_BITMAP, hbmp);
    }
    return h != nullptr;
}

bool CopyImageToClipboard(HBITMAP hbmp, bool appendOnly) {
    if (!appendOnly) {
        if (!OpenClipboard(nullptr)) {
            return false;
        }
        EmptyClipboard();
    }

    bool ok = SetClipboardImage(hbmp);

    if (!appendOnly) {
        CloseClipboard();
    }

    return ok;
}

bool CopyFilesToClipboard(const StrVec& paths) {
    if (paths.IsEmpty()) {
        return false;
    }
    size_t chars = 1;
    for (const char* path : paths) {
        if (str::IsEmpty(path)) {
            return false;
        }
        chars += (size_t)str::Leni(ToWStrTemp(path)) + 1;
    }
    size_t bytes = sizeof(DROPFILES) + chars * sizeof(WCHAR);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
    if (!mem) {
        return false;
    }
    auto* drop = (DROPFILES*)GlobalLock(mem);
    if (!drop) {
        GlobalFree(mem);
        return false;
    }
    drop->pFiles = sizeof(DROPFILES);
    drop->fWide = TRUE;
    WCHAR* dst = (WCHAR*)((u8*)drop + sizeof(DROPFILES));
    for (const char* path : paths) {
        TempWStr pathW = ToWStrTemp(path);
        int n = str::Leni(pathW);
        memcpy(dst, pathW, (size_t)n * sizeof(WCHAR));
        dst += n + 1;
    }
    GlobalUnlock(mem);
    if (!OpenClipboard(nullptr)) {
        GlobalFree(mem);
        return false;
    }
    EmptyClipboard();
    bool ok = SetClipboardData(CF_HDROP, mem) != nullptr;
    // Match Explorer's Copy operation. Chromium-based applications can use
    // this shell format to distinguish a file copy from a drag/drop payload.
    if (ok) {
        UINT preferredDropEffect = RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT);
        HGLOBAL effectMem = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
        DWORD* effect = effectMem ? (DWORD*)GlobalLock(effectMem) : nullptr;
        if (effect) {
            *effect = DROPEFFECT_COPY;
            GlobalUnlock(effectMem);
            if (!SetClipboardData(preferredDropEffect, effectMem)) {
                GlobalFree(effectMem);
            }
        } else if (effectMem) {
            GlobalFree(effectMem);
        }
    }
    CloseClipboard();
    if (!ok) {
        GlobalFree(mem);
    }
    return ok;
}

static void SetWindowStyle(HWND hwnd, DWORD flags, bool enable, int type) {
    DWORD style = GetWindowLongW(hwnd, type);
    DWORD newStyle;
    if (enable) {
        newStyle = style | flags;
    } else {
        newStyle = style & ~flags;
    }
    if (newStyle != style) {
        SetWindowLongW(hwnd, type, newStyle);
    }
}

bool IsWindowStyleSet(HWND hwnd, DWORD flags) {
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE);
    return bit::IsMaskSet<DWORD>(style, flags);
}

bool IsWindowStyleExSet(HWND hwnd, DWORD flags) {
    DWORD style = GetWindowLongW(hwnd, GWL_EXSTYLE);
    return (style != flags) != 0;
}

bool HwndIsRtl(HWND hwnd) {
    DWORD style = GetWindowLongW(hwnd, GWL_EXSTYLE);
    return bit::IsMaskSet<DWORD>(style, WS_EX_LAYOUTRTL);
}

void HwndSetRtl(HWND hwnd, bool isRtl) {
    SetWindowExStyle(hwnd, WS_EX_LAYOUTRTL | WS_EX_NOINHERITLAYOUT, isRtl);
}

void SetWindowStyle(HWND hwnd, DWORD flags, bool enable) {
    SetWindowStyle(hwnd, flags, enable, GWL_STYLE);
}

void SetWindowExStyle(HWND hwnd, DWORD flags, bool enable) {
    SetWindowStyle(hwnd, flags, enable, GWL_EXSTYLE);
}

Rect ChildPosWithinParent(HWND hwnd) {
    POINT pt = {0, 0};
    ClientToScreen(GetParent(hwnd), &pt);
    Rect rc = WindowRect(hwnd);
    rc.Offset(-pt.x, -pt.y);
    return rc;
}

constexpr u16 kFontFlagItalic = 0x01;
constexpr u16 kFontFlagBold = 0x02;

struct CreatedFontInfo {
    CreatedFontInfo* next = nullptr;
    const char* name = nullptr; // if nullptr, default gui font
    HFONT font = nullptr;
    u16 size = 0;
    u16 flags = 0;
    u16 weightOffset = 0;
    u16 dpi = 0;
};

// those are cached for the lifetime of the app
static CreatedFontInfo* gFonts = nullptr;
static HFONT gMenuFont = nullptr;

static CreatedFontInfo* FindCreatedFont(const char* name, int size, u16 flags, u16 weightOffset, u16 dpi) {
    CreatedFontInfo* curr = gFonts;
    while (curr) {
        if (curr->size == (u16)size && curr->flags == flags && curr->weightOffset == weightOffset && curr->dpi == dpi &&
            str::Eq(curr->name, name)) {
            name = name ? name : "";
            /* logf("FindCreatedFont: found font '%s', size: %d, flags: %x, weightOffset: %d\n", name, (int)size,
                 (int)flags, (int)weightOffset); */
            return curr;
        }
        curr = curr->next;
    }
    return nullptr;
}

void DeleteCreatedFonts() {
    CreatedFontInfo* curr = gFonts;
    while (curr) {
        auto next = curr->next;
        free((void*)curr->name);
        DeleteFont(curr->font);
        delete curr;
        curr = next;
    }
    gFonts = nullptr;

    DeleteFont(gMenuFont);
    gMenuFont = nullptr;
}

static HFONT RememberCreatedFont(HFONT font, const char* name, int size, u16 flags, u16 weightOffset, u16 dpi) {
    auto cf = new CreatedFontInfo();
    cf->name = str::Dup(name);
    cf->font = font;
    cf->size = (u16)size;
    cf->flags = flags;
    cf->weightOffset = weightOffset;
    cf->dpi = dpi;
    ListInsertFront(&gFonts, cf);
    int n = ListLen(gFonts);
    name = name ? name : "";
    /* logf("RememberCreatedFont: added font '%s', size: %d, flags: %x, weightOffset: %d\n", name, size, (int)flags,
         (int)weightOffset);  */
    return font;
}

HFONT GetMenuFont() {
    if (!gMenuFont) {
        NONCLIENTMETRICS ncm{};
        ncm.cbSize = sizeof(ncm);
        SystemParametersInfo(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        gMenuFont = CreateFontIndirectW(&ncm.lfMenuFont);
    }
    return gMenuFont;
}

HFONT CreateSimpleFont(HDC hdc, const char* fontName, int fontSizePt) {
    int realSize = MulDiv(fontSizePt, GetDeviceCaps(hdc, LOGPIXELSY), USER_DEFAULT_SCREEN_DPI);

    u16 flags = 0;
    auto f = FindCreatedFont(fontName, realSize, flags, 0, 0);
    if (f) {
        return f->font;
    }

    WCHAR* fontNameW = ToWStrTemp(fontName);
    LOGFONTW lf{};

    lf.lfWidth = 0;
    lf.lfHeight = -realSize;
    lf.lfItalic = FALSE;
    lf.lfUnderline = FALSE;
    lf.lfStrikeOut = FALSE;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfOutPrecision = OUT_TT_PRECIS;
    lf.lfQuality = DEFAULT_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH;
    str::BufSet(lf.lfFaceName, dimof(lf.lfFaceName), fontNameW);
    lf.lfWeight = FW_DONTCARE;
    lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    lf.lfEscapement = 0;
    lf.lfOrientation = 0;

    HFONT res = CreateFontIndirectW(&lf);
    return RememberCreatedFont(res, fontName, realSize, flags, 0, 0);
}

HFONT GetDefaultGuiFontOfSize(int size) {
    auto f = FindCreatedFont(nullptr, size, 0, 0, 0);
    if (f) {
        return f->font;
    }

    NONCLIENTMETRICS ncm = {};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    ncm.lfMessageFont.lfHeight = -size;
    HFONT res = CreateFontIndirectW(&ncm.lfMessageFont);
    return RememberCreatedFont(res, nullptr, size, 0, 0, 0);
}

bool GetNonClientMetricsForDpi(int dpi, NONCLIENTMETRICS* ncm) {
    if (!ncm) {
        return false;
    }
    ncm->cbSize = sizeof(NONCLIENTMETRICS);
    if (DynSystemParametersInfoForDpi &&
        DynSystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICS), ncm, 0, (UINT)dpi)) {
        return true;
    }
    if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICS), ncm, 0)) {
        return false;
    }
    int sysDpi = DpiGet(nullptr);
    if (sysDpi <= 0 || sysDpi == dpi) {
        return true;
    }
    auto scaleLf = [sysDpi, dpi](LOGFONTW& lf) {
        int h = (int)std::abs(lf.lfHeight);
        lf.lfHeight = -MulDiv(h, dpi, sysDpi);
    };
    scaleLf(ncm->lfMessageFont);
    scaleLf(ncm->lfMenuFont);
    scaleLf(ncm->lfStatusFont);
    scaleLf(ncm->lfCaptionFont);
    scaleLf(ncm->lfSmCaptionFont);
    return true;
}

int GetSizeOfDefaultGuiFontForDpi(int dpi) {
    NONCLIENTMETRICS ncm{};
    if (GetNonClientMetricsForDpi(dpi, &ncm)) {
        return (int)std::abs(ncm.lfMessageFont.lfHeight);
    }
    return MulDiv(12, dpi, 96);
}

HFONT GetUserGuiFontForDpi(const char* fontName, int size, int dpi) {
    if (str::EqI(fontName, "automatic") || str::EqI(fontName, "auto")) {
        fontName = nullptr;
    }
    auto f = FindCreatedFont(fontName, size, 0, (u16)0, (u16)dpi);
    if (f) {
        return f->font;
    }

    NONCLIENTMETRICS ncm = {};
    if (!GetNonClientMetricsForDpi(dpi, &ncm)) {
        return GetUserGuiFont(fontName, size);
    }
    if (fontName) {
        WCHAR* dest = ncm.lfMessageFont.lfFaceName;
        int cchDestBufSize = dimof(ncm.lfMessageFont.lfFaceName);
        TempWStr nameW = ToWStrTemp(fontName);
        str::BufSet(dest, cchDestBufSize, nameW);
    }
    ncm.lfMessageFont.lfHeight = -size;
    HFONT res = CreateFontIndirectW(&ncm.lfMessageFont);
    return RememberCreatedFont(res, fontName, size, 0, 0, (u16)dpi);
}

HFONT GetUserGuiFont(const char* fontName, int size) {
    if (str::EqI(fontName, "automatic") || str::EqI(fontName, "auto")) {
        fontName = nullptr;
    }
    auto f = FindCreatedFont(fontName, size, 0, (u16)0, 0);
    if (f) {
        return f->font;
    }

    NONCLIENTMETRICS ncm = {};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    if (fontName) {
        WCHAR* dest = ncm.lfMessageFont.lfFaceName;
        int cchDestBufSize = dimof(ncm.lfMessageFont.lfFaceName);
        TempWStr nameW = ToWStrTemp(fontName);
        str::BufSet(dest, cchDestBufSize, nameW);
    }
    ncm.lfMessageFont.lfHeight = -size;
    HFONT res = CreateFontIndirectW(&ncm.lfMessageFont);
    return RememberCreatedFont(res, fontName, size, 0, 0, 0);
}

HFONT GetDefaultGuiFont(bool bold, bool italic) {
    u16 flags = 0;
    if (bold) {
        flags |= kFontFlagBold;
    }
    if (italic) {
        flags |= kFontFlagItalic;
    }

    NONCLIENTMETRICS ncm = {};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    int size = (int)std::abs(ncm.lfMessageFont.lfHeight);

    auto f = FindCreatedFont(nullptr, size, flags, 0, 0);
    if (f) {
        return f->font;
    }

    if (bold) {
        ncm.lfMessageFont.lfWeight = FW_BOLD;
    }
    if (italic) {
        ncm.lfMessageFont.lfItalic = true;
    }
    HFONT res = CreateFontIndirectW(&ncm.lfMessageFont);
    return RememberCreatedFont(res, nullptr, size, flags, 0, 0);
}

int GetSizeOfDefaultGuiFont() {
    return GetSizeOfDefaultGuiFontForDpi(DpiGet(nullptr));
}

DoubleBuffer::DoubleBuffer(HWND hwnd, Rect rect) : hTarget(hwnd), hdcCanvas(::GetDC(hwnd)), rect(rect) {
    if (rect.IsEmpty()) {
        return;
    }

    doubleBuffer = CreateCompatibleBitmap(hdcCanvas, rect.dx, rect.dy);
    if (!doubleBuffer) {
        return;
    }

    hdcBuffer = CreateCompatibleDC(hdcCanvas);
    if (!hdcBuffer) {
        return;
    }

    if (rect.x != 0 || rect.y != 0) {
        SetGraphicsMode(hdcBuffer, GM_ADVANCED);
        XFORM ctm = {1.0, 0, 0, 1.0, (float)-rect.x, (float)-rect.y};
        SetWorldTransform(hdcBuffer, &ctm);
    }
    DeleteObject(SelectObject(hdcBuffer, doubleBuffer));
}

DoubleBuffer::~DoubleBuffer() {
    DeleteDC(hdcBuffer);
    DeleteObject(doubleBuffer);
    ReleaseDC(hTarget, hdcCanvas);
}

HDC DoubleBuffer::GetDC() const {
    if (hdcBuffer != nullptr) {
        return hdcBuffer;
    }
    return hdcCanvas;
}

void DoubleBuffer::Flush(HDC hdc, RECT* rcPaint) const {
    ReportIf(hdc == hdcBuffer);
    if (!hdcBuffer) {
        return;
    }
    if (!rcPaint) {
        BitBlt(hdc, rect.x, rect.y, rect.dx, rect.dy, hdcBuffer, 0, 0, SRCCOPY);
        return;
    }
    RECT dest = *rcPaint;
    if (dest.left >= dest.right || dest.top >= dest.bottom) {
        return;
    }
    int w = dest.right - dest.left;
    int h = dest.bottom - dest.top;
    BitBlt(hdc, dest.left, dest.top, w, h, hdcBuffer, dest.left, dest.top, SRCCOPY);
}

void DoubleBuffer::Flush(HDC hdc, const RECT* dst, Point dstOrigin) const {
    ReportIf(hdc == hdcBuffer);
    if (!hdcBuffer || !dst) {
        return;
    }
    if (dst->left >= dst->right || dst->top >= dst->bottom) {
        return;
    }
    int w = dst->right - dst->left;
    int h = dst->bottom - dst->top;
    // the buffer origin sits at dstOrigin in hdc coordinates; the source
    // position is therefore the destination shifted by that offset
    BitBlt(hdc, dst->left, dst->top, w, h, hdcBuffer, dst->left - dstOrigin.x, dst->top - dstOrigin.y, SRCCOPY);
}

DeferWinPosHelper::DeferWinPosHelper() : hdwp(::BeginDeferWindowPos(32)) {}

DeferWinPosHelper::~DeferWinPosHelper() {
    End();
}

void DeferWinPosHelper::End() {
    if (hdwp) {
        ::EndDeferWindowPos(hdwp);
        hdwp = nullptr;
    }
}

void DeferWinPosHelper::SetWindowPos(HWND hWnd, HWND hWndInsertAfter, int x, int y, int cx, int cy, uint uFlags) {
    hdwp = ::DeferWindowPos(hdwp, hWnd, hWndInsertAfter, x, y, cx, cy, uFlags);
}

void DeferWinPosHelper::SetWindowPos(HWND hwnd, const Rect rc) {
    uint flags = SWP_NOZORDER;
    hdwp = ::DeferWindowPos(hdwp, hwnd, nullptr, rc.x, rc.y, rc.dx, rc.dy, flags);
}

void DeferWinPosHelper::MoveWindow(HWND hWnd, int x, int y, int cx, int cy, BOOL bRepaint, uint extraFlags) {
    uint uFlags = SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOZORDER | extraFlags;
    if (!bRepaint) {
        uFlags |= SWP_NOREDRAW;
    }
    this->SetWindowPos(hWnd, nullptr, x, y, cx, cy, uFlags);
}

void DeferWinPosHelper::MoveWindow(HWND hWnd, Rect r, uint extraFlags) {
    this->MoveWindow(hWnd, r.x, r.y, r.dx, r.dy, TRUE, extraFlags);
}

void MenuSetChecked(HMENU m, int id, bool isChecked) {
    ReportIf(id < 0);
    CheckMenuItem(m, (UINT)id, MF_BYCOMMAND | (isChecked ? MF_CHECKED : MF_UNCHECKED));
}

bool MenuSetEnabled(HMENU m, int id, bool isEnabled) {
    ReportIf(id < 0);
    BOOL ret = EnableMenuItem(m, (UINT)id, MF_BYCOMMAND | (isEnabled ? MF_ENABLED : MF_GRAYED));
    return ret != -1;
}

void MenuRemove(HMENU m, int id) {
    ReportIf(id < 0);
    RemoveMenu(m, (UINT)id, MF_BYCOMMAND);
}

void MenuEmpty(HMENU m) {
    while (RemoveMenu(m, 0, MF_BYPOSITION)) {
        // no-op
    }
}

bool MenuHasItem(HMENU m, int id) {
    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_ID;
    return id >= 0 && GetMenuItemInfoW(m, (UINT)id, FALSE, &mii);
}

// Menu items are often removed conditionally, so a missing item is not an error.
bool MenuSetText(HMENU m, int id, const WCHAR* s) {
    ReportIf(id < 0);
    if (!MenuHasItem(m, id)) {
        logf("MenuSetText(): no menu item id=%d\n", id);
        return false;
    }
    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_STRING;
    mii.fType = MFT_STRING;
    mii.dwTypeData = (WCHAR*)s;
    mii.cch = (uint)str::Len(s);
    BOOL ok = SetMenuItemInfoW(m, id, FALSE, &mii);
    if (!ok) {
        const char* tmp = s ? ToUtf8Temp(s) : "(null)";
        logf("MenuSetText(): id=%d, s='%s'\n", id, tmp);
        LogLastError();
        ReportDebugIf(true);
    }
    return ok;
}

bool MenuSetText(HMENU m, int id, const char* s) {
    TempWStr ws = ToWStrTemp(s);
    return MenuSetText(m, id, ws);
}

/* Make a string safe to be displayed as a menu item
   (preserving all & so that they don't get swallowed)
   if no change is needed, the string is returned as is,
   else it's also saved in newResult for automatic freeing */
TempStr MenuToSafeStringTemp(const char* s) {
    TempStr safe = str::ReplaceTemp(s, "&", "&&");
    return safe;
}

IStream* CreateStreamFromData(const ByteSlice& d) {
    if (d.empty()) {
        return nullptr;
    }

    const void* data = d.data();
    size_t len = d.size();
    ScopedComPtr<IStream> stream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) {
        return nullptr;
    }

    ULONG n;
    if (FAILED(stream->Write(data, (ULONG)len, &n)) || n != len) {
        return nullptr;
    }

    LARGE_INTEGER zero{};
    stream->Seek(zero, STREAM_SEEK_SET, nullptr);

    stream->AddRef();
    return stream;
}

static HRESULT GetDataFromStream(IStream* stream, void** data, ULONG* len) {
    if (!stream) {
        return E_INVALIDARG;
    }

    STATSTG stat;
    HRESULT res = stream->Stat(&stat, STATFLAG_NONAME);
    if (FAILED(res)) {
        return res;
    }
    if (stat.cbSize.HighPart > 0 || stat.cbSize.LowPart > UINT_MAX - sizeof(WCHAR) - 1) {
        return E_OUTOFMEMORY;
    }

    ULONG n = stat.cbSize.LowPart;
    // zero-terminate the stream's content, so that it could be
    // used directly as either a char* or a WCHAR* string
    char* d = AllocArray<char>(n + sizeof(WCHAR) + 1);
    if (!d) {
        return E_OUTOFMEMORY;
    }

    ULONG read;
    LARGE_INTEGER zero{};
    stream->Seek(zero, STREAM_SEEK_SET, nullptr);
    res = stream->Read(d, stat.cbSize.LowPart, &read);
    if (FAILED(res) || read != n) {
        free(d);
        return res;
    }

    *len = n;
    *data = d;
    return S_OK;
}

ByteSlice GetDataFromStream(IStream* stream, HRESULT* resOpt) {
    void* data = nullptr;
    ULONG size = 0;
    HRESULT res = GetDataFromStream(stream, &data, &size);
    if (resOpt) {
        *resOpt = res;
    }
    if (FAILED(res)) {
        free(data);
        return {};
    }
    return {(u8*)data, (size_t)size};
}

ByteSlice GetStreamOrFileData(IStream* stream, const char* filePath) {
    if (stream) {
        return GetDataFromStream(stream, nullptr);
    }
    if (!filePath) {
        return {};
    }
    return file::ReadFile(filePath);
}

bool ReadDataFromStream(IStream* stream, void* buffer, size_t len, size_t offset) {
    LARGE_INTEGER off;
    off.QuadPart = offset;
    HRESULT res = stream->Seek(off, STREAM_SEEK_SET, nullptr);
    if (FAILED(res)) {
        return false;
    }
    ULONG read;
#ifdef _WIN64
    for (; len > ULONG_MAX; len -= ULONG_MAX) {
        res = stream->Read(buffer, ULONG_MAX, &read);
        if (FAILED(res) || read != ULONG_MAX) {
            return false;
        }
        len -= ULONG_MAX;
        buffer = (char*)buffer + ULONG_MAX;
    }
#endif
    res = stream->Read(buffer, (ULONG)len, &read);
    return SUCCEEDED(res) && read == len;
}

uint GuessTextCodepage(const char* data, size_t len, uint defVal) {
    // try to guess the codepage
    ScopedComPtr<IMultiLanguage2> pMLang;
    if (!pMLang.Create(CLSID_CMultiLanguage)) {
        return defVal;
    }

    int ilen = std::min((int)len, INT_MAX);
    int count = 1;
    DetectEncodingInfo info{};
    HRESULT hr = pMLang->DetectInputCodepage(MLDETECTCP_NONE, CP_ACP, (char*)data, &ilen, &info, &count);
    if (FAILED(hr) || count != 1) {
        return defVal;
    }
    return info.nCodePage;
}

char* NormalizeString(const char* strA, int /* NORM_FORM */ form) {
    if (!DynNormalizeString) {
        return nullptr;
    }
    WCHAR* str = ToWStrTemp(strA);
    int sizeEst = DynNormalizeString(form, str, -1, nullptr, 0);
    if (sizeEst <= 0) {
        return nullptr;
    }
    // according to MSDN the estimate may be off somewhat:
    // http://msdn.microsoft.com/en-us/library/windows/desktop/dd319093(v=vs.85).aspx
    sizeEst = sizeEst * 2;
    AutoFreeWStr res(AllocArray<WCHAR>(sizeEst));
    sizeEst = DynNormalizeString(form, str, -1, res, sizeEst);
    if (sizeEst <= 0) {
        return nullptr;
    }
    return ToUtf8(res.Get());
}

bool RegisterOrUnregisterServerDLL(const char* dllPath, bool install, const char* args) {
    if (FAILED(OleInitialize(nullptr))) {
        return false;
    }

    // make sure that the DLL can find any DLLs it depends on and
    // which reside in the same directory (in this case: libmupdf.dll)
    if (DynSetDllDirectoryW) {
        TempStr dllDir = path::GetDirTemp(dllPath);
        TempWStr dllDirW = ToWStrTemp(dllDir);
        DynSetDllDirectoryW(dllDirW);
    }

    defer {
        if (DynSetDllDirectoryW) {
            DynSetDllDirectoryW(L"");
        }
        OleUninitialize();
    };

    HMODULE lib = LoadLibraryA(dllPath);
    if (!lib) {
        return false;
    }
    defer {
        FreeLibrary(lib);
    };

    bool ok = false;
    typedef HRESULT(WINAPI * DllInstallProc)(BOOL, LPCWSTR);
    typedef HRESULT(WINAPI * DllRegUnregProc)(VOID);
    if (args) {
        DllInstallProc DllInstall = (DllInstallProc)GetProcAddress(lib, "DllInstall");
        if (DllInstall) {
            WCHAR* argsW = ToWStrTemp(args);
            ok = SUCCEEDED(DllInstall(install, argsW));
        } else {
            args = nullptr;
        }
    }

    if (!args) {
        const char* func = install ? "DllRegisterServer" : "DllUnregisterServer";
        DllRegUnregProc DllRegUnreg = (DllRegUnregProc)GetProcAddress(lib, func);
        if (DllRegUnreg) {
            ok = SUCCEEDED(DllRegUnreg());
        }
    }
    return ok;
}

bool RegisterServerDLL(const char* dllPath, const char* args) {
    return RegisterOrUnregisterServerDLL(dllPath, true, args);
}

bool UnRegisterServerDLL(const char* dllPath, const char* args) {
    if (!file::Exists(dllPath)) {
        return true;
    }
    return RegisterOrUnregisterServerDLL(dllPath, false, args);
}

void HwndToForeground(HWND hwnd) {
    if (IsIconic(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
    }
    SetForegroundWindow(hwnd);
}

size_t HwndGetTextLen(HWND hwnd) {
    return (size_t)SendMessageW(hwnd, WM_GETTEXTLENGTH, 0, 0);
}

// return text of window or edit control, nullptr in case of an error
TempWStr HwndGetTextWTemp(HWND hwnd) {
    size_t cch = HwndGetTextLen(hwnd);
    WCHAR* txt = AllocArrayTemp<WCHAR>(cch + 2); // +2 for extra room
    if (nullptr == txt) {
        return nullptr;
    }
    SendMessageW(hwnd, WM_GETTEXT, cch + 1, (LPARAM)txt);
    return txt;
}

// return text of window or edit control, nullptr in case of an error
TempStr HwndGetTextTemp(HWND hwnd) {
    size_t cch = HwndGetTextLen(hwnd);
    WCHAR* txt = AllocArrayTemp<WCHAR>(cch + 2); // +2 jic
    if (nullptr == txt) {
        return nullptr;
    }
    SendMessageW(hwnd, WM_GETTEXT, cch + 1, (LPARAM)txt);
    return ToUtf8Temp(txt);
}

bool HwndHasFrameThickness(HWND hwnd) {
    return bit::IsMaskSet(GetWindowLong(hwnd, GWL_STYLE), WS_THICKFRAME);
}

bool HwndHasCaption(HWND hwnd) {
    return bit::IsMaskSet(GetWindowLong(hwnd, GWL_STYLE), WS_CAPTION);
}

void HwndSetVisibility(HWND hwnd, bool visible) {
    bool isVisible = IsWindowVisible(hwnd);
    if (isVisible == visible) {
        return;
    }
    ShowWindow(hwnd, visible ? SW_SHOW : SW_HIDE);
}

static bool IsScrollBarVisible(HWND hwnd, LONG objId) {
    SCROLLBARINFO sbi{};
    sbi.cbSize = sizeof(sbi);
    if (!GetScrollBarInfo(hwnd, objId, &sbi)) {
        return false;
    }
    return (sbi.rgstate[0] & STATE_SYSTEM_INVISIBLE) == 0;
}

bool ShowScrollBarIfChanged(HWND hwnd, int bar, BOOL show) {
    if (!hwnd) {
        return false;
    }
    if (bar == SB_BOTH) {
        bool changed = ShowScrollBarIfChanged(hwnd, SB_HORZ, show);
        changed = ShowScrollBarIfChanged(hwnd, SB_VERT, show) || changed;
        return changed;
    }
    LONG objId = (bar == SB_HORZ) ? OBJID_HSCROLL : OBJID_VSCROLL;
    bool visible = IsScrollBarVisible(hwnd, objId);
    if (visible == (show != FALSE)) {
        return false;
    }
    ShowScrollBar(hwnd, bar, show);
    return true;
}

Size GetBitmapSize(HBITMAP hbmp) {
    BITMAP bmpInfo;
    GetObject(hbmp, sizeof(BITMAP), &bmpInfo);
    return Size(bmpInfo.bmWidth, bmpInfo.bmHeight);
}

// cf. fz_mul255 in fitz.h
inline int mul255(int a, int b) {
    int x = a * b + 128;
    x += x >> 8;
    return x >> 8;
}

void FinalizeBitmapPixels(BitmapPixels* bitmapPixels) {
    HDC hdc = bitmapPixels->hdc;
    if (hdc) {
        SetDIBits(bitmapPixels->hdc, bitmapPixels->hbmp, 0, bitmapPixels->size.dy, bitmapPixels->pixels,
                  &bitmapPixels->bmi, DIB_RGB_COLORS);
        DeleteDC(hdc);
    }
    free(bitmapPixels);
}

static bool IsPalettedBitmap(DIBSECTION& info, int nBytes) {
    return sizeof(info) == nBytes && info.dsBmih.biBitCount != 0 && info.dsBmih.biBitCount <= 8;
}

COLORREF GetPixel(BitmapPixels* bitmap, int x, int y) {
    ReportIf(x < 0 || x >= bitmap->size.dx);
    ReportIf(y < 0 || y >= bitmap->size.dy);
    u8* pixels = bitmap->pixels;
    u8* pixel = pixels + y * bitmap->nBytesPerRow + x * bitmap->nBytesPerPixel;
    // color order in DIB is blue-green-red-alpha
    COLORREF c = 0;
    if (3 == bitmap->nBytesPerPixel) {
        c = RGB(pixel[2], pixel[1], pixel[0]);
    } else if (4 == bitmap->nBytesPerPixel) {
        c = RGB(pixel[2], pixel[1], pixel[0]);
    } else {
        ReportIf(true);
    }
    return c;
}

BitmapPixels* GetBitmapPixels(HBITMAP hbmp) {
    BitmapPixels* res = AllocStruct<BitmapPixels>();

    DIBSECTION info{};
    int nBytes = GetObject(hbmp, sizeof(info), &info);
    ReportIf(nBytes < sizeof(info.dsBm));
    Size size(info.dsBm.bmWidth, info.dsBm.bmHeight);

    res->size = size;
    res->hbmp = hbmp;

    if (nBytes >= sizeof(info.dsBm)) {
        res->pixels = (u8*)info.dsBm.bmBits;
    }

    // for mapped 32-bit DI bitmaps: directly access the pixel data
    if (res->pixels && 32 == info.dsBm.bmBitsPixel && size.dx * 4 == info.dsBm.bmWidthBytes) {
        res->nBytesPerPixel = 4;
        res->nBytesPerRow = info.dsBm.bmWidthBytes;
        res->nBytes = size.dx * size.dy * 4;
        return res;
    }

    // for mapped 24-bit DI bitmaps: directly access the pixel data
    if (res->pixels && 24 == info.dsBm.bmBitsPixel && info.dsBm.bmWidthBytes >= size.dx * 3) {
        res->nBytesPerPixel = 3;
        res->nBytesPerRow = info.dsBm.bmWidthBytes;
        res->nBytes = size.dx * size.dy * 4;
        return res;
    }

    // we don't support paletted DI bitmaps
    if (IsPalettedBitmap(info, nBytes)) {
        FinalizeBitmapPixels(res);
        return nullptr;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = size.dx;
    bmi.bmiHeader.biHeight = size.dy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC hdc = CreateCompatibleDC(nullptr);
    int bmpBytes = size.dx * size.dy * 4;
    ScopedMem<u8> bmpData((u8*)malloc(bmpBytes));
    ReportIf(!bmpData);

    if (!GetDIBits(hdc, hbmp, 0, size.dy, bmpData, &bmi, DIB_RGB_COLORS)) {
        DeleteDC(hdc);
        FinalizeBitmapPixels(res);
        return nullptr;
    }
    res->hdc = hdc;
    return res;
}

void UpdateBitmapColors(HBITMAP hbmp, COLORREF textColor, COLORREF bgColor, COLORREF linkColor, Vec<Rect>* skipRects,
                        bool keepChromatic) {
    if ((textColor & 0xFFFFFF) == WIN_COL_BLACK && (bgColor & 0xFFFFFF) == WIN_COL_WHITE && !linkColor && !skipRects) {
        return;
    }

    byte linkR = 0, linkG = 0, linkB = 0;
    bool recolorLinks = linkColor != 0;
    if (recolorLinks) {
        UnpackColor(linkColor, linkR, linkG, linkB);
    }

    auto isLikelyLinkPixel = [](u8 r, u8 g, u8 b) -> bool {
        int maxRG = r > g ? r : g;
        if (b < maxRG + 25) {
            return false;
        }
        if (b < 72) {
            return false;
        }
        int lum = (int(r) + g + b) / 3;
        if (lum > 230) {
            return false;
        }
        return true;
    };

    auto setLinkPixel = [&](u8* px) {
        px[0] = linkB;
        px[1] = linkG;
        px[2] = linkR;
    };

    // 公文 红头 / 红章: linear invert turns red into cyan/green.
    auto keepOfficialRed = [](u8 r, u8 g, u8 b, u8* pxB, u8* pxG, u8* pxR) -> bool {
        int maxC = r > g ? (r > b ? r : b) : (g > b ? g : b);
        int minC = r < g ? (r < b ? r : b) : (g < b ? g : b);
        if (maxC - minC < 28) {
            return false;
        }
        if (r <= g + 12 || r <= b + 12) {
            return false;
        }
        int lum = (int(r) * 54 + int(g) * 183 + int(b) * 19) >> 8;
        if (lum > 230) {
            return false;
        }
        if (g > 158 && b > 140) {
            return false;
        }
        int nr = (int)(r * 1.15f);
        int ng = (int)(g * 0.45f);
        int nb = (int)(b * 0.45f);
        if (nr > 255) {
            nr = 255;
        }
        if (ng > nr * 45 / 100) {
            ng = nr * 45 / 100;
        }
        if (nb > nr * 45 / 100) {
            nb = nr * 45 / 100;
        }
        *pxR = (u8)nr;
        *pxG = (u8)ng;
        *pxB = (u8)nb;
        return true;
    };

    // color order in DIB is blue-green-red-alpha
    byte rt, gt, bt;
    UnpackColor(textColor, rt, gt, bt);
    const int base[4] = {bt, gt, rt, 0};
    byte rb, gb, bb;
    UnpackColor(bgColor, rb, gb, bb);
    int const diff[4] = {(int)bb - base[0], (int)gb - base[1], (int)rb - base[2], 255};
    // sharpenAchromaticAfterRemap is for inverted (dark) remaps only; on light eye-care
    // gauze it floods white photo highlights into flat gray/white patches.
    bool invertedRemap = (int(rt) + int(gt) + int(bt)) > (int(rb) + int(gb) + int(bb));
    // Light custom paper (#98a2a7 and similar) is a per-channel scale. Blue and purple
    // shift because the background channels are not equal. Leave saturated pixels alone;
    // ink and paper (low chroma) still map onto the text↔background axis.
    auto keepChromaPixel = [&](u8 r, u8 g, u8 b) -> bool {
        if (!keepChromatic || invertedRemap) {
            return false;
        }
        int maxC = r > g ? (r > b ? r : b) : (g > b ? g : b);
        int minC = r < g ? (r < b ? r : b) : (g < b ? g : b);
        return maxC - minC > 28;
    };

    DIBSECTION info{};
    int ret = GetObject(hbmp, sizeof(info), &info);
    ReportIf(ret < sizeof(info.dsBm));
    Size size(info.dsBm.bmWidth, info.dsBm.bmHeight);

    auto skipPixel = [&](int x, int y) -> bool {
        if (!skipRects) {
            return false;
        }
        for (Rect& sr : *skipRects) {
            if (sr.Contains(x, y)) {
                return true;
            }
        }
        return false;
    };

    // After linear invert, mid-gray AA fringes stay mid-gray (halo on dark bg).
    // Sharpen in source luminance, then remap along theme text↔paper. Writing
    // grayscale of the remapped pixel used to crush Dracula paper (#282A36)
    // to near-black (#0D0D0D).
    auto sharpenAchromaticAfterRemap = [&](u8 srcR, u8 srcG, u8 srcB, u8* pxB, u8* pxG, u8* pxR) {
        int maxC = srcR > srcG ? (srcR > srcB ? srcR : srcB) : (srcG > srcB ? srcG : srcB);
        int minC = srcR < srcG ? (srcR < srcB ? srcR : srcB) : (srcG < srcB ? srcG : srcB);
        if (maxC - minC > 28) {
            return;
        }
        int srcLum = (int(srcR) * 54 + int(srcG) * 183 + int(srcB) * 19) >> 8;
        int t;
        if (srcLum < 128) {
            t = (srcLum * srcLum) / 128;
        } else {
            int inv = 255 - srcLum;
            t = 255 - (inv * inv) / 127;
        }
        *pxB = (u8)(base[0] + mul255(t, diff[0]));
        *pxG = (u8)(base[1] + mul255(t, diff[1]));
        *pxR = (u8)(base[2] + mul255(t, diff[2]));
    };

    // for mapped 32-bit DI bitmaps: directly access the pixel data
    if (ret >= sizeof(info.dsBm) && info.dsBm.bmBits && 32 == info.dsBm.bmBitsPixel &&
        size.dx * 4 == info.dsBm.bmWidthBytes) {
        int bmpBytes = size.dx * size.dy * 4;
        u8* bmpData = (u8*)info.dsBm.bmBits;
        for (int i = 0; i < bmpBytes; i += 4) {
            int x = (i / 4) % size.dx;
            int y = (i / 4) / size.dx;
            u8 b = bmpData[i];
            u8 g = bmpData[i + 1];
            u8 r = bmpData[i + 2];
            if (skipPixel(x, y)) {
                continue;
            }
            if (keepChromaPixel(r, g, b)) {
                continue;
            }
            if (recolorLinks && isLikelyLinkPixel(r, g, b)) {
                setLinkPixel(&bmpData[i]);
                continue;
            }
            if (invertedRemap && keepOfficialRed(r, g, b, &bmpData[i], &bmpData[i + 1], &bmpData[i + 2])) {
                continue;
            }
            for (int k = 0; k < 4; k++) {
                bmpData[i + k] = (u8)(base[k] + mul255(bmpData[i + k], diff[k]));
            }
            if (invertedRemap) {
                sharpenAchromaticAfterRemap(r, g, b, &bmpData[i], &bmpData[i + 1], &bmpData[i + 2]);
            }
        }
        return;
    }

    // for mapped 24-bit DI bitmaps: directly access the pixel data
    if (ret >= sizeof(info.dsBm) && info.dsBm.bmBits && 24 == info.dsBm.bmBitsPixel &&
        info.dsBm.bmWidthBytes >= size.dx * 3) {
        u8* bmpData = (u8*)info.dsBm.bmBits;
        for (int y = 0; y < size.dy; y++) {
            for (int x = 0; x < size.dx; x++) {
                u8* px = bmpData + y * info.dsBm.bmWidthBytes + x * 3;
                u8 b = px[0];
                u8 g = px[1];
                u8 r = px[2];
                if (skipPixel(x, y)) {
                    continue;
                }
                if (keepChromaPixel(r, g, b)) {
                    continue;
                }
                if (recolorLinks && isLikelyLinkPixel(r, g, b)) {
                    setLinkPixel(px);
                    continue;
                }
                if (invertedRemap && keepOfficialRed(r, g, b, &px[0], &px[1], &px[2])) {
                    continue;
                }
                for (int k = 0; k < 3; k++) {
                    px[k] = (u8)(base[k] + mul255(px[k], diff[k]));
                }
                if (invertedRemap) {
                    sharpenAchromaticAfterRemap(r, g, b, &px[0], &px[1], &px[2]);
                }
            }
        }
        return;
    }

    // for paletted DI bitmaps: only update the color palette
    if (sizeof(info) == ret && info.dsBmih.biBitCount && info.dsBmih.biBitCount <= 8) {
        ReportIf(info.dsBmih.biBitCount != 8);
        RGBQUAD palette[256];
        HDC hDC = CreateCompatibleDC(nullptr);
        DeleteObject(SelectObject(hDC, hbmp));
        uint num = GetDIBColorTable(hDC, 0, dimof(palette), palette);
        for (uint i = 0; i < num; i++) {
            u8 r = palette[i].rgbRed;
            u8 g = palette[i].rgbGreen;
            u8 b = palette[i].rgbBlue;
            if (keepChromaPixel(r, g, b)) {
                continue;
            }
            if (recolorLinks && isLikelyLinkPixel(r, g, b)) {
                palette[i].rgbRed = linkR;
                palette[i].rgbGreen = linkG;
                palette[i].rgbBlue = linkB;
                continue;
            }
            u8 kr, kg, kb;
            if (invertedRemap && keepOfficialRed(r, g, b, &kb, &kg, &kr)) {
                palette[i].rgbRed = kr;
                palette[i].rgbGreen = kg;
                palette[i].rgbBlue = kb;
                continue;
            }
            palette[i].rgbRed = (u8)(base[2] + mul255(palette[i].rgbRed, diff[2]));
            palette[i].rgbGreen = (u8)(base[1] + mul255(palette[i].rgbGreen, diff[1]));
            palette[i].rgbBlue = (u8)(base[0] + mul255(palette[i].rgbBlue, diff[0]));
        }
        if (num > 0) {
            SetDIBColorTable(hDC, 0, num, palette);
        }
        DeleteDC(hDC);
        return;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = size.dx;
    bmi.bmiHeader.biHeight = size.dy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC hDC = CreateCompatibleDC(nullptr);
    int bmpBytes = size.dx * size.dy * 4;
    ScopedMem<u8> bmpData((u8*)malloc(bmpBytes));
    ReportIf(!bmpData);

    if (GetDIBits(hDC, hbmp, 0, size.dy, bmpData, &bmi, DIB_RGB_COLORS)) {
        for (int i = 0; i < bmpBytes; i += 4) {
            int x = (i / 4) % size.dx;
            int y = (i / 4) / size.dx;
            u8 b = bmpData[i];
            u8 g = bmpData[i + 1];
            u8 r = bmpData[i + 2];
            if (skipPixel(x, y)) {
                continue;
            }
            if (keepChromaPixel(r, g, b)) {
                continue;
            }
            if (recolorLinks && isLikelyLinkPixel(r, g, b)) {
                setLinkPixel(&bmpData[i]);
                continue;
            }
            if (invertedRemap && keepOfficialRed(r, g, b, &bmpData[i], &bmpData[i + 1], &bmpData[i + 2])) {
                continue;
            }
            for (int k = 0; k < 4; k++) {
                bmpData[i + k] = (u8)(base[k] + mul255(bmpData[i + k], diff[k]));
            }
        }
        SetDIBits(hDC, hbmp, 0, size.dy, bmpData, &bmi, DIB_RGB_COLORS);
    }

    DeleteDC(hDC);
}

// create data for a .bmp file from this bitmap (if saved to disk, the HBITMAP
// can be deserialized with LoadImage(nullptr, ..., LD_LOADFROMFILE) and its
// dimensions determined again with GetBitmapSize(...))
ByteSlice SerializeBitmap(HBITMAP hbmp) {
    Size size = GetBitmapSize(hbmp);
    DWORD bmpHeaderLen = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFO);
    DWORD bmpBytes = ((size.dx * 3 + 3) / 4) * 4 * size.dy + bmpHeaderLen;
    u8* bmpData = AllocArray<u8>(bmpBytes);
    if (!bmpData) {
        return {};
    }

    BITMAPINFO* bmi = (BITMAPINFO*)(bmpData + sizeof(BITMAPFILEHEADER));
    bmi->bmiHeader.biSize = sizeof(bmi->bmiHeader);
    bmi->bmiHeader.biWidth = size.dx;
    bmi->bmiHeader.biHeight = size.dy;
    bmi->bmiHeader.biPlanes = 1;
    bmi->bmiHeader.biBitCount = 24;
    bmi->bmiHeader.biCompression = BI_RGB;

    HDC hDC = GetDC(nullptr);
    if (GetDIBits(hDC, hbmp, 0, size.dy, bmpData + bmpHeaderLen, bmi, DIB_RGB_COLORS)) {
        BITMAPFILEHEADER* bmpfh = (BITMAPFILEHEADER*)bmpData;
        bmpfh->bfType = MAKEWORD('B', 'M');
        bmpfh->bfOffBits = bmpHeaderLen;
        bmpfh->bfSize = bmpBytes;
    } else {
        free(bmpData);
        bmpData = nullptr;
    }
    ReleaseDC(nullptr, hDC);

    return {(u8*)bmpData, bmpBytes};
}

HBITMAP CreateMemoryBitmap(Size size, HANDLE* hDataMapping) {
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = size.dx;
    bmi.bmiHeader.biHeight = -size.dy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biCompression = BI_RGB;
    // trading speed for memory (32 bits yields far better performance)
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biSizeImage = size.dx * 4 * size.dy;

    void* data = nullptr;
    if (hDataMapping && !*hDataMapping) {
        *hDataMapping =
            CreateFileMapping(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, bmi.bmiHeader.biSizeImage, nullptr);
    }
    return CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &data, hDataMapping ? *hDataMapping : nullptr, 0);
}

// render the bitmap into the target rectangle (streching and skewing as requird)
bool BlitHBITMAP(HBITMAP hbmp, HDC hdc, Rect target) {
    HDC bmpDC = CreateCompatibleDC(hdc);
    if (!bmpDC) {
        return false;
    }

    BITMAP bi{};
    GetObject(hbmp, sizeof(BITMAP), &bi);
    int dx = bi.bmWidth;
    int dy = bi.bmHeight;

    HGDIOBJ oldBmp = SelectObject(bmpDC, hbmp);
    if (!oldBmp) {
        DeleteDC(bmpDC);
        return false;
    }
    SetStretchBltMode(hdc, HALFTONE);
    int x = target.x;
    int y = target.y;
    int tdx = target.dx;
    int tdy = target.dy;
    bool ok = StretchBlt(hdc, x, y, tdx, tdy, bmpDC, 0, 0, dx, dy, SRCCOPY);
    SelectObject(bmpDC, oldBmp);
    DeleteDC(bmpDC);
    return ok;
}

// This is meant to measure program startup time from the user perspective.
// One place to measure it is at the beginning of WinMain().
// Another place is on the first run of WM_PAINT of the message loop of main window.
double GetProcessRunningTime() {
    FILETIME currTime, startTime, d1, d2, d3;
    GetSystemTimeAsFileTime(&currTime);
    HANDLE hproc = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, GetCurrentProcessId());
    double timeInMs = 0;
    if (!hproc) {
        return 0;
    }
    if (GetProcessTimes(hproc, &startTime, &d1, &d2, &d3)) {
        ULARGE_INTEGER start = FileTimeToLargeInteger(startTime);
        ULARGE_INTEGER curr = FileTimeToLargeInteger(currTime);
        ULONGLONG diff = curr.QuadPart - start.QuadPart;
        // FILETIME is in 100 ns chunks
        timeInMs = ((double)(diff * 100)) / (double)1000000;
    }
    CloseHandle(hproc);
    return timeInMs;
}

bool IsValidHandle(HANDLE h) {
    return !(h == nullptr || h == INVALID_HANDLE_VALUE);
}

// close handle returned by FindFirstFile()
bool SafeFindClose(HANDLE* hPtr) {
    HANDLE h = *hPtr;
    if (!IsValidHandle(h)) {
        *hPtr = nullptr;
        return false;
    }
    BOOL ok = FindClose(h);
    *hPtr = nullptr;
    return !!ok;
}

// This is just to satisfy /analyze. CloseHandle(nullptr) works perfectly fine
// but /analyze complains anyway
bool SafeCloseHandle(HANDLE* hPtr) {
    HANDLE h = *hPtr;
    if (!IsValidHandle(h)) {
        *hPtr = nullptr;
        return false;
    }
    BOOL ok = CloseHandle(h);
    *hPtr = nullptr;
    return !!ok;
}

// based on http://mdb-blog.blogspot.com/2013/01/nsis-lunch-program-as-user-from-uac.html
// uses $WINDIR\explorer.exe to launch cmd
// Other promising approaches:
// - http://blogs.msdn.com/b/oldnewthing/archive/2013/11/18/10468726.aspx
// - http://brandonlive.com/2008/04/27/getting-the-shell-to-run-an-application-for-you-part-2-how/
// - http://www.codeproject.com/Articles/23090/Creating-a-process-with-Medium-Integration-Level-f
// Approaches tried but didn't work:
// - http://stackoverflow.com/questions/3298611/run-my-program-asuser
// - using CreateProcessAsUser() with hand-crafted token
// It'll always run the process, might fail to run non-elevated if fails to find explorer.exe
// Also, if explorer.exe is running elevated, it'll probably run elevated as well.
void RunNonElevated(const char* exePath) {
    if (!file::Exists(exePath)) {
        logf("RunNonElevated: file '%s' doesn't exist\n", exePath);
        return;
    }
    logf("RunNonElevated: '%s'\n", exePath);
    TempStr cmd = nullptr;
    char* explorerPath = nullptr;
    WCHAR buf[MAX_PATH] = {};
    uint res = GetWindowsDirectoryW(buf, dimof(buf));
    if (0 == res || res >= dimof(buf)) {
        goto Run;
    }
    explorerPath = ToUtf8Temp(buf);
    explorerPath = path::JoinTemp(explorerPath, "explorer.exe");
    if (!file::Exists(explorerPath)) {
        goto Run;
    }
    cmd = str::FormatTemp("\"%s\" \"%s\"", explorerPath, exePath);
Run:
    HANDLE h = LaunchProcessInDir(cmd ? cmd : exePath);
    SafeCloseHandle(&h);
}

void ResizeHwndToClientArea(HWND hwnd, int dx, int dy, bool hasMenu) {
    WINDOWINFO wi{};
    wi.cbSize = sizeof(wi);
    ::GetWindowInfo(hwnd, &wi);

    RECT r{};
    r.right = dx;
    r.bottom = dy;
    DWORD style = wi.dwStyle;
    DWORD exStyle = wi.dwExStyle;
    AdjustWindowRectEx(&r, style, hasMenu, exStyle);
    if ((dx == RectDx(wi.rcClient)) && (dy == RectDy(wi.rcClient))) {
        return;
    }

    dx = RectDx(r);
    dy = RectDy(r);
    int x = wi.rcWindow.left;
    int y = wi.rcWindow.top;
    MoveWindow(hwnd, x, y, dx, dy, TRUE);
}

// -1 to use existing value
void ResizeWindow(HWND hwnd, int dx, int dy) {
    RECT rc;
    GetWindowRect(hwnd, &rc);
    if (dx == -1) {
        dx = RectDx(rc);
    }
    if (dy == -1) {
        dy = RectDy(rc);
    }
    SetWindowPos(hwnd, nullptr, 0, 0, dx, dy, SWP_NOMOVE | SWP_NOZORDER);
}

void MessageBoxWarningSimple(HWND hwnd, const WCHAR* msg, const WCHAR* title) {
    uint type = MB_OK | MB_ICONEXCLAMATION;
    if (!title) {
        title = L"Warning";
    }
    NativeMessageBox(hwnd, msg, title, type);
}

void MessageBoxNYI(HWND hwnd) {
    MessageBoxWarningSimple(hwnd, L"Not Yet Implemented!", L"NYI");
}

void VariantInitBstr(VARIANT& urlVar, const WCHAR* s) {
    VariantInit(&urlVar);
    urlVar.vt = VT_BSTR;
    urlVar.bstrVal = SysAllocString(s);
}

static HDDEDATA CALLBACK DdeCallback(UINT, UINT, HCONV, HSZ, HSZ, HDDEDATA, ULONG_PTR, ULONG_PTR) {
    return nullptr;
}

bool DDEExecute(const WCHAR* server, const WCHAR* topic, const WCHAR* command) {
    DWORD inst = 0;
    HSZ hszServer = nullptr, hszTopic = nullptr;
    HCONV hconv = nullptr;
    bool ok = false;
    uint result = 0;
    DWORD cbLen = 0;
    HDDEDATA answer;

    ReportIf(str::Len(command) >= INT_MAX - 1);
    if (str::Len(command) >= INT_MAX - 1) {
        return false;
    }

    result = DdeInitializeW(&inst, DdeCallback, APPCMD_CLIENTONLY, 0);
    if (result != DMLERR_NO_ERROR) {
        return false;
    }

    hszServer = DdeCreateStringHandleW(inst, server, CP_WINNEUTRAL);
    if (!hszServer) {
        goto Exit;
    }
    hszTopic = DdeCreateStringHandleW(inst, topic, CP_WINNEUTRAL);
    if (!hszTopic) {
        goto Exit;
    }
    hconv = DdeConnect(inst, hszServer, hszTopic, nullptr);
    if (!hconv) {
        goto Exit;
    }

    cbLen = ((DWORD)str::Len(command) + 1) * sizeof(WCHAR);
    answer = DdeClientTransaction((BYTE*)command, cbLen, hconv, nullptr, CF_UNICODETEXT, XTYP_EXECUTE, 10000, nullptr);
    if (answer) {
        DdeFreeDataHandle(answer);
        ok = true;
    }

Exit:
    if (hconv) {
        DdeDisconnect(hconv);
    }
    if (hszTopic) {
        DdeFreeStringHandle(inst, hszTopic);
    }
    if (hszServer) {
        DdeFreeStringHandle(inst, hszServer);
    }
    DdeUninitialize(inst);

    return ok;
}

// given r,  sets r1, r2 and r3 so that:
//  [         r       ]
//  [ r1 ][  r2 ][ r3 ]
//        ^     ^
//        y     y+dy
void DivideRectV(const RECT& r, int x, int dx, RECT& r1, RECT& r2, RECT& r3) {
    r1 = r2 = r3 = r;
    r1.right = x;
    r2.left = x;
    r2.right = x + dx;
    r3.left = x + dx + 1;
}

// like DivideRectV
void DivideRectH(const RECT& r, int y, int dy, RECT& r1, RECT& r2, RECT& r3) {
    r1 = r2 = r3 = r;
    r1.bottom = y;
    r2.top = y;
    r2.bottom = y + dy;
    r3.top = y + dy + 1;
}

void RectInflateTB(RECT& r, int top, int bottom) {
    r.top += top;
    r.bottom += bottom;
}

static LPWSTR knownCursorIds[] = {IDC_ARROW,  IDC_IBEAM,    IDC_HAND,     IDC_SIZEALL, IDC_SIZEWE,
                                  IDC_SIZENS, IDC_SIZENWSE, IDC_SIZENESW, IDC_NO,      IDC_CROSS};

static HCURSOR cachedCursors[dimof(knownCursorIds)]{};
// True when cachedCursors[i] came from CreateIconIndirect and must be destroyed.
// LoadCursor cursors are shared and must not be passed to DestroyCursor.
static bool cachedCursorOwned[dimof(knownCursorIds)]{};

static int GetCursorIndex(LPWSTR cursorId) {
    int n = (int)dimof(knownCursorIds);
    for (int i = 0; i < n; i++) {
        if (cursorId == knownCursorIds[i]) {
            return i;
        }
    }
    return -1;
}

#if 0
static const char* cursorNames =
    "IDC_ARROW\0IDC_BEAM\0IDC_HAND\0IDC_SIZEALL\0IDC_SIZEWE\0IDC_SIZENS\0IDC_SIZENWSE\0IDC_SIZENESW\0IDC_NO\0IDC_CROSS\0";

static const char* GetCursorName(LPWSTR cursorId) {
    int i = GetCursorIndex(cursorId);
    if (i == -1) {
        return "unknown";
    }
    return seqstrings::IdxToStr(cursorNames, i);
}

static void LogCursor(LPWSTR cursorId) {
    static int n = 0;
    const char* name = GetCursorName(cursorId);
    logf("SetCursor %s 0x%x %d\n", name, (int)(intptr_t)cursorId, n);
    n++;
}
#else
static void LogCursor(LPWSTR) {
    // no-op
}
#endif

// The size-cursor glyph sits in the corner of the 32x32 bitmap. The system
// hotspot is already the center of that arrow. Moving it to the bitmap center
// draws the arrow up and to the left of the pointer.
HCURSOR GetCachedCursor(LPWSTR cursorId) {
    int i = GetCursorIndex(cursorId);
    ReportIf(i < 0);
    if (i < 0) {
        return nullptr;
    }
    if (nullptr == cachedCursors[i]) {
        cachedCursors[i] = LoadCursor(nullptr, cursorId);
        cachedCursorOwned[i] = false;
        ReportIf(cachedCursors[i] == nullptr);
    }
    return cachedCursors[i];
}

void SetCursorCached(LPWSTR cursorId) {
    LogCursor(cursorId);
    HCURSOR c = GetCachedCursor(cursorId);
    HCURSOR prevCursor = GetCursor();
    if (c == prevCursor) {
        return;
    }
    SetCursor(c);
}

// Distance from the <-> hotspot to the farther tip of the drawn arrow.
// The hotspot is the pointer; the tips sit to either side of it.
static int gSizeWeReach = 0;
static int gSizeWeReachCursorPx = 0;

int SizeWeCursorReachPx() {
    int cursorPx = GetSystemMetrics(SM_CXCURSOR);
    if (cursorPx < 16) {
        cursorPx = 32;
    }
    if (gSizeWeReach > 0 && gSizeWeReachCursorPx == cursorPx) {
        return gSizeWeReach;
    }
    HCURSOR cur = GetCachedCursor(IDC_SIZEWE);
    int fallback = cursorPx / 4;
    if (!cur) {
        return fallback;
    }
    ICONINFO info{};
    if (!GetIconInfo(cur, &info)) {
        return fallback;
    }
    int reach = fallback;
    int side = cursorPx;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = side;
    bi.bmiHeader.biHeight = -side;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP dib = screen ? CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    HDC mem = dib ? CreateCompatibleDC(screen) : nullptr;
    HGDIOBJ old = nullptr;
    if (mem) {
        old = SelectObject(mem, dib);
    }
    // Magenta background. Whatever DrawIconEx changes is part of the arrow.
    if (mem && bits) {
        RECT fill{0, 0, side, side};
        HBRUSH mag = CreateSolidBrush(RGB(255, 0, 255));
        FillRect(mem, &fill, mag);
        DeleteObject(mag);
        DrawIconEx(mem, 0, 0, cur, side, side, 0, nullptr, DI_NORMAL);
        int hot = (int)info.xHotspot;
        int best = 0;
        u8* pix = (u8*)bits;
        for (int y = 0; y < side; y++) {
            for (int x = 0; x < side; x++) {
                u8* p = pix + ((size_t)y * (size_t)side + (size_t)x) * 4;
                if (p[0] > 250 && p[1] < 8 && p[2] > 250) {
                    continue;
                }
                int dx = x - hot;
                if (dx < 0) {
                    dx = -dx;
                }
                if (dx > best) {
                    best = dx;
                }
            }
        }
        if (best > 0) {
            reach = best;
        }
    }
    if (mem) {
        if (old) {
            SelectObject(mem, old);
        }
        DeleteDC(mem);
    }
    if (dib) {
        DeleteObject(dib);
    }
    if (screen) {
        ReleaseDC(nullptr, screen);
    }
    if (info.hbmMask) {
        DeleteObject(info.hbmMask);
    }
    if (info.hbmColor) {
        DeleteObject(info.hbmColor);
    }
    if (reach < 4) {
        reach = fallback;
    }
    gSizeWeReach = reach;
    gSizeWeReachCursorPx = cursorPx;
    return reach;
}

void DeleteCachedCursors() {
    gSizeWeReach = 0;
    gSizeWeReachCursorPx = 0;
    for (int i = 0; i < dimof(knownCursorIds); i++) {
        HCURSOR cur = cachedCursors[i];
        if (cur && cachedCursorOwned[i]) {
            DestroyCursor(cur);
        }
        cachedCursors[i] = nullptr;
        cachedCursorOwned[i] = false;
    }
}

// 0 - metric (centimeters etc.)
// 1 - imperial (inches etc.)
// this triggers drmemory. Force no inlining so that it's easy to write a
// localized suppression
__declspec(noinline) int GetMeasurementSystem() {
    WCHAR unitSystem[2]{};
    GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_IMEASURE, unitSystem, dimof(unitSystem));
    if (unitSystem[0] == '0') {
        return 0;
    }
    return 1;
}

// ask for getting WM_MOUSELEAVE for the window
// returns true if started tracking
bool TrackMouseLeave(HWND hwnd) {
    TRACKMOUSEEVENT tme{};
    tme.cbSize = sizeof(TRACKMOUSEEVENT);
    tme.dwFlags = TME_QUERY;
    tme.hwndTrack = hwnd;
    TrackMouseEvent(&tme);
    if (0 != (tme.dwFlags & TME_LEAVE)) {
        // is already tracking
        return false;
    }
    tme.dwFlags = TME_LEAVE;
    tme.hwndTrack = hwnd;
    TrackMouseEvent(&tme);
    return true;
}

// http://blogs.msdn.com/b/oldnewthing/archive/2004/10/25/247180.aspx
EXTERN_C IMAGE_DOS_HEADER __ImageBase;

// A convenient way to grab the same value as HINSTANCE passed to WinMain
HINSTANCE GetInstance() {
    return (HINSTANCE)&__ImageBase;
}

Size ButtonGetIdealSize(HWND hwnd) {
    // adjust to real size and position to the right
    SIZE s{};
    Button_GetIdealSize(hwnd, &s);
    // add padding
    int xPadding = DpiScale(hwnd, 8 * 2);
    int yPadding = DpiScale(hwnd, 2 * 2);
    s.cx += xPadding;
    s.cy += yPadding;
    Size res = {s.cx, s.cy};
    return res;
}

constexpr int kResourceNotFound = -1;

bool LockDataResource(int resId, LoadedDataResource* res) {
    if (res->dataSize != 0) {
        return res->dataSize != kResourceNotFound;
    }

    auto h = GetModuleHandleW(nullptr);
    WCHAR* name = MAKEINTRESOURCEW(resId);
    HRSRC resSrc = FindResourceW(h, name, RT_RCDATA);
    if (!resSrc) {
        res->dataSize = kResourceNotFound;
        return false;
    }
    HGLOBAL hres = LoadResource(nullptr, resSrc);
    if (!hres) {
        res->dataSize = kResourceNotFound;
        return false;
    }
    res->data = (const u8*)LockResource(hres);
    res->dataSize = (int)SizeofResource(nullptr, resSrc);
    return true;
}

bool IsValidDelayType(int type) {
    switch (type) {
        case TTDT_AUTOPOP:
        case TTDT_INITIAL:
        case TTDT_RESHOW:
        case TTDT_AUTOMATIC:
            return true;
    }
    return false;
}

void HwndSetText(HWND hwnd, const char* sv) {
    // can be called before a window is created
    if (!hwnd) {
        return;
    }
    if (str::IsEmpty(sv)) {
        SendMessageW(hwnd, WM_SETTEXT, 0, (LPARAM)L"");
        return;
    }
    TempWStr ws = ToWStrTemp(sv);
    SendMessageW(hwnd, WM_SETTEXT, 0, (LPARAM)ws);
}

void HwndSetDlgItemText(HWND hDlg, int itemID, const char* s) {
    TempWStr ws = ToWStrTemp(s);
    SetDlgItemTextW(hDlg, itemID, ws);
}

// hwnd should be Combo Box control
void CbAddString(HWND hwnd, const char* s) {
    TempWStr ws = ToWStrTemp(s);
    SendMessageW(hwnd, CB_ADDSTRING, 0, (LPARAM)ws);
}

// hwnd should be Combo Box control
void CbSetCurrentSelection(HWND hwnd, int selIdx) {
    SendMessageW(hwnd, CB_SETCURSEL, (WPARAM)selIdx, 0);
}

// https://docs.microsoft.com/en-us/windows/win32/winmsg/wm-seticon
HICON HwndSetIcon(HWND hwnd, HICON icon) {
    if (!hwnd || !icon) {
        return nullptr;
    }
    HICON res = (HICON)SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);
    // also set the small icon, otherwise the title bar and taskbar button
    // fall back to the generic application icon for windows whose class
    // doesn't register a small icon (e.g. the annotation editor)
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icon);
    return res;
}

// https://docs.microsoft.com/en-us/windows/win32/winmsg/wm-geticon
HICON HwndGetIcon(HWND hwnd) {
    HICON res = (HICON)SendMessageW(hwnd, WM_GETICON, ICON_BIG, 0);
    return res;
}

// schedule WM_PAINT at window's leasure
void HwndScheduleRepaint(HWND hwnd) {
    if (!hwnd || !::IsWindow(hwnd)) {
        return;
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

// do WM_PAINT immediately
void HwndRepaintNow(HWND hwnd) {
    if (!hwnd || !::IsWindow(hwnd)) {
        return;
    }
    InvalidateRect(hwnd, nullptr, FALSE);
    // send WM_PAINT right away (normally would wait for empty msg queue)
    UpdateWindow(hwnd);
}

void HwndSetFont(HWND hwnd, HFONT font) {
    if (!hwnd || !font) {
        return;
    }
    SetWindowFont(hwnd, font, TRUE);
}

void HwndSetTreeFontForDpi(HWND hwndTree, HFONT font, int dpi) {
    if (!hwndTree || !font) {
        return;
    }
    if (dpi <= 0) {
        dpi = DpiGet(hwndTree);
    }
    HwndSetFont(hwndTree, font);
    ScopedGetDC dc(hwndTree);
    if (!dc) {
        return;
    }
    ScopedSelectFont sel(dc, font);
    TEXTMETRICW tm{};
    if (!GetTextMetricsW(dc, &tm)) {
        return;
    }
    int itemH = tm.tmHeight + tm.tmExternalLeading + MulDiv(2, dpi, 96);
    SendMessageW(hwndTree, TVM_SETITEMHEIGHT, (WPARAM)itemH, 0);
}

void HwndSetTreeFont(HWND hwndTree, HFONT font) {
    HwndSetTreeFontForDpi(hwndTree, font, DpiGet(hwndTree));
}

HFONT HwndGetFont(HWND hwnd) {
    if (!hwnd) {
        return nullptr;
    }
    auto res = GetWindowFont(hwnd);
    return res;
}

// change size of the window to have a given client size
void HwndResizeClientSize(HWND hwnd, int dx, int dy) {
    Rect rc = WindowRect(hwnd);
    int x = rc.x;
    int y = rc.y;
    DWORD style = GetWindowStyle(hwnd);
    DWORD exStyle = GetWindowExStyle(hwnd);
    RECT r = {x, y, x + dx, y + dy};
    BOOL ok = AdjustWindowRectEx(&r, style, false, exStyle);
    ReportIf(!ok);
    int dx2 = RectDx(r);
    int dy2 = RectDy(r);
    ok = SetWindowPos(hwnd, nullptr, 0, 0, dx2, dy2, SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOREPOSITION);
    ReportIf(!ok);
}

// position hwnd on the right of hwndRelative
void HwndPositionToTheRightOf(HWND hwnd, HWND hwndRelative) {
    Rect rHwnd = WindowRect(hwnd);
    Rect rHwndRelative = WindowRect(hwndRelative);
    rHwnd.x = rHwndRelative.x + rHwndRelative.dx;
    rHwnd.y = rHwndRelative.y;
    // position hwnd vertically in the middle of hwndRelative
    int dyDiff = rHwndRelative.dy - rHwnd.dy;
    if (dyDiff > 0) {
        rHwnd.y += dyDiff / 2;
    }
    Rect r = ShiftRectToWorkArea(rHwnd, hwndRelative, true);
    SetWindowPos(hwnd, nullptr, r.x, r.y, 0, 0, SWP_NOZORDER | SWP_NOSIZE);
}

// Dock hwnd against the right of hwndRelative.
// Maximized main window: overlay the right side (raised above the frame).
// Otherwise: place flush outside to the right, clamped to the main window's monitor.
void HwndDockToRightOf(HWND hwnd, HWND hwndRelative, int preferredWidth) {
    if (!hwnd || !hwndRelative || !IsWindow(hwnd) || !IsWindow(hwndRelative)) {
        return;
    }

    Rect frame = WindowRect(hwndRelative);
    Rect annot = WindowRect(hwnd);
    int minWidth = DpiScale(hwnd, 200);
    int defaultWidth = DpiScale(hwnd, 460);
    int width = preferredWidth > 0 ? preferredWidth : annot.dx;
    if (width < minWidth) {
        width = defaultWidth;
    }

    bool maximized = IsZoomed(hwndRelative) != FALSE;
    Rect r;
    if (maximized) {
        width = std::min(width, std::max(minWidth, frame.dx));
        r = {frame.x + frame.dx - width, frame.y, width, frame.dy};
    } else {
        // Use visible right edge so Win10/11 shadow borders do not push the window
        // onto the next monitor; then clamp width to the main monitor work area.
        Rect mainVis = WindowVisibleRect(hwndRelative);
        Rect annotWin = WindowRect(hwnd);
        Rect annotVis = WindowVisibleRect(hwnd);
        int padL = annotVis.x - annotWin.x;
        int padR = annotWin.Right() - annotVis.Right();

        Rect work = GetWorkAreaRect(mainVis, hwndRelative);
        int workRight = work.x + work.dx;
        int visX = mainVis.Right();
        int visWidth = width - padL - padR;
        if (visWidth < minWidth) {
            visWidth = minWidth;
            width = visWidth + padL + padR;
        }
        if (visX + visWidth > workRight) {
            visWidth = workRight - visX;
        }
        if (visWidth < minWidth) {
            visWidth = minWidth;
            visX = workRight - visWidth;
        }
        r = {visX - padL, frame.y, visWidth + padL + padR, frame.dy};
    }

    HWND insertAfter = maximized ? HWND_TOP : nullptr;
    UINT flags = SWP_NOACTIVATE;
    if (!maximized) {
        flags |= SWP_NOZORDER;
    }
    SetWindowPos(hwnd, insertAfter, r.x, r.y, r.dx, r.dy, flags);
}

void HwndPositionInCenterOf(HWND hwnd, HWND hwndRelative) {
    Rect rRelative = WindowRect(hwndRelative);
    Rect r = WindowRect(hwnd);
    int x = rRelative.x + (rRelative.dx / 2) - (r.dx / 2);
    int y = rRelative.y + (rRelative.dy / 2) - (r.dy / 2);

    Rect r2 = {x, y, r.dx, r.dy};
    r = ShiftRectToWorkArea(r2, hwndRelative, true);
    SetWindowPos(hwnd, nullptr, r.x, r.y, 0, 0, SWP_NOZORDER | SWP_NOSIZE);
}

void HwndSendCommand(HWND hwnd, int cmdId, LPARAM lp) {
    SendMessageW(hwnd, WM_COMMAND, (WPARAM)cmdId, lp);
}

void HwndPostCommand(HWND hwnd, int cmdId, LPARAM lp) {
    PostMessageW(hwnd, WM_COMMAND, (WPARAM)cmdId, lp);
}

void HwndDestroyWindowSafe(HWND* hwndPtr) {
    auto hwnd = *hwndPtr;
    *hwndPtr = nullptr;

    if (!hwnd || !::IsWindow(hwnd)) {
        return;
    }
    ::DestroyWindow(hwnd);
}

void TbSetButtonInfoById(HWND hwnd, int buttonId, TBBUTTONINFO* info) {
    auto res = SendMessageW(hwnd, TB_SETBUTTONINFO, buttonId, (LPARAM)info);
    ReportDebugIf(0 == res);
}

void TbGetPadding(HWND hwnd, int* padX, int* padY) {
    DWORD res = (DWORD)SendMessageW(hwnd, TB_GETPADDING, 0, 0);
    *padX = (int)LOWORD(res);
    *padY = (int)HIWORD(res);
}

void TbSetPadding(HWND hwnd, int padX, int padY) {
    LPARAM lp = MAKELPARAM(padX, padY);
    auto res = SendMessageW(hwnd, TB_SETPADDING, 0, lp);
    ReportIf(0 == res);
}

// https://docs.microsoft.com/en-us/windows/win32/controls/tb-getrect
void TbGetRectById(HWND hwnd, int buttonId, RECT* r) {
    if (!hwnd) {
        return;
    }
    auto res = SendMessageW(hwnd, TB_GETRECT, buttonId, (LPARAM)r);
    if (res == 0) {
        logf("TbGetRect: hwnd=0x%p, buttonId: %d pos: (%d, %d) size: (%d, %d)\n", hwnd, buttonId, r->left, r->top,
             RectDx(*r), RectDy(*r));
        LogLastError();
    }
}

void TbGetRectByIdx(HWND hwnd, int buttonIdx, RECT* rc) {
    if (!hwnd) {
        return;
    }
    auto res = SendMessageW(hwnd, TB_GETITEMRECT, buttonIdx, (LPARAM)rc);
    if (res == 0) {
        logf("TbGetRectByIdx: hwnd=0x%p, buttonId: %d\n", hwnd, buttonIdx);
        LogLastError();
    }
}

void TbGetMetrics(HWND hwnd, TBMETRICS* metrics) {
    LPARAM lp = (LPARAM)metrics;
    SendMessageW(hwnd, TB_GETMETRICS, 0, lp);
}

void TbSetMetrics(HWND hwnd, TBMETRICS* metrics) {
    LPARAM lp = (LPARAM)metrics;
    SendMessageW(hwnd, TB_SETMETRICS, 0, lp);
}

bool DeleteObjectSafe(HGDIOBJ* h) {
    if (!h || !*h) {
        return false;
    }
    auto res = ::DeleteObject(*h);
    *h = nullptr;
    return ToBool(res);
}

bool DeleteBrushSafe(HBRUSH* br) {
    return DeleteObjectSafe((HGDIOBJ*)br);
}

bool DestroyIconSafe(HICON* h) {
    if (!h || !*h) {
        return false;
    }
    auto res = ::DestroyIcon(*h);
    *h = nullptr;
    return ToBool(res);
}

int HdcDrawText(HDC hdc, const char* s, RECT* r, uint fmt, HFONT font) {
    if (!s) {
        return 0;
    }
    TempWStr ws = ToWStrTemp(s);
    if (!ws) {
        return 0;
    }
    int cch = (int)str::Len(ws);
    ScopedSelectFont f(hdc, font);
    return DrawTextW(hdc, ws, cch, r, fmt);
}

int HdcDrawText(HDC hdc, const char* s, const Rect& r, uint fmt, HFONT font) {
    RECT r2 = ToRECT(r);
    return HdcDrawText(hdc, s, &r2, fmt, font);
}

int HdcDrawText(HDC hdc, const char* s, const Point& pos, uint fmt, HFONT font) {
    Rect r = {pos.x, pos.y, 0, 0};
    RECT r2 = ToRECT(r);
    return HdcDrawText(hdc, s, &r2, fmt, font);
}

// uses the same logic as HdcDrawText
Size HdcMeasureText(HDC hdc, const char* s, uint fmt, HFONT font) {
    fmt |= DT_CALCRECT;
    TempWStr ws = ToWStrTemp(s);
    if (!ws) {
        return {};
    }

    ScopedSelectFont f(hdc, font);
    HGDIOBJ origFont = nullptr;
    if (font) {
        origFont = SelectObject(hdc, font);
    }
    int sLen = (int)str::Len(ws);
    // pick a very large area
    // TODO: allow limiting by dx
    RECT rc{0, 0, 4096, 4096};
    int dy = DrawTextW(hdc, ws, sLen, &rc, fmt);
    if (font) {
        SelectObject(hdc, origFont);
    }
    if (0 == dy) {
        return {};
    }
    int dx = RectDx(rc);
    int dy2 = RectDy(rc);
    if (dy2 > dy) {
        dy = dy2;
    }
    return Size(dx, dy);
}

Size HdcMeasureText(HDC hdc, const char* s, HFONT font) {
    // DT_LEFT - left-aligned
    // DT_NOCLIP - is faster, no clipping
    // DT_NOPREFIX - doesn't process & to underline next char
    uint fmt = DT_LEFT | DT_NOCLIP | DT_NOPREFIX;
    return HdcMeasureText(hdc, s, fmt, font);
}

void DrawCenteredText(HDC hdc, const Rect r, const char* txt, bool isRTL) {
    TempWStr ws = ToWStrTemp(txt);
    int prevMode = SetBkMode(hdc, TRANSPARENT);
    RECT tmpRect = ToRECT(r);
    uint format = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
    if (isRTL) {
        format |= DT_RTLREADING;
    }
    DrawTextW(hdc, ws, -1, &tmpRect, format);
    if (prevMode != 0) {
        SetBkMode(hdc, prevMode);
    }
}

/* Return size of a text <txt> in a given <hwnd>, taking into account its font */
static Size HwndMeasureText(HWND hwnd, const WCHAR* txt, HFONT font) {
    if (!txt || !*txt) {
        return Size{};
    }
    AutoReleaseDC dc(hwnd);
    /* GetWindowDC() returns dc with default state, so we have to first set
       window's current font into dc */
    if (font == nullptr) {
        font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
    }
    ScopedSelectFont prev(dc, font);

    RECT r{};
    // TODO: DT_EDITCONTROL is probably not correct here
    // TODO: what about DT_NOPREFIX?
    uint fmt = DT_CALCRECT | DT_LEFT | DT_NOCLIP | DT_EDITCONTROL;
    size_t txtLen = str::Len(txt);
    DrawTextExW(dc, (WCHAR*)txt, (int)txtLen, &r, fmt, nullptr);

    int dx = RectDx(r);
    int dy = RectDy(r);
    return {dx, dy};
}

Size HwndMeasureTextWrapped(HWND hwnd, const char* txt, HFONT font, int maxDx) {
    if (!txt || !*txt) {
        return Size{};
    }
    if (maxDx <= 0) {
        return HwndMeasureText(hwnd, txt, font);
    }
    AutoReleaseDC dc(hwnd);
    if (font == nullptr) {
        font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
    }
    ScopedSelectFont prev(dc, font);
    TempWStr sw = ToWStrTemp(txt);
    RECT r{0, 0, maxDx, 0};
    uint fmt = DT_CALCRECT | DT_LEFT | DT_NOPREFIX | DT_WORDBREAK | DT_EDITCONTROL;
    if (HwndIsRtl(hwnd)) {
        fmt |= DT_RTLREADING;
    }
    DrawTextExW(dc, sw, -1, &r, fmt, nullptr);
    return {RectDx(r), RectDy(r)};
}

/* Return size of a text <txt> in a given <hwnd>, taking into account its font */
Size HwndMeasureText(HWND hwnd, const char* txt, HFONT font) {
    if (!txt || !*txt) {
        return Size{};
    }
    TempWStr sw = ToWStrTemp(txt);
    return HwndMeasureText(hwnd, sw, font);
}

// return approximate height of font in pixels
int FontDyPx(HWND hwnd, HFONT hfont) {
    Size s = HwndMeasureText(hwnd, "A", hfont);
    return s.dy;
}

void TreeViewExpandRecursively(HWND hTree, HTREEITEM hItem, uint flag, bool subtree) {
    while (hItem) {
        TreeView_Expand(hTree, hItem, flag);
        HTREEITEM child = TreeView_GetChild(hTree, hItem);
        if (child) {
            TreeViewExpandRecursively(hTree, child, flag, false);
        }
        if (subtree) {
            break;
        }
        hItem = TreeView_GetNextSibling(hTree, hItem);
    }
}

void AddPathToRecentDocs(const char* path) {
    WCHAR* pathW = ToWStrTemp(path);
    SHAddToRecentDocs(SHARD_PATH, pathW);
}

TempStr HGLOBALToStrTemp(HGLOBAL h, bool isUnicode) {
    void* mem = GlobalLock(h);
    if (!mem) {
        return nullptr;
    }

    TempStr res;
    if (isUnicode) {
        res = ToUtf8Temp((WCHAR*)mem);
    } else {
        res = str::DupTemp((char*)mem);
    }
    GlobalUnlock(h);
    return res;
}

HGLOBAL MemToHGLOBAL(void* src, int n, UINT flags) {
    HGLOBAL h = GlobalAlloc(flags, n);
    if (!h) {
        return 0;
    }
    void* d = GlobalLock(h);
    if (d) {
        memcpy(d, src, n);
    }
    GlobalUnlock(h);
    return h;
}

HGLOBAL StrToHGLOBAL(const char* s, UINT flags) {
    int cb = (int)str::Len(s) + 1;
    return MemToHGLOBAL((void*)s, cb, flags);
}

TempStr AtomToStrTemp(ATOM a) {
    WCHAR buf[1024];
    UINT cch = GlobalGetAtomNameW(a, buf, dimofi(buf));
    if (cch == 0) {
        return nullptr;
    }
    return ToUtf8Temp(buf, cch);
}

static PVOID volatile gNativeMessageBoxHandler = nullptr;

void SetNativeMessageBoxHandler(NativeMessageBoxHandler handler) {
    InterlockedExchangePointer(&gNativeMessageBoxHandler, (PVOID)handler);
}

int NativeMessageBox(HWND hwnd, const WCHAR* text, const WCHAR* caption, UINT flags) {
    auto handler =
        (NativeMessageBoxHandler)InterlockedCompareExchangePointer(&gNativeMessageBoxHandler, nullptr, nullptr);
    return handler ? handler(hwnd, text, caption, flags) : MessageBoxW(hwnd, text, caption, flags);
}

int MsgBox(HWND hwnd, const char* text, const char* caption, UINT flags) {
    TempWStr textW = ToWStrTemp(text);
    TempWStr captionW = ToWStrTemp(caption);
    return NativeMessageBox(hwnd, textW, captionW, flags);
}

static const WCHAR* kPropHwndPtr = L"HwndPtr";

bool TextViewWindowPreTranslate(MSG& msg) {
    if (msg.message < WM_KEYFIRST || msg.message > WM_KEYLAST) {
        return false;
    }
    HWND root = GetAncestor(msg.hwnd, GA_ROOT);
    WCHAR className[64]{};
    GetClassNameW(root, className, dimof(className));
    if (!str::Eq(className, L"SumatraPDF_TextViewWnd") && !str::Eq(className, L"SumatraPDF_TextViewDlgWnd")) {
        return false;
    }
    HWND edit = (HWND)GetWindowLongPtr(root, GWLP_USERDATA);
    if (msg.message == WM_KEYDOWN && IsCtrlPressed() && !IsAltPressed()) {
        if (msg.wParam == 'A') {
            SendMessageW(edit, EM_SETSEL, 0, -1);
            return true;
        }
        if (msg.wParam == 'C' || msg.wParam == VK_INSERT) {
            SendMessageW(edit, WM_COPY, 0, 0);
            return true;
        }
    }
    // These windows are independent of the document frame. In particular,
    // don't let the last active frame's accelerators consume their edit keys.
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
    return true;
}

static LRESULT CALLBACK WndProcTextView(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SETFOCUS) {
        HWND edit = (HWND)GetWindowLongPtr(hwnd, GWLP_USERDATA);
        if (edit) {
            SetFocus(edit);
        }
        return 0;
    }
    if (msg == WM_SIZE) {
        HWND hwndEdit = (HWND)GetWindowLongPtr(hwnd, GWLP_USERDATA);
        if (hwndEdit) {
            int dx = LOWORD(lp);
            int dy = HIWORD(lp);
            MoveWindow(hwndEdit, 0, 0, dx, dy, TRUE);
        }
        return 0;
    }
    if (msg == WM_DESTROY) {
        HWND* hwndPtr = (HWND*)GetPropW(hwnd, kPropHwndPtr);
        if (hwndPtr) {
            *hwndPtr = nullptr;
            RemovePropW(hwnd, kPropHwndPtr);
        }
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK WndProcTextViewDialog(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return WndProcTextView(hwnd, msg, wp, lp);
}

static void RegisterTextViewClass(const WCHAR* className, WNDPROC wndProc) {
    HMODULE h = GetModuleHandleW(nullptr);
    WNDCLASSEX wcex = {};
    FillWndClassEx(wcex, className, wndProc);
    wcex.hIcon = LoadIconW(h, MAKEINTRESOURCEW(1));
    RegisterClassEx(&wcex);
}

static HWND CreateTextViewWindow(const WCHAR* className, const char* title, const char* text) {
    HMODULE h = GetModuleHandleW(nullptr);
    auto titleW = ToWStrTemp(title);
    DWORD style = WS_OVERLAPPEDWINDOW;
    HWND hwnd = CreateWindowExW(0, className, titleW, style, CW_USEDEFAULT, CW_USEDEFAULT, 800, 600, nullptr, nullptr,
                                h, nullptr);
    if (!hwnd) {
        return nullptr;
    }

    Rect cRc = ClientRect(hwnd);
    DWORD editStyle =
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL;
    HWND hwndEdit =
        CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, L"", editStyle, 0, 0, cRc.dx, cRc.dy, hwnd, nullptr, h, nullptr);
    SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)hwndEdit);

    HDC hdc = GetDC(hwnd);
    HFONT font = CreateSimpleFont(hdc, "Consolas", 14);
    ReleaseDC(hwnd, hdc);
    if (font) {
        SendMessageW(hwndEdit, WM_SETFONT, (WPARAM)font, TRUE);
    }

    // set tab stop to 4 spaces (16 dialog units; default is 32 = 8 spaces)
    DWORD tabStop = 16;
    SendMessageW(hwndEdit, EM_SETTABSTOPS, 1, (LPARAM)&tabStop);

    // edit control needs \r\n line endings
    StrBuilder crlfText;
    for (const char* s = text; *s; s++) {
        if (*s == '\n' && (s == text || *(s - 1) != '\r')) {
            crlfText.AppendChar('\r');
        }
        crlfText.AppendChar(*s);
    }
    HwndSetText(hwndEdit, crlfText.CStr());
    SendMessageW(hwndEdit, EM_SETSEL, 0, 0);

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    return hwnd;
}

HWND ShowTextInWindow(const char* title, const char* text, HWND* hwndPtr) {
    static const WCHAR* kClassName = L"SumatraPDF_TextViewWnd";
    static bool registered = false;
    if (!registered) {
        RegisterTextViewClass(kClassName, WndProcTextView);
        registered = true;
    }
    HWND hwnd = CreateTextViewWindow(kClassName, title, text);
    if (hwnd && hwndPtr) {
        SetPropW(hwnd, kPropHwndPtr, (HANDLE)hwndPtr);
    }
    return hwnd;
}

void ShowTextInWindowDialog(const char* title, const char* text) {
    static const WCHAR* kClassName = L"SumatraPDF_TextViewDlgWnd";
    static bool registered = false;
    if (!registered) {
        RegisterTextViewClass(kClassName, WndProcTextViewDialog);
        registered = true;
    }
    HWND hwnd = CreateTextViewWindow(kClassName, title, text);
    if (!hwnd) {
        return;
    }
    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0)) {
        if (TextViewWindowPreTranslate(msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}

u32 CpuID() {
#if IS_ARM_64
    // https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-isprocessorfeaturepresent
    u32 res = 0;
    if (IsProcessorFeaturePresent(PF_ARM_NEON_INSTRUCTIONS_AVAILABLE)) {
        res |= kCpuNEON;
    }
    if (IsProcessorFeaturePresent(PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE)) {
        res |= kCpuArmCrypto;
    }
    if (IsProcessorFeaturePresent(PF_ARM_V81_ATOMIC_INSTRUCTIONS_AVAILABLE)) {
        res |= kCpuArmAtomics;
    }
    if (IsProcessorFeaturePresent(PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE)) {
        res |= kCpuArmDotProd;
    }
    return res;
#else
    // https://learn.microsoft.com/en-us/cpp/intrinsics/cpuid-cpuidex?view=msvc-170
    std::bitset<32> f_1_ECX_;
    std::bitset<32> f_1_EDX_;
    std::bitset<32> f_7_EBX_;
    std::bitset<32> f_7_ECX_;

    u32 res = 0;
    int cpuInfo[4]{};
    __cpuid(cpuInfo, 0);
    int nIds = cpuInfo[0];
    if (nIds >= 1) {
        __cpuid(cpuInfo, 1);
        f_1_ECX_ = cpuInfo[2];
        f_1_EDX_ = cpuInfo[3];
    }
    if (nIds >= 7) {
        __cpuid(cpuInfo, 7);
        f_7_EBX_ = cpuInfo[1];
        f_7_ECX_ = cpuInfo[2];
    }

    if (f_1_EDX_[23]) {
        res = res | kCpuMMX;
    }
    if (f_1_EDX_[25]) {
        res = res | kCpuSSE;
    }
    if (f_1_EDX_[26]) {
        res = res | kCpuSSE2;
    }
    if (f_1_ECX_[0]) {
        res = res | kCpuSSE3;
    }
    if (f_1_ECX_[9]) {
        res = res | kCpuSSE3;
    }
    if (f_1_ECX_[19]) {
        res = res | kCpuSSE41;
    }
    if (f_1_ECX_[20]) {
        res = res | kCpuSSE42;
    }
    if (f_1_ECX_[28]) {
        res = res | kCpuAVX;
    }
    if (f_7_EBX_[5]) {
        res = res | kCpuAVX2;
    }
    return res;
#endif
}

const char* LatestSupportedSIMD() {
    u32 id = CpuID();
    // x86/x64
    if (id & kCpuAVX2) {
        return "avx2";
    }
    if (id & kCpuAVX) {
        return "avx";
    }
    if (id & kCpuSSE42) {
        return "sse42";
    }
    if (id & kCpuSSE41) {
        return "sse41";
    }
    if (id & kCpuSSE3) {
        return "sse3";
    }
    if (id & kCpuSSE2) {
        return "sse2";
    }
    if (id & kCpuSSE) {
        return "sse";
    }
    // ARM
    if (id & kCpuArmDotProd) {
        return "dotprod";
    }
    if (id & kCpuNEON) {
        return "neon";
    }
    return "none";
}

LARGE_INTEGER TimeNow() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now;
}

double TimeDiffSecs(const LARGE_INTEGER& start, const LARGE_INTEGER& end) {
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    auto diff = end.QuadPart - start.QuadPart;
    double res = (double)(diff) / (double)(freq.QuadPart);
    return res;
}

double TimeDiffMs(const LARGE_INTEGER& start, const LARGE_INTEGER& end) {
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    auto diff = end.QuadPart - start.QuadPart;
    double res = (double)(diff) / (double)(freq.QuadPart);
    return res * 1000;
}

bool IsPEFileSigned(const char* filePath) {
    TempWStr ws = ToWStrTemp(filePath);
    WINTRUST_FILE_INFO fileInfo = {};
    fileInfo.cbStruct = sizeof(WINTRUST_FILE_INFO);
    fileInfo.pcwszFilePath = ws;
    fileInfo.hFile = NULL;
    fileInfo.pgKnownSubject = NULL;

    GUID actionGUID = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_DATA trustData = {};

    trustData.cbStruct = sizeof(WINTRUST_DATA);
    trustData.pPolicyCallbackData = NULL;
    trustData.pSIPClientData = NULL;
    trustData.dwUIChoice = WTD_UI_NONE;
    trustData.fdwRevocationChecks = WTD_REVOKE_NONE;
    trustData.dwUnionChoice = WTD_CHOICE_FILE;
    trustData.dwStateAction = WTD_STATEACTION_IGNORE;
    trustData.hWVTStateData = NULL;
    trustData.pwszURLReference = NULL;
    trustData.dwProvFlags = WTD_SAFER_FLAG;
    trustData.dwUIContext = 0;
    trustData.pFile = &fileInfo;

    LONG status = WinVerifyTrust(NULL, &actionGUID, &trustData);

    if (status == ERROR_SUCCESS) {
        return true; // File is signed and signature is valid
    } else {
        return false; // File is not signed or signature is not valid
    }
}

TempStr GetExecutableSignerTemp(const char* exePath) {
    TempWStr ws = ToWStrTemp(exePath);

    HCERTSTORE hStore = nullptr;
    HCRYPTMSG hMsg = nullptr;
    BOOL ok = CryptQueryObject(CERT_QUERY_OBJECT_FILE, ws, CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,
                               CERT_QUERY_FORMAT_FLAG_BINARY, 0, nullptr, nullptr, nullptr, &hStore, &hMsg, nullptr);
    if (!ok) {
        return nullptr;
    }

    DWORD signerInfoSize = 0;
    CryptMsgGetParam(hMsg, CMSG_SIGNER_INFO_PARAM, 0, nullptr, &signerInfoSize);
    if (signerInfoSize == 0) {
        CryptMsgClose(hMsg);
        CertCloseStore(hStore, 0);
        return nullptr;
    }

    auto signerInfo = (CMSG_SIGNER_INFO*)AllocZero(GetTempAllocator(), signerInfoSize);
    ok = CryptMsgGetParam(hMsg, CMSG_SIGNER_INFO_PARAM, 0, signerInfo, &signerInfoSize);
    if (!ok) {
        CryptMsgClose(hMsg);
        CertCloseStore(hStore, 0);
        return nullptr;
    }

    CERT_INFO certInfo = {};
    certInfo.Issuer = signerInfo->Issuer;
    certInfo.SerialNumber = signerInfo->SerialNumber;

    PCCERT_CONTEXT certCtx = CertFindCertificateInStore(hStore, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0,
                                                        CERT_FIND_SUBJECT_CERT, &certInfo, nullptr);
    TempStr res = nullptr;
    if (certCtx) {
        char buf[512];
        DWORD n = CertGetNameStringA(certCtx, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, buf, dimof(buf));
        if (n > 1) {
            res = str::DupTemp(buf);
        }
        CertFreeCertificateContext(certCtx);
    }

    CryptMsgClose(hMsg);
    CertCloseStore(hStore, 0);
    return res;
}

void PaintCheckerboard(HDC hdc, int x, int y, int w, int h) {
    constexpr int kCheckerSize = 8;
    COLORREF lightColor = RGB(255, 255, 255);
    COLORREF darkColor = RGB(204, 204, 204);
    HBRUSH lightBrush = CreateSolidBrush(lightColor);
    HBRUSH darkBrush = CreateSolidBrush(darkColor);

    for (int cy = 0; cy < h; cy += kCheckerSize) {
        for (int cx = 0; cx < w; cx += kCheckerSize) {
            int cellW = std::min(kCheckerSize, w - cx);
            int cellH = std::min(kCheckerSize, h - cy);
            RECT rc = {x + cx, y + cy, x + cx + cellW, y + cy + cellH};
            bool isDark = ((cx / kCheckerSize) + (cy / kCheckerSize)) % 2 != 0;
            FillRect(hdc, &rc, isDark ? darkBrush : lightBrush);
        }
    }

    DeleteObject(lightBrush);
    DeleteObject(darkBrush);
}
