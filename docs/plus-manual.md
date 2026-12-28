# Sumatra PDF Plus 手册 · Manual

Sumatra PDF Plus 是基于 SumatraPDF 的 Windows 阅读器，增加了中文电子书、扫描件 OCR、页面整理、目录识别、批注、离线查词和朗读。本手册说明本分支自己的用法。
Sumatra PDF Plus is a Windows reader based on SumatraPDF, with Chinese ebook support, scanned-page OCR, page editing, table-of-contents recognition, annotations, offline lookup, and read aloud. This manual describes this fork.

源码与下载 · Source and downloads:

- GitHub：https://github.com/dengxibo/sumatrapdf-plus
- Gitee：https://gitee.com/dengxibo/sumatrapdf-plus
- 问题反馈 · Issues：https://github.com/dengxibo/sumatrapdf-plus/issues
- 讨论 · Discussions：https://github.com/dengxibo/sumatrapdf-plus/discussions

## 下载 · Download

已有完整安装的用户，退出程序后只需替换 `SumatraPDF-Plus.exe`。
If you already have a complete install, quit the app and replace `SumatraPDF-Plus.exe`.

全新安装 · New install:

- 安装版 · Installer：`SumatraPDF-Plus-install.exe`，默认装到 Program Files
- 便携完整包 · Portable package：`SumatraPDF-Plus-portable.zip`，解压后运行 `SumatraPDF-Plus.exe`
- 单文件 · Standalone EXE：`SumatraPDF-Plus.exe`。它不含 OCR、字体、词典和朗读运行库

GitHub 发布页 · GitHub releases：https://github.com/dengxibo/sumatrapdf-plus/releases/latest

Gitee 发布页 · Gitee releases：https://gitee.com/dengxibo/sumatrapdf-plus/releases

Gitee 单个附件不能超过 100 MB。安装包和便携完整包在 Gitee 上是分卷：
Gitee release files cannot exceed 100 MB. The installer and portable package are split there:

- `SumatraPDF-Plus-install.part1.rar` 和 `SumatraPDF-Plus-install.part2.rar`
- `SumatraPDF-Plus-portable.part1.rar` 和 `SumatraPDF-Plus-portable.part2.rar`

两个分卷放在同一文件夹，用 WinRAR 或 7-Zip 打开 `part1`，解压后得到原来的安装包或便携包。
Put both volumes in one folder, open `part1` with WinRAR or 7-Zip, and extract the original installer or portable package.

OCR 需要 Microsoft Visual C++ 2015-2022 运行库（x64）。
OCR needs the Microsoft Visual C++ 2015-2022 Redistributable (x64).

## 阅读 · Reading

支持 PDF、EPUB、MOBI、AZW/AZW3、FB2、CHM、CBZ/CBR、DjVu、XPS、Markdown、DOC、DOCX，以及 PPTX 的文字内容。
Supported formats include PDF, EPUB, MOBI, AZW/AZW3, FB2, CHM, CBZ/CBR, DjVu, XPS, Markdown, DOC, DOCX, and the text of PPTX files.

工具栏可切换主题、文档颜色、自动 OCR、查词和朗读。选项窗口可调整阅读和识别设置。
Use the toolbar for themes, document colors, automatic OCR, lookup, and read aloud. Options holds reading and recognition settings.

配置文件是 `SumatraPDF-settings.txt`。便携版放在 EXE 同目录，安装版在 `%LOCALAPPDATA%\SumatraPDF`。
Settings live in `SumatraPDF-settings.txt`: beside the EXE for a portable copy, or in `%LOCALAPPDATA%\SumatraPDF` after install.

## 扫描件 OCR · Scanned-page OCR

保留 EXE 旁的 `ocr` 文件夹。可在翻页时自动识别，也可识别当前页、框选区域或整份文档，并保存可搜索 PDF。说明见 [OCR](md/OCR.md)。
Keep the `ocr` folder beside the EXE. Pages can be recognized while reading, or you can recognize the current page, a selected region, or the whole document, then save a searchable PDF. See [OCR](md/OCR.md).

## 查词和朗读 · Lookup and read aloud

双击查词。词典在 EXE 旁的 `dict` 文件夹。朗读说明见 [朗读](md/Read-Aloud-TTS.md)。
Double-click a word to look it up. Dictionaries are in the `dict` folder beside the EXE. See [Read Aloud](md/Read-Aloud-TTS.md).

## 页面整理 · Page editing

在 PDF 页面上右键，选择手动调整页面，可倾斜校正、旋转、镜像和裁切。缩略图侧栏可多选、复制、删除、拖动排序、插入和提取页面。
Right-click a PDF page and choose Manually Adjust Pages to deskew, rotate, flip, and crop. The thumbnail sidebar can multi-select, copy, delete, drag to reorder, insert, and extract pages.

## 目录 · Table of contents

可用印刷目录或正文生成书签。导入前可以校准。
Bookmarks can be generated from a printed contents page or from the body text, and reviewed before import.

## 快捷键 · Shortcuts

见 [快捷键](plus-shortcuts.md)。
See [keyboard shortcuts](plus-shortcuts.md).

## 反馈 · Feedback

请到 [Issues](https://github.com/dengxibo/sumatrapdf-plus/issues) 反馈本分支的问题，并附上版本、文件类型和复现步骤。请不要提交到上游 SumatraPDF。
Report problems in this fork on [Issues](https://github.com/dengxibo/sumatrapdf-plus/issues), with the version, file type, and steps to reproduce. Please do not file them on upstream SumatraPDF.
