// SumatraPDF Plus installer. Default destination is Program Files.
// Zip packages stay portable; this setup writes an installed copy.
// The build script appends a zip payload:
//   [stub exe][zip bytes][uint64 zip size][magic SPPLUSPK]
//
// Usage:
//   SumatraPDF-Plus-install.exe
//   SumatraPDF-Plus-install.exe -install -silent -d <dir>
//   SumatraPDF-Plus-install.exe -uninstall -silent

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdint.h>
#include <string>
#include <vector>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")

#ifndef PLUS_VERSION
#define PLUS_VERSION "0.0.0"
#endif

static const char kMagic[8] = {'S', 'P', 'P', 'L', 'U', 'S', 'P', 'K'};
static const wchar_t kAppName[] = L"Sumatra PDF Plus";
static const wchar_t kExeName[] = L"SumatraPDF-Plus.exe";
static const wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Sumatra PDF Plus";

static bool gSilent = false;
static bool gInstall = false;
static bool gUninstall = false;
static std::wstring gInstallDir;

static bool IsChineseUi() {
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
}

static const wchar_t* Tr(const wchar_t* zh, const wchar_t* en) {
    return IsChineseUi() ? zh : en;
}

static void Fail(const wchar_t* msg) {
    if (gSilent) {
        fwprintf(stderr, L"%s\n", msg);
    } else {
        MessageBoxW(nullptr, msg, kAppName, MB_OK | MB_ICONERROR);
    }
}

static std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) {
        return b;
    }
    if (a.back() == L'\\' || a.back() == L'/') {
        return a + b;
    }
    return a + L"\\" + b;
}

static std::wstring DefaultInstallDir() {
    wchar_t buf[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILES, nullptr, SHGFP_TYPE_CURRENT, buf))) {
        return L"C:\\Program Files\\Sumatra PDF Plus";
    }
    return JoinPath(buf, kAppName);
}

static bool IsElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_ELEVATION elev{};
    DWORD size = 0;
    BOOL ok = GetTokenInformation(token, TokenElevation, &elev, sizeof(elev), &size);
    CloseHandle(token);
    return ok && elev.TokenIsElevated;
}

static bool PathIsUnder(const std::wstring& path, const std::wstring& dir) {
    if (dir.empty() || path.size() < dir.size()) {
        return false;
    }
    if (_wcsnicmp(path.c_str(), dir.c_str(), dir.size()) != 0) {
        return false;
    }
    return path.size() == dir.size() || path[dir.size()] == L'\\' || path[dir.size()] == L'/';
}

static bool DirNeedsAdmin(const std::wstring& dir) {
    wchar_t pf[MAX_PATH]{};
    wchar_t pfx86[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILES, nullptr, SHGFP_TYPE_CURRENT, pf)) &&
        PathIsUnder(dir, pf)) {
        return true;
    }
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILESX86, nullptr, SHGFP_TYPE_CURRENT, pfx86)) &&
        PathIsUnder(dir, pfx86)) {
        return true;
    }
    return false;
}

static int RelaunchElevated(const std::wstring& args) {
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) {
        Fail(Tr(L"无法请求管理员权限。", L"Could not request administrator permission."));
        return 1;
    }
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = path;
    sei.lpParameters = args.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei)) {
        Fail(Tr(L"安装或卸载需要管理员权限。", L"Administrator permission is required to install or uninstall."));
        return 1;
    }
    DWORD code = 1;
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, INFINITE);
        GetExitCodeProcess(sei.hProcess, &code);
        CloseHandle(sei.hProcess);
    }
    return (int)code;
}

static bool EnsureDir(const std::wstring& dir) {
    int rc = SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    return rc == ERROR_SUCCESS || rc == ERROR_ALREADY_EXISTS || rc == ERROR_FILE_EXISTS;
}

static bool ReadSelf(std::vector<uint8_t>& out) {
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) {
        return false;
    }
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart <= 16) {
        CloseHandle(h);
        return false;
    }
    out.resize((size_t)size.QuadPart);
    DWORD got = 0;
    BOOL ok = ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr);
    CloseHandle(h);
    return ok && got == out.size();
}

