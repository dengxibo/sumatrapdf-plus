# SumatraPDF Plus 3.7.200

## 中文

- Markdown 会显示文件旁边的相对路径图片，并绘制 `$...$`、`$$...$$` 公式。宽表会缩进页面，代码块会高亮，过长的行会折行。
- 新的设置文件默认打开平滑滚动，以及在滚动条上快速翻页。已经保存过的这两项保持原值。
- 主工具栏可以分别显示或隐藏标注、电子书字体、显示工具，以及识别和朗读这几组按钮。设置里的界面页和工具栏空白处右键都可以改。
- 双显示器退出全屏时，旁边那块屏幕不再闪出窗口边缘，屏幕顶边也不再闪出一条细线。

**升级**　已有完整安装的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。

**全新安装**　下载 `SumatraPDF-Plus-install.exe`，默认安装到 Program Files，安装后带上主程序、OCR、字体、朗读运行库和精简词典。便携完整包是 `SumatraPDF-Plus-portable.zip`。单文件可下载 `SumatraPDF-Plus.exe`。macOS 下载 `SumatraPDF-Plus-3.7.200-arm64.dmg`。

Gitee 单个附件不能超过 100 MB。安装包和便携完整包在 Gitee 上是分卷：`SumatraPDF-Plus-install.part1.rar`、`SumatraPDF-Plus-install.part2.rar`，以及 `SumatraPDF-Plus-portable.part1.rar`、`SumatraPDF-Plus-portable.part2.rar`。两个分卷放在同一文件夹，用 WinRAR 或 7-Zip 打开 `part1`。

macOS 对从网上下载且未签名的安装包会有安全限制。安装前请先执行：

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.200-arm64.dmg
```

## English

- Markdown shows relative images beside the file and draws `$...$` and `$$...$$` math. Wide tables fit on the page, fenced code is highlighted, and long lines wrap.
- A new settings file turns on smooth scrolling and fast page scrolling over the scrollbar. A settings file that already saved either value keeps it.
- The main toolbar can show or hide the annotation, ebook font, display, and reading button groups. The Interface settings page and a right-click on empty toolbar space both change them.
- Leaving fullscreen on two monitors no longer flashes the window edge onto the neighboring screen, and no longer flashes a thin line along the top of the screen.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation.

**New installation**  Download `SumatraPDF-Plus-install.exe`. It installs to Program Files by default and includes the program, OCR, fonts, speech runtime, and the slim dictionary. The portable complete package is `SumatraPDF-Plus-portable.zip`. The single file is `SumatraPDF-Plus.exe`. On macOS, download `SumatraPDF-Plus-3.7.200-arm64.dmg`.

Gitee release files cannot exceed 100 MB. The installer and portable package are split there as `SumatraPDF-Plus-install.part1.rar`, `SumatraPDF-Plus-install.part2.rar`, `SumatraPDF-Plus-portable.part1.rar`, and `SumatraPDF-Plus-portable.part2.rar`. Put both volumes in one folder and open `part1` with WinRAR or 7-Zip.

macOS restricts unsigned packages downloaded from the internet. Before installing, run:

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.200-arm64.dmg
```
