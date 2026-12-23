# macOS 兼容层符号与 GDI+ 子集清单（步骤 1）

状态：步骤 1 完成时清单（2026-12-21）。
范围：`macos/compat/` 当前实际提供给 macOS 编译的兼容头、符号与行为约定；`macos/compat/gdiplus/` 排版子集。

## 1. 编译约定

| 项 | 约定 |
| --- | --- |
| 宽字符 | `-fshort-wchar`，`WCHAR` 为 16 位 `wchar_t`；`base_compat.h` 用 `static_assert(sizeof(WCHAR) == 2)` 约束；宽字符串字面量 `L"..."` 直接兼容现有代码 |
| 平台宏 | `OS_WIN=0`、`OS_DARWIN=1`、`IS_ARM_64=1`（`BaseUtil.h` 增加 `__aarch64__` 判定） |
| `min/max` | 与 Windows 一致，不在 `BaseUtil.h` 之后保留为宏；现有代码使用 `std::max` 等写法 |
| 编码语义 | `CP_ACP`/`CP_OEMCP`/`CP_MACCP` 按 UTF-8 处理（Windows 版为系统 ANSI 代码页）；其余代码页通过系统 `iconv`（`-liconv`）转换；`CP_UTF16LE` 与 16 位 `WCHAR` 内存布局一致 |
| 头文件优先级 | `-Imacos/compat/win -Imacos/compat` 位于系统与 mupdf 头之前 |

`BaseUtil.h` / `common.h` 的 Windows 头分支保持原样，macOS 分支分别包含 `macos/compat/base_compat.h` 与 `<gdiplus.h>`（解析到 `macos/compat/win/gdiplus.h`）。`win/` 下其余头文件均为包含 `base_compat.h` 的占位头：`windows.h`、`winsock2.h`、`ws2def.h`、`unknwn.h`、`objidl.h`、`shlwapi.h`、`shlobj.h`、`commctrl.h`、`windowsx.h`、`winsafer.h`、`wininet.h`、`versionhelpers.h`、`tlhelp32.h`、`shellapi.h`、`ole2.h`、`io.h`。

## 2. Win32 基础类型与宏