static bool ExtractPayloadZip(const std::wstring& zipPath) {
    std::vector<uint8_t> self;
    if (!ReadSelf(self) || self.size() < 16) {
        return false;
    }
    const uint8_t* tail = self.data() + self.size() - 16;
    if (memcmp(tail + 8, kMagic, 8) != 0) {
        return false;
    }
    uint64_t zipSize = 0;
    memcpy(&zipSize, tail, 8);
    if (zipSize == 0 || zipSize + 16 > self.size()) {
        return false;
    }
    const uint8_t* zip = self.data() + (self.size() - 16 - (size_t)zipSize);
    HANDLE h = CreateFileW(zipPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD wrote = 0;
    BOOL ok = WriteFile(h, zip, (DWORD)zipSize, &wrote, nullptr);
    CloseHandle(h);
    return ok && wrote == zipSize;
}

static bool RunTarExtract(const std::wstring& zipPath, const std::wstring& destDir) {
    std::wstring cmd = L"tar.exe -xf \"" + zipPath + L"\" -C \"" + destDir + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back(0);
    if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si,
                        &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

static bool FileExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static bool IsTargetExeRunning(const std::wstring& exePath) {
    // Best-effort: try to open the installed exe exclusively.
    if (!FileExists(exePath)) {
        return false;
    }
    HANDLE h = CreateFileW(exePath.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_SHARING_VIOLATION;
    }
    CloseHandle(h);
    return false;
}

static bool CreateShortcut(const std::wstring& lnkPath, const std::wstring& target, const std::wstring& workDir) {
    IShellLinkW* link = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&link);
    if (FAILED(hr) || !link) {
        return false;
    }
    link->SetPath(target.c_str());
    link->SetWorkingDirectory(workDir.c_str());
    link->SetIconLocation(target.c_str(), 0);
    IPersistFile* file = nullptr;
    hr = link->QueryInterface(IID_IPersistFile, (void**)&file);
    bool ok = false;
    if (SUCCEEDED(hr) && file) {
        ok = SUCCEEDED(file->Save(lnkPath.c_str(), TRUE));
        file->Release();
    }
    link->Release();
    return ok;
}

static std::wstring SpecialDir(int csidl) {
    wchar_t buf[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, csidl, nullptr, SHGFP_TYPE_CURRENT, buf))) {
        return L"";
    }
    return buf;
}

static bool WriteUninstallRegistry(const std::wstring& installDir, bool machine) {
    HKEY root = machine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, kUninstallKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    if (machine) {
        RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallKey);
    }
    std::wstring exe = JoinPath(installDir, kExeName);
    std::wstring uninstall = L"\"" + exe + L"\" -uninstall";
    if (machine) {
        uninstall += L" -all-users";
    }
    std::wstring quiet = uninstall + L" -silent";
    auto setStr = [&](const wchar_t* name, const std::wstring& value) {
        RegSetValueExW(key, name, 0, REG_SZ, (const BYTE*)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    };
    setStr(L"DisplayName", kAppName);
    setStr(L"DisplayVersion", L"" PLUS_VERSION);
    setStr(L"Publisher", L"SumatraPDF Plus");
    setStr(L"InstallLocation", installDir);
    setStr(L"DisplayIcon", exe);
    setStr(L"UninstallString", uninstall);
    setStr(L"QuietUninstallString", quiet);
    DWORD one = 1;
    RegSetValueExW(key, L"NoModify", 0, REG_DWORD, (const BYTE*)&one, sizeof(one));
    RegSetValueExW(key, L"NoRepair", 0, REG_DWORD, (const BYTE*)&one, sizeof(one));
    RegCloseKey(key);
    return true;
}

static bool InstallTo(const std::wstring& installDir) {
    std::wstring exePath = JoinPath(installDir, kExeName);
    if (IsTargetExeRunning(exePath)) {
        Fail(Tr(L"请先退出已安装的 Sumatra PDF Plus，再继续安装。",
                L"Close the installed Sumatra PDF Plus before continuing."));
        return false;
    }
    if (!EnsureDir(installDir)) {
        Fail(Tr(L"无法创建安装目录。", L"Could not create the installation directory."));
        return false;
    }

    wchar_t tempDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tempDir);
    std::wstring zipPath = JoinPath(tempDir, L"SumatraPDF-Plus-payload.zip");
    if (!ExtractPayloadZip(zipPath)) {
        Fail(Tr(L"安装包已损坏，请重新下载。", L"The installer is corrupted. Please download it again."));
        return false;
    }
    bool extracted = RunTarExtract(zipPath, installDir);
    DeleteFileW(zipPath.c_str());
    if (!extracted || !FileExists(exePath)) {
        Fail(Tr(L"释放安装文件失败。", L"Failed to extract the installation files."));
        return false;
    }

    bool machine = DirNeedsAdmin(installDir);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::wstring startMenu = SpecialDir(machine ? CSIDL_COMMON_STARTMENU : CSIDL_STARTMENU);
    std::wstring desktop = SpecialDir(machine ? CSIDL_COMMON_DESKTOPDIRECTORY : CSIDL_DESKTOP);
    if (!startMenu.empty()) {
        CreateShortcut(JoinPath(startMenu, L"Sumatra PDF Plus.lnk"), exePath, installDir);
    }
    if (!desktop.empty()) {
        CreateShortcut(JoinPath(desktop, L"Sumatra PDF Plus.lnk"), exePath, installDir);
    }
    CoUninitialize();

    if (!WriteUninstallRegistry(installDir, machine)) {
        Fail(Tr(L"无法写入卸载信息。", L"Could not write uninstall information."));
        return false;
    }
    return true;
}

