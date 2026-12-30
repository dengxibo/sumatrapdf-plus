# SumatraPDF Plus 3.7.193

## 中文

- 《中华经典藏书》里用 `math-super` 标成上标的 `[N]`、`(N)` 注释，悬停时会显示注释内容。以前这些记号看起来是上标，程序却没有把它们当成注释。普通链接跳转不变。
- 翻译弹出窗口的复制和朗读图标线条改细，关闭叉号加大，大小接近复制图标。只改这个窗口，查词窗口和标签页的关闭按钮不变。

**升级**　已有完整安装的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。

**全新安装**　下载 `SumatraPDF-Plus-install.exe`，默认安装到 Program Files，安装后带上主程序、OCR、字体、朗读运行库和精简词典。便携完整包是 `SumatraPDF-Plus-portable.zip`。单文件可下载 `SumatraPDF-Plus.exe`。macOS 下载 `SumatraPDF-Plus-3.7.193-arm64.dmg`。

Gitee 单个附件不能超过 100 MB。安装包和便携完整包在 Gitee 上是分卷：`SumatraPDF-Plus-install.part1.rar`、`SumatraPDF-Plus-install.part2.rar`，以及 `SumatraPDF-Plus-portable.part1.rar`、`SumatraPDF-Plus-portable.part2.rar`。两个分卷放在同一文件夹，用 WinRAR 或 7-Zip 打开 `part1`。

macOS 对从网上下载且未签名的安装包会有安全限制。安装前请先执行：

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.193-arm64.dmg
```

## English

- In 中华经典藏书, a `[N]` or `(N)` note mark raised by the `math-super` class now shows the note on hover. Those marks already looked like superscripts, but the reader did not treat them as notes. Ordinary link jumps stay the same.
- The translation popup uses thinner copy and speak icons, and a larger close mark about the size of the copy icon. Only this popup changes. The lookup window and tab close buttons stay the same.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation.

**New installation**  Download `SumatraPDF-Plus-install.exe`. It installs to Program Files by default and includes the program, OCR, fonts, speech runtime, and the slim dictionary. The portable complete package is `SumatraPDF-Plus-portable.zip`. The single file is `SumatraPDF-Plus.exe`. On macOS, download `SumatraPDF-Plus-3.7.193-arm64.dmg`.

Gitee release files cannot exceed 100 MB. The installer and portable package are split there as `SumatraPDF-Plus-install.part1.rar`, `SumatraPDF-Plus-install.part2.rar`, `SumatraPDF-Plus-portable.part1.rar`, and `SumatraPDF-Plus-portable.part2.rar`. Put both volumes in one folder and open `part1` with WinRAR or 7-Zip.

macOS restricts unsigned packages downloaded from the internet. Before installing, run:

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.193-arm64.dmg
```
