# SumatraPDF Plus 3.7.186

## 中文

- CHM 帮助改用系统的网页控件显示。目录链接和正文链接可以点击。把文件拖到 CHM 页面上会打开该文件。
- 深色主题下，CHM 左侧目录里带页面的条目和只能展开的分类使用同一种文字颜色。帮助页顶部工具栏的图标在鼠标移上去时会变亮。
- 在 CHM 页面里切换白天或黑夜时，阅读器的主题会跟着切换。
- 打开 CHM 后按 Alt+F4，会关闭当前这个阅读器窗口。
- 全屏时把鼠标移到窗口顶部，工具栏会显示出来。全屏按钮改成和最大化按钮同一套四角图标，线条粗细和大小一致。
- CHM 标签上，左右分栏和上下分栏按钮仍显示，但不能使用。
- 标注备注、词典和划词弹窗的底色重新跟随主窗口主题，不再跟页面纸色或画布间隙色。自定义纸色或间隙色时，弹窗文字仍按主题色显示。这几处弹窗使用同一套底色。
- 便携完整包改名为 `SumatraPDF-Plus-portable.zip`。

**升级**　已有完整安装的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。

**全新安装**　下载 `SumatraPDF-Plus-install.exe`，默认安装到 Program Files，安装后带上主程序、OCR、字体、朗读运行库和精简词典。便携完整包是 `SumatraPDF-Plus-portable.zip`。单文件可下载 `SumatraPDF-Plus.exe`。macOS 下载 `SumatraPDF-Plus-3.7.186-arm64.dmg`。

macOS 对从网上下载且未签名的安装包会有安全限制。安装前请先执行：

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.186-arm64.dmg
```

## English

- CHM help now uses the system web view. Contents links and links inside the page can be clicked. Dropping a file onto a CHM page opens that file.
- In dark themes, CHM contents items that open a page and categories that only expand use the same text color. Help toolbar icons brighten when the pointer is over them.
- Switching a CHM page between day and night also switches the reader theme.
- After a CHM file is open, Alt+F4 closes this reader window.
- In fullscreen, moving the pointer to the top of the window shows the toolbar. The fullscreen button uses the same four-corner icon as the maximize button, with the same stroke and size.
- On a CHM tab, the side-by-side and stacked split buttons stay visible and stay unavailable.
- Annotation notes, dictionary lookup, and the selection popup use the main window theme background again, not the page paper or canvas gap color. Custom paper or gap colors no longer make the popup text hard to read. These popups share one background.
- The portable complete package is now named `SumatraPDF-Plus-portable.zip`.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation.

**New installation**  Download `SumatraPDF-Plus-install.exe`. It installs to Program Files by default and includes the program, OCR, fonts, speech runtime, and the slim dictionary. The portable complete package is `SumatraPDF-Plus-portable.zip`. The single file is `SumatraPDF-Plus.exe`. On macOS, download `SumatraPDF-Plus-3.7.186-arm64.dmg`.

macOS restricts unsigned packages downloaded from the internet. Before installing, run:

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.186-arm64.dmg
```
