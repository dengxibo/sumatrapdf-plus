# macOS 支持技术方案

状态：草案（2026-12-21，第 5 版）
范围：在现有 SumatraPDF Plus 代码库上增加 macOS 版本。本文只做结构分析和方案设计，不包含代码改动。

## 1. 结论

推荐路线：**现有 C++ 核心尽量不动，所有 macOS 代码放到 `macos/`，外壳用 Tauri 2**。

- 复用：MuPDF（含本地修改的 EPUB/HTML 排版）、`ext/` 下的解码器和排版库、`src/` 里与 Win32 无关的引擎层、设置/标注/书签/搜索/TOC/EPUB 叠加层等纯逻辑。
- 新建代码全部放在 `macos/`：
  - `macos/compat/`：最小 Win32 / GDI+ 兼容层，让现有核心源码能直接编到 macOS；
  - `macos/platform/`：用现有头文件声明的同名函数实现 macOS 版本（文件、线程、HTTP、字体、音频、TTS、OCR 等）；
  - `macos/bridge/`：C ABI，把 Core 暴露给 Rust；
  - `macos/src-tauri/`、`macos/src/`：Tauri 2 后端与简体中文前端；
  - `macos/build.ts`：macOS 构建入口。
- 现有工程改动控制在最小：
  - 不删除、不重写任何 Windows 文件，不修改 `premake5*.lua`、`vs2022/`、`cmd/`；
  - Windows-only 文件不进入 macOS 构建清单即可；
  - 只有无法通过兼容层隔离的共享入口，才加 `#if OS_WIN` 保护，Windows 分支语义不变。预计需要小改的现有文件为 7 个、总改动不超过 350 行，明细见 4.7。
- Tauri 可行的基础：
  - 现有 Windows UI 本来就是自绘控件（`wingui` + GDI/GDI+），改成 Web 界面不算推翻原生控件习惯；
  - macOS 15 自带 WKWebView，Tauri 不打包 Chromium，体积和内存可控；
  - 页面渲染继续由 C++ Core 的 MuPDF 产出位图，Web 侧只负责显示和叠加层，不需要在 Web 里重做 PDF 引擎；
  - 项目已有 Bun/TypeScript 工具链，前端构建不引入新体系。
- 不推荐的做法：
  - 用 Qt/SDL 重写现有 `src/wingui` 控件库：206 个源文件直接使用 `HWND`/`HDC`，迁移到新控件库等于重写整个 UI 层，收益低于 Tauri。
  - 直接给 Win32 代码加 `#ifdef __APPLE__`：现有 UI 与业务逻辑在同一个类里（`Canvas`、`SumatraPDF.cpp`、`MainWindow`），条件编译会把文件撕成两套不可维护的代码。

macOS 第一版定位为阅读器：打开 PDF/XPS/EPUB/MOBI/CBZ/DjVu/CHM/图片，目录、搜索、文本选择、标注、书签、主题、EPUB 朗读与媒体叠加、AI 目录/翻译、OCR（按需下载模型）、TTS。打印第一版不实现。Windows 专有的壳集成（IFilter、预览处理程序、DDE、注册表、资源管理器缩略图、UIA）不在 macOS 版本范围内。

## 2. 已确认的范围

| 项目 | 决定 |
| --- | --- |
| 分发渠道 | 不上 Mac App Store。Developer ID 签名 + 公证，`.app` / `.dmg` 直接分发 |
| 界面语言 | 简体中文单语言。壳内文案不接入 Windows 的多语言表 |
| 最低系统 | macOS 15.0 及以上，只出 `arm64` |
| UI 壳 | Tauri 2（Rust + 系统 WKWebView + TypeScript 前端），代码放 `macos/` |
| Office 转 PDF | 不做 |
| 手写签名 | 不做 |
| 打印 | 第一版不实现 |
| OCR | 需要。模型按需下载到应用数据目录，运行时加载 onnxruntime。Windows 版目前没有应用内下载逻辑（见 6.4），下载器是 macOS 版新增代码 |
| TTS | 需要。Edge TTS 为主，系统 `AVSpeechSynthesizer` 作为离线兜底 |
| 设置格式 | 与 Windows 版完全一致，同一套 JSON 字段、同一套读写代码 |

## 3. 现状盘点

### 3.1 代码规模与模块划分

`src/` 共 175 个 `.cpp`、159 个 `.h`，C++ 约 31 万行，全部源码/头文件约 39.8 万行。

| 目录/文件 | 职责 | 平台属性 |
| --- | --- | --- |
| `src/utils/` | 字符串、容器、文件、线程、HTTP、Archive、Zip、HTML/XML 解析、日志、任务调度 | 混合：`StrUtil`/`Vec`/`Archive`/`ZipUtil`/`HtmlPullParser` 可移植；`WinUtil`/`GdiPlusUtil`/`DbgHelpDyn`/`FileWatcher`/`UITask` 依赖 Win32 |
| `src/` 引擎层 | `EngineMupdf`、`EngineEbook`、`EngineDjVu`、`EngineImages`、`EnginePs`、`EngineBase`、`EngineCreate`、`EbookDoc`、`EbookFormatter`、`HtmlFormatter`、`MobiDoc`、`PdfCreator`、`PalmDbReader` | 大体可移植；通过 `BaseUtil.h` 间接引入 Win32 类型，需兼容层或少量条件编译 |
| `src/` 文档逻辑 | `DisplayModel`、`DisplayMode`、`DocProperties`、`TextSelection`、`TextSearch`、`TableOfContents`、`Annotation`、`EbookAnnotations`、`EditAnnotations`、`PdfDarkMode*`、`PdfTools`、`PdfPageAudio`、`WordLookup`、`InlineTranslate`、`AiToc*`、`TocCalib`、`EpubMediaOverlay`、`MediaOverlayPlayer` | 大部分逻辑可移植，部分文件直接调 GDI+、COM、WinHTTP 或混有 Win32 UI |
| `src/` UI 层 | `SumatraPDF.cpp`（2.1 万行）、`Canvas.cpp`（8.3k）、`MainWindow`、`Tabs`、`Toolbar`、`Menu`、`CommandPalette`、`SelectionToolbar`、`OverlayScrollbar`、`ReadAloudBar`、`HomePage`、`SumatraDialogs`、`EditAnnotations`、`WordToc`、`TocCalib` | Windows 专用，基于 `wingui` 自绘控件，macOS 不编译 |
| `src/wingui/` | 基于 Win32 的自绘控件库（布局、树、列表、标签页、WebView、虚拟窗口） | Windows 专用，macOS 用 Tauri 前端替代 |
| `src/mui/` | 文本排版与控件渲染（多语言 UI） | Windows 专用（GDI/GDI+），macOS 不用 |
| `src/uia/`、`src/ifilter/`、`src/previewer/` | 无障碍、Windows 搜索筛选器、资源管理器预览 | Windows 专用，macOS 不迁移 |
| `src/utils/` 之外的 `src/common/` | C++ Win32 小工具 | `common.h` 直接包含 Windows 头，需要兼容分支或用 macOS 实现替代 |
| `src/tests*`、`tests/` | 单元测试、回归测试脚本 | 部分可复用 |

### 3.2 平台耦合度

统计口径为 `src/` 下 `.cpp`/`.h`：

| 指标 | 数量 |
| --- | --- |
| 引用 `HWND`/`HDC`/`HBITMAP`/`HMENU`/`HINSTANCE`/`HICON`/`HFONT`/`HCURSOR` 的文件 | 206 |
| 使用 `WCHAR` 的文件 | 184 |
| 使用 `Gdiplus::` 的文件 | 65 |
| 显式 `#include <windows.h>` 的文件 | 8 |
| 通过 `utils/BaseUtil.h` 间接获得 Win32 头文件的文件 | 几乎全部 |

关键点：`src/utils/BaseUtil.h` 在顶部强制包含 `winsock2.h`、`windows.h`、`shlwapi.h`、`shlobj.h`、`commctrl.h`、`gdiplus.h` 等，并全局定义了 `min/max` 宏；`src/common/common.h` 也直接包含 `windows.h` 等。目前**没有任何一个翻译单元能脱离 Windows 头文件编译**，即使它不使用任何 Win32 API。macOS 侧需要解决这个入口，但可以用兼容头把改动限制在极少数文件内（见 4.1、4.7）。

### 3.3 构建系统

