# Commands

You can control SumatraPDF with commands:

- use [command palette](Command-Palette.md) (`Ctrl + K`) to invoke a command by its description
- [customize a keyboard shortcut](Customizing-keyboard-shortcuts.md) to invoke a command by its id
- **ver 3.5+:** [send a command via DDE](DDE-Commands.md) e.g. `[CmdClose]` to invoke `Close Document` command
- **ver 3.6+:** some commands [accept arguments](Commands.md#commands-with-arguments)

:search:

## File

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdClose,"Ctrl + W, Ctrl + F4",Close Document,
CmdCloseCurrentDocument,q,Close Current Document,
CmdCommandPalette,Ctrl + K,Command Palette,
CmdDuplicateInNewWindow,Shift + Ctrl + N,Open Current Document In New Window,
CmdDuplicateInNewTab,,Open Current Document In New Tab,ver 3.6+
CmdExit,Ctrl + Q,Exit Application,
CmdMoveFrameFocus,F6,Move Frame Focus,
CmdNewWindow,Ctrl + N,Open New SumatraPDF Window,
CmdOpenFile,Ctrl + O,Open File...,
CmdOpenNextFileInFolder,Shift + Ctrl + Right,Open Next File In Folder,
CmdOpenPrevFileInFolder,Shift + Ctrl + Left,Open Previous File In Folder,
CmdOpenSelectedDocument,,Open Selected Document,
CmdPinSelectedDocument,,Pin Selected Document,
CmdPrint,Ctrl + P,Print Document...,
CmdProperties,Ctrl + D,Show Document Properties...,
CmdReloadDocument,r,Reload Document,
CmdRenameFile,F2,Rename File...,
CmdReopenLastClosedFile,Shift + Ctrl + T,Reopen Last Closed,
CmdSaveAs,Ctrl + S,Save File As...,
CmdToggleCursorPosition,m,Toggle Cursor Position,
CmdShowInFolder,,Show File In Folder...,
CmdToggleBookmarks,"Shift + F12, F12",Toggle Bookmarks,
CmdToggleThumbnails,,Show Thumbnails,
CmdPickEbookLatinFont,,Western Body Font,
CmdPickEbookCjkFont,,CJK Body Font,
CmdToggleTableOfContents,,Toggle Table Of Contents,ver 3.6+
CmdAssociateCommonFileTypes,,Associate Common Document Formats...,
CmdCollapseAll,,Collapse All,
CmdExpandAll,,Expand All,
CmdOpenEmbeddedPDF,,Open Embedded PDF,
CmdSaveEmbeddedFile,,Save Embedded File...,
CmdCreateShortcutToFile,,Create .lnk Shortcut,
CmdSelectAll,Ctrl + A,Select All,
CmdCopyComment,,Copy Comment,
CmdCopyImage,,Copy Image,
CmdCopyLinkTarget,,Copy Link Target,
CmdCopySelection,"Ctrl + C, Ctrl + Insert",Copy Selection,
CmdCopyFilePath,,Copy File Path,ver 3.5+
CmdDeleteFile,,Delete Currently Opened File, ver 3.6+
```

## Search

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdFindFirst,Ctrl + F,Find,
CmdFindToggleMatchCase,,Find: Toggle Match Case,
CmdFindToggleMatchWholeWord,,Find: Toggle Match Whole Word,
CmdFindNext,F3,Find Next,
CmdFindNextSel,Ctrl + F3,Find Next Selection,
CmdFindPrev,Shift + F3,Find Previous,
CmdFindPrevSel,Shift + Ctrl + F3,Find Previous Selection,
```

## Viewing

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdBookView,Ctrl + 8,Book View,
CmdFacingView,Ctrl + 7,Facing View,
CmdViewImage,,,"First item in the Image context submenu. Double-click an illustration to preview it in the reading area and double-click again to close it."
CmdInvertColors,Shift + I,Invert Colors,was `i` before 3.6
CmdDisplayFilter,,Enhance Display,"toolbar button; click toggles, dropdown sets Light / Standard / Strong per document"
CmdDisplayFilterLight,,Enhance Display: Light,"much lighter enhancement, closer to the original scan"
CmdDisplayFilterStandard,,Enhance Display: Standard,"current enhancement; default when first turned on"
CmdDisplayFilterStrong,,Enhance Display: Strong,"whiter paper and darker gray ink than Standard"
CmdTogglePreservePdfImages,,Toggle Preserve PDF Image Colors in Dark Mode,toggles `PreservePdfImagesInDarkMode` advanced setting
CmdToggleJoinSplitPdfImages,,Toggle Join Split PDF Images,toggles `JoinSplitPdfImages` (hide Calibre-style strip pages)
CmdRotateLeft,"[, Shift + Ctrl + Subtract",Rotate Left,
CmdRotateRight,"], Shift + Ctrl + Add",Rotate Right,
CmdDeskewPage,,Deskew Page,"straighten a slightly tilted scan page; marks dirty, bake on Save"
CmdDeskewAllScannedPages,,Deskew All Scanned Pages,"deskew every scan-like page; marks dirty, bake on Save"
CmdToggleOcrDeskew,,Toggle Deskew During OCR,"when on, Recognize All straightens pages before OCR"
CmdSinglePageView,Ctrl + 6,Single Page View,
CmdToggleContinuousView,c,Toggle Continuous View,
CmdToggleFullscreen,"f, Shift + Ctrl + L, F11",Toggle Fullscreen,Toolbar button, ver 3.7.28+
CmdToggleMangaMode,,Toggle Manga Mode,
CmdToggleMenuBar,F9,Toggle Menu Bar,
CmdTogglePageInfo,i,Show / Hide Current Page Number,was Shift + i before 3.6
CmdChangeScrollbar,,Change Scrollbar,"Opens dialog to choose scrollbar mode (windows/smart/overlay/hidden)"
CmdChangeBackgroundColor,,Change Background Color,"Opens color picker to change document background color"
CmdToggleToolbar,F8,Toggle Toolbar,
CmdToggleChmUI,,Toggle CHM UI,"Toggle dedicated CHM UI for CHM documents, reloading the current CHM document, ver 3.7+"
CmdToggleUseTabs,,Toggle Use Tabs,"Toggle UseTabs setting, only affects new windows, ver 3.7+"
CmdToggleTabsMru,,Toggle Tabs MRU Order,"Toggle TabsMru setting: Ctrl+Tab switches tabs in most recently used order, ver 3.7+"
CmdToggleFrequentlyRead,,Toggle Frequently Read,ver 3.5+
CmdSelectNextTheme,,Select Next Theme,ver 3.5+
CmdToggleLightDarkTheme,,Toggle Light/Dark Theme,Toolbar button and command palette, ver 3.7+
CmdSetPdfDocumentColorModeAuto,,Set Document Color Mode: Smart,"Toolbar button; smart color adaptation for any readable document, ver 3.7+"
CmdSetPdfDocumentColorModeBlack,,Set Document Color Mode: Match Theme,"Toolbar button; match current theme colors for document content, ver 3.7+"
CmdSetPdfDocumentColorModeLight,,Set Document Color Mode: Original,"Toolbar button; original document colors unchanged, ver 3.7+"
CmdSetDocumentImageDarkAuto,,Images: Automatic,"Dark theme image menu; classify each picture, ver 3.7+"
CmdSetDocumentImageDarkOriginal,,Images: Keep Original Colors,"Dark theme image menu; draw picture pixels unchanged, ver 3.7+"
CmdSetDocumentImageDarkTone,,Images: Smart Invert,"Dark theme image menu; keep hue and reseat lightness onto the theme, ver 3.7+"
CmdToggleDoubleClickWordLookup,,Toggle Double-Click Word Lookup,"Toolbar button and command palette; toggles EnableDoubleClickWordLookup advanced setting, ver 3.7+"
CmdEbookFontSizeDecrease,,Ebook Font Size: Decrease,"Toolbar button and command palette; decreases reflowable ebook font size and reloads the document, ver 3.7+"
CmdEbookFontSizeIncrease,,Ebook Font Size: Increase,"Toolbar button and command palette; increases reflowable ebook font size and reloads the document, ver 3.7+"
CmdEbookFontSizeReset,,Ebook Font Size: Reset to Default,"Reading Font menu and command palette; restores the built-in document-aware ebook font size and reloads the document, ver 3.7+"
CmdEpubParagraphLayout,,Paragraph Layout,"Opens the EPUB, MOBI/AZW, FB2, or TXT toolbar menu for per-book paragraph spacing, line spacing, first-line indent, and text alignment"
CmdCaptureRegionForAskAi,,Add Page Region to AI Chat,"Capture an image from a document page and attach it to the AI chat draft"
CmdToggleLinks,,Toggle Show Links,"Toggle drawing blue rectangle around links, ver 3.6+"
```

## Tabs

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdCloseAllTabs,,Close All Tabs,ver 3.6+
CmdCloseTabsToTheLeft,,Close Tabs To The Left,ver 3.6+
CmdCloseTabsToTheRight,,Close Tabs To The Right,ver 3.6+
CmdCloseOtherTabs,,Close Other Tabs,ver 3.6+
CmdNextTab,Ctrl + PageUp,Next Tab,
CmdPrevTab,Ctrl + PageDown,Previous Tab,
CmdMoveTabRight,Ctrl + Shift + PageUp,Move Tab Right,ver 3.6+
CmdMoveTabLeft,Ctrl + Shift + PageDown,Move Tab Left,ver 3.6+
CmdNextTabSmart,Ctrl + Tab,Smart tab Switch,ver 3.6+
CmdPrevTabSmart,Ctrl + Shift + Tab,Smart tab Switch,ver 3.6+
CmdTabGroupSave,,Save Tab Group,ver 3.7+
CmdTabGroupRestore,,Restore Tab Group,ver 3.7+
```

## Navigation

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdScrollUp,"k, Up",Scroll Up,
CmdScrollDown,"j, Down",Scroll Down,
CmdScrollLeft,"h, Left",Scroll Left,
CmdScrollRight,"l, Right",Scroll Right,
CmdScrollUpHalfPage,Shift + Up,Scroll Up By Half Page,
CmdScrollDownHalfPage,Shift + Down,Scroll Down By Half Page,
CmdScrollUpPage,"Ctrl + Up, PageUp, Shift + Return, Shift + Space",Scroll Up By Page,
CmdScrollDownPage,"Ctrl + Down, PageDown, Return, Space",Scroll Down By Page,
CmdScrollLeftPage,Shift + Left,Scroll Left By Page,
CmdScrollRightPage,Shift + Right,Scroll Right By Page,
CmdGoToFirstPage,"Ctrl + Home, Home",First Page,
CmdGoToLastPage,"Ctrl + End, End",Last Page,
CmdGoToPrevPage,"p",Previous Page,
CmdGoToNextPage,"n",Next Page,
CmdGoToPage,"g, Ctrl + G",Go to Page...,
CmdNavigateBack,"Alt + Left, Backspace",Navigate Back,
CmdNavigateForward,"Alt + Right, Shift + Backspace",Navigate Forward,
```

## Favorites

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdFavoriteAdd,Ctrl + B,Add Favorite,"ver next: with text selected on a PDF, adds a TOC item as the first child if the current bookmark has children, otherwise as the next sibling"
CmdFavoriteDel,,Delete Favorite,
CmdFavoriteToggle,,Toggle Favorites,
```

## Presentation

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdTogglePresentationMode,"Ctrl + L, Shift + F11, F5",View: Presentation Mode,
CmdPresentationBlackBackground,.,Presentation Black Background,
CmdPresentationWhiteBackground,w,Presentation White Background,
```

## Annotations

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdCreateAnnotCaret,,Create Caret Annotation,
CmdCreateAnnotCircle,,Create Circle Annotation,
CmdCreateAnnotFileAttachment,,Create File Attachment Annotation,
CmdCreateAnnotFreeText,,Create Free Text Annotation,
CmdCreateAnnotHighlight,"a, A",Create Highlight Annotation,
CmdCreateAnnotInk,,Create Ink Annotation,
CmdCreateAnnotLine,,Create Line Annotation,
CmdCreateAnnotLink,,Create Link Annotation,
CmdCreateAnnotPolygon,,Create Polygon Annotation,
CmdCreateAnnotPolyLine,,Create Poly Line Annotation,toolbar and page menu: click or drag each segment like a line; double-click, right-click, or Enter finishes without selecting it
CmdCreateAnnotPopup,,Create Popup Annotation,
CmdCreateAnnotRedact,,Create Redact Annotation,
CmdCreateAnnotSquare,,Create Rectangle Area,
CmdCreateAnnotSquiggly,,Create Squiggly Annotation,
CmdCreateAnnotStamp,,Create Stamp Annotation,page context menu (click to place built-in Final/Approved/…)
CmdAddHandwrittenSignature,,Add Handwritten Signature,toolbar button and page menu: draw a signature, then click the page to place it as ink
CmdCreateAnnotStrikeOut,,Create Strike Out Annotation,
CmdCreateAnnotText,,Create Text Annotation,
CmdCreateAnnotUnderline,"u, U",Create Underline Annotation,
CmdDeleteAnnotation,Delete,Delete Annotation,
CmdEditAnnotations,,Edit Annotations,
CmdGoToPrevAnnotation,Shift + Ctrl + Up,Previous Annotation,ver 3.7+
CmdGoToNextAnnotation,Shift + Ctrl + Down,Next Annotation,ver 3.7+
CmdSaveAnnotations,Shift + Ctrl + S,Save changes to existing PDF,
CmdSaveAnnotationsNewFile,,Save changes to a new PDF,ver 3.6+
CmdPdfTocAddAfter,,PDF TOC: Add Item After,"PDF only, ver 3.7+"
CmdPdfTocAddChild,,PDF TOC: Add Child Item,"PDF only, ver 3.7+"
CmdPdfTocEdit,,PDF TOC: Edit Item,"PDF only, ver 3.7+"
CmdPdfTocDelete,,PDF TOC: Delete Item,"PDF only, ver 3.7+"
CmdPdfTocMoveUp,,PDF TOC: Move Item Up,"PDF only, ver 3.7+"
CmdPdfTocMoveDown,,PDF TOC: Move Item Down,"PDF only, ver 3.7+"
CmdPdfTocPromote,,PDF TOC: Promote Item,"PDF only, ver 3.7+"
CmdPdfTocDemote,,PDF TOC: Demote Item,"PDF only, ver 3.7+"
CmdExtractPdfToc,,Extract Table of Contents,"PDF only, ver next: View menu, bookmark context menu, and command palette; infer bookmarks from printed TOC or headings"
CmdAiRecognizePdfToc,,AI Recognize Table of Contents,"Experimental: render a selected PDF page range and send it to Doubao web AI"
CmdPdfTocCalibrate,,Calibrate TOC Pages,"PDF only, ver next: View menu, bookmark context menu, and command palette; open enhance mode to set printed pages (PDF page is read-only). Offset is majority-voted from pinned rows"
CmdPdfTocSetCurrentPage,,Set TOC Item to Current Page,"PDF only, ver next: page context menu, bookmark context menu, and command palette; bind the selected TOC item to the current view (enhance mode pins the mapping; otherwise updates the outline dest)"
CmdPdfTocFindInBody,,Find TOC Item in Body,"PDF only, ver next: bookmark context menu and command palette in enhance mode; BM25-lite locate of the selected heading in the body (does not change printed page). Enhance-mode row button finds and pins the dest"
CmdPdfTocApplyOffsetBelow,,Apply This Page Offset Below,"PDF only, ver next: bookmark context menu in enhance mode; from the selected row down, set unedited rows' PDF dests to that row's PDF-minus-printed offset. Printed folios stay. Rows above and hand-edited rows stay"
CmdPdfTocDeleteInvalid,,Delete Invalid Bookmarks,"PDF only, ver 3.7.181: bookmark context menu and command palette; remove bookmarks whose dest page object is gone, whose page index is outside the document, or that have no destination, and promote their children. In calibrate view, a printed-page question mark is also an invalid bookmark."
CmdPdfTocReplaceFromSelection,Ctrl + Shift + B,Replace TOC Item from Selection,"PDF only, ver next: replace the selected bookmark title and dest with the current text selection (enhance mode updates the session only)"
CmdShowAnnotations,,Show Annotations,"ver 3.6+, for current document"
CmdHideAnnotations,,Hide Annotations,"ver 3.6+, for current document"
CmdToggleShowAnnotations,,Toggle Showing Annotations,"ver 3.6+, for current document"
```

## Zoom

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdToggleZoom,z,Toggle Zoom,
CmdZoomActualSize,Ctrl + 1,Zoom: Actual Size,
CmdZoomCustom,Ctrl + Y,Zoom: Custom...,
CmdZoomFitContent,Ctrl + 3,Zoom: Fit Content,
CmdZoomShrinkToFit,,Zoom: Shrink To Fit,"Shows at 100% if page is smaller than view area, otherwise fits page"
CmdZoomFitPage,Ctrl + 0,Zoom: Fit Page,
CmdZoomFitPageAndSinglePage,,Zoom: Fit Page and Single Page,
CmdZoomFitWidth,Ctrl + 2,Zoom: Fit Width,
CmdZoomFitWidthAndContinuous,,Zoom: Fit Width And Continuous,
CmdZoomIn,Ctrl + Add,Zoom In,
CmdZoomOut,Ctrl + Subtract,Zoom Out,
CmdZoom100,,Zoom: 100%,
CmdZoom12_5,,Zoom: 12.5%,
CmdZoom125,,Zoom: 125%,
CmdZoom150,,Zoom: 150%,
CmdZoom1600,,Zoom: 1600%,
CmdZoom200,,Zoom: 200%,
CmdZoom25,,Zoom: 25%,
CmdZoom3200,,Zoom: 3200%,
CmdZoom400,,Zoom: 400%,
CmdZoom50,,Zoom: 50%,
CmdZoom6400,,Zoom: 6400%,
CmdZoom8_33,,Zoom: 8.33%,
CmdZoom800,,Zoom: 800%,
```

## File information / conversion

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdPdShowInfo,,Show PDF Info,shows information about currently opened PDF file
CmdDocumentShowOutline,,Show Document Outline,shows the outline (table of contents) of currently opened document
CmdPdfBake,,Bake PDF File,bakes interactive form and annotation content into static graphics; saves to a new PDF file and opens it
CmdDocumentExtractText,,Extract Text From Document,"extract text from document pages to a .txt file, with configurable page ranges, ver 3.7+"
CmdPdfRotatePages,,Manually Adjust Pages...,"turn, flip, or crop PDF pages by any angle and save the changes, ver 3.8+"
CmdOcrCurrentPage,,Recognize Current Page,"recognize the current page (high accuracy), even if it already has a text layer. Memory cache only; does not change the PDF file, ver 3.8+"
CmdOcrDocument,,Recognize All Scanned Pages (Fast),"toolbar OCR menu: clear session OCR and re-recognize every page with the fast profile; then extract bookmarks (in memory, replaces existing outline), ver 3.8+"
CmdToggleAutoOcr,,Toggle Auto OCR,"toolbar switch for AutoOcrScanPages: OCR visible scanned pages as you view them, ver 3.8+"
CmdOcrRegion,Ctrl+Shift+X,OCR Region,"toolbar OCR menu: drag a rectangle to recognize and copy text. Preferred: Alt+LMB drag (temporary). Also Ctrl+Shift+O. ver 3.8+"
CmdOcrCancel,,Cancel OCR,"stop queued page OCR; already recognized pages are kept, ver 3.8+"
CmdSaveSearchablePdf,,Save as Searchable PDF,"toolbar OCR menu: OCR missing scan pages with progress, then overwrite the current PDF (no Save As dialog), ver 3.8+"
CmdOcrFullDocumentModeFast,,Full-document OCR Mode: Fast,"full-document OCR uses the fast profile (Recognize All Scanned Pages / Save as Searchable PDF). Setting OcrFullDocumentMode=fast, ver 3.8+"
CmdOcrFullDocumentModeAccurate,,Full-document OCR Mode: High Accuracy,"full-document OCR uses high accuracy. Setting OcrFullDocumentMode=accurate, ver 3.8+"
CmdOcrReRecognizeAllPages,,Recognize All Scanned Pages (Accurate),"toolbar OCR menu: clear session OCR and re-recognize every page with high accuracy; then extract bookmarks (in memory, replaces existing outline), ver 3.8+"
CmdToggleOcrAutoSave,,Toggle Auto-save After OCR,"toolbar OCR menu: when checked, Recognize All Scanned Pages overwrites the current PDF and extracting bookmarks saves to disk. Setting OcrAutoSave, ver 3.8+"
```

## External app

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdOpenWithExplorer,,Open Directory In Explorer,ver 3.5+
CmdOpenWithDirectoryOpus,,Open Directory In Directory Opus,ver 3.5+
CmdOpenWithTotalCommander,,Open Directory In Total Commander,ver 3.5+
CmdOpenWithDoubleCommander,,Open Directory In Double Commander,ver 3.5+
CmdOpenWithAcrobat,,Open in Adobe Acrobat,
CmdOpenWithFoxIt,,Open in Foxit Reader,
CmdOpenWithFoxItPhantom,,Open in Foxit Phantom,
CmdOpenWithHtmlHelp,,Open in Microsoft HTML Help,
CmdOpenWithPdfDjvuBookmarker,,Open in Pdf&Djvu Bookmarker,
CmdOpenWithPdfXchange,,Open in PDF-XChange,
CmdOpenWithXpsViewer,,Open in Microsoft Xps Viewer,
CmdTranslateSelectionWithDeepL,,Translate Selection With DeepL,
CmdTranslateSelectionWithGoogle,,Translate Selection with Google,
CmdSearchSelectionWithBing,,Search Selection with Bing,
CmdSearchSelectionWithGoogle,,Search Selection with Google,
CmdSearchSelectionWithWikipedia,,Search Selection with Wikipedia,ver 3.6+
CmdSearchSelectionWithGoogleScholar,,Search Selection with Google Scholar,ver 3.6+
CmdAnalyzeSelectionWithDoubao,,Ask AI,Selection context menu and selection toolbar; with AiToc API configured opens an in-app Q&A panel on the selection, otherwise opens web chat (Doubao, DeepSeek, or ChatGPT via AiChatProvider), ver 3.7+
CmdOpenAskAi,,Open Ask AI,Page context menu; opens the in-app Ask AI panel with an empty question and does not send the page or the selection, ver 3.7+
CmdTranslateSelection,,Translate Selection,Selection context menu and selection toolbar; Volcengine Translate when keys are set, otherwise AiToc API pure-translate fallback; shows an in-app panel, ver 3.7+
CmdLookupSelection,,Look Up Selection,Selection context menu and selection toolbar; offline dictionary lookup for selected text, ver 3.7+
CmdSendByEmail,,Send Document By Email...,
CmdInvokeInverseSearch,,Invoke Inverse Search,ver 3.6+

```

## System

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdAdvancedOptions,,Advanced Options (Settings)...,
CmdAdvancedSettings,,Advanced Options (Settings)...,
CmdChangeLanguage,,Change Language...,
CmdCheckUpdate,,Check For Updates,
CmdClearHistory,,Clear History,Clears history of opened files (for recently opened list in home page)
CmdHomePageRemoveMissingFiles,,Remove missing files from home,"Home page: drop local files that no longer exist (USB/network skipped). Thumbnail and empty-canvas context menu, ver next"
CmdContributeTranslation,,Contribute Translation,
CmdForgetSelectedDocument,,Remove Selected Document From History,
CmdListPrinters,,List Printers,ver 3.7+
CmdOptions,,Options...,
CmdReadAloudSettings,,Read Aloud Settings...,"Opens Settings on the Read Aloud page (voice, speed, highlight and follow, narrated books), ver 3.7.35"
CmdScreenshot,,Take Screenshot,"ver 3.7+, requires Shortcuts entry (e.g. Key = PrtSc) to register global hotkey"
CmdCropImage,,Crop Image,ver 3.7+
CmdResizeImage,,Resize Image,ver 3.7+
CmdSaveImage,,Save Image,"Save image from context menu, ver 3.7+"
CmdConvertImageToPdf,,Convert Image to PDF,"Convert image to PDF from context menu, ver 3.7+"
CmdPasteClipboardImage,,Paste Image From Clipboard,"Paste image from clipboard and open it, ver 3.7+"
CmdShowErrors,,Show Errors,"Show mupdf warnings/errors in right-click context menu, ver 3.7+"
CmdShowLog,,Show Logs,
```

## Help

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdHelpOpenManual,F1,Help: Manual,
CmdHelpOpenKeyboardShortcuts,,Help: Keyboard Shortcuts,
CmdHelpAbout,,Help: About SumatraPDF,
CmdHelpOpenManualOnWebsite,,Help: Manual On Website,
CmdHelpVisitWebsite,,Help: SumatraPDF Website,
```

## Misc

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdToggleInverseSearch,,Toggle Inverse Search,"temporarily disable TeX inverse search on left mouse click, ver 3.6+"
CmdToggleAntiAlias,,Toggle Anti-Alias Rendering,"Toggle anti-alias rendering in pdf and epub documents, ver 3.6+"
CmdToggleSmoothScroll,,Toggle Smooth Scroll,"Toggle SmoothScroll advanced setting, ver 3.7+"
CmdToggleScrollbarInSinglePage,,Toggle Scrollbar In Single Page,"Toggle ScrollbarInSinglePage advanced setting, ver 3.7+"
CmdToggleLazyLoading,,Toggle Lazy Loading,"Toggle LazyLoading advanced setting, ver 3.7+"
CmdToggleEscToExit,,Toggle Esc to Exit,"Toggle EscToExit advanced setting, ver 3.7+"
CmdToggleTips,,Toggle Tips,"Toggle ShowTips advanced setting, ver 3.7+"
CmdToggleDoubleClickWordLookup,,Toggle Double-Click Word Lookup,"Toggle EnableDoubleClickWordLookup advanced setting, ver 3.7+"
CmdToggleReuseInstance,,Toggle Reuse Instance,"Toggle ReuseInstance advanced setting, ver 3.7+"
CmdToggleWindowsPreviewer,,Register / Un-register Windows Previewer,"Only available when SumatraPDF is installed. Registers or un-registers the PDF preview handler for Windows Explorer preview pane, ver 3.7+"
CmdToggleWindowsSearchFilter,,Register / Un-register Windows Search Filter,"Only available when SumatraPDF is installed. Registers or un-registers the PDF search filter for Windows Search indexing, ver 3.7+"
CmdSetTabColor,,Set Tab Color,"Set a custom color for the tab of the current document, available from tab context menu, ver 3.7+"
CmdPdfCompress,,Compress PDF,"Compress a PDF file. Can recompress scanned images and try to fit under a size limit, default 100 MB, ver 3.7+"
CmdPdfScanEnhance,,Scan Enhance PDF,"PDF only, ver 3.7.181: File menu and command palette; binarize scanned text pages to black and white and save a new PDF. Strength can be Light, Standard, or Strong, with a live preview of the selected strength. Color photos and ordinary text pages stay unchanged"
CmdPdfDecompress,,Decompress PDF,"Decompress a PDF file for easier inspection, ver 3.7+"
CmdPdfDeletePages,,Delete Pages From PDF,"Delete pages from a PDF file using page ranges like 1,3-8,13-N where N is the last page, ver 3.7+"
CmdDeleteCurrentPage,Ctrl + Shift + D,Delete Current Page,"Delete the current PDF page. Asks for confirmation unless SkipDeletePageConfirm is true. The shortcut is listed under Settings, Keyboard shortcuts. ver 3.7+"
CmdPdfExtractPages,,Extract Pages From PDF,"Extract pages from a PDF file using page ranges like 1,3-8,13-N where N is the last page, ver 3.7+"
CmdPdfEncrypt,,Encrypt PDF,"Encrypt a PDF file with a password using AES-256 encryption, ver 3.7+"
CmdPdfDecrypt,,Decrypt PDF,"Decrypt an encrypted PDF file, removing password protection, ver 3.7+"
CmdPdfRemovePermissions,,Remove PDF Permissions,"Remove PDF permission restrictions and write an unrestricted copy. Works for a PDF that opens without a user password but still limits printing, copying, or editing, and for a password-protected PDF after it has been opened, ver 3.7+"
CmdOfficeChangePassword,,Change Password,"Change the password of an opened encrypted Word or Excel document and save a new file, ver 3.7+"
CmdOfficeRemovePassword,,Remove Password,"Remove the password from an opened encrypted Word or Excel document and save an unprotected copy, ver 3.7+"
CmdSetScreenshotHotkey,,Set Screenshot Hotkey,"Open dialog to set or remove a global hotkey for taking screenshots, ver 3.7+"
```

## Debug

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdDebugCrashMe,,Debug: Crash Me,
CmdDebugDownloadSymbols,,Debug: Download Symbols,
CmdDebugShowNotif,,Debug: Show Notification,
CmdDebugStartStressTest,,Debug: Start Stress Test,
CmdDebugTestApp,,Debug: Test App,
CmdDebugTogglePredictiveRender,,Debug: Toggle Predictive Rendering,
CmdDebugToggleRtl,,Debug: Toggle Rtl,
CmdCreateAnnotSquareOutline,,Create Rectangle Outline,
CmdNone,,Do nothing,
```

## Deprecated or internal

```commands
Command IDs,Keyboard shortcuts,Command Palette,Notes
CmdDebugCorruptMemory,,don't use,
CmdOpenWithKnownExternalViewerFirst,,don't use,
CmdOpenWithKnownExternalViewerLast,,don't use,
CmdSelectionHandler,,use SelectionHandlers advanced setting instead,
CmdSetTheme,,don't use,
CmdViewWithExternalViewer,,don't use,
CmdSaveAttachment,,don't use,
CmdOpenAttachment,,don't use,
CmdExec,,don't use,
CmdFindMatch,,since 3.6 it's called CmdFindToggleMatchCase,
```

# Commands with arguments

**Ver 3.6+:** some commands accept arguments which provides more capabilities when creating [custom keyboard shortcut](Customizing-keyboard-shortcuts.md).

For example:

```
Shortcuts [
    [
        Cmd = CmdCreateAnnotHighlight #00ff00 openedit
        Key = a
    ]
]
```

By default `a` invokes `CmdCreateAnnotHighlight` with default yellow color.

You can over-ride `a` shortcut to create green (`#00ff00`) highlight annotation instead and automatically open annotations edit window (`openedit` boolean argument).

You can create multiple keyboard shortcuts for multiple colors.

Arguments can be: strings, numbers, booleans, colors (`#rrggbb` or `#aarrggbb` format).

Arguments have names. For example `CmdCreateAnnotHighlight` has `color` argument of type color and optional `openedit` boolean argument.

The format of providing arguments is: `CmdCreateAnnotHighlight color: #fafafa openedit: true`.

For boolean arguments name is the same as `true` value i.e. `openedit` is the same as `openedit: true`.

For default arguments you can skip the name. For example: `color` is a default `CmdCreateAnnotHighlight` argument so `CmdCreateAnnotHighlight #fafafa` is the same as `CmdCreateAnnotHighlight color: #fafafa`

You can combine those rules: `CmdCreateAnnotHighlight #fafafa openedit` is the same as `CmdCreateAnnotHighlight color: #fafafa openedit: true`.

## `CmdScrollUp`, `CmdScrollDown`

**Ver 3.6+**

Arguments:

- `n` : default, integer, how many lines to scroll up or down (default: 1)

Use case: if you want to speed up scrolling with `j`, `k` keys, you can re-assign them:

```
Shortcuts [
    [
        Cmd = CmdScrollDown 5
        Key = j
    ]
    [
        Cmd = CmdScrollUp n: 5
        Key = k
    ]
]
```

## `CmdGoToNextPage`, `CmdGoToPrevPage`

**Ver 3.6+**

Arguments:

- `n` : default, integer, how many pages to advance by (default: 1)

Use case: if you want to go forward, back by more than 1 page

## `CmdCreateAnnotHighlight` and other `CmdCreateAnnot*`

Arguments:

- `color` : default, color
- `openedit` : boolean, `false` if not given
- `copytoclipboard` : boolean, `false` if not given. For highlight/underline/squiggly/strikeout annotations, copies the selection (text of annotation) to clipboard. This used to be default behavior for built-in `a` etc. keyboard shortcuts but now it has to be explicitly chosen.
- `setcontent` : boolean, false if not given. For highlight/underline/squiggly/strikeout sets content of annotation to the selection (text of annotation)

Use cases:

- change default color for annotations
- create multiple shortcuts for different colors

Example: change `a` to create green highlight annotation:

```
Shortcuts [
    [
        Cmd = CmdCreateAnnotHighlight #00ff00 openedit
        Key = a
    ]
]
```

## Other CmdCreateAnnot\* arguments

**Ver 3.6+**

Arguments for `CmdCreateAnnotHighlight` plus:

- `color` : default, color of text and border, black if not given
- `bgcolor` : background color of annotation, fully transparent if not given
- `textsize` : size of annotation text, 12 if not given
- `borderwidth` : border width, 1 if not given
- `opacity` : opacity of annotation, 0 - fully transparent (i.e. invisible), 100 - fully opaque (default if not given)
- `interiorcolor` : interior color for circle, square etc. annotations, fully transparent if not given
- `focusedit` : boolean, when annotation edit window opens, focus the contents edit control
- `focuslist` : boolean, when annotation edit window opens, focus the annotations list

## `CmdZoomCustom`

**Ver 3.6+**

Arguments:

- `level` : default, string or integer, zoom level

`level` can be:

- a number describing zoom level in percent e.g.:
  - `50` or `50%` means 50% zoom
  - `125` means 125% zoom
- a virtual zoom level:
  - `actual size` (100% zoom level)
  - `fit page`
  - `fit width`
  - `fit content`

Example:

```
Shortcuts [
    [
        Cmd = CmdZoomCustom 50%
        Key = z
    ]
]
```

## `CmdCommandPalette`

**Ver 3.6+**

Argument:

- `mode` : default, optional string, Values:
  - `@` for opened files (tabs)
  - `#` for history of files
  - `>` for commands

Without an argument it defaults to `>`.

Example:

```
Shortcuts [
    [
        Cmd = CmdCommandPalette #
        Key = Ctrl + h
    ]
]
```

# Debugging

If a custom shortcut defined in `Shortcuts` doesn't work it could be caused by invalid command name or invalid command arguments.

We log information about unsuccessful parsing of a shortcut so [check the logs](Debugging-Sumatra.md#getting-logs) if things don't work as expected.

## Quick image export and cropping

`CmdExportPageImages` (**Ctrl+Shift+E**) opens **File → Export pages as images...** for a loaded PDF. Choose the current page, a continuous page range (for example `30-45`, including both endpoints; selected by default with a dedicated input and page-count hint), or all pages, PNG or JPEG, an output folder, and 96 / 150 / 200 / 300 / 600 DPI (default 300). Each export creates a new `document-images` subfolder, adding a numeric suffix if necessary, and writes one image per page as `document-001.png` (or `.jpg`). Existing files are not overwritten. “Open folder after successful export” is enabled by default and remembers your choice. It opens the newly created output subfolder once all pages finish successfully; cancellation or failure does not open it. The export dialog stays open to show the result. Output uses the document's original colors and current view rotation, including current PDF annotations and page edits. Display themes and monitor DPI do not affect image resolution.

Export runs on a worker thread and shows progress. Cancel stops after the current page finishes rendering or encoding; completed images remain in the output folder. Oversized pages report an error with a request to lower DPI rather than allocating unbounded bitmap memory. The export dialog uses the application's standard themed controls and Windows per-monitor-v2 dialog scaling.

On pages of any document supported by the fixed-page renderer (including PDF, images, Word, ebooks and comics), hold **Alt+Shift** and drag with the left mouse button to select an area, then release to open the image save window. The selection stays on the starting page. Press **Esc** to cancel. This shortcut does not require OCR. Export uses the current page zoom and rotation with the original document colors.

In the crop window, drag to draw a new selection, drag one of the eight handles to resize it, or hold **Space** and drag to move it. The initial selection covers the whole image. Tab moves between controls; Space toggles the focused checkbox.

“Open image after saving” is off by default and remembers your choice. Successful saves close the editor, remember the destination folder, and open the result only when this option is enabled. Invalid remembered folders fall back to the normal destination; suggested filenames avoid existing files. Failed or cancelled saves keep the editor and selection.

高级设置：`ImageOpenAfterSave = false` 控制保存后打开，`ImageSaveFolder` 记录最近成功保存的目录。

## Responsive toolbar

`CmdToggleSingleFacing` switches between single-page and facing (double-page)
layouts while preserving continuous scrolling and the current reading page.
The toolbar button between Fit a Single Page and Rotate Left uses a fixed split-page
icon, pressed for double-page layout; its tooltip describes the next action. Book layout switches to single
page; switching back uses facing layout. CHM documents do not support this command.

`CmdTocLocateCurrentChapter` (**Locate Current Chapter / 定位当前章节**) opens the
document's bookmark sidebar, clears its search filter, expands only the current
chapter's ancestor path, and selects and reveals the matching entry without
navigating the document. It is available from **View**, the command palette and
the locate icon beside Expand/Collapse in the bookmark header. There is no default
shortcut; a custom shortcut can use this command ID. In a very narrow sidebar the
icon hides while the menu and palette remain available. Documents without a TOC,
bookmark calibration and bookmark dragging disable this command. While EPUB
pagination is incomplete, it uses available page mappings and may ask you to try
again; it does not force a complete pagination pass. Entries on the same page use
the existing conservative chapter-matching rule.

When the window becomes narrow, lower-priority tools move into the **More tools** menu, grouped by function. Widen the window to restore them. The menu retains checked and disabled states, custom toolbar commands, and OCR/read-aloud options. Search keeps the same edit control and query while resizing. In very narrow windows the search field collapses secondary icons; these commands remain in the menu. If the page-number field cannot fit, use **Navigation → Go to Page...** from the menu. Tab from search reaches the toolbar overflow button; Enter or Space opens the menu.


`CmdCapturePageRegion` starts document region capture. The toolbar button beside the annotation tools lets you drag a region without holding Shift+Alt. Release the pointer to preview and save the image; press Escape to cancel. It is available for fixed-layout documents that allow copying, and follows the annotation toolbar visibility setting. In narrow windows it hides with the annotation buttons and has no separate entry in More tools; Shift+Alt+drag remains available.
`CmdReadAloudSystemVoice`, `CmdReadAloudOfflineVoice`, and `CmdReadAloudEdgeVoice` select the corresponding source and reuse its remembered voice. If a source needs configuration, the command opens the Read Aloud settings on that source.

- `CmdCreateCover` covers selected text.
- `CmdToggleCovers` reveals or restores all covers in the current document.
- `CmdDeleteCover` deletes the cover under the context menu pointer.
- `CmdChangeCoverColor` changes the cover color.

- `CmdCopySelectionAsSingleParagraph` copies selected document text as one paragraph.
- `CmdTogglePdfSplit` toggles a second reading pane for the current document in the same tab, including CHM.

- `CmdToggleStackedSplit` toggles an independent lower reading pane within the current tab.