- 标量：`CHAR`、`UCHAR`、`WCHAR`、`BYTE`、`WORD`、`DWORD`、`LONG`、`ULONG`、`INT`、`UINT`、`BOOL`、`SHORT`、`USHORT`、`LONGLONG`、`ULONGLONG`、`INT64`、`UINT64`、`UINT_PTR`、`INT_PTR`、`LONG_PTR`、`ULONG_PTR`、`SIZE_T`、`LPARAM`、`WPARAM`、`LRESULT`、`FLOAT`、`DOUBLE`、`COLORREF`、`HRESULT`、`ATOM`、`LCID`、`LCTYPE`、`LANGID`、`BOOLEAN`、`VOID`、`LPVOID`、`LPCVOID`、`LPSTR`、`LPCSTR`、`LPWSTR`、`LPCWSTR`、`LPBYTE`、`HGLOBAL`、`HLOCAL`、`HRSRC`、`HANDLE`、`HINTERNET`。
- 句柄：`HWND`、`HDC`、`HMENU`、`HINSTANCE`/`HMODULE`、`HKEY`、`HMONITOR`、`HDWP`、`HTREEITEM` 等为独立不透明结构指针；GDI 对象句柄 `HBITMAP`、`HICON`、`HCURSOR`、`HBRUSH`、`HFONT`、`HPEN`、`HRGN`、`HPALETTE`、`HGDIOBJ` 统一为 `void*` 以便现有 `SelectObject` 等隐式转换。
- 结构：`POINT`、`POINTL`、`POINTS`、`SIZE`、`RECT`、`RECTL`、`FILETIME`、`SYSTEMTIME`、`LARGE_INTEGER`、`ULARGE_INTEGER`、`WIN32_FIND_DATAW`、`WIN32_FILE_ATTRIBUTE_DATA`、`SYSTEM_INFO`、`MEMORYSTATUSEX`、`OSVERSIONINFOEX`、`CRITICAL_SECTION`、`SRWLOCK`（8 字节指针以匹配 `Arena` 静态断言，内部惰性分配互斥量）、`CONDITION_VARIABLE`、`INIT_ONCE`、`LOGFONTW`、`NONCLIENTMETRICSW`、`WNDCLASSEXW`、`PAINTSTRUCT`、`MSG`、`BITMAP`、`BITMAPINFOHEADER`、`BITMAPINFO`、`RGBQUAD`、`DIBSECTION`、`SCROLLINFO`、`DRAWITEMSTRUCT`、`MEASUREITEMSTRUCT`、`DELETEITEMSTRUCT`、`COMPAREITEMSTRUCT`、`COMBOBOXINFO`、`NMHDR`、`NMLINK`、`TBBUTTONINFO`、`TBMETRICS`、`VARIANT`、`WAVEFORMATEX`、`GUID`/`IID`/`CLSID`、`STATSTG`。
- 类型别名：`#define _stat stat`（`PdfSync.h` 需要）。
- 常量：`CP_*`、`MB_ERR_INVALID_CHARS`、`WC_*`、`LOCALE_*`、`CT_CTYPE*`、`C1_*/C2_*`、`GENERIC_*`、`FILE_SHARE_*`、`CREATE_*`、`OPEN_*`、`TRUNCATE_EXISTING`、`FILE_ATTRIBUTE_*`、`FILE_FLAG_*`、`FILE_BEGIN/CURRENT/END`、`PAGE_*`、`MEM_*`、`FILE_MAP_*`、`WAIT_*`、`INFINITE`、`ERROR_*`、`URLZONE_*`、`GMEM_*`、`STREAM_SEEK_*`、`STATFLAG_*`、`STGC_DEFAULT`、`CLSCTX_*`、`STGM_*`、`SM_*`（含 `SM_CXVSCROLL`/`SM_CYHSCROLL`）、`BI_*`、`DIB_RGB_COLORS`、`SRCCOPY`、`RGB`/`RGBA` 与 `Get*Value`、`LOWORD/HIWORD/MAKEWORD/MAKELONG/MAKELPARAM` 等。
- 宏与内联：`ZeroMemory`、`FillMemory`、`CopyMemory`、`MoveMemory`、`SecureZeroMemory`、`ARRAYSIZE`/`_countof`、`UNREFERENCED_PARAMETER`、`FORCEINLINE`、`__forceinline`、`NOINLINE`、`WINAPI`/`CALLBACK`/`STDMETHODCALLTYPE`、`sprintf_s`、`strncpy_s`、`strncat_s`、`_strdup`、`_stricmp`、`_strnicmp`、`DebugBreak`、`gmtime_s`、`localtime_s`、`MessageBox`/`MessageBoxW`、`lstrlen/lstrcpy/lstrcmp/lstrcmpi/lstrcat`（映射到宽字符版）、`CharLower/CharUpper`（映射到宽字符版）。

## 3. 已实现的 Win32 符号（`base_compat.cpp`）