- `premake5.lua` + `premake5.files.lua` 定义工程，`premake5.exe` 只生成 `vs2022/`，平台只有 x86/x64/arm64/x64_asan，工具集 v143。
- `cmd/build.ts` 调 MSBuild 构建 Debug x64。
- `cmd/build-with-mingw.ts` 是纯 Bun 脚本，用 `x86_64-w64-mingw32-g++` 编译同一份文件列表并链接成 EXE。它说明：
  - 文件清单可以被非 MSVC 构建复用；
  - GCC 风格编译器（`-std=c++23 -fno-rtti -fno-exceptions -fpermissive`）已能编译大部分源码；
  - 构建脚本显式挑文件的方式已有先例，macOS 可以照此维护自己的子集，不碰现有 Windows 清单。
- 图标、字体：`fonts/`、`mupdf/resources/fonts/`、`ocr/`（`ppocr*.onnx` 模型 + `onnxruntime.dll`）、`opencc/` 文本数据，构建后用 `cmd/util.ts` 复制到输出目录。macOS 打包对应改为 `.app/Contents/Resources/` 与应用数据目录。

### 3.4 第三方依赖分类

| 类别 | 依赖 | macOS 处理 |
| --- | --- | --- |
| 可直接编译 | `mupdf`、`ext/extract`、`ext/mujs`、`ext/gumbo-parser`、`ext/freetype`、`ext/harfbuzz`、`ext/lcms2`、`ext/libjpeg-turbo`、`ext/openjpeg`、`ext/jbig2dec`、`ext/libwebp`、`ext/dav1d`、`ext/libheif`、`ext/brotli`、`ext/bzip2`、`ext/zlib`、`ext/lzma`、`ext/unarr`、`ext/unrar`、`ext/libarchive`、`ext/libdjvu`、`ext/CHMLib`、`ext/md4c`、`ext/cmark-gfm`、`ext/synctex`、`ext/opencc`（数据文件） | 直接参与 macOS 构建，不改源码。SIMD/汇编分支改为 NEON 或纯 C（`build-with-mingw.ts` 已有 `jsimd_none.c`、`HAVE_ASM=0` 的先例） |
| 需要替换实现 | `ext/darkmodelib`、`ext/tts-hd`（WinRT 语音）、`ext/onnxruntime`（当前仅头文件 + Windows DLL） | 不编译进 macOS 目标；onnxruntime 换 macOS dylib，能力由 `macos/platform` 提供 |
| 直接放弃 | WebView2 包（`packages/Microsoft.Web.WebView2.*`）、Windows 专属 MuPDF 文件（`load-jxr-win.c`、`platform/win32`） | 壳用 WKWebView/Tauri WebView；JPEG XR 不提供 |

`mupdf/Makerules` 已识别 `Darwin`，`mupdf/platform/gl` 有 GLFW 版查看器，但本项目的 mupdf 是裁剪并修改过的（EPUB 排版修复、`html-outline.c`、`epub-doc.c` 等），不能直接套上游 Makefile 产物，需要按本项目文件清单构建。`ext/mupdf_load_system_font.c` 的主体在 `#ifdef _WIN32` 内，macOS 上编译为空，不需要改它，系统字体加载在 `macos/platform` 里另行注册。

## 4. 代码改动边界与架构

### 4.1 最小改动原则

1. 新增代码只写进 `macos/`。不在 `src/` 里加 macOS 业务实现，不搬动现有文件。
2. 通过构建清单隔离平台文件。Windows-only 的 `.cpp` 不加入 macOS 编译清单，不删除、不注释、不改 Windows 构建产物。
3. 同声明替换。现有头文件（`FileUtil.h`、`DirIter.h`、`ThreadUtil.h`、`HttpUtil.h`、`GdiPlusUtil.h` 等）的声明保持不变，在 `macos/platform/` 实现同名函数；macOS 构建跳过原 Windows `.cpp`。
4. 用兼容头吸收 Win32 类型和 API。`macos/compat/win/` 提供最小 `<windows.h>`、`<gdiplus.h>`、`<shlobj.h>`、`<windowsx.h>` 等兼容头，构建时把该目录放在 include 路径最前面；只实现实际编进 macOS 的核心文件引用到的符号，缺符号由链接器报错驱动补齐。
5. 必须改的现有文件只加 `#if OS_WIN` 保护，不改 Windows 分支逻辑，预计为 7 个文件、总改动不超过 350 行（4.7 节）。每一处改动都要跑 Windows 构建验证。
6. Windows 构建、premake 工程、现有 `cmd/*.ts` 脚本不因 macOS 支持发生变化。
7. 新代码规范：`macos/` 下 C++/ObjC++ 按仓库 `agents.md` 执行 clang-format、注释不超过两行、关键路径打日志；Rust 使用 `cargo fmt`/`cargo clippy`，TypeScript 使用 `prettier`/`eslint`，在 `macos/build.ts` 中提供检查入口。

### 4.2 分层

```
┌─────────────────────────────────────────────────────────────┐
│ macos/ Tauri 壳                                              │
│ macos/src          前端：TypeScript + HTML/CSS（简体中文）    │
│ macos/src-tauri    Rust：Tauri commands、菜单/对话框/拖放、   │
│                    原生能力、FFI、单实例                       │
└───────────────────────────┬─────────────────────────────────┘
                            │ C ABI（macos/bridge）
┌───────────────────────────┴─────────────────────────────────┐
│ 现有 C++ Core（不改或极少改，编译为 libsumatracore.a）        │
│  EngineBase/EngineCreate/EngineMupdf/EngineEbook/EngineDjVu… │
│  DisplayModel, TextSearch, TextSelection, TOC, Annotation,   │
│  Ebook*, PdfDarkMode, EpubMediaOverlay, PdfTools 逻辑,        │
│  AiTocApi, InlineTranslate, AppSettings（与 Windows 同一套）  │
│  utils 可移植部分（StrUtil, Vec, Archive, ZipUtil, JsonParser,│
│  HtmlPullParser, Log…）                                      │
└───────────┬──────────────────────────────────┬──────────────┘
            │                                  │
┌───────────┴────────────┐       ┌─────────────┴──────────────┐
│ ext/ 与 mupdf/          │       │ macos/compat + macos/      │
│ 跨平台 C/C++ 库          │       │ platform                   │
└────────────────────────┘       └────────────────────────────┘
```

原则：

- 现有 Core 中禁止新增平台分支；macOS 差异全部留在 `macos/`。
- 字符串统一用 UTF-8（现有 `char*` + `Str`/`TempStr` 已是 UTF-8）。兼容层把 `WCHAR` 定义为 `char16_t`，并提供现有代码用到的宽字符与转码函数，保持 Windows 代码语义不变。
- Rust 不承载文档业务逻辑。Rust 只做三件事：调用 C ABI、提供 macOS 原生能力、运行 Tauri 命令与像素协议。设置、标注、TOC、搜索等逻辑仍只在 C++ 里实现一次。

### 4.3 C ABI 桥接

放在 `macos/bridge/`，用 `extern "C"` 暴露稳定接口，头文件只用 C 类型：

- 生命周期：`core_init`、`core_shutdown`、`doc_open`、`doc_close`、`doc_get_meta`。
- 页面：`doc_get_page_count`、`doc_get_page_size`、`render_tile`（返回 RGBA/BGRA 缓冲、宽高、stride、缩放）、`render_cancel`。
- 结构：`doc_get_toc`、`doc_get_text_page`、`get_line_rects`（供前端做选择框/高亮）、`search_begin`/`search_next`/`search_end`。
- 状态：`doc_get_annotations`、`doc_add_annotation`、`doc_delete_annotation`、`doc_get_bookmarks`、`doc_set_bookmarks`、`doc_set_theme`、`doc_set_zoom`、`doc_goto_page`。
- 设置：`settings_load`、`settings_save`、`settings_get_*`（直接由 Core 内部持有 `gGlobalPrefs`，Rust 只发变更命令）。
- 异步事件：Rust 注册回调 `void (*)(void* ctx, int event, const void* data, size_t len)`；回调只投递到 Tauri 事件队列，Rust 侧不阻塞、不反向调用 Core。
- 错误码：C ABI 统一返回 `int32` 错误码：`OK`、`INVALID_ARG`、`NOT_FOUND`、`BUSY`、`CANCELLED`、`IO_ERROR`、`UNSUPPORTED`、`INTERNAL`；详细错误文本由 `core_last_error()` 获取。所有会话相关事件带 `sessionId` 和递增 `seq`，前端丢弃过期 `seq` 的事件。

**宿主适配（Core 到 UI）**

