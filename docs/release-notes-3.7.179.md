# SumatraPDF Plus 3.7.179

## 中文

- 打开图片或漫画时，画布底色跟随当前主题。以前四周默认是黑色，浅色主题下和窗口对不上。ImageUI / ComicBookUI 的 WindowBgCol 仍可单独指定。
- 打开「和标签一起显示菜单栏」后，从首页打开文件或关掉最后一个文件，菜单栏和标签会马上换成新布局。以前菜单可能被截断、标签消失，旧菜单还会留在新菜单上面。
- 删除、改名或新增一条 PDF 书签时，只改这一条。以前会把整棵书签树重写一遍，保存后文件反而变大。大纲结构损坏时仍整树重写。
- EPUB 里写成 `rgba(..., 1)` 的颜色会按几乎全透明绘制，章节插图、标题、日期和引文因此空白。现在按 0 到 1 的透明度显示。
- EPUB 样式表中的 `@import` 会继续加载。字体声明写在被引入的 CSS 里时，标题和引文会使用书中的嵌入字体。
- 离线词典只给常用单词保留录音，并压到 24 kbps。短语、带连字符的条目和生僻词改用当前朗读音色。词典音频从约 288 MB 降到约 29 MB。
- 发布页新增 EXE 安装版。默认安装到 Program Files，安装后会带上主程序、OCR、字体、朗读运行库和精简词典。完整程序包仍按便携方式使用。
- 微信读书导出的 EPUB 会显示正文里的脚注标记，悬停或点击可查看注文。
- EPUB 脚注改成贴紧前文的上标小号，注文不再插进正文。
- 书中指定黑体的标题和正文，不再因为前面的西文字体没有汉字而显示成宋体。
- 打开「覆盖正文字体」后，段落里单独指定了字体的文字也改用阅读字体。
- 高级设置增加 MaxOpenDocuments。大于 0 时，同一窗口再打开文档会关掉最左边的文档标签，避免标签被挤得太窄。0 表示不限制。恢复上次会话时仍打开原来的标签。

**升级**　已有完整包的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。若要改用精简后的词典音频，再替换程序目录里的 `dict` 文件夹，或改用安装版 / 词典完整包。Windows 10 用户若尚未安装离线语音运行库，可将 `Win10-TTS-runtime.zip` 解压到程序目录。

**全新安装**　可下载 `SumatraPDF-Plus-install.exe`，默认安装到 Program Files。也可解压 `Sumatra.PDF.Plus.MainProgram.zip`，需要离线词典可选 `Sumatra.PDF.Plus.MainProgram+dictionary.zip`。两者均包含语音运行库。macOS 下载 `SumatraPDF-Plus-3.7.179-arm64.dmg`。

## English

- Image and comic-book pages now use the current theme color around the page. The margin used to stay black, which clashed with a light theme. ImageUI / ComicBookUI WindowBgCol can still set a custom color.
- With “Show menu bar with tabs” on, opening a file from the home page or closing the last file now updates the menu bar and tabs immediately. The menu used to stay truncated, tabs could disappear, and the old menu could remain painted over the new one.
- Deleting, renaming, or adding one PDF bookmark now edits only that item. The whole outline used to be rewritten, so the saved file grew. A damaged outline is still rewritten in full.
- EPUB colors written as `rgba(..., 1)` were painted nearly transparent, so chapter art, titles, dates, and quotations went blank. Alpha is now treated as 0 to 1.
- EPUB stylesheets now follow `@import`. When the font rules live in the imported CSS, titles and quotations use the book’s embedded fonts.
- The offline dictionary keeps recordings only for common words and recompresses them to 24 kbps. Phrases, hyphenated entries, and rare words use the current Read Aloud voice. Dictionary audio drops from about 288 MB to about 29 MB.
- The release page now includes an EXE installer. It installs to Program Files by default and includes the program, OCR, fonts, speech runtime, and the slim dictionary. Complete packages remain portable.
- EPUB files exported from WeRead now show footnote markers in the text. Hover or click a marker to read the note.
- EPUB footnotes are now a small superscript tight against the preceding text, and the note body no longer appears inline.
- Titles and body text that ask for a Heiti face no longer fall back to Songti when an earlier Latin font has no Chinese glyphs.
- With “Override body font” on, text that names its own font inside a paragraph also uses the reading font.
- Advanced settings add MaxOpenDocuments. A value above 0 closes the leftmost document tab when another document would exceed the limit, so tabs do not become too narrow. 0 means no limit. Restoring the last session still reopens the saved tabs.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation. To use the slim dictionary audio, also replace the `dict` folder, or switch to the installer or the dictionary package. Windows 10 users missing the offline speech runtime can extract `Win10-TTS-runtime.zip` into the application folder.

**New installation**  Download `SumatraPDF-Plus-install.exe`, which installs to Program Files by default. Or extract `Sumatra.PDF.Plus.MainProgram.zip`, or choose `Sumatra.PDF.Plus.MainProgram+dictionary.zip` for the offline dictionary. Both packages include the speech runtime. On macOS, download `SumatraPDF-Plus-3.7.179-arm64.dmg`.
