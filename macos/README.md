# macOS 构建与开发指南

本目录是 SumatraPDF Plus 的 macOS 实现：C++ Core 通过 `macos/compat` 和 `macos/platform` 编译为静态库，`macos/bridge` 提供 C ABI，Rust/Tauri 2 负责窗口与原生能力，TypeScript 前端位于 `macos/web`。

## 环境要求

- macOS 15 或更高版本（Apple Silicon / arm64）
- Xcode Command Line Tools（提供 `clang`、`clang-format`、`codesign`、`hdiutil` 等）
- [Bun](https://bun.sh/)（用于运行构建脚本、测试与打包）
- Rust stable 工具链与 Cargo（首次构建需要联网下载 crate；若依赖已缓存可使用 `--offline`）

检查工具链：

```bash
sw_vers
xcode-select -p
clang --version
bun --version
cargo --version
```

## 日常构建

在项目根目录执行：

```bash
bun macos/build.ts
```

输出：

- `out/macos-dbg64/lib/*.a`：C++ 静态库
- `out/macos-dbg64/sumatra-headless`：无界面的调试/校验程序
- `out/macos-dbg64/sumatra-core-verify`：核心功能脚本测试入口
- `macos/web/main.js`：由 `macos/web/src/main.ts` 打包生成的前端文件

常用参数：

```bash
# Release 构建，输出到 out/macos-rel64
bun macos/build.ts --release

# 清理后重建（修改公共头文件或怀疑增量缓存过期时使用）
bun macos/build.ts --clean
```

## 运行应用（Debug）

当前项目**不使用** `npm run tauri dev` / `tauri dev`：

- 仓库根目录没有 `package.json`，未安装 `tauri-cli`
- [src-tauri/tauri.conf.json](src-tauri/tauri.conf.json) 未配置 `devUrl`，前端通过 `frontendDist: "../web"` 在编译时内嵌进 Rust 二进制
- 没有 Vite/HMR 热更新，前端改动后需要重新生成 `main.js` 并重启应用

运行步骤：

```bash
# 1. 构建前端与 C++ 静态库
bun macos/build.ts

# 2. 编译并启动 Rust/Tauri 应用
cargo run --features custom-protocol --manifest-path macos/src-tauri/Cargo.toml
```

如果本地 Cargo 依赖缓存完整，可追加 `--offline` 避免访问网络：

```bash
cargo run --offline --features custom-protocol --manifest-path macos/src-tauri/Cargo.toml
```

等价于直接运行已生成的二进制：

```bash
./macos/src-tauri/target/debug/sumatra-reader
```

修改代码后的最小重建方式：

| 修改内容 | 需要执行的命令 |
| --- | --- |
| 前端 `macos/web/src/*.ts`、`index.html`、`styles.css` | `bun macos/build.ts`（重新生成 `macos/web/main.js`），然后重新 `cargo run` |
| Rust `macos/src-tauri/src/*.rs`、菜单或命令 | `cargo run --features custom-protocol --manifest-path macos/src-tauri/Cargo.toml` |
| C++ `src/`、`macos/bridge`、`macos/platform`、`macos/compat` | `bun macos/build.ts`，然后重新 `cargo run` |

`macos/src-tauri/build.rs` 会根据 `PROFILE` 自动链接 `out/macos-dbg64/lib`（debug）或 `out/macos-rel64/lib`（release）。

## 调试

使用 lldb 调试 Rust 二进制：

```bash
lldb ./macos/src-tauri/target/debug/sumatra-reader
```

常用环境变量：

| 变量 | 作用 |
| --- | --- |
| `SUMATRA_SETTINGS_PATH` | 覆盖设置文件路径，便于隔离测试 |
| `SUMATRA_OCR_DIR` | 覆盖 OCR 模型与 `libonnxruntime.dylib` 所在目录 |
| `SUMATRA_OCR_MANIFEST` | 覆盖 OCR 模型清单路径 |
| `SUMATRA_OCR_BASE_URL` | 覆盖 OCR 模型下载基址 |
| `SUMATRA_CRASH_LOG_DIR` | 覆盖崩溃日志目录（默认 `~/Library/Application Support/SumatraPDF Plus/logs`） |

查看崩溃日志也可通过菜单“工具 > 查看崩溃日志…”。

## 测试

核心功能脚本测试（需先执行 `bun macos/build.ts`）：

```bash
bun macos/tests/core_step3_test.ts
bun macos/tests/settings_compat_test.ts
bun macos/tests/frontend_utils_test.ts
bun macos/tests/core_step4_test.ts
bun macos/tests/core_step4_tts_test.ts
bun macos/tests/core_step4_http_test.ts
bun macos/tests/core_step5_ocr_test.ts
bun macos/tests/core_step5_image_test.ts
bun macos/tests/core_step5_crash_test.ts
```

Rust 侧测试：

```bash
cargo test --features custom-protocol --manifest-path macos/src-tauri/Cargo.toml
```

直接使用 `sumatra-core-verify` 校验导出图片、崩溃日志等能力：

```bash
./out/macos-dbg64/sumatra-core-verify \
  path/to/book.pdf \
  --save-image 1 /tmp/page1.png 0 1 0 0 0 0 90
```

参数依次为：`--save-image 页码 输出路径 格式(0=PNG,1=JPEG,2=TIFF) 缩放 裁剪X 裁剪Y 裁剪宽 裁剪高 JPEG质量`。

## 发布打包

本地 ad-hoc 签名并生成 DMG：

```bash
bun macos/package.ts
```

跳过 C++/Rust 构建、复用已编译产物：

```bash
bun macos/package.ts --skip-build
```

产物：

- `out/macos-rel64/SumatraPDF Plus.app`
- `dist/macos/SumatraPDF-Plus-<版本>-arm64.dmg`

正式发布时通过环境变量签名与公证：

```bash
# Developer ID Application 证书名称
SIGN_IDENTITY="Developer ID Application: Your Name (TEAMID)" bun macos/package.ts

# 使用 notarytool keychain profile 公证并 staple DMG
NOTARY_PROFILE="your-profile" \
SIGN_IDENTITY="Developer ID Application: Your Name (TEAMID)" \
bun macos/package.ts

# 或直接提供 Apple ID 凭据
APPLE_ID="you@example.com" \
APPLE_TEAM_ID="TEAMID" \
APPLE_APP_PASSWORD="app-specific-password" \
SIGN_IDENTITY="Developer ID Application: Your Name (TEAMID)" \
bun macos/package.ts
```

未配置 `SIGN_IDENTITY` 时使用 ad-hoc 签名，仅适合本机运行；未配置公证凭据时会跳过公证并提示。

## 常见问题

- **链接或运行时报找不到新符号**：修改头文件后增量编译可能未重编依赖文件，执行 `bun macos/build.ts --clean`。
- **Cargo 报离线模式缺少依赖**：去掉 `--offline` 让 Cargo 下载缺少的 crate，或先执行 `cargo fetch --manifest-path macos/src-tauri/Cargo.toml`。
- **修改前端后界面未变化**：前端被内嵌进 Rust 二进制，需重新执行 `bun macos/build.ts` 并重新启动应用。
- **OCR 模型缺失**：在应用内通过“工具 > OCR 模型状态…”下载，或设置 `SUMATRA_OCR_DIR` 指向已包含模型与 `libonnxruntime.dylib` 的目录。
- **真实 OCR 推理依赖外部模型**：`macos/resources/ocr-models.json` 中空 SHA-256 表示发布前需回填校验值与下载地址。