现有 Core 并不完全独立于 UI：`EngineMupdf.cpp` 调用 `NotifyEbookPagesLoadingProgress`、`NotifyEngineDisplayReady`、`NotifyPdfFollowThemeProbeComplete`，这些函数只在 `SumatraPDF.cpp` 定义；`DisplayModel.cpp` 包含 `MainWindow.h`/`WindowTab.h`，遍历 `gWindows` 判断文档是否存活/是否当前标签，并调用 `uitask::Post` 回到 UI 线程。macOS 侧按现有 `src/EngineNotifyNoOp.cpp` 的思路处理：

- 步骤 2 先编译现有 `EngineNotifyNoOp.cpp` 作为无头占位，解决 `Notify*` 与 `Theme*` 符号。
- 步骤 3 起改由 `macos/bridge/core_host.cpp` 实现同名符号：`Notify*` 转发为 bridge 事件，`Theme*` 从 `gGlobalPrefs` 计算真实颜色，替换 `EngineNotifyNoOp.cpp` 参与 macOS 链接。
- `uitask` 接口在 `macos/platform/task_mac.cpp` 中实现为向 Core 调度线程投递，由调度线程依次执行并产生 bridge 事件，不依赖 Win32 消息循环。
- `DisplayModel.cpp` 中依赖 `gWindows` 的存活/当前标签判断加 `#if OS_WIN` 分支，macOS 调用 `CoreHost` 注入的回调（按 sessionId 查询会话表），见 4.7 A 表。

**会话生命周期与并发**

- Core 只有一个调度线程（`CoreDispatcher`），所有对 Core 的调用（打开、关闭、搜索、标注、设置、主题、布局）都投递到该线程串行执行，沿用现有 Core 的单线程假设；渲染 tile、分页计数等耗时任务在渲染线程池执行，完成后回到调度线程提交结果。
- 每个打开的文档对应一个 `DocSession`，状态为 `Opening → Loading → Ready → Closing → Closed`；`close` 幂等，进入 `Closing` 后先把 generation 加一、取消渲染/搜索/重排任务，等这些任务退出或确认丢弃结果后再释放引擎；对已关闭会话的调用返回 `NOT_FOUND` 或 `CANCELLED`。
- 渲染线程池默认 `min(4, CPU 核数)` 个线程，每个线程持有独立 `fz_context`，文档引擎访问遵守现有引擎锁；同一 tile 的并发请求合并为一个。
- 全局状态（`gGlobalPrefs`、主题、最近文件、快捷键表）只由调度线程读写；多标签共享设置时由前端在调度线程完成修改后再刷新各标签。
- tile 缓存默认上限 256 MB，按 LRU 淘汰；文档关闭时释放该会话的 tile。

Rust 侧用 `bindgen` 生成绑定或手写 `extern "C"` 声明；C ABI 字符串/缓冲区由 Core 分配并配套释放函数，避免跨分配器释放。

### 4.4 渲染与界面叠加层

MuPDF 的 `fz_pixmap` 输出与平台无关。推荐渲染路径：

1. Core 按视口和缩放把页面切 tile（例如 512×512 或 1024×1024 设备像素）渲染成 BGRA/RGBA 位图，复用现有 `RenderCache` 的缓存策略。
2. Rust 通过 Tauri 命令返回原始字节（`tauri::ipc::Response`）或注册自定义协议（`pdf://tile/...`）返回位图。**不要用 JSON/base64 传位图**。
3. 前端把 `ArrayBuffer` 转成 `ImageBitmap`，画到 `<canvas>`；按 `devicePixelRatio` 计算缩放，Retina 下按物理像素渲染。

需要先做性能验证，再决定是否加原生层：

- 优先方案（纯 WebView 画布）：tile 异步加载 + `ImageBitmap` + canvas 2D 或 WebGL 合成。实现简单，滚动、缩放、选中框都在前端坐标系完成。
- 备选方案（原生画布）：如果大页面快速滚动下 canvas 拷贝成为瓶颈，用 Tauri 插件嵌入 `NSView`/`CALayer` 显示同一批 tile，Web 前端只保留工具栏、侧栏和浮层。这会增加 WebView 与原生视图的坐标同步成本，只在实测需要时启用。
- 步骤 2 用 1000 页左右的大 PDF 做基准：验证 2x 屏幕下连续滚动帧率、内存峰值、tile 往返延迟。指标不达标再走备选方案。

**性能与容量门槛**

基准设备：Apple Silicon（M1/8 GB 或更高）、macOS 15、2x Retina 屏幕。样例文档：1000 页文本 PDF、300 页扫描 PDF（平均页 1 MB 图片）、2 MB 中文 EPUB。

| 指标 | 目标 | 不达标判定 |
| --- | --- | --- |
| 1000 页文本 PDF 连续滚动 | 平均 ≥ 55 fps，p95 帧时间 ≤ 25 ms | 持续低于 45 fps 或 p95 > 33 ms |
| 512×512@2x 文本页 tile 往返（Core 渲染 + 传到前端） | p95 ≤ 50 ms | p95 > 80 ms |
| 打开 50 MB 文本 PDF 到首屏可读 | ≤ 1.5 s | > 2.5 s |
| 2 MB EPUB 首次可阅读 | ≤ 3 s，与同机 Windows 版差距 ≤ 20% | > 5 s |
| 单会话连续滚动峰值 RSS（300 页扫描 PDF） | ≤ 600 MB（tile 缓存上限 256 MB） | > 800 MB |
| 关闭全部文档后常驻内存 | ≤ 空白窗口 RSS + 100 MB | 未释放会话 tile 或引擎 |

上述任一「不达标判定」触发，步骤 2 不强制走原生叠层，但必须先给出原因分析（IPC 拷贝 / canvas 合成 / MuPDF 渲染 / 缓存策略）并选择对应方案；仅当证明瓶颈在 WebView 显示层时，才切换 `NSView`/`CALayer` 叠层。tile 缓存、并发渲染线程数、缓存淘汰策略在步骤 2 固化到 `macos/platform` 配置中。

叠加层（选中、搜索命中、标注、朗读高亮、链接）：

- 文本几何由 Core 提供：按页返回行/字符框（页面坐标）和到视口坐标的变换。
- 高亮、选中、搜索命中用 DOM 绝对定位的 div 或 canvas 覆盖层绘制；标注编辑（拖动手柄、双击输入）在 DOM 层处理，Save 时把页面坐标传回 Core。
- 视频/音频、EPUB 版面仍由 MuPDF 排版，前端不参与分页；分页变化时重新取几何。

前端不直接解析 PDF/EPUB，不复制 Core 的布局逻辑，避免两端搜索结果和选区不一致。

### 4.5 平台能力实现位置