- 原子与时间：`InterlockedIncrement`、`InterlockedDecrement`、`InterlockedExchange`、`InterlockedExchangeAdd`、`InterlockedAdd`、`InterlockedOr`、`InterlockedAnd`、`InterlockedCompareExchange`、`InterlockedIncrement64`、`InterlockedDecrement64`、`InterlockedExchangeAdd64`、`InterlockedCompareExchange64`、`GetTickCount`、`GetTickCount64`、`Sleep`、`QueryPerformanceCounter`、`QueryPerformanceFrequency`。
- 日期时间：`GetSystemTime`、`GetLocalTime`、`GetSystemTimeAsFileTime`、`FileTimeToSystemTime`、`SystemTimeToFileTime`、`FileTimeToLocalFileTime`、`LocalFileTimeToFileTime`、`CompareFileTime`、`FileTimeToDosDateTime`、`DosDateTimeToFileTime`。
- 线程与同步：`GetCurrentThreadId`、`GetCurrentProcessId`、`GetCurrentProcess`、`GetCurrentThread`、`CreateThread`、`CloseHandle`、`InitializeCriticalSection`、`InitializeCriticalSectionEx`、`DeleteCriticalSection`、`EnterCriticalSection`、`LeaveCriticalSection`、`TryEnterCriticalSection`、`InitializeSRWLock`、`AcquireSRWLockExclusive`、`ReleaseSRWLockExclusive`、`AcquireSRWLockShared`、`ReleaseSRWLockShared`、`InitializeConditionVariable`、`WakeConditionVariable`、`WakeAllConditionVariable`、`SleepConditionVariableCS`、`SleepConditionVariableSRW`、`CreateEventW`、`CreateEventA`、`SetEvent`、`ResetEvent`、`WaitForSingleObject`、`WaitForMultipleObjects`（占位失败值）。
- 编码与本地化：`MultiByteToWideChar`、`WideCharToMultiByte`、`CharLowerW`、`CharUpperW`、`CharLowerBuffW`、`CharUpperBuffW`、`CharLowerA`、`CharUpperA`、`GetLocaleInfoW`（千分位 `,`、小数点 `.`）、`GetStringTypeExW`（CT_CTYPE1 与 CT_CTYPE2，基本拉丁/数字/空白/方向）、`lstrlenA/W`、`lstrcpyA/W`、`lstrcpynW`、`lstrcmpA/W`、`lstrcmpiA/W`、`lstrcatA/W`、`CommandLineToArgvW`。
- 宽字符标准函数覆盖（因 `-fshort-wchar`，由兼容层提供 16 位实现）：`wcslen`、`wcscpy`、`wcsncpy`、`wcscat`、`wcscmp`、`wcsncmp`、`wcschr`、`wcsrchr`、`wcsstr`、`wcspbrk`、`wcsspn`、`wcstoul`、`wcstol`、`wcstod`、`_wcsdup`、`_wcsicmp`、`_wcsnicmp`、`_wcsrev`、`_wcslwr`、`_wcsupr`。
- 文件与路径：`CreateFileW`、`CreateFileA`、`ReadFile`、`WriteFile`、`GetFileSize`、`GetFileSizeEx`、`SetFilePointer`、`SetFilePointerEx`、`GetFileAttributesW`、`GetFileAttributesExW`、`SetFileAttributesW`、`DeleteFileW`、`DeleteFileA`、`MoveFileW`、`MoveFileExW`、`CopyFileW`、`CreateDirectoryW`、`CreateDirectoryA`、`RemoveDirectoryW`、`RemoveDirectoryA`、`FindFirstFileW`、`FindNextFileW`、`FindClose`、`GetFullPathNameW`、`GetCurrentDirectoryW`、`GetModuleFileNameW`、`GetModuleFileNameA`、`GetWindowsDirectoryW`、`GetTempPathW`、`GetTempPathA`、`GetEnvironmentVariableW`、`GetEnvironmentVariableA`、`SetEnvironmentVariableW`、`LoadLibraryW`、`LoadLibraryA`、`GetProcAddress`、`FreeLibrary`、`GetSystemMetrics`。
- 内存与映射：`CreateFileMappingW`、`CreateFileMappingA`、`MapViewOfFile`（只读映射简化实现，`UnmapViewOfFile` 不释放映射，后续由平台层替换）、`OpenFileMappingW`、`VirtualAlloc`（`MEM_RESERVE`/`MEM_COMMIT` 基于 `mmap`/`mprotect`）、`VirtualFree`、`GetLargePageMinimum`、`GetSystemInfo`。
- COM 最小子集：`IUnknown`、`ISequentialStream`、`IStream`、`STATSTG`、`QITAB`/`QITABENT`/`QISearch`（按已注册接口返回对象并 `AddRef`）、`IID_IUnknown`、`IID_ISequentialStream`、`IID_IStream`、`CreateStreamOnHGlobal`（`MemoryStream`；仅完整支持 `hGlobal == nullptr` 新建流的路径，`ZipUtil` 当前只用该路径）、`CoCreateInstance`（返回 `E_NOTIMPL`）、`IID_PPV_ARGS`。
- 调试辅助：`src/CrashHandlerNoOp.cpp` 编入 `libsumatra-mac-compat.a` 提供 `_uploadDebugReport`。

## 4. 仅声明的 Win32/GDI 符号（步骤 2 由 `macos/platform` 替换或补齐实现）

`GetDC`、`GetWindowDC`、`ReleaseDC`、`CreateCompatibleDC`、`DeleteDC`、`SelectObject`、`DeleteObject`、`CreateCompatibleBitmap`、`CreateDIBSection`、`SetDIBColorTable`、`GetObject`、`BitBlt`、`GetDIBits`、`GetClientRect`、`GetWindowRect`、`IsWindow`、`SendMessageW`、`PostMessageW`、`CoInitialize`、`CoUninitialize`、`OleInitialize`、`OleUninitialize`、`GetACP`、`GetOEMCP`。这些符号在步骤 1 的垂直切片中通过 `-Wl,-undefined,dynamic_lookup` 链接，运行时路径由步骤 2/3 的 macOS 平台实现或 Core 渲染适配接管。

