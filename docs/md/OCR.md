# OCR · 扫描页识别

Sumatra PDF Plus can recognize **scanned pages** (little or no text layer) so you can select, search, look up words, read aloud, and extract bookmarks. Engine: **RapidOCR / PP-OCRv6** Tiny/Small ONNX, fully offline.  
可识别**几乎没有文字层的扫描页**，便于选择、搜索、查词、朗读和提取书签。引擎为 **RapidOCR / PP-OCRv6** Tiny/Small ONNX，**完全离线**。

## Setup · 准备

Keep the `ocr` folder next to `SumatraPDF-Plus.exe` (the standalone GitHub EXE does not include models or the runtime; get the supporting package from the download links in the repository README). Typical files:
请保留 exe 同目录的 `ocr` 文件夹（GitHub 独立 EXE 不含模型和运行库；首次使用请从项目首页的下载入口获取配套程序包）。通常包括：

- `onnxruntime.dll` (ONNX Runtime **1.20.x** CPU, plus `onnxruntime_providers_shared.dll`)
- **Fast** (full-document OCR): `PP-OCRv6_det_tiny.onnx` + `PP-OCRv6_rec_tiny.onnx` + `ppocrv6_tiny_dict.txt`
- **Balanced** (current-page OCR): `PP-OCRv6_det_small.onnx` + `PP-OCRv6_rec_small.onnx` + `ppocrv6_dict.txt`
- Optional Hybrid: small det + tiny rec + `ppocrv6_tiny_dict.txt`

`onnxruntime.dll` needs the [Microsoft Visual C++ 2015-2022 Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe) (x64; [x86](https://aka.ms/vs/17/release/vc_redist.x86.exe) / [ARM64](https://aka.ms/vs/17/release/vc_redist.arm64.exe) for those builds). Fresh or upgraded Windows installs often lack it. When it is missing or too old, OCR shows a dialog that says so and opens the download; restart the app after installing. Copying the runtime DLLs into the `ocr` folder is not a substitute.  
`onnxruntime.dll` 依赖 [Microsoft Visual C++ 2015-2022 运行库](https://aka.ms/vs/17/release/vc_redist.x64.exe)（x64；x86 / ARM64 版分别装对应版本）。新装或升级后的 Windows 常常没有。缺少或版本太旧时，OCR 会弹窗明确说明并提供下载按钮，安装后重启程序即可。不要只把几个运行库 DLL 拷进 `ocr` 目录，那样往往版本不配套。

The recognition model and its dictionary must match. Generic `rec.onnx` requires `keys.txt` (the engine will not guess a v6 dict).  
识别模型和字典必须成对；不要混用 tiny / small 字典。通用 `rec.onnx` 必须配 `keys.txt`。

If this folder is missing or incomplete, OCR commands show a hint and do nothing. For first use, include the supporting files. For later updates, close the app and replace only the EXE, keeping the existing ocr folder unless the release notes require updated resources.
缺少模型时命令会提示且不会识别。首次使用需补齐配套文件。后续更新时退出程序，只替换 EXE 并保留原有 ocr 目录；仅在更新说明要求时更新资源，无需每次重新下载整包。

Models are RapidOCR builds of Baidu Paddle PP-OCR. See `ocr/README.txt` in the resource package if you need to replace them.
模型来自 RapidOCR 的 PP-OCR ONNX。自行更换时见资源包内 `ocr/README.txt`。

## How to use · 使用方法

Toolbar **Auto OCR** (before Read Aloud). Click the icon to toggle; the arrow opens the rest.  
工具栏 **自动 OCR**（在朗读按钮前）。单击图标开关；箭头打开其余命令。

| Action | 中文 | What it does |
| --- | --- | --- |
| Auto OCR | 自动 OCR | Click the OCR icon to toggle. On: recognize **visible** scanned pages as you browse (high accuracy). Does **not** OCR the whole file. Setting: `AutoOcrScanPages`, default **on** when the key is missing. A saved off value stays off. |
| OCR region | 框选识别 | `Ctrl+Shift+O`: drag a rectangle; recognized text is copied. High accuracy. |
| Recognize All Scanned Pages (Fast) | 识别所有扫描页（快速） | Clear this session's OCR results and re-recognize **every** page with the fast profile. Then extract bookmarks (in memory). Progress and cancel. |
| Recognize All Scanned Pages (Accurate) | 识别所有扫描页（精确） | Same as Fast, using high accuracy. Then extract bookmarks (in memory). |
| Auto-save | 自动保存 | Toggle. On: after Recognize All Scanned Pages, overwrite the current PDF (and extract bookmarks to disk). Extracting bookmarks also saves. Setting: `OcrAutoSave`, default **off**. |
| Cancel OCR | 取消 OCR | Stop queued page jobs; pages already done are kept. |

Copying selected text automatically joins soft-wrapped lines and tries to keep paragraph breaks. Use **Copy as One Paragraph** to join the remaining breaks.

Auto OCR / region also work on DjVu, images, and comic books. Vertical books stay upright (columns are recognized in place). Landscape official forms may still get a per-page `/Rotate`.  
自动识别 / 框选也适用于 DjVu、图片和漫画。竖版书保持正立（按栏识别，不转页面）。公文横表仍可能按页写入 `/Rotate`。

## After OCR · 识别之后

You can search (`Ctrl+F`), select text, use the offline dictionary, Read Aloud (TTS), and extract bookmarks from a printed table of contents.  
之后可搜索（`Ctrl+F`）、选中文字、离线查词、朗读，以及从印刷目录提取书签。

Session recognition (Auto OCR / recognize all pages) is **in memory** until you save. Close the tab without saving and the hidden text layer is not written to disk.  
自动 OCR / 识别所有扫描页的结果先放在**本次打开的文档内存**里；不保存就关标签，不会写回文件。

## Settings · 设置

```
AutoOcrScanPages = true
OcrFullDocumentMode = fast
```

`OcrFullDocumentMode`: `fast` (default) or `accurate`. Interactive OCR (auto, region) always uses high accuracy. Recognize All Scanned Pages (Fast / Accurate) sets this and uses it. `SUMATRA_OCR_PROFILE=fast|balanced|hybrid` still overrides for debugging.

See [Advanced options](Advanced-options-settings.md) and commands in [Commands.md](Commands.md) (`CmdToggleAutoOcr`, `CmdOcrDocument`, `CmdOcrReRecognizeAllPages`, `CmdSaveSearchablePdf`, `CmdOcrRegion`, `CmdOcrCancel`, `CmdOcrFullDocumentModeFast`, `CmdOcrFullDocumentModeAccurate`).