| 能力 | Windows 现有实现（macOS 不编译） | macOS 实现（全部在 `macos/` 下） |
| --- | --- | --- |
| 文件、路径、目录、应用数据目录 | `utils/FileUtil.cpp`、`DirIter.cpp`、`RegistryPaths` | `macos/platform/file_mac.mm`，实现 `FileUtil.h`/`DirIter.h` 的同名函数；设置路径返回 `~/Library/Application Support/SumatraPDF Plus/` |
| 线程、锁、任务投递、定时器 | `utils/ThreadUtil.cpp`、`UITask.cpp` | `macos/platform/thread_mac.cpp`、`task_mac.cpp`；兼容层提供 `CRITICAL_SECTION`/`Interlocked*` 等价实现 |
| HTTP、下载、WebSocket | `utils/HttpUtil.cpp`（WinINet）、`EdgeSpeechTransport.cpp`（WinHTTP） | 统一用系统 `NSURLSession`/`NSURLSessionWebSocketTask`，实现在 `macos/platform/http_mac.mm` 与 `macos/platform/edge_tts.mm`，不引入 libcurl/reqwest；Rust 侧下载也通过 bridge 调用同一层 |
| 系统字体枚举与加载 | `utils/GdiPlusUtil.cpp`、`ext/mupdf_load_system_font.c`（仅 `_WIN32` 生效） | `macos/platform/system_fonts.mm`（CoreText） |
| 图片编解码（PNG/JPEG 保存、缩略图） | `GdiPlusUtil.cpp`、WIC | `macos/platform/image_io.mm`（ImageIO/CoreGraphics） |
| 图片集合引擎（PNG/JPEG/GIF/TIFF/WebP/AVIF 文档） | `EngineImages.cpp`（GDI+ 图像帧/锁位图） | 不编译 `EngineImages.cpp`；`macos/platform/engine_images_mac.mm` 实现 `EngineImages.h` 声明的同名入口，解码用 ImageIO/MuPDF 与现有 `FzImgReader`/`WebpReader`/`AvifReader` |
| 音频解码与播放 | `LookupAudio.cpp`、`MediaOverlayAudio.cpp`（Media Foundation/WASAPI） | `macos/platform/audio_mac.mm`（AVAudioPlayer/AVAudioEngine），格式嗅探复用 Core |
| TTS | `TextToSpeech.cpp`、`SapiSpeechWorker.h`、`OfflineSpeech*.cpp`（SAPI/WinRT/`tts-hd`） | 不编译原文件；`macos/platform/tts_mac.mm` 实现文本切分/SSML 组装与 `AVSpeechSynthesizer` 兜底，主路径走 `macos/platform/edge_tts.mm` 的 Edge TTS |
| 朗读与媒体叠加调度 | `ReadAloudHighlight.cpp`、`ReadAloudFollow.cpp`、`MediaOverlayPlayer.cpp`、`MediaOverlayAudio.cpp` | 不编译原文件；SMIL 解析复用 `EpubMediaOverlay.cpp`，播放/高亮调度在 `macos/platform/media_overlay_mac.mm` + 前端 DOM 叠层 |
| OCR | `OcrOnnx.cpp`（`LoadLibrary` 加载 `onnxruntime.dll`）、`OcrService.cpp`（UI） | 经兼容层把 `LoadLibrary*` 映射到 `dlopen`，编译并复用 `OcrOnnx.cpp` 的加载与识别；模型下载器在 `macos/platform/ocr_models.cpp`，UI 在 Tauri 前端 |
| 设置读写 | `AppSettings.cpp`、`GlobalPrefs.cpp` | 复用现有实现，不改；兼容层提供路径与文件系统，保持 JSON 字段一致 |
| 剪贴板、文件对话框、打开文件、拖放、单实例 | Win32/COM | Rust 侧 `tauri-plugin-*` 与 `macos/src-tauri` |
| 通知、崩溃日志 | `Notifications.cpp`、`CrashHandler.cpp`、`DbgHelpDyn.cpp` | Rust 通知插件；`macos/platform/crash_mac.mm`（POSIX 信号 + `mach_exception`），日志继续用 `Log` |
| 打印 | `Print.cpp` | 第一版不实现 |
| 更新检查 | `UpdateCheck.cpp`（WinHTTP + 启动安装器） | 复用版本比较逻辑或在新代码中重写；下载 `.dmg` 后提示用户打开 |

### 4.6 目录结构

```
macos/
  compat/
    win/                 # 最小 Win32 兼容头：windows.h、gdiplus.h、shlobj.h、
                         # windowsx.h、wininet.h、commctrl.h 等
    base_compat.h/.cpp   # 基础类型与宏：WCHAR(char16_t)、DWORD、HANDLE、
                         # HRESULT、Interlocked*、GetTickCount、转码 API 等
    gdiplus/             # Gdiplus 命名空间最小子集（CoreGraphics/CoreText 实现）
    mupdf/helpers/pkcs7-windows.h  # 角括号包含的兼容头，声明 pkcs7_windows_new_verifier
    mupdf/helpers/pkcs7_stub.cpp   # 返回 stub verifier，跳过证书校验而不崩溃
    mupdf_wchar_bridge.cpp  # fz_open_file_w(WCHAR) 适配
  platform/              # 同名替换现有声明（文件/线程/HTTP/字体/音频/TTS/OCR 等）
    file_mac.mm
    dir_mac.cpp
    thread_mac.cpp
    task_mac.cpp
    http_mac.mm
    system_fonts.mm
    image_io.mm
    engine_images_mac.mm
    audio_mac.mm
    tts_mac.mm
    edge_tts.mm
    media_overlay_mac.mm
    ocr_models.cpp
    crash_mac.mm
    ...
  bridge/
    core_api.h           # extern "C" 接口声明
    core_api.cpp         # 会话调度、tile 渲染、搜索、标注、设置接口
    core_host.cpp        # Notify*/Theme* 等宿主符号实现，转发为 bridge 事件
  src-tauri/             # Rust crate：Tauri commands、菜单、对话框、单实例、更新
  src/                   # 前端：TypeScript/HTML/CSS（简体中文界面）
  resources/             # 字体、opencc 数据、图标、onnxruntime dylib；OCR 模型不随包
  Info.plist             # 文档类型、UTI 声明
  build.ts               # 构建入口：Core 静态库 + 前端 + cargo tauri build
```

仓库根目录只新增 `macos/`（以及本方案的文档），现有 `src/`、`ext/`、`mupdf/`、`cmd/`、`premake5*.lua`、`vs2022/` 不需要因为新增目录而改动。

`macos/core-files.json` 是 macOS 编译清单与文件处置清单的唯一来源：记录每类现有文件（macOS Core 编译 / 不编译 / 由 `macos/platform` 替代 / A 表小改），`macos/build.ts` 和 CI 检查脚本都读取它，避免文档与构建漂移。

### 4.7 需要修改的现有项目内容

下表是预计要动的全部现有文件。优先用兼容层做到不改；能不改的会在步骤 2 结束后删除对应条目。目标是现有 `src/` 的 diff 文件数不超过 7 个，总改动量控制在 350 行以内（新增代码都在 `macos/`）。文件清单以 `macos/core-files.json` 为准，CI 按该清单检查 `src/` diff；修改清单需同步更新本表并重跑架构评审。

#### A. 预计需要小改的现有文件

| 文件 | 改什么 | 原因 | 预计改动 |
| --- | --- | --- | --- |
| `src/utils/BaseUtil.h` | 用 `#if OS_WIN` 包住 Windows/GDI+ 头文件包含；`#else` 分支包含 `macos/compat/base_compat.h`；保留 `min/max`、`NO_INLINE`、`IS_UNUSED` 等宏在 macOS 也可用 | 所有文件都经过这个头，必须避免在 macOS 上找 `<windows.h>` | 15–25 行，只加预处理分支 |
| `src/common/common.h` | 用 `#if OS_WIN` 包住 `windows.h`/`shellapi.h`/`commctrl.h`/`shlobj.h`/`ole2.h`/`tlhelp32.h`/`io.h`；`#else` 引入 `macos/compat/base_compat.h` 里的 `AtomicBool`/`AtomicInt`/`LONG` 等定义 | `BaseUtil.h` 会包含它，macOS 上不能引入 Windows 头 | 10–15 行，只加预处理分支 |
| `src/EngineMupdf.cpp` | 如果兼容层提供的 pkcs7 stub verifier 不能安全通过 MuPDF 的空指针检查，则给 `#include <mupdf/helpers/pkcs7-windows.h>` 和 `GetProperties` 里签名验证段加 `#if OS_WIN`；macOS 跳过签名校验或后续接 OpenSSL | 该文件直接包含 Windows 专属 MuPDF 头，Sign verifier API 没有 macOS 实现 | 15–30 行（若 stub 可行则为 0） |
| `src/DisplayModel.cpp` | 给依赖 `gWindows` 的 `DisplayModelIsAlive`、`IsDisplayModelCurrentTab` 加 `#if OS_WIN`，macOS 分支调用 `macos/bridge/core_host.cpp` 提供的会话查询回调（按 `DocSession` 表判断存活与当前标签）；其余逻辑不变 | 该文件被列为"不改源码复用"，但代码遍历 `gWindows` 并引用 `MainWindow`/`WindowTab` 成员，兼容层无法提供这些 C++ 宿主类型 | 20–40 行，只替换宿主查询 |
| `src/ExtractPdfToc.cpp` | 文件末尾（约 30650 行起）的进度窗口/消息框代码用 `HWND`/`LONG`/Win32 消息，加 `#if OS_WIN` 包住或改为调用 `macos/bridge` 的进度回调；前面的提取逻辑不动 | 纯提取算法在这个 3 万行文件里，UI 部分与算法同文件 | 20–50 行 |
| `src/TocExtraction.cpp` | `TocDialogProc`、`ConfirmTocPageSend`、方法选择对话框等 Win32 对话框代码加 `#if OS_WIN`；macOS 由前端提供同样选择的回调 | 核心 TOC 提取逻辑可复用，但文件内混有 Win32 对话框 | 20–40 行 |
| `src/TableOfContents.cpp` | 步骤 2 确认：若整文件可不编译（UI 树控件占多数），则不改，TOC 数据操作在 `macos/bridge` 里复用其他纯逻辑；若必须复用其中纯函数，只把函数移出或加 `#if OS_WIN` | 该文件大量依赖 `HWND`/`HDC`/树控件；直接编译成本高 | 0 或 <50 行 |
| `src/EnginePs.cpp` | 第一版不编进 macOS；在 `macos/platform` 提供同名空实现 `CreateEnginePsFromFile` 返回 `nullptr`，`EngineCreate.cpp` 不改 | 依赖注册表、PATH、Win32 进程启动 | 0（第一版不改） |

