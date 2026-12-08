# SumatraPDF Plus 3.7.138

## 中文

3.7.137 发出后已撤回，本版从 3.7.136 起包含那一版的全部改动。

- 顶部工具栏去掉“页码：”标签，页码框按文档总页数收窄，翻页时后面的图标不再左右跳。
- 启动后马上在两个标签之间切换，窗口不再被最小化。
- 切换标签、页面还在重画时，不再在页角画刷新标记。
- 打开大部头 EPUB 时按 F12 展开目录，封面不再变成 `[image]` 文字。
- 文字批注嵌入所选字体时，只写入用到的字，同一套字体在文件里只放一份。
- 图片浏览时，拖动目录分隔条或改变窗口大小，关闭、上一张、下一张不再反一下并闪烁。
- 标注侧栏顶上、关闭按钮左侧增加上一条、下一条和删除。快捷键 Ctrl+Shift+↑ / Ctrl+Shift+↓ 按当前筛选列表顺序跳转；删除会清掉当前所选（含多选）。列表每行不再单独放垃圾桶，仍可用 Delete 或右键删除。
- 从目录、标注等切到 Ask AI 时，侧栏不再自动加宽，沿用当前宽度；自己拖过以后仍会记住 AI 的宽度。
- Ask AI 侧栏不再显示「Ask AI」标题，输入框也不再放「问问这篇文档...」。关闭按钮左侧是「新建对话」和「选择 AI 模型」：新建对话直接清空，不再询问；选择模型打开带搜索的列表，不显示模型名，也不进入整页 AI 设置。两个图标与缩略图工具栏同一线宽、浓淡和垂直位置。

已有完整包的用户可以退出程序并替换 `SumatraPDF-Plus.exe`，保留原有配套资源。新用户可先下载 [3.7.117 完整包](https://github.com/dengxibo/sumatrapdf-plus/releases/tag/3.7.117)，再替换本版 EXE。

## English

3.7.137 was published and then withdrawn. This build includes those changes on top of 3.7.136.

- The toolbar drops the "Page:" label. The page box sizes to the document page count so later icons stop jumping on page turns.
- Switching tabs right after startup no longer minimizes the window.
- While a page is still redrawing after a tab switch, the corner reload cue is no longer drawn.
- Opening a large EPUB and pressing F12 no longer turns the cover into the text `[image]`.
- Free-text annotations that embed a chosen font keep only the glyphs in use, and one shared copy of that font in the file.
- In image browsing, dragging the sidebar splitter or resizing the window no longer flips or flashes the Close / Prev / Next buttons.
- The annotation sidebar adds previous, next, and delete buttons to the left of close. Ctrl+Shift+Up / Ctrl+Shift+Down follow the filtered list. Delete clears the current selection, including a multi-selection. Per-row trash icons are gone; Delete and the context menu still work.
- Switching to Ask AI no longer widens the sidebar. A width you set by dragging is still remembered.
- The Ask AI sidebar no longer shows an "Ask AI" title or the "Ask about this document..." placeholder. Left of close: New Chat and Select AI Model. New Chat clears the conversation without asking. Select AI Model opens a searchable list and does not show the model name or open the full AI settings page. The two icons match the thumbnail toolbar in stroke, weight, and vertical alignment.

If you already have a complete package, exit the app and replace only `SumatraPDF-Plus.exe`. For a new installation, start with the [3.7.117 complete package](https://github.com/dengxibo/sumatrapdf-plus/releases/tag/3.7.117), then replace its EXE with this build.