## 5. MuPDF 桥接

- `macos/compat/mupdf/helpers/pkcs7-windows.h`：在 `_WIN32` 之外声明 `fz_open_file_w(fz_context*, const wchar_t*)` 与 `pkcs7_windows_new_verifier(fz_context*)`。
- `macos/compat/mupdf_wchar_bridge.cpp`：`fz_open_file_w` 将 16 位路径转 UTF-8 后调用 `fz_open_file`。
- `macos/compat/pkcs7_stub.cpp`：`pkcs7_windows_new_verifier` 返回 `nullptr`，步骤 1 不提供签名验证；后续由 `macos/platform` 替换为 macOS 实现或移出 macOS 构建清单。
- `ext/mupdf_load_system_font.c` 不加入 macOS 构建（文件末尾存在未受 `_WIN32` 保护的 Windows 字体回退代码）；系统字体注册由 `macos/platform/system_fonts.mm` 在步骤 2 提供。

## 6. GDI+ 排版子集（`macos/compat/gdiplus/gdiplus.h`）

当前提供编译/链接所需的命名空间子集，几何与常量类为内联实现，绘制/测量函数为声明（步骤 2 由 CoreText/CoreGraphics 实现替换，步骤 1 垂直切片以动态查找链接）：

- 类型与常量：`ARGB`、`Status`、`Unit`、`FontStyle`、`TextRenderingHint`、`DashStyle`、`MatrixOrder`、`LineCap`、`StringAlignment`、`StringFormatFlags`、`ImageLockMode`、`PixelFormat` 及 `PixelFormat32bppARGB`/`PixelFormat32bppRGB`/`PixelFormat24bppRGB`/`PixelFormat8bppIndexed`。
- 值类型：`Color`（`ARGB`、RGB、ARGB 分量构造及读取）、`Point`/`PointF`、`Size`/`SizeF`、`Rect`/`RectF`、`Matrix`（`Translate`/`Scale`/`Reset` 内联，`Rotate`/`Invert`/`Multiply`/`TransformPoints` 声明）。
- 对象：`Brush`、`SolidBrush`、`Pen`（`SetDashStyle`/`SetColor`/`SetWidth`）、`FontFamily`、`Font`（`GetSize`/`GetStyle`/`GetFamily`）、`StringFormat`、`ImageAttributes`、`Graphics`（`SetTextRenderingHint`/`SetTextContrast`、`GetDpiX`/`GetDpiY` 返回 96、变换与状态设置内联；`MeasureString`、`DrawString`、`DrawLine`、`DrawRectangle`、`FillRectangle`、`FillPolygon`、`DrawPolygon`、`DrawImage` 声明）、`BitmapData`、`Image`、`Bitmap`（`LockBits`/`UnlockBits`/`GetHBITMAP` 声明）、`PrivateFontCollection`。
- 启动：`GdiplusStartupInput`、`GdiplusStartupOutput`、`GdiplusStartup`、`GdiplusShutdown` 声明；`ScopedGdiPlus` 头文件可编译但 macOS 不使用。

## 7. DisplayModel 宿主查询替换（A 表）

- `src/DisplayModel.cpp`：`DisplayModelIsAlive` 与 `IsDisplayModelCurrentTab` 在 `#if OS_WIN` 下保持 `gWindows` 遍历逻辑；macOS 分支调用 `CoreHostDisplayModelAlive(const DisplayModel*)` 与 `CoreHostDisplayModelCurrent(const DisplayModel*)`（`extern "C"`）。
- 步骤 1 占位实现在 `macos/platform/core_host_stub.cpp`：两者均返回 `dm != nullptr`；步骤 3 由 `macos/bridge/core_host.cpp` 按会话表替换。
- 仍待平台层补齐的 Core 依赖符号：`uitask::Post`（步骤 2 `task_mac.cpp`）、`Notify*`（步骤 2 先编译 `src/EngineNotifyNoOp.cpp`，步骤 3 由 `core_host.cpp` 实现）、文件/字体/HTTP/TTS 等 `macos/platform` 同名实现。