`src/EngineMupdf.cpp` 之外的引擎实现（`EngineBase`、`EngineCreate`、`EngineDjVu`、`EngineEbook`、`EbookDoc`、`EbookFormatter`、`HtmlFormatter`、`MobiDoc`、`ChmFile` 等）目标是不改源码，由兼容层补齐类型和 API；`EngineImages.cpp` 例外，按 B 表改由 `macos/platform/engine_images_mac.mm` 实现。步骤 2 编译时若出现无法用兼容层覆盖的点，再按“只加 `#if OS_WIN`、不改逻辑”的标准补进上表并更新记录。

#### B. 不改源码，macOS 构建不编译，由 `macos/` 替代的现有文件

| 分组 | 现有文件 | macOS 处理 |
| --- | --- | --- |
| 平台工具（Win32 实现） | `src/utils/WinUtil.cpp`、`WinDynCalls.cpp`、`DbgHelpDyn.cpp`、`GdiPlusUtil.cpp`、`FileWatcher.cpp`、`UITask.cpp`、`Dpi.cpp`、`HttpUtil.cpp`、`FileUtil.cpp`、`DirIter.cpp`、`ThreadUtil.cpp`、`windrawlib.cpp`、`RegistryPaths.*` | 不进入 macOS 编译清单。Core 用到的函数在 `macos/platform` 同名实现或由 `macos/compat` 垫片提供 |
| 主程序与 UI 壳 | `src/SumatraPDF.cpp`、`SumatraStartup.cpp`、`MainWindow.cpp`、`Canvas*.cpp`、`Tabs.cpp`、`Toolbar.cpp`、`Menu.cpp`、`CommandPalette.cpp`、`SelectionToolbar.cpp`、`OverlayScrollbar.cpp`、`ReadAloudBar.cpp`、`FindBar.cpp`、`FindWindow.cpp`、`HomePage.cpp`、`SimpleBrowserWindow.cpp`、`SumatraDialogs.cpp`、`SumatraProperties.cpp`、`AppDialogTheme.cpp`、`Caption*.cpp`、`Notifications.cpp`、`FloatingPopupStyle.cpp`、`WindowTab.cpp`、`WindowCompare.cpp`、`TabGroupsManage.cpp`、`ToolbarPageText.h`、`SvgIcons.cpp`、`Style.*` 等 | 不编译。界面与交互在 `macos/src`（前端）和 `macos/src-tauri`（Rust）重写 |
| 控件与渲染库 | `src/wingui/`、`src/mui/`、`src/uia/`、`src/ifilter/`、`src/previewer/`、`src/regress/`、`src/testcode/`、`src/icons/` | 不编译。macOS 用 Tauri 前端控件；无障碍走系统 WebView |
| 与 UI 强耦合的阅读逻辑 | `src/ChmModel.cpp`（`wingui/HtmlWindow`）、`src/ReadAloudHighlight.cpp`、`src/ReadAloudFollow.cpp`、`src/MediaOverlayPlayer.cpp`（`MainWindow`/`Canvas`/`wingui`）、`src/EngineImages.cpp`（GDI+ 锁位图/图像帧） | 不编译。阅读高亮与媒体叠加在 `macos/platform/media_overlay_mac.mm` 与前端叠层实现；图片集合引擎用 `macos/platform/engine_images_mac.mm` 实现同名入口；CHM 文档通过 `EngineEbook.cpp` 的 `EngineChm` + `ChmFile.cpp` 读取，CHM 的 HTML 显示模型不迁移 |
| Windows 集成与安装 | `Installer*`、`Registry*`、`Uninstaller.cpp`、`RegistryPreview.*`、`RegistrySearchFilter.*`、`RegistryInstaller.*`、`SearchAndDDE.cpp`、`FileThumbnails.cpp`、`PreviewFilterStubs.cpp`、`PdfFilterOnlyStubs.cpp` | 不编译，功能不迁移 |
| Windows 专有功能 | `Print.cpp`、`Screenshot.cpp`、`OfficeConvert.cpp`、`HandwrittenSignature.cpp`、`PdfTools.cpp`、`OcrService.cpp`、`TextToSpeech.cpp`、`SapiSpeechWorker.h`、`LookupAudio.cpp`、`LookupSpeechTail.h`、`LookupTtsVoice.h`、`OfflineSpeech.cpp`、`OfflineSpeechInstall.cpp`、`OfflineVoiceCatalog.h`、`MediaOverlayAudio.cpp`、`EdgeSpeechTransport.cpp`、`CrashHandler.cpp`、`WebView`/WebView2 相关、`SimpleBrowserWindow` 的 WebView 部分、`UpdateCheck.cpp` 的安装器部分 | 不编译。OCR 加载可复用 `OcrOnnx.cpp`；其余能力在 `macos/platform`、`macos/src-tauri`、`macos/src` 实现；更新检查重写或抽公共逻辑 |
| Windows 专属第三方 | `ext/darkmodelib/`、`ext/tts-hd/`、`packages/Microsoft.Web.WebView2.*`、`mupdf/source/fitz/load-jxr-win.c`、`mupdf/platform/win32/` | 不参与 macOS 构建；macOS 用系统替代能力 |

#### C. 不改源码，通过 `macos/compat` 编译并复用的现有 Core 文件

| 模块 | 用到的兼容能力 |
| --- | --- |
| `utils` 字符串/容器/解析：`StrUtil.cpp`、`StrFormat.cpp`、`StrVec.cpp`、`JsonParser.cpp`、`HtmlPullParser.cpp`、`Archive.cpp`、`ZipUtil.cpp`、`GuessFileType.cpp`、`Log.cpp`、`CryptoUtil.cpp`、`BaseUtil.cpp` 等 | `WCHAR`=char16_t、宽字符函数、`MultiByteToWideChar`/`WideCharToMultiByte`、`GetTickCount`、`Interlocked*`、CRT `_s` 系列函数 |
| 引擎：`EngineBase.cpp`、`EngineCreate.cpp`、`EngineMupdf.cpp`、`EngineDjVu.cpp`、`EngineEbook.cpp`、`EbookDoc.cpp`、`EbookFormatter.cpp`、`HtmlFormatter.cpp`、`MobiDoc.cpp`、`ChmFile.cpp`、`PalmDbReader.cpp`、`PdfCreator.cpp`、`EngineNotifyNoOp.cpp` | COM `IStream` 最小接口、`CreateStreamFromData`、Gdiplus 排版/绘制最小子集（`Graphics`、`Font`、`StringFormat`、`Pen`、`Brush`、`Matrix`、`RectF`、`PointF`、`Color`，不含 `BitmapData`/`PropertyItem`/`ImageAttributes`）、文件映射/文件 API、`GetTickCount`、`Interlocked*`、`MultiByteToWideChar`、`fz_open_file_w` 宽字符适配、pkcs7 stub |
| 文档逻辑：`DisplayModel.cpp`、`RenderCache.cpp`、`TextSelection.cpp`、`TextSearch.cpp`、`DisplayMode.cpp`、`DocProperties.cpp`、`Annotation.cpp`、`PdfDarkMode*.cpp`、`EpubMediaOverlay.cpp`、`PdfPageAudio.cpp`、`TocCalib.cpp`、`TocStructureScan.cpp`、`ExtractBookToc.cpp`、`WordLookup.cpp`、`InlineTranslate.cpp`、`AiTocApi.cpp`、`WordToc.cpp` 等 | `DWORD`/`GetTickCount`、`CRITICAL_SECTION`/事件/等待、`GetSystemInfo`、`WCHAR`、`HWND`/`HDC` 作为空类型或空实现（仅用于未调用的声明/进度回调）；`DisplayModel.cpp` 的宿主查询按 A 表处理 |
| 设置与状态：`AppSettings.cpp`、`GlobalPrefs.cpp`、`SettingsUtil.cpp`、`SumatraConfig.cpp`、`FileHistory.cpp`、`Favorites.cpp` | 路径与原子写由 `macos/platform/file_mac` 提供；`HWND`/`HFONT` 相关字体辅助函数用空实现；设置 JSON 字段和读写流程不变 |
| MuPDF 与排版修改：`mupdf/source/html/*`、`mupdf/source/fitz/*`、`mupdf/source/pdf/*`、`mupdf/source/svg/*`、`mupdf/source/xps/*` | 不改源码；macOS 构建只挑选现有文件，跳过 `load-jxr-win.c` 等 Windows 文件；系统字体加载在 `macos/platform/system_fonts.mm` 注册 |

