# SumatraPDF Plus 3.7.192

## 中文

- 打开带大量脚注的 EPUB 时，注释索引不再逐个对照全书引用。像《中华经典藏书》这种拆成很多小 HTML 的书，以前要等一两分钟才出现第 1 页，现在可以马上阅读。脚注卡片、悬停预览和普通链接跳转不变。
- CAD 工程图上不再显示有备注标注旁边的小便签。尺寸和构件号旁边原来会铺满这些角标。标注本身还在，双击仍可看备注。普通 PDF 的角标不变。
- 删除 PDF 页面后，指向已删页面的书签会去掉。以前目标页删掉后，书签会被当成指向第 1 页，所以还留着。「删除失效书签」也按同一标准处理，没有目标的书签也会去掉。校准目录里印刷页显示问号的书签也会删掉。
- 扫描增强预览平时显示当前强度的增强页。按住「按住显示原图」时显示原页，松开后回到增强页。
- PDF 上左键或右键拖动只在开始拖动的那一页内平移。连续滚动时，以前会拖到下一页。

**升级**　已有完整安装的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。

**全新安装**　下载 `SumatraPDF-Plus-install.exe`，默认安装到 Program Files，安装后带上主程序、OCR、字体、朗读运行库和精简词典。便携完整包是 `SumatraPDF-Plus-portable.zip`。单文件可下载 `SumatraPDF-Plus.exe`。macOS 下载 `SumatraPDF-Plus-3.7.192-arm64.dmg`。

Gitee 单个附件不能超过 100 MB。安装包和便携完整包在 Gitee 上是分卷：`SumatraPDF-Plus-install.part1.rar`、`SumatraPDF-Plus-install.part2.rar`，以及 `SumatraPDF-Plus-portable.part1.rar`、`SumatraPDF-Plus-portable.part2.rar`。两个分卷放在同一文件夹，用 WinRAR 或 7-Zip 打开 `part1`。

macOS 对从网上下载且未签名的安装包会有安全限制。安装前请先执行：

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.192-arm64.dmg
```

## English

- Opening an EPUB with many footnotes no longer compares every note reference with every HTML id. A book split into many small HTML files, such as 中华经典藏书, used to wait one or two minutes before the first page. It now opens promptly. Note cards, hover previews, and ordinary link jumps stay the same.
- CAD drawings no longer show the small note badge beside annotations that have a note. Those badges used to cover dimensions and member marks. The annotations stay, and a double-click still opens the note. Ordinary PDFs keep the badges.
- After a PDF page is deleted, bookmarks that pointed at that page are removed. Previously the missing page was treated as page 1, so the bookmark stayed. Delete Invalid Bookmarks uses the same check, and also removes bookmarks that have no destination. In the calibrate view, a bookmark whose printed page shows a question mark is removed as well.
- Scan enhance preview shows the enhanced page at the current strength. Hold "Hold to show original" to see the original page, and release to return to the enhanced page.
- Left- or right-drag on a PDF now pans only within the page where the drag started. In continuous view, the drag previously moved onto the next page.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation.

**New installation**  Download `SumatraPDF-Plus-install.exe`. It installs to Program Files by default and includes the program, OCR, fonts, speech runtime, and the slim dictionary. The portable complete package is `SumatraPDF-Plus-portable.zip`. The single file is `SumatraPDF-Plus.exe`. On macOS, download `SumatraPDF-Plus-3.7.192-arm64.dmg`.

Gitee release files cannot exceed 100 MB. The installer and portable package are split there as `SumatraPDF-Plus-install.part1.rar`, `SumatraPDF-Plus-install.part2.rar`, `SumatraPDF-Plus-portable.part1.rar`, and `SumatraPDF-Plus-portable.part2.rar`. Put both volumes in one folder and open `part1` with WinRAR or 7-Zip.

macOS restricts unsigned packages downloaded from the internet. Before installing, run:

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.192-arm64.dmg
```
