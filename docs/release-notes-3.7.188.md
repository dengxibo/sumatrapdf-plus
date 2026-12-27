# SumatraPDF Plus 3.7.188

## 中文

- 电子书里用小图代替的缺字，笔画改成和旁边汉字接近的深浅和粗细，笔画之间不再留灰影。字面大小、左右间距和水平位置也按旁边的汉字对齐。
- AZW3 正文里上标的「(22)」这类注释号，悬停或点一下会弹出注文。以前这种记号没有被当成脚注，浮窗不会出现。
- 工具栏搜索框在输入关键词后重新显示三个点。点它可以打开详细搜索。以前搜索框只差一点宽度时，会先藏掉这三个点，详细搜索就打不开。
- 电子书注释号如「[1]」「[2]」恢复为正体。阅读字体文件不在时，西文会误用斜体的 Georgia，方括号和数字就斜了。
- 翻译浮窗标题「翻译」改用微软雅黑正体，并比「中文 → 英语」略大、颜色更深。语言方向小一号、颜色更淡。喇叭和复制图标按浮窗尺寸重画，线条比工具栏图标更清楚。
- 离线语音等下拉列表的滚动条会铺满整个列表。列表伸出对话框时，滚动条可以拖到列表底部。
- 设置里的主题下拉先列出浅色主题，再列出深色主题。Light-Custom 排在浅色主题的最后。
- 把设置窗口在缩放不同的显示器之间来回拖动后，左侧分类列表的行高会跟着新的缩放恢复，条目不再挤在一起。

**升级**　已有完整安装的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。

**全新安装**　下载 `SumatraPDF-Plus-install.exe`，默认安装到 Program Files，安装后带上主程序、OCR、字体、朗读运行库和精简词典。便携完整包是 `SumatraPDF-Plus-portable.zip`。单文件可下载 `SumatraPDF-Plus.exe`。macOS 下载 `SumatraPDF-Plus-3.7.188-arm64.dmg`。

macOS 对从网上下载且未签名的安装包会有安全限制。安装前请先执行：

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.188-arm64.dmg
```

## English

- Missing-glyph pictures in ebooks now use a stroke weight and darkness close to the neighboring Han, without the gray shadow between strokes. Size, side spacing, and horizontal position follow the surrounding characters.
- In AZW3 books, a superscript note mark such as "(22)" shows the note on hover or click. Those marks were not treated as footnotes, so the popup did not appear.
- After a query is typed, the toolbar search box shows the three dots again. Clicking them opens Detailed Search. The box used to hide those dots when it was only a few pixels too narrow, so Detailed Search could not be opened.
- Ebook note marks such as "[1]" and "[2]" are upright again. When the reading font files were missing, Latin text fell back to italic Georgia, so the brackets and digits slanted.
- The translation popup title "翻译" now uses regular Microsoft YaHei, a little larger and darker than "中文 → 英语". The language direction is one step smaller and quieter. The speaker and copy icons are redrawn for the popup size, with clearer strokes than the toolbar icons.
- Dropdown lists such as offline voices now show a scrollbar that covers the whole list. When the list extends past the dialog, the scrollbar can be dragged to the bottom of the list.
- The Settings theme dropdown lists light themes first, then dark themes. Light-Custom is last among the light themes.
- After the Settings window is dragged between monitors with different scaling, the left category list restores its row height for the new scale, and the items no longer pack together.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation.

**New installation**  Download `SumatraPDF-Plus-install.exe`. It installs to Program Files by default and includes the program, OCR, fonts, speech runtime, and the slim dictionary. The portable complete package is `SumatraPDF-Plus-portable.zip`. The single file is `SumatraPDF-Plus.exe`. On macOS, download `SumatraPDF-Plus-3.7.188-arm64.dmg`.

macOS restricts unsigned packages downloaded from the internet. Before installing, run:

```
sudo xattr -rd com.apple.quarantine SumatraPDF-Plus-3.7.188-arm64.dmg
```