说明：

- `mupdf/` 和 `ext/` 现有源码不做修改；只在 `macos/build.ts` 的文件清单和编译宏里区分平台。
- 兼容层是“够用就好”的薄层：不实现完整的 Win32/GDI+，不把 macOS 专属逻辑写进兼容层；只补齐编进 macOS 的核心文件实际引用到的符号。
- 图片集合引擎 `EngineImages.cpp` 不纳入兼容层，因为其依赖的 `Gdiplus::BitmapData`/`PropertyItem`/`ImageAttributes`/`FrameDimension` 等偏图像编解码能力，改由 `macos/platform/engine_images_mac.mm` 用 ImageIO/MuPDF 实现，兼容层只需要服务文本排版/绘制。
- 设置格式兼容依赖现有 `AppSettings.cpp` 逻辑，不在 Rust 或前端另写一套设置结构。
- 宿主符号、替代实现全部位于 `macos/`：`macos/bridge/core_host.cpp`、`macos/platform/*`，不把 macOS 分支写进 `src/` 的 B/C 类文件。

## 5. 构建系统方案

macOS 上不依赖 VS/`premake5.exe`，也不改现有 `cmd/build.ts`、`cmd/build-with-mingw.ts`、`premake5.lua`。

**构建入口：`bun macos/build.ts`**

1. 用 Bun 脚本调用 `clang/clang++` 编译 C/C++ 静态库，文件清单读取 `macos/core-files.json`：
   - 公共库：`zlib`、`mupdf`（裁剪版）、`ext` 各库、`utils` 可移植部分；
   - Core：4.7 节 C 类源码 + 同声明替换的 `macos/platform`；
   - 桥接：`macos/bridge/core_api.cpp`、`core_host.cpp` 等。
   - 编译参数：`-mmacosx-version-min=15.0`、`-arch arm64`、`-std=c++23 -fno-rtti -fno-exceptions`、`-Imacos/compat/win -Imacos/compat -I.`（兼容头优先）等。
2. 前端统一用 Bun 构建静态资源（`bun build`，不引入 Vite），产物放进 `macos/src/` 的 dist。
3. `cargo tauri build` 编译 Rust、链接静态库与系统 framework，产出 `.app` 与 `.dmg`。`build.rs` 只负责 `cargo:rustc-link-lib=static=...` 和 framework 声明；C++ 编译仍由 Bun 脚本完成。
4. 只构建 `arm64`，不需要 `lipo`。
5. 依赖框架：`Cocoa`、`CoreGraphics`、`CoreText`、`ImageIO`、`AVFoundation`、`WebKit`、`UniformTypeIdentifiers`。
6. `macos/build.ts` 支持 `--check-format`，依次运行 clang-format 检查、`cargo fmt --check`、`cargo clippy`、prettier/eslint；CI 与本地开发使用同一入口。

代码签名与分发（非 App Store）：

- 本地开发用 ad-hoc 签名；发布用 Developer ID Application 证书 + Hardened Runtime，`notarytool` 公证后 staple 到 `.app`/`.dmg`。
- 不启用 App Sandbox。开启沙盒会限制用户目录读写、下载模型和调用外部程序，与当前需求冲突；但下载的 OCR 模型和 dylib 仍要校验哈希与签名。
- 更新：第一版不接 Tauri updater；复用 Core 的 `update-check.txt` 解析逻辑，经 `macos/platform/http_mac.mm` 下载 `.dmg` 并校验后提示用户手动安装。

## 6. Tauri 壳设计细节

### 6.1 窗口与导航

- 窗口、标签页、侧栏（目录/书签/缩略图/搜索/标注）、工具栏、查找栏、朗读条全部在前端实现。侧栏与标签页沿用现有 Windows 版的布局和交互，不引入新的导航模型。
- 菜单栏用 Tauri 原生菜单（`tauri::menu`），把现有 `Commands.h` 的命令 ID 映射到菜单项与快捷键；快捷键定义保留在 Core/共享表里，前端只绑定。
- 设置窗口、关于、快捷键说明、命令面板用前端页面或弹窗实现。

### 6.2 中文单语言

- macOS 壳直接写简体中文文案，不再引入 `src/mui` 和 `Translations.cpp` 的多语言表。
- Core 里少量返回给界面的固定文本（例如文件类型名、错误信息）需要中文时，在 C ABI 层统一转换或直接从现有中文翻译表取 zh-CN 项；不编译整张多语言表。
- `docs`、帮助、关于中的外部链接保持现有地址。

### 6.3 设置与数据格式兼容

这是硬要求，做法是**复用而不是重写**：

- Core 里的 `AppSettings.cpp`、`Settings.h`（`gen-settings.ts` 生成）、`GlobalPrefs` 继续作为唯一读写实现，macOS 侧只提供路径与原子写实现（`macos/platform/file_mac`）。
- 设置文件放在 `~/Library/Application Support/SumatraPDF Plus/`，文件名、JSON 结构、字段名、默认值与 Windows 版一致；不迁移到 Tauri store 插件的目录或格式。
- 书签、标注、最近文件、历史记录等数据文件同样沿用现有格式和文件命名。页面锚点保持基于页号/字符偏移的既有表示，不因 macOS 版引入新的锚点类型。
- 端到端校验：用同一份设置和标注文件在 Windows 与 macOS 上分别打开，比较读写后的字段差异；未知字段必须原样保留。

平台相关字段的归一化规则（字段名以 `Settings.h` 为准，集中实现在 `macos/platform/settings_mac`，不改 `AppSettings.cpp` 的解析结构）：

| 字段组 | macOS 读取 | macOS 写回 | 兼容测试断言 |
| --- | --- | --- | --- |
| `windowPos`、`searchUIWindowPos` 等窗口矩形 | 按当前屏幕可见区域裁剪，不合法值回退默认居中 | 写当前平台窗口位置 | 文件结构合法，不越界；双端各自读取不崩溃 |
| `treeFontName`、默认 UI 字体等字体名 | 字体不存在时映射到系统字体（如 PingFang SC / 思源宋体），映射表在 `macos/platform/settings_mac` | 保留读入的原字符串，不做无提示替换 | 未知字体不报错；写回后 Windows 端字段不变 |
| `externalViewers`（`commandLine` 等）及外部程序路径 | 路径按原样保存；不存在/非可执行时仅在内存禁用菜单入口 | 保留原字符串 | Windows 绝对路径在 macOS 不导致设置解析失败 |
| `uiLanguage` | 忽略，界面固定简体中文 | 写 `zh-CN` | 写回后字段为合法语言码 |
| `timeOfLastUpdateCheck`、`lastPrefUpdate` 等时间字段 | 沿用现有数值序列化，经兼容层 `FILETIME` 转换 | 写同等格式数值 | 双端读回时间无明显偏移 |
| 其余字段 | 按现有 `AppSettings.cpp` 默认逻辑 | 原样写回 | 与 Windows 字段值一致；未知字段保留 |

回归样本：把一份 Windows 侧生成的设置、标注、书签文件放到 `macos/tests/fixtures/`（由测试脚本对比读写结果，差异只能落在上表白名单内；连续两次读写必须稳定）。

### 6.4 OCR 模型下载

先说明 Windows 版现状：目前**没有应用内下载**。`OcrOnnx.cpp`/`OcrService.cpp` 只从 `{exedir}/ocr/` 找 `onnxruntime.dll`、`PP-OCRv6_*.onnx` 和字典文件，缺失时提示用户把文件放进该目录（`ocr/README.txt` 写了手动获取地址）；打包脚本 `copyOcrSidecar` 只是把仓库 `ocr/` 里已有的文件复制到输出目录。所以 macOS 的模型下载功能是新写的模块，不是从 Windows 版搬。

- 应用包不内置模型；首次进入 OCR 时检查 `~/Library/Application Support/SumatraPDF Plus/ocr/`。
- 第一版模型清单（文件名、大小、SHA-256、下载地址）随包放在 `macos/resources/ocr-models.json`，文件托管在项目 GitHub Releases；下载基址可在配置中覆盖，方便后续换自有地址，不影响架构。
- 下载到临时文件，校验 SHA-256 后原子改名；支持断点/重试和进度事件；并发进入 OCR 时只允许一个下载任务，重复请求复用同一进度事件流。
- 下载器放在 `macos/platform/ocr_models.cpp`，模型选择、文件名匹配、字典配对规则沿用 `OcrOnnx.cpp` 的现有逻辑（Fast/Balanced/Hybrid 三档及回退）。
- 模型文件沿用现有 `ocr/` 目录名和 `ppocrv6_*` / `PP-OCRv6_*` 命名；`libonnxruntime.dylib` 随包放在 `Contents/Frameworks/` 并参与签名，不单独下载。
- 模型加载复用 `OcrOnnx.cpp` 的识别与后处理部分，只替换动态库加载（兼容层把 `LoadLibrary*` 映射到 `dlopen`）。