static bool DirExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

static bool UninstallRegistryPresent() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kUninstallKey, 0, KEY_READ, &key) == ERROR_SUCCESS) {
        RegCloseKey(key);
        return true;
    }
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, KEY_READ, &key) == ERROR_SUCCESS) {
        RegCloseKey(key);
        return true;
    }
    return false;
}

static bool ReadInstallLocation(std::wstring& dir, bool& machine) {
    wchar_t buf[MAX_PATH]{};
    DWORD cb = sizeof(buf);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, kUninstallKey, L"InstallLocation", RRF_RT_REG_SZ, nullptr, buf, &cb) ==
        ERROR_SUCCESS) {
        dir = buf;
        machine = true;
        return true;
    }
    cb = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kUninstallKey, L"InstallLocation", RRF_RT_REG_SZ, nullptr, buf, &cb) ==
        ERROR_SUCCESS) {
        dir = buf;
        machine = false;
        return true;
    }
    return false;
}

static bool WaitForUninstallDone(const std::wstring& installDir) {
    // The installed exe copies itself to %TEMP%\Sumatra-Uninstaller.exe and
    // exits, so waiting on the first process is not enough.
    for (int i = 0; i < 150; i++) {
        if (!DirExists(installDir) && !UninstallRegistryPresent()) {
            return true;
        }
        Sleep(200);
    }
    return !DirExists(installDir) && !UninstallRegistryPresent();
}

static bool LaunchUninstaller() {
    std::wstring installDir;
    bool machine = false;
    if (!ReadInstallLocation(installDir, machine)) {
        Fail(Tr(L"没有找到已安装的 Sumatra PDF Plus。", L"Sumatra PDF Plus installation was not found."));
        return false;
    }
    std::wstring exe = JoinPath(installDir, kExeName);
    std::wstring cmd = L"\"" + exe + L"\" -uninstall";
    if (machine) {
        cmd += L" -all-users";
    }
    if (gSilent) {
        cmd += L" -silent";
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back(0);
    if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE, 0, nullptr, installDir.c_str(), &si,
                        &pi)) {
        Fail(Tr(L"无法启动卸载程序。", L"Could not start the uninstaller."));
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (!WaitForUninstallDone(installDir)) {
        Fail(Tr(L"卸载没有完成。", L"Uninstall did not finish."));
        return false;
    }
    return true;
}

static void ParseArgs() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        return;
    }
    for (int i = 1; i < argc; i++) {
        if (_wcsicmp(argv[i], L"-silent") == 0 || _wcsicmp(argv[i], L"-s") == 0) {
            gSilent = true;
        } else if (_wcsicmp(argv[i], L"-install") == 0) {
            gInstall = true;
        } else if (_wcsicmp(argv[i], L"-uninstall") == 0) {
            gUninstall = true;
        } else if ((_wcsicmp(argv[i], L"-d") == 0 || _wcsicmp(argv[i], L"-install-dir") == 0) && i + 1 < argc) {
            gInstallDir = argv[++i];
        }
    }
    LocalFree(argv);
}

static bool AskInstallDir() {
    if (gInstallDir.empty()) {
        gInstallDir = DefaultInstallDir();
    }
    if (gSilent || (gInstall && !gInstallDir.empty() && IsElevated())) {
        return true;
    }
    wchar_t prompt[1024];
    swprintf_s(prompt, Tr(L"将安装到：\n%s\n\n确定安装吗？", L"Install to:\n%s\n\nContinue?"), gInstallDir.c_str());
    return MessageBoxW(nullptr, prompt, kAppName, MB_OKCANCEL | MB_ICONINFORMATION) == IDOK;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    ParseArgs();
    if (gUninstall) {
        std::wstring installDir;
        bool machine = false;
        if (ReadInstallLocation(installDir, machine) && machine && !IsElevated()) {
            std::wstring args = L"-uninstall";
            if (gSilent) {
                args += L" -silent";
            }
            return RelaunchElevated(args);
        }
        return LaunchUninstaller() ? 0 : 1;
    }
    if (!AskInstallDir()) {
        return 1;
    }
    if (DirNeedsAdmin(gInstallDir) && !IsElevated()) {
        std::wstring args = L"-install -d \"" + gInstallDir + L"\"";
        if (gSilent) {
            args += L" -silent";
        }
        return RelaunchElevated(args);
    }
    if (!InstallTo(gInstallDir)) {
        return 1;
    }
    if (!gSilent) {
        if (MessageBoxW(
                nullptr,
                Tr(L"安装完成。现在启动 Sumatra PDF Plus 吗？", L"Installation finished. Start Sumatra PDF Plus now?"),
                kAppName, MB_YESNO | MB_ICONINFORMATION) == IDYES) {
            std::wstring exe = JoinPath(gInstallDir, kExeName);
            ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, gInstallDir.c_str(), SW_SHOWNORMAL);
        }
    }
    return 0;
}
