# SumatraPDF Plus 3.7.194

## 中文

- 缩略图侧栏可用 Ctrl 和 Shift 选页。右键菜单里的「打印选中页面」会打开打印对话框，并按页码顺序填好范围，例如 `1,3,5-8`。一段连续页和几段分开的页都会马上打开对话框。只选一页时只打印这一页。右键点在未选中的页上时，只打印这一页。不能编辑但允许打印的文档也可以这样打印。

**升级**　已有完整安装的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。

**全新安装**　下载 `SumatraPDF-Plus-install.exe`，默认安装到 Program Files，安装后带上主程序、OCR、字体、朗读运行库和精简词典。便携完整包是 `SumatraPDF-Plus-portable.zip`。单文件可下载 `SumatraPDF-Plus.exe`。macOS 下载 `SumatraPDF-Plus-3.7.194-arm64.dmg`。

Gitee 单个附件不能超过 100 MB。安装包和便携完整包在 Gitee 上是分卷：`SumatraPDF-Plus-install.part1.rar`、`SumatraPDF-Plus-install.part2.rar`，以及 `SumatraPDF-Plus-portable.part1.rar`、`SumatraPDF-Plus-portable.part2.rar`。两个分卷放在同一文件夹，用 WinRAR 或 7-Zip 打开 `part1`。

macOS 对从网上下载且未签名的安装包会有安全限制。安装前请先执行：

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.194-arm64.dmg
```

## English

- The thumbnail sidebar can select pages with Ctrl and Shift. Print selected pages on the context menu opens the print dialog with the range already filled in page order, such as `1,3,5-8`. A continuous range and several separate ranges both open the dialog right away. One selected page prints only that page. Right-clicking a page that is not selected prints only that page. Documents that cannot be edited but allow printing can use this too.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation.

**New installation**  Download `SumatraPDF-Plus-install.exe`. It installs to Program Files by default and includes the program, OCR, fonts, speech runtime, and the slim dictionary. The portable complete package is `SumatraPDF-Plus-portable.zip`. The single file is `SumatraPDF-Plus.exe`. On macOS, download `SumatraPDF-Plus-3.7.194-arm64.dmg`.

Gitee release files cannot exceed 100 MB. The installer and portable package are split there as `SumatraPDF-Plus-install.part1.rar`, `SumatraPDF-Plus-install.part2.rar`, `SumatraPDF-Plus-portable.part1.rar`, and `SumatraPDF-Plus-portable.part2.rar`. Put both volumes in one folder and open `part1` with WinRAR or 7-Zip.

macOS restricts unsigned packages downloaded from the internet. Before installing, run:

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.194-arm64.dmg
```
