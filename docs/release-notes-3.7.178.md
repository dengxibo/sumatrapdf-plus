# SumatraPDF Plus 3.7.178

## 中文

- 修复 EPUB 朗读跨页时卡住、把跨页拆开的词断开念，以及念到页尾就退出、朗读条消失的问题。
- 修复 Windows 10 上离线自然语音偶发初始化失败后一直改用系统语音的问题。设置里试听成功后，文档朗读也会继续使用所选离线音色。

**升级**　已有完整包的用户退出阅读器后，只需替换 `SumatraPDF-Plus.exe`。Windows 10 用户若尚未安装离线语音运行库，可将 `Win10-TTS-runtime.zip` 解压到程序目录。

**全新安装**　下载并解压 `Sumatra.PDF.Plus.MainProgram.zip`，需要离线词典可选 `Sumatra.PDF.Plus.MainProgram+dictionary.zip`。两者均包含语音运行库。macOS 下载 `SumatraPDF-Plus-3.7.178-arm64.dmg`。

## English

- EPUB read-aloud no longer stalls at page turns, speaks a word split across pages as two pieces, or stops with the toolbar gone at the last character of a page.
- Fixed Windows 10 offline natural voices falling back to the system voice after a transient initialization failure. After a successful preview in Settings, document reading keeps using the selected offline voice.

**Upgrade**  Exit the reader and replace only `SumatraPDF-Plus.exe` in an existing complete installation. Windows 10 users missing the offline speech runtime can extract `Win10-TTS-runtime.zip` into the application folder.

**New installation**  Extract `Sumatra.PDF.Plus.MainProgram.zip` or choose `Sumatra.PDF.Plus.MainProgram+dictionary.zip` for the offline dictionary. Both include the speech runtime. On macOS, download `SumatraPDF-Plus-3.7.178-arm64.dmg`.
