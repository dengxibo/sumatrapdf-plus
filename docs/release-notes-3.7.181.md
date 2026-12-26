# SumatraPDF Plus 3.7.181

## 中文

- 启动时不再先闪一下系统蓝色标题栏，也不会短暂露出系统自带的最小化、最大化和关闭按钮。窗口仍会先按普通边框显示，以便任务栏按钮正常出现，自定义标题栏画好后才呈现出来。
- CHM 帮助页侧栏和正文之间的分隔条跟随当前主题。以前这条是帮助页自己的浅灰线，深色主题下特别显眼。
- 深色主题下打开 CHM 时，章节正文可以正常显示。以前匹配主题配色时，帮助页脚本和样式接着加载，正文可能变成空白。代码块和帮助页自己的目录栏也改成深色底，浅色字能看清。
- CHM 帮助页里目录栏、索引列表和章节框自己的滚动条，改成和主窗口同一套自定义滚动条。以前这些位置仍是系统自带的浅色滚动条。滚动条留在各自栏内，不再挡住旁边的正文。浅色主题下，帮助页侧栏也改成和正文一样的纸色。
- 工具栏的「显示侧栏」可以开关 CHM 帮助页自己的侧栏。帮助页加载完成后按钮会变为可用。以前这份帮助没有 Sumatra 目录时，这个按钮一直是灰的。
- 缩略图右键增加「选择页面…」。可按当前页或自定义范围选择，支持奇数页、偶数页，以及 `^2` 这种从末尾倒数的页码。确定后只选中这些页，再用删除页面去掉。对话框跟随当前主题。
- 删除 PDF 页面时，指向这些页的书签一并去掉。父书签失效而子书签仍有效时，子书签上移一级。外部链接和没有目标页的分组标题保留。
- 书签右键增加「删除失效书签」，去掉目标页已经不存在的书签。
- 书签编辑模式里，再点一次已选中的书签可以改名。会等过双击间隔，避免和跳转抢。
- 文件菜单增加「扫描增强…」。只处理 PDF。识别扫描文字页，做成黑白图后另存新 PDF。彩色照片和普通文字页保持原样。书签和已有文字层会留下。对话框跟随当前主题。处理过程中显示当前页，压缩和保存时进度继续往前走。强度可选轻微、标准、强烈。切换强度时预览当前扫描页的二值化效果，预览按页面比例放大显示，超出时可滚动查看。可用上一页、下一页或页码切换预览页。点保存后才处理整本。

**升级**　已有完整安装的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。

**全新安装**　下载 `SumatraPDF-Plus-install.exe`，默认安装到 Program Files，安装后带上主程序、OCR、字体、朗读运行库和精简词典。便携完整包是 `Sumatra.PDF.Plus.MainProgram+dictionary.zip`。单文件可下载 `SumatraPDF-Plus.exe`。macOS 下载 `SumatraPDF-Plus-3.7.181-arm64.dmg`。

## English

- Startup no longer flashes the system blue title bar, and the native minimize, maximize, and close buttons no longer appear briefly. The window still shows a normal frame first so the taskbar button is created, and it is presented only after the custom caption is painted.
- The divider between a CHM help sidebar and the page follows the current theme. It used to be the help page’s own light gray line, which stood out on dark themes.
- CHM chapter text shows in dark themes. When document colors matched the theme, the help page could keep loading scripts and styles and leave the chapter blank. Code blocks and the help page’s own contents pane also use a dark background so light text stays readable.
- Scrollbars in a CHM contents pane, index list, and chapter frame use the same custom scrollbar as the main window. Those places used to keep the light system scrollbar. Each scrollbar stays inside its pane and no longer covers the text beside it. On light themes, the help sidebar also uses the same paper color as the page.
- The toolbar button Show Sidebar can open and close a CHM help page’s own sidebar. The button becomes available after the help page loads. It used to stay gray when that help file had no Sumatra table of contents.
- The thumbnail context menu adds Select Pages. You can choose the current page or a custom range, including odd pages, even pages, and counts from the end such as `^2`. Confirming only selects those pages; Delete Pages then removes them. The dialog follows the current theme.
- Deleting PDF pages also removes bookmarks that point at those pages. If a parent bookmark loses its destination and a child bookmark is still valid, the child moves up one level. External links and group titles with no destination stay.
- The bookmark context menu adds Delete Invalid Bookmarks, which removes bookmarks whose destination page no longer exists.
- In bookmark edit mode, clicking the selected bookmark again renames it. The rename waits past the double-click interval so it does not compete with jumping.
- The File menu adds Scan Enhance. It works on PDFs only. Scanned text pages are turned into black-and-white images and saved as a new PDF. Color photos and ordinary text pages stay as they are. Bookmarks and an existing text layer are kept. The dialog follows the current theme. While it runs, the current page is shown, and progress keeps moving during compression and saving. Strength can be Light, Standard, or Strong. Changing the strength previews the binarized scan of the current page. The preview is scaled to the page and can be scrolled when it is larger than the window. Previous, Next, or a page number changes the preview page. The whole book is processed only after Save.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation.

**New installation**  Download `SumatraPDF-Plus-install.exe`. It installs to Program Files by default and includes the program, OCR, fonts, speech runtime, and the slim dictionary. The portable complete package is `Sumatra.PDF.Plus.MainProgram+dictionary.zip`. The single file is `SumatraPDF-Plus.exe`. On macOS, download `SumatraPDF-Plus-3.7.181-arm64.dmg`.