### 6.5 TTS 与媒体叠加

Windows 的 `TextToSpeech.cpp`、`ReadAloudHighlight.cpp`、`ReadAloudFollow.cpp`、`MediaOverlayPlayer.cpp` 都直接依赖 WinRT/SAPI、`MainWindow`、`Canvas`、`wingui`，macOS 不编译这些文件，也不宣称复用其实现。macOS 侧重新组织：

- **TTS 主路径**：`macos/platform/edge_tts.mm` 用 `NSURLSessionWebSocketTask` 实现 Edge TTS（文本切分、SSML 组装、音频流接收都在此文件内完成，需要网络）。
- **离线兜底**：`macos/platform/tts_mac.mm` 用 `AVSpeechSynthesizer` 和系统中文语音，不移植 `ext/tts-hd`。
- **朗读高亮与跟随**：前端基于 Core 提供的当前页文本几何画 DOM 高亮层；当前朗读位置/词由 `macos/platform/tts_mac.mm` 的时间戳或前端估算给出，自动跟随与停止/继续逻辑在 `macos/platform/media_overlay_mac.mm` 与前端实现；不编译 `ReadAloudHighlight.cpp`/`ReadAloudFollow.cpp`。
- **EPUB Media Overlays**：纯解析 `EpubMediaOverlay.cpp` 复用于 C 表；时间轴播放、跨文档续播、音频播放由 `macos/platform/media_overlay_mac.mm`（`AVAudioPlayer`）和前端控制条实现，不编译 `MediaOverlayPlayer.cpp`/`MediaOverlayAudio.cpp`。
- 如果后续要求“完全离线的中文自然语音”，再单独引入本地语音模型（下载方式与 OCR 模型相同）；第一版不承诺。

### 6.6 其他原生能力

- 文件关联：`Info.plist` 声明 PDF/EPUB/MOBI/CBZ/DjVu/CHM/XPS 等 UTI；应用启动和 `open -a` 通过 Tauri 事件把文件路径传给前端再调 Core。
- 拖放：Tauri 窗口拖放事件，支持同时打开多个文件。
- 更新检查：第一版不接 Tauri updater；沿用 `update-check.txt` 拉取与版本比较，经 `macos/platform/http_mac.mm`（NSURLSession）下载 `.dmg` 并校验后提示用户手动安装，不自替换正在运行的 `.app`。
- 主题：跟随系统深浅色（`matchMedia('(prefers-color-scheme: dark)')`）并应用 Core 的主题配色；文档配色模式仍由 Core 决定。

## 7. 功能迁移矩阵

| 功能 | Windows 现状 | macOS 方案 | 阶段 |
| --- | --- | --- | --- |
| PDF/XPS/EPUB/MOBI/CBZ/DjVu/CHM/图片打开 | `EngineCreate` + `EngineMupdf` 等 | 复用 Core 源码，经 `macos/compat` 编译；`load-jxr-win.c` 不参与构建 | 步骤2 |
| 渲染缓存、连续滚动、缩放、旋转 | `DisplayModel` + `RenderCache` + `Canvas` | Core 复用；tile 经 C ABI → Tauri 像素协议 → canvas 显示 | 步骤2/3 |
| 文本选择/搜索/复制、目录、书签、最近文件 | Core + UI 壳 | Core 复用；UI 用前端实现；几何数据由 Core 提供 | 步骤3 |
| 标注显示/编辑、EPUB 标注、批注侧栏 | `Annotation`、`EditAnnotations`、`EbookAnnotations` | Core 复用；交互在 DOM 叠层，写入走 C ABI | 步骤3 |
| 主题、文档配色、自定义配色 | `Theme`、`AppSettings` | 设置结构与读写复用；系统外观由 WebView 媒体查询监听 | 步骤3 |
| EPUB 重排、字体设置、字体枚举 | `EngineMupdf` + `EbookFontConfig` | 字体枚举换 CoreText；排版在 MuPDF 内不变 | 步骤3 |
| 朗读（TTS） | SAPI + WinRT + 离线 `tts-hd` + Edge TTS | 不编译原 TTS/朗读 UI 文件；`macos/platform/tts_mac.mm` + `edge_tts.mm` 新实现播放与时间戳，前端 DOM 高亮 | 步骤4 |
| 媒体叠加播放 | SMIL 解析 + Media Foundation | `EpubMediaOverlay.cpp` 复用 SMIL 解析；播放/调度在 `macos/platform/media_overlay_mac.mm` + 前端 | 步骤4 |
| AI 目录、AI 翻译、在线词典 | `AiTocApi`、`InlineTranslate`、`WordLookup` | 请求/解析复用 Core；HTTP 统一走 `macos/platform/http_mac.mm`（NSURLSession） | 步骤4 |
| 首页/AI 侧栏/内置浏览器 | WebView2 独立窗口 | 前端页面或 Tauri 子 WebView；不再需要单独 WebView2 | 步骤4 |
| 打印 | `Print.cpp`（winspool） | 第一版不实现 | 不做 |
| OCR | `OcrOnnx` + `ocr/onnxruntime.dll` + 模型 | 随包 `libonnxruntime.dylib`；模型按需下载；识别与后处理复用 | 步骤5 |
| 图片保存/裁剪/缩放 | GDI+ | ImageIO/CoreGraphics（`macos/platform/image_io.mm`） | 步骤5 |
| 更新检查 | WinHTTP 下载 + 启动安装器 | 沿用版本检查逻辑，下载 `.dmg` 后提示 | 步骤5 |
| 文件关联/拖放/最近文件 | 注册表、DDE、命令行 | `Info.plist` + Tauri 事件 | 步骤3 |
| Office 转 PDF | Word COM | 不做 | 不做 |
| 手写签名 | `HandwrittenSignature`（GDI+ 笔迹） | 不做 | 不做 |
| IFilter/资源管理器预览/缩略图/UIA/注册表安装 | Windows 专有 | 不迁移 | 不做 |

## 8. 实施步骤

共 5 步，按顺序完成。每一步结束都要满足：macOS 目标可构建、现有 Windows 目标构建不回归（至少 `bun cmd/build.ts` 与单元测试通过）、该步验收项可演示。

### 步骤 1：兼容层、垂直切片与无头构建冒烟

- 建 `macos/compat/win/` 最小兼容头、`macos/compat/base_compat`、`macos/platform` 骨架，以及 `macos/core-files.json` 初始清单（每个 `src/*.cpp/.h` 的处置）。
- 给 `src/utils/BaseUtil.h`、`src/common/common.h` 加 `#if OS_WIN` 分支，Windows 分支行为不变。
- 新增 `macos/build.ts`，先编 `zlib`、裁剪版 `mupdf`、`utils` 可移植部分与兼容层，产出无头测试可执行文件。
- **垂直切片编译验证**：至少让 `EngineMupdf.cpp`、`DisplayModel.cpp`、`HtmlFormatter.cpp` 各一个翻译单元通过编译/链接，产出 `macos/compat/symbols.md`（实际补齐的兼容符号与 GDI+ 子集 API 清单）；据此确认 4.7 A 表与 350 行预算是否成立，超出预算需先更新方案。
- 验收：`clang++` 编译通过；Windows Debug/Release 继续通过；无头程序能用 MuPDF 打开 PDF 并输出页数；垂直切片编译/链接通过并产出兼容符号清单。

### 步骤 2：Core 跑通、C ABI 与 Tauri 渲染验证

