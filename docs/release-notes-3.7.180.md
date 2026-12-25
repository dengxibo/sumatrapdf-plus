# SumatraPDF Plus 3.7.180

## 中文

- 选项的「界面 → 标签和工具栏」增加「最多打开文档数」。0 表示不限制。大于 0 时，同一窗口再打开文档会关掉最左边的文档标签。不必再改高级设置文件。
- EPUB / MOBI 里的黑体标题和正文用常规字重。只有 `<b>`、`<strong>` 或书里写明加粗的地方才加重。汉仪旗黑这类书中字体名也会按黑体处理。
- 微信读书导出的 EPUB 把缺字做成行内小图。这些图按正文字号显示，和前后文字排在同一行。字面大小、基线和字距再收一档，看起来和旁边的汉字齐。笔画也改成和正文一样的颜色。
- EPUB 脚注圈码改用和正文接近的颜色，并略放大。浅色纸和深色纸上都能看清。
- 电子书脚注浮窗只显示注文。字号跟阅读器设定的正文字号，窗口缩小、正文跟着变小时，浮窗仍保持这个字号。标题、关闭和底部按钮不再占地方。浅色主题下卡片跟标注浮窗用同一套纸色，比页面深一档；暗黑主题沿用当前主题色，并从页面上托起一档。注文不能选中。右键可以复制注文。书里有单独的注文位置时，右键还可以跳过去；注文只写在圈码上、没有别处可去时，跳转是灰的。

**升级**　已有完整安装的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。

**全新安装**　下载 `SumatraPDF-Plus-install.exe`，默认安装到 Program Files，安装后带上主程序、OCR、字体、朗读运行库和精简词典。便携完整包是 `Sumatra.PDF.Plus.MainProgram+dictionary.zip`。单文件可下载 `SumatraPDF-Plus.exe`。macOS 下载 `SumatraPDF-Plus-3.7.180-arm64.dmg`。

## English

- Settings, Interface, Tabs and toolbar, adds “Maximum open documents.” 0 means no limit. A value above 0 closes the leftmost document tab when another document would exceed the limit. The advanced settings file no longer has to be edited by hand.
- Heiti titles and body text in EPUB and MOBI use regular weight. Only `<b>`, `<strong>`, or text the book marks as bold is heavier. Font names such as Hanyi Flag Hei are treated as Heiti.
- WeRead-exported EPUBs turn missing glyphs into small inline images. Those images match the body size, sit on the same line, and use the body color. Size, baseline, and spacing are tightened so they line up with the surrounding characters.
- EPUB footnote markers use a color close to the body text and are slightly larger, so they stay readable on light and dark paper.
- Ebook footnote popups show only the note. The type size follows the reader font setting and stays that size when the window shrinks and the page text gets smaller. The title, close button, and bottom buttons are gone. Light themes use the annotation card paper, one step deeper than the page. Dark themes use the current theme color, lifted one step above the page. The note cannot be selected. Right-click copies it. When the book has a separate note location, right-click can also jump there. When the note lives only on the marker, Jump is gray.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation.

**New installation**  Download `SumatraPDF-Plus-install.exe`. It installs to Program Files by default and includes the program, OCR, fonts, speech runtime, and the slim dictionary. The portable complete package is `Sumatra.PDF.Plus.MainProgram+dictionary.zip`. The single file is `SumatraPDF-Plus.exe`. On macOS, download `SumatraPDF-Plus-3.7.180-arm64.dmg`.
