# SumatraPDF Plus 3.7.176

## 中文

- 资源管理器里 PDF、EPUB、MOBI、DjVu、XPS、漫画压缩包等文件重新显示页面预览，不再只剩文件图标。便携版启动时会把预览组件放到程序目录并注册缩略图；已有其它可用的预览程序时保持不动。首页缺少预览时也会重新生成页面图。
- 修复 Word 表格行高于一页时整行被推到下一页的问题。跨页单元格会从当前页接着排，并拆到后续页。
- 表格里「单    位」这类两字中间的多个空格会保留。
- Word 文档网格的行距会作用到自动行距和默认单倍行距。中文 14 磅单倍行距会按网格占两行。表格按 Word 的宽度和左缩进排列，伸进页边的表格线和文字会完整画出来。单元格左右边距按 Word 默认留空，表内段落不再额外加段前段后间距。
- PDF 可用 Ctrl+Shift+D 删除当前页。确认框写出页码，默认选否。设置的阅读页可勾选删除页面时不再提示；键盘快捷键页可以改这个快捷键。
- Light-White 主窗口加上灰色描边，白底上也能看出窗口边缘。
- 新增三套护眼浅色主题：Light-Paper 纸色、Light-Green 豆沙绿、Light-Mist 雾灰。页面和界面都不用纯白底、纯黑字。

**升级**　已有完整包的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。Windows 10 用户若尚未安装离线语音运行库，可将 `Win10-TTS-runtime.zip` 解压到程序目录。

**全新安装**　下载并解压 `Sumatra.PDF.Plus.MainProgram.zip`，需要离线词典可选 `Sumatra.PDF.Plus.MainProgram+dictionary.zip`。两者均包含语音运行库。

## English

- Explorer again shows page previews for PDF, EPUB, MOBI, DjVu, XPS, comic archives, and similar files, instead of only the file icon. The portable build places the preview components in the program folder and registers thumbnails. An existing working preview program is left in place. The home page also regenerates a missing preview.
- A Word table row taller than one page is no longer pushed entirely onto the next page. A cell that crosses a page continues on the current page and splits onto later pages.
- Multiple spaces between the two characters in a table label such as 「单    位」 are kept.
- Word document-grid line spacing applies to automatic and default single spacing. Chinese 14 pt single spacing occupies two grid lines. Tables follow Word's width and left indent, and table lines and text that extend into the page margin are drawn in full. Cell left and right margins use Word's default padding, and paragraphs inside cells no longer add extra spacing before and after.
- PDF can delete the current page with Ctrl+Shift+D. The confirmation shows the page number and defaults to No. Reading settings can turn off the delete confirmation, and the keyboard shortcuts page can change this shortcut.
- The Light-White main window has a gray border, so the window edge is visible on a white background.
- Three eye-care light themes are added: Light-Paper, Light-Green, and Light-Mist. Pages and the interface avoid pure white backgrounds and pure black text.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation. Windows 10 users missing the offline speech runtime can extract `Win10-TTS-runtime.zip` into the application folder.

**New installation**  Extract `Sumatra.PDF.Plus.MainProgram.zip` or choose `Sumatra.PDF.Plus.MainProgram+dictionary.zip` for the offline dictionary. Both include the speech runtime.
