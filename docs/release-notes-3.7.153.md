# SumatraPDF Plus 3.7.153

## 中文

- Windows 10 x64 现在可以离线使用晓晓和晓晓 HD 等自然语音。阅读器优先使用系统语音引擎，系统缺少该组件时自动加载程序目录下的 `tts/runtime`（#127）。已下载的音色可继续使用。
- 修复晓晓 HD 首次中英混读时可能漏读英文后半句、导致高亮提前结束的问题。

**升级**　已有完整包的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。在 Windows 10 上使用离线自然语音时，还需将 `Win10-TTS-runtime.zip` 解压到 EXE 所在目录一次，保留 `tts/runtime` 目录结构。

**全新安装**　下载并解压 3.7.153 完整包 `Sumatra.PDF.Plus.MainProgram.zip` 或含词典的 `Sumatra.PDF.Plus.MainProgram+dictionary.zip`。两者均已包含运行库，音色可在阅读器中按需下载。

## English

- Windows 10 x64 now supports offline natural voices including Xiaoxiao and Xiaoxiao HD. The reader uses the system speech engine when available and otherwise loads `tts/runtime` beside the executable (#127). Existing voice downloads still work.
- Fixed a problem where Xiaoxiao HD could skip the end of an English phrase and stop highlighting early on the first read of mixed Chinese and English text.

**Upgrade** — If you already have a complete installation, close the reader and replace only `SumatraPDF-Plus.exe`. To use offline natural voices on Windows 10, also extract `Win10-TTS-runtime.zip` next to the EXE once, keeping the `tts/runtime` folder structure.

**New installation** — Download and extract the 3.7.153 complete package `Sumatra.PDF.Plus.MainProgram.zip` or the dictionary edition `Sumatra.PDF.Plus.MainProgram+dictionary.zip`. Both include the runtime. Download voices in the reader as needed.
