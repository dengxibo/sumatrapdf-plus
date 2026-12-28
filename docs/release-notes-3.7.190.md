# SumatraPDF Plus 3.7.190

## 中文

- 大图或整页扫描图上，左键拖动改为平移页面。以前会先取出整张图，几十 MB 的图会把窗口卡住。小插图仍可拖出；大图可用右键菜单复制。
- CAD 矢量工程图在屏幕上不再对线条做高倍抗锯齿。放大或缩小后重新变清晰更快。文字仍保持抗锯齿；细线仍按工程图增强加粗，缩小时不容易看不见。
- 文档颜色按钮改回：按下带阴影时页面用原稿颜色，不跟随主题；不按时页面跟随主题。

**升级**　已有完整安装的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。

**全新安装**　下载 `SumatraPDF-Plus-install.exe`，默认安装到 Program Files，安装后带上主程序、OCR、字体、朗读运行库和精简词典。便携完整包是 `SumatraPDF-Plus-portable.zip`。单文件可下载 `SumatraPDF-Plus.exe`。macOS 下载 `SumatraPDF-Plus-3.7.190-arm64.dmg`。

macOS 对从网上下载且未签名的安装包会有安全限制。安装前请先执行：

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.190-arm64.dmg
```

## English

- Left-drag on a full-page scan or a large embedded image now pans the page. Previously the reader extracted the whole image first, and a multi-megabyte image could freeze the window. Small pictures can still be dragged out; a large image can still be copied from the context menu.
- Vector CAD drawings no longer use high-sample graphics anti-aliasing on screen. Zooming back to a sharp view is faster. Text stays anti-aliased, and engineering-drawing enhance still thickens hairlines so they remain visible when zoomed out.
- The document color button is pressed, with a shadow, when the page keeps its own colors and does not follow the theme. When it is not pressed, the page follows the theme.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation.

**New installation**  Download `SumatraPDF-Plus-install.exe`. It installs to Program Files by default and includes the program, OCR, fonts, speech runtime, and the slim dictionary. The portable complete package is `SumatraPDF-Plus-portable.zip`. The single file is `SumatraPDF-Plus.exe`. On macOS, download `SumatraPDF-Plus-3.7.190-arm64.dmg`.

macOS restricts unsigned packages downloaded from the internet. Before installing, run:

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.190-arm64.dmg
```
