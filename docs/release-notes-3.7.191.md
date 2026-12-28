# SumatraPDF Plus 3.7.191

## 中文

- 安装包 `SumatraPDF-Plus-install.exe` 使用和主程序相同的图标。以前资源管理器里显示的是 Windows 默认程序图标。
- 检查更新时，如果 GitHub 连不上，会改从 Gitee 读取版本信息，并从 Gitee 下载更新用的程序。
- 作者名单把 dengxibo 写为 Sumatra PDF Plus 的作者和维护者，并补上代码贡献者，以及按反馈和复测多少排列的测试网友。龙泉铸剑等在小众软件帖和 GitHub 上长期提意见、认真测试的人都写进去了。
- 帮助菜单的「手册」仍打开程序内置页面。「在线手册」和「快捷键」打开 Sumatra PDF Plus 自己的页面。关于窗口的主页、用户手册和讨论页也改到本分支。GitHub 连不上时，这些网页改从 Gitee 打开。

**升级**　已有完整安装的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。

**全新安装**　下载 `SumatraPDF-Plus-install.exe`，默认安装到 Program Files，安装后带上主程序、OCR、字体、朗读运行库和精简词典。便携完整包是 `SumatraPDF-Plus-portable.zip`。单文件可下载 `SumatraPDF-Plus.exe`。macOS 下载 `SumatraPDF-Plus-3.7.191-arm64.dmg`。

Gitee 单个附件不能超过 100 MB。安装包和便携完整包在 Gitee 上是分卷：`SumatraPDF-Plus-install.part1.rar`、`SumatraPDF-Plus-install.part2.rar`，以及 `SumatraPDF-Plus-portable.part1.rar`、`SumatraPDF-Plus-portable.part2.rar`。两个分卷放在同一文件夹，用 WinRAR 或 7-Zip 打开 `part1`。

macOS 对从网上下载且未签名的安装包会有安全限制。安装前请先执行：

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.191-arm64.dmg
```

## English

- The `SumatraPDF-Plus-install.exe` installer now uses the same icon as the program. Explorer previously showed the generic Windows application icon.
- If GitHub cannot be reached, the update check reads the version file from Gitee and downloads the update from Gitee.
- The authors list names dengxibo as the author and maintainer of Sumatra PDF Plus, and includes code contributors and testers ordered by how much they reported and retested, including 龙泉铸剑 and other readers on the Appinn thread and GitHub issues.
- Help > Manual still opens the built-in page. Manual On Website and Keyboard Shortcuts open Sumatra PDF Plus's own pages. The About window home, user manual, and discussions links also point at this fork. If GitHub cannot be reached, those web pages open from Gitee.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation.

**New installation**  Download `SumatraPDF-Plus-install.exe`. It installs to Program Files by default and includes the program, OCR, fonts, speech runtime, and the slim dictionary. The portable complete package is `SumatraPDF-Plus-portable.zip`. The single file is `SumatraPDF-Plus.exe`. On macOS, download `SumatraPDF-Plus-3.7.191-arm64.dmg`.

Gitee release files cannot exceed 100 MB. The installer and portable package are split there as `SumatraPDF-Plus-install.part1.rar`, `SumatraPDF-Plus-install.part2.rar`, `SumatraPDF-Plus-portable.part1.rar`, and `SumatraPDF-Plus-portable.part2.rar`. Put both volumes in one folder and open `part1` with WinRAR or 7-Zip.

macOS restricts unsigned packages downloaded from the internet. Before installing, run:

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.191-arm64.dmg
```