- 用兼容层编译并跑通 `EngineBase`、`EngineCreate`、`EngineMupdf`、`EngineDjVu`、`DisplayModel`、`RenderCache`、`TextSelection`、`TextSearch`、`Annotation`、`AppSettings` 等现有 Core 文件；完成 4.7 A 表的最小条件编译。
- 实现 `macos/bridge/core_api.h/.cpp`、`core_host.cpp`、`macos/platform/task_mac.cpp`：CoreDispatcher 单线程串行调度、`DocSession` 生命周期、`gWindows` 回调、`Notify*`/`Theme*` 宿主适配（步骤 2 可先用 `EngineNotifyNoOp.cpp` 占位）、打开文档、页数、页面尺寸、渲染 tile、文本与搜索、设置读写。
- 搭最小 Tauri 工程，Rust 链接 Core 静态库，实现文档打开 + 单页 tile 显示；用 1000 页级 PDF、300 页扫描 PDF、2 MB EPUB 测 4.4 节性能与容量门槛，对比「命令返回原始字节」与「自定义协议」两种传图方式。
- 验收：无头程序可列出 TOC、搜索、提取文本、导出页面 PNG，EPUB 页数与 Windows 版一致，同一样例纯 MuPDF 渲染输出哈希一致或差异有记录；4.4 节所有性能指标达标或有原因分析与方案调整；关闭文档后渲染线程与 tile 被回收；`src/` 改动符合 4.7 目标。

### 步骤 3：最小可用阅读器（Tauri 壳）

- 窗口、标签页、侧栏（目录/书签/缩略图/搜索）、画布滚动缩放、查找栏、状态栏页码、原生菜单与快捷键（映射 `Commands.h`）、打开文件/拖放/文件关联。
- 设置复用 `AppSettings`，按 6.3 节字段归一化规则实现并验证与 Windows 设置文件互读；最近文件、历史导航、输入法、右键菜单、复制。
- 异常路径：打不开/损坏文件、加密 PDF 密码错误与取消、加载中关闭文档、查找无结果/空态、拖入多个文件、输入法组合输入、剪贴板复制/粘贴、快速切换标签；Web UI 实现前先过一遍页面/交互规范检查。
- 验收：能完成"打开大 PDF → 搜关键词 → 跳转 → 选文本复制 → 加书签 → 切深色主题 → 退出重开恢复"完整链路；使用 `macos/tests/fixtures/` 的双端样本验证设置读写差异只在 6.3 白名单内；上述异常路径逐项记录结果。

### 步骤 4：阅读增强与网络功能

- 注释渲染与编辑、文本高亮、按 6.5 节实现 TTS 与朗读高亮（Edge TTS + AVSpeechSynthesizer，前端 DOM 高亮）、按 6.5 节实现 EPUB Media Overlays（复用 `EpubMediaOverlay.cpp` 解析）、AI 目录与翻译（统一走 `macos/platform/http_mac.mm`）、更新检查（自定义下载 `.dmg`）。
- 验收：各入口都有手工验收清单，覆盖正常、失败、取消、空态；核心链路有自动化/脚本覆盖。

### 步骤 5：OCR、分发与收尾

- OCR 模型下载管理、onnxruntime dylib 加载、识别入口；图片工具；崩溃日志与日志导出。
- Developer ID 签名、公证、DMG、CI 构建（macOS 15 runner）、普通用户路径全量冒烟。
- 验收：全新机器（未登录开发者账号）双击 DMG 可打开、首次打开文件、按需下载 OCR 模型并识别、TTS 播放、崩溃后生成可读日志。

## 9. 风险与对策

| 风险 | 影响 | 对策 |
| --- | --- | --- |
| 兼容层语义偏差（Win32 字符串、线程、路径、GDI+ 子集在 macOS 上行为不同） | 渲染或分页结果异常、偶发死锁 | 兼容层只实现编进 macOS 的核心文件用到的符号；步骤 1 用垂直切片编译产出 `symbols.md` 清单；路径/字符串/线程都有单元测试；图片编解码改走平台实现，复杂行为不放兼容层，放 `macos/platform` |
| Core 与 UI 耦合符号（`gWindows`/`Notify*`/`Theme*`）缺失 | 链接失败或行为不符 | 按 4.3 宿主适配设计：`EngineNotifyNoOp.cpp` 占位 + `macos/bridge/core_host.cpp` 实现事件与主题；`DisplayModel.cpp` 宿主查询按 4.7 A 表处理 |
| 兼容层改动扩散到现有源码 | 维护两套逻辑、Windows 回归 | 新代码只进 `macos/`；必须改的现有文件只加 `#if OS_WIN` 且不改逻辑；`macos/core-files.json` 单一清单；CI 检查 `src/` diff 是否超出 4.7 清单与 350 行预算 |
| 兼容头通过 include 路径遮蔽系统头导致误包含 | 难排查的编译/运行问题 | 兼容头只使用 Windows 专属文件名（`windows.h`、`gdiplus.h` 等），不遮蔽标准头；构建脚本固定 include 顺序并在 CI 检查 |
| WKWebView canvas 显示大位图的吞吐/内存不达标 | 步骤2/3 | 先按 4.4 节性能门槛实测；tile 化 + 原始字节协议，避免 JSON/base64；先定位瓶颈（IPC/canvas/MuPDF/缓存），仅当确认瓶颈在 WebView 显示层时切原生 `NSView`/`CALayer` 叠层 |
| Tauri/Rust 引入新工具链，增加构建复杂度 | 步骤1/2 | C++ 仍由 Bun 脚本编译成静态库，Rust 只做薄 FFI 和原生能力；跨语言边界限制在 `macos/bridge` |
| UI 层重写成本被低估 | 步骤3 | 第一版只做阅读必需界面；批量工具、高级编辑后置；把纯逻辑从 UI 文件中抽出来共享 |
| 设置格式与 Windows 不一致 | 跨端使用 | 复用 `AppSettings.cpp` 读写，不另写 Rust 设置存储；用同一份文件做双端读写差异测试，未知字段保留 |
| 文本排版/字体度量差异导致 EPUB 分页变化 | 跨端体验不一致 | 排版和字体回退都在 MuPDF 内完成，两端使用同一字体资源集；字体枚举差异只在"选择系统字体"时出现，记录映射表 |
| `mupdf/`、`ext/` 本地修改多，构建脚本容易和上游脱节 | 步骤2/5 | 不改这些目录的源码；用同一份文件清单/宏定义源；增加两端构建文件集一致性检查脚本 |
| Edge TTS 依赖网络，离线场景能力下降 | 步骤4/5 | 系统 `AVSpeechSynthesizer` 离线兜底并在界面标注音色差异；完全离线的高质量语音单独立项 |
| OCR 模型下载失败/校验不完整 | 步骤5 | 临时文件 + SHA-256 + 原子替换 + 断点重试；界面给出失败原因和手动放置目录 |
| 非 App Store 分发的 Gatekeeper/公证 | 步骤5 | 尽早配置 Developer ID 与公证流程；DMG 内放安装说明；下载的模型和 dylib 做签名/哈希校验 |

## 10. 测试与验收

- 单元测试：优先把 `src/utils`、`EpubMediaOverlay`、`TextSearch`、`Annotation`、`PdfAdjustmentGeometry` 等纯逻辑测试迁到 macOS 构建；现有 `tests/` 与 `cmd/run-tests.ts` 作为入口扩展。
- 渲染一致性：固定 MuPDF 版本与字体，批量导出样例页面 PNG，记录哈希；Windows 与 macOS 不一致时先判断是字体回退还是像素格式/缩放差异。
- 设置兼容：使用 `macos/tests/fixtures/` 的 Windows 设置/标注/书签样本双端读写，逐字段比对，差异只能落在 6.3 节字段白名单内，且连续读写稳定。
- 性能验收：每次合并前对 `macos/benchmarks/` 的固定样例执行步骤 2 基准，对照 4.4 节门槛输出结果；指标回退超过 10% 需在 PR 中说明。
- 兼容层验收：步骤 1 垂直切片编译通过并生成 `macos/compat/symbols.md`；后续新增兼容符号需同步该清单。
- 改动约束检查：CI 读取 `macos/core-files.json`，检查 `src/` 的 macOS 相关修改只出现在 4.7 节 A 表清单内且总行数不超过 350 行，`ext/`、`mupdf/` 无源码改动。
- 回归样例：`testdata/`、现有 EPUB/PDF 回归清单；新增一个 `macos` 手工验收表，覆盖步骤 3 验收链路、异常态和步骤 4/5 每个功能入口。
- 构建门禁：Windows Debug（`bun cmd/build.ts`）、macOS Debug（`bun macos/build.ts`）双端都必须在合并前通过。

## 11. 已定决策与待确认

- OCR 模型托管：第一版清单随包（`macos/resources/ocr-models.json`），文件放在项目 GitHub Releases；下载基址可通过配置覆盖，后续换自有地址只改配置，不阻塞步骤 1–4。
- 截至本版，无阻塞性待确认项；实现阶段如遇与 4.7 预算或性能门槛冲突的变更，按架构评审流程更新本文档后再推进。
