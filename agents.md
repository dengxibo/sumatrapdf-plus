This is a C++ program for Windows, using mostly win32 windows API functions

We don't use STL but our own string / helper / container functions implemented in src\utils directory

Assume that Visual Studio command-line tools are available in the PATH environment variable (cl.exe, msbuild.exe etc.)

Our code is in src/ directory. External dependencies are in ext/ directory and mupdf\ directory

To build run: bun ./cmd/build.ts

This creates ./out/dbg64/SumatraPDF-Plus.exe executable

If the linker cannot write that EXE because it is still running (LNK1168), rename the existing EXE and build again. Do not kill the user's Sumatra process. The open window keeps using the renamed file, and the new EXE is written at the original path. Tell the user to close the old window and open the new EXE.

To debug run: `windbgx -Q -o -g ./out/dbg64/SumatraPDF-Plus.exe`

After making a change to .cpp, .c or .h file (and before running build.ts), run clang-format on those files to reformat them in place

Never commit changes automatically. Always wait for explicit command to commit changes.

## Adding a new advanced setting

To add a new advanced setting:
- add definition in cmd/gen-settings.ts
- run "bun cmd/gen-settings.ts" to regenerate src/Settings.h and src/Settings.cpp

## Adding a new command

To add a new command:
- add to cmd/gen-commands.ts, always at the end of the list (before the "CmdNone" command)
- run "bun cmd/gen-commands.ts" to regenerate src/Commands.h and src/Commands.cpp
- document in docs/md/Commands.md
- document in docs/md/Version-history.md in **next** section

## Publishing a release

GitHub release notes are bilingual. Chinese comes first under `## 中文`, then the same changes in English under `## English`. Include the upgrade note in both languages: an existing complete install replaces only the EXE; a new install starts from the complete package named in the notes. Also attach the EXE installer built by `bun cmd/build-installer.ts` (`SumatraPDF-Plus-install.exe`).

`docs/release-notes-X.Y.Z.md` is the text passed to `gh release create` or `gh release edit` with `--notes-file`. In `update-check.txt`, `Notes` stays English and `NotesZh` stays Chinese.

## Adding a new cmd-line flag

To add a new cmd-line flag:
- add to cmd/gen-flags.ts
- run "bun cmd/gen-flags.ts" to regenerate src/Flags.h and src/Flags.cpp
- implement handling in Flags.cpp
- document in docs/md/Version-history.md in **next** section

## Windows Shell Safety

The Bash tool runs under Git Bash (MSYS2), **not** cmd.exe. This causes critical issues with Windows-style commands:

- **NEVER use `2>nul`** — Bash interprets this literally and creates a file called `nul`. On Windows NTFS, `nul` is a reserved device name, making the file extremely difficult to delete (requires UAC/admin privileges). Use `2>/dev/null` instead.
- **NEVER use `rmdir /s /q`** — Bash `rmdir` does not understand cmd.exe flags. Use `rm -rf` instead.
- **NEVER use `del`** — Not available in Bash. Use `rm` instead.
- **NEVER use `dir`** — Use `ls` instead.
- **For Windows-native commands**, wrap in `cmd /c "..."` explicitly.
- In general, always use Unix-style commands and paths in the Bash tool.

## Reflowable EPUB: theme and document color mode

When changing **theme** or **document color mode** (Smart / Original / Match theme), MuPDF reflow EPUBs re-parse CSS and recount pages. Do **not** call `DisplayModel::Relayout` until the canvas viewport is valid (`MainWindow::UpdateCanvasSize` / `SetViewPortSize`).

Both code paths must finish layout after the viewport is known:

- `UpdateAfterThemeChange` (application theme)
- `UpdateDocumentColors` with `updateReflowDocuments` (toolbar document color mode)

Use `ReflowMupdfRelayoutUiAfterCanvasResize` in `SumatraPDF.cpp`. If `totalViewPortSize.dy <= 0` during `RefreshDisplayModelAfterThemeChange`, invalidate layout only and defer full relayout.

Theme recount must hold `reflowCountLock` for the whole pass and warm each chapter (`fz_load_chapter_page` ch,0) before `fz_count_chapter_pages` so pagination matches new CSS.

Full postmortem, symptoms, and regression checklist: [docs/epub-performance-checkpoint-2026-07-17.md](docs/epub-performance-checkpoint-2026-07-17.md) (section **2026-07-26**).
