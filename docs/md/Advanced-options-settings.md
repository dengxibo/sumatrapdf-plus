# Advanced options / settings

SumatraPDF has many [advanced settings](https://www.sumatrapdfreader.org/settings/settings) to customize look and behavior.

To open advanced settings file:

- `Settings` / `Options...` → **Advanced** → `Open Advanced Options File...`
- or with Command Palette: `Ctrl + K`, type `adv` to narrow down to command, press `Enter` to select `Advanced Options...` command

This opens a settings text file in default .txt editor. Make changes and save the file.

To reset to default settings, delete settings file. SumatraPDF will re-create it with default values.

Most settings take effect immediately after saving the settings file. Some settings (e.g. `UseTabs`) require closing and re-starting SumatraPDF.

Documentation for all settings is at [https://www.sumatrapdfreader.org/settings/settings](https://www.sumatrapdfreader.org/settings/settings)

Here are some things you can customize:

- [keyboard shortcuts](Customizing-keyboard-shortcuts.md)
- width of tab with `Tab Width`
- window background color with `FixedPageUI.BackgroundColor`
- color used to highlight text with `FixedPageUI.SelectionColor`
- control scrollbar mode with `FixedPageUI.Scrollbars` (values: `windows`, `smart`, `overlay`, `hidden`)

Advanced settings file also stores the history and state of opened files so that we can e.g. re-open on the page

## Settings

Below is an explanation of what the different settings mean and what their default values are.

If you add or remove lines with square brackets, **make sure to always add/remove square brackets in pairs**! Else you risk losing all the data following them.

```
; if true, we check once a day if an update is available
CheckForUpdates = true

; actual resolution of the main screen in DPI (if this value isn't positive, the
; system's UI setting is used) (introduced in version 2.5)
CustomScreenDPI = 0

; default layout of pages. valid values: automatic, single page, facing, book
; view, continuous, continuous facing, continuous book view
DefaultDisplayMode = automatic

; default zoom. valid values: fit page, fit width, fit content or percent like
; 100%
DefaultZoom = fit page

; if true, we expose the SyncTeX inverse search command line in Settings ->
; Options
EnableTeXEnhancements = false

; if true, Esc key closes SumatraPDF
EscToExit = false

; if true, we show the full path to a file in the title bar (introduced in
; version 3.0)
FullPathInTitle = false

; pattern used to launch the LaTeX editor when doing inverse search
InverseSearchCmdLine =

; when restoring session, delay loading of documents until their tab is selected
; (introduced in version 3.6)
LazyLoading = false

; background color of the non-document windows, traditionally yellow
MainWindowBackground = #80fff200

; if true, doesn't open Home tab
NoHomeTab = false

; if true implements pre-3.6 behavior of showing opened files by frequently used
; count. If false, shows most recently opened first
HomePageSortByFrequentlyRead = false

; Valid values: thumbnails, list (introduced in version 3.7)
HomePageViewMode = thumbnails

; preferred home page thumbnail width in pixels; layout grows or shrinks
; slightly so the grid fills the window. List view is unchanged. Valid range:
; 160-280 (introduced in version 3.7)
HomePageThumbnailDx = 212

; if true, a document will be reloaded automatically whenever it's changed
; (currently doesn't work for documents shown in the ebook UI) (introduced in
; version 2.5)
ReloadModifiedDocuments = true

; if true, we remember which files we opened and their display settings
RememberOpenedFiles = true

; if true, we store display settings for each document separately (i.e.
; everything after UseDefaultState in FileStates)
RememberStatePerDocument = true

; if true and SessionData isn't empty, that session will be restored at startup
RestoreSession = true

; if true, we'll always open files using existing SumatraPDF process
ReuseInstance = true

; if false, the menu bar will be hidden (use F9 to toggle, persisted across
; sessions) (introduced in version 2.5)
ShowMenubar = true

; if true, show the menu bar when using tabs (useTabs = true) (introduced in
; version 3.7)
ShowMenubarWithTabs = false

; if true, we show tips on the home page (introduced in version 3.7)
ShowTips = false

; up to 13 custom colors for the background color picker, separated by space
; (e.g. '#ff0000 #00ff00 #0000ff') (introduced in version 3.7)
CustomColors =

; if true, we show the toolbar at the top of the window
ShowToolbar = true

; if true, show rectangle/ellipse/line/ink quick annotation buttons on the
; toolbar (introduced in version 3.8)
ShowAnnotToolbarButtons = true

; if true, show ebook font buttons on the toolbar
ShowEbookToolbarButtons = true

; if true, show display tool buttons on the toolbar
ShowDisplayToolbarButtons = true

; if true, show OCR and read-aloud buttons on the toolbar
ShowReadingToolbarButtons = true

; if true, Ctrl+F opens the detailed search window; the toolbar search box is
; always shown (introduced in version 3.7)
SearchUIFloating = false

; directory containing SumatraDict.* dictionary files. If empty, {exedir}/dict
; is used (introduced in version 3.7)
OfflineDictionaryPath =

; if true, double-clicking a word looks it up in the offline dictionary
; (introduced in version 3.7)
EnableDoubleClickWordLookup = true

; if true, automatically OCR scanned pages with little or no text so they can be
; selected and searched. Models live in {exedir}/ocr/ (introduced in version
; 3.8)
AutoOcrScanPages = true

; if true, overwrite the current PDF after Recognize All Scanned Pages and after
; extracting bookmarks (introduced in version 3.8)
OcrAutoSave = false

; if true, straighten slightly tilted scan pages before OCR (and when running
; Deskew All Scanned Pages heuristics) (introduced in version 3.8)
OcrDeskew = true

; Valid values: fast, accurate (introduced in version 3.8)
OcrFullDocumentMode = fast

; merge copied document text into one paragraph by default
CopySelectionAsSingleParagraph = false

; if true, delete the current page or selected thumbnail pages without a
; confirmation prompt
SkipDeletePageConfirm = false

; Valid values: conservative, standard, detailed (introduced in version 3.8)
ExtractPdfTocMode = standard

; Valid values: doubao, deepseek, chatgpt (introduced in version 3.7)
AiChatProvider = doubao

; AI table of contents API base URL
AiTocApiBaseUrl = 

; AI table of contents API key
AiTocApiKey = 

; AI table of contents model
AiTocApiModel = 

; saved AI table of contents API profiles (JSON)
AiTocApiProfiles = 

; default chat API profile; -1 inherits the general AI API
AiChatApiProfile = -1

; default chat model; empty inherits the selected API model
AiChatModel = 

; maximum simultaneous AI table of contents requests (1-8)
AiTocApiConcurrency = 4

; last chosen body TOC AI method: api/web; empty asks on first use
AiTocBodyProvider = 

; deprecated: use AiChatProvider instead; if true and AiChatProvider is not in
; settings, migrates to deepseek (introduced in version 3.7)
AiChatUseDeepSeekInsteadOfDoubao = false

; if false, hide Ask AI (online chat) in the selection toolbar, context menu,
; and command palette (introduced in version 3.7)
EnableAskAI = true

; if false, hide Translate in the selection toolbar, context menu, and command
; palette (introduced in version 3.7)
EnableInlineTranslate = true

; Volcengine Translate access key (Access Key ID); stored DPAPI-protected when
; possible (introduced in version 3.7)
TranslateVolcAccessKey = 

; Volcengine Translate secret key; stored DPAPI-protected when possible
; (introduced in version 3.7)
TranslateVolcSecretKey = 

; inline translate target language: auto (UI language, flip when source
; matches), ui, or a language code (zh, zh-Hant, en, ja, ko, fr, de, es, ru,
; ...) (introduced in version 3.7)
TranslateTargetMode = auto

; if true, we show the Favorites sidebar
ShowFavorites = false

; if true, we show table of contents (Bookmarks) sidebar if it's present in the
; document
ShowToc = true

; if true we draw a blue border around links in the document (introduced in
; version 3.6)
ShowLinks = false

; if true, we show a list of frequently read documents when no document is
; loaded
ShowStartPage = true

; width of favorites/bookmarks sidebar (if shown)
SidebarDx = 0

; scrollbar mode: windows (standard self-drawn scrollbars), smart (auto-hiding
; self-drawn scrollbars), hidden (no scrollbars); legacy overlay is treated as
; windows (introduced in version 3.7)
Scrollbars = windows

; if true, we show scrollbar in single page mode (introduced in version 3.6)
ScrollbarInSinglePage = true

; if true, implements smooth scrolling (introduced in version 3.6)
SmoothScroll = true

; vertical lines per mouse wheel notch: 0 follows Windows, 1-100 overrides it;
; invalid values follow Windows
WheelScrollLines = 0

; if true, mouse wheel scrolling is faster when mouse is over a scrollbar
; (introduced in version 3.6)
FastScrollOverScrollbar = true

; if true, prevents the screen from turning off when in fullscreen or
; presentation mode
PreventSleepInFullscreen = true

; main toolbar in fullscreen (not presentation): Always (reserve space),
; AutoHide (overlay), or Never (introduced in version 3.7)
FullscreenToolbarMode = AutoHide

; maximum width of a single tab
TabWidth = 300

; font size for the tab bar. 0 means use UIFontSize / Windows default
; (introduced in version 3.8)
TabFontSize = 0

; height of the tab bar in DIPs. 0 means automatic from font size (default ~24)
; (introduced in version 3.8)
TabBarHeight = 0

; Light-Warm color intensity from 0 to 100; 20 is the default warm yellow
LightWarmIntensity = 20

; internal version of the Light-Warm intensity scale
LightWarmIntensityScale = 2

; Light-Warm interface and paper brightness from 65 to 100
LightWarmBrightness = 100

; base color for the custom light theme, stored as a Windows COLORREF
LightCustomColor = 12949088

; Valid themes: Light-Warm, Light-White, Light-Paper, Light-Green, Light-Mist,
; System, Dark-Dracula, Dark-Black (introduced in version 3.5)
Theme = 

; Valid dark themes: Dark-Dracula, Dark-Black (introduced in version 3.7)
LastDarkTheme = Dark-Dracula

; Valid light themes: Light-Warm, Light-White, Light-Paper, Light-Green,
; Light-Mist (introduced in version 3.7)
LastLightTheme = Light-Warm

; Valid values: original, theme. Legacy aliases smart, auto, black, light are
; still accepted on load. (introduced in version 3.7)
DocumentColorMode = theme

; Valid values: auto (classify each image), original (draw image pixels
; unchanged), simple (map white paper to the theme background and black ink to
; the theme text), tone (shift image colors toward the theme). Ignored for
; Original document color mode and for light themes. (introduced in version 3.7)
DocumentImageDarkStrategy = auto

; if both favorites and bookmarks parts of sidebar are visible, this is the
; height of bookmarks (table of contents) part
TocDy = 0

; height of toolbar (introduced in version 3.4)
ToolbarSize = 18

; font name for bookmarks and favorites tree views. automatic means Windows
; default
TreeFontName = automatic

; font size for bookmarks and favorites tree views. 0 means Windows default
; (introduced in version 3.3)
TreeFontSize = 0

; if true, bookmark and favorites tree labels wrap to multiple lines; if false,
; single line with ellipsis and full text in tooltip on hover (introduced in
; version 3.7)
TreeWrapLabels = false

; over-ride application font size. 0 means Windows default (introduced in
; version 3.6)
UIFontSize = 0

; if true, disables anti-aliasing for rendering PDF documents (introduced in
; version 3.6)
DisableAntiAlias = false

; CAD/engineering PDF line display: off, auto (detect), or on
EngineeringDrawingEnhance = auto

; if true, we use Windows system colors for background/text color. Over-rides
; other settings
UseSysColors = false

; if true, documents are opened in tabs instead of new windows (introduced in
; version 3.0)
UseTabs = true

; if true, Ctrl+Tab and Ctrl+Shift+Tab show the tab switcher in most recently
; used order instead of tab-strip order
TabsMru = false

; maximum number of documents open in one window. 0 means no limit. When opening
; another document would exceed this, the leftmost document tab is closed
MaxOpenDocuments = 0

; sequence of zoom levels when zooming in/out; all values must lie between 8.33
; and 6400
ZoomLevels = 

; zoom step size in percents relative to the current zoom level. if zero or
; negative, the values from ZoomLevels are used instead
ZoomIncrement = 0

; customization options for PDF, XPS, DjVu and PostScript UI
FixedPageUI [
    ; color value with which black (text) will be substituted
    TextColor = #000000

    ; color value with which white (background) will be substituted
    BackgroundColor = #ffffff

    ; color value for the text selection rectangle. Use an #aarrggbb value to
    ; control opacity: a smaller alpha (e.g. #40ffff00) makes the selection more
    ; transparent so the selected text stays crisp; #rrggbb uses the default
    ; opacity (introduced in version 2.4)
    SelectionColor = #99c1da

    ; height of native text selection, find, read-aloud, and new highlights
    ; relative to the glyph band; 0.5-1.5, default 1.0; OCR uses
    ; OcrSelectionHeightRatio
    SelectionHeightRatio = 1

    ; height of OCR selection, find, read-aloud, and new highlights relative to
    ; the glyph band; 0.5-1.5, default 1.35; applies to cached OCR and scanned
    ; PDFs with hidden text
    OcrSelectionHeightRatio = 1.35

    ; top, right, bottom and left margin (in that order) between window and
    ; document
    WindowMargin = 2 4 2 4

    ; horizontal and vertical distance between two pages in facing and book view
    ; modes
    PageSpacing = 4 4

    ; colors to use for the gradient from top to bottom (stops will be inserted
    ; at regular intervals throughout the document); currently only up to three
    ; colors are supported; the idea behind this experimental feature is that
    ; the background might allow to subconsciously determine reading progress;
    ; suggested values: #2828aa #28aa28 #aa2828
    GradientColors =

    ; if true, TextColor and BackgroundColor of the document will be swapped
    InvertColors = false

    ; if given, sets the canvas background color for PDF files (introduced in
    ; version 3.7)
    WindowBgCol = 

    ; color used to highlight the current search match on the page (introduced
    ; in version 3.7.15)
    FindMatchColor = #ffff00

    ; if true, join Calibre-style split photos: paint the clipped-off strip onto
    ; the keeper page and hide the redundant thin-strip page (introduced in
    ; version 3.7)
    JoinSplitPdfImages = true
]

; customization options for eBookUI
EBookUI [
    ; legacy ebook body font size in points; 0 uses built-in default; 8-32
    ; forces this size for other reflow documents
    FontSize = 0

    ; default ebook font size in CSS pixels for all views, 8-32, 0 uses 16
    DefaultFontSize = 0

    ; legacy single-page font size, migrated to DefaultFontSize
    SinglePageFontSize = 0

    ; legacy facing-view font size, migrated to DefaultFontSize
    FacingFontSize = 0

    ; open new ebooks (EPUB, MOBI/AZW, FB2, PalmDoc, and TXT) in continuous
    ; facing view; false uses the global default layout
    OpenEpubInContinuousFacing = true

    ; default EPUB paragraph spacing preset (0-3)
    DefaultEpubParagraphSpacing = 0

    ; default EPUB line spacing preset (0-3)
    DefaultEpubLineSpacing = 0

    ; default EPUB first-line indent preset (0-2)
    DefaultEpubFirstLineIndent = 0

    ; default EPUB alignment preset (0-2)
    DefaultEpubTextAlignment = 0

    ; default Latin/serif body font for reflowable ebooks (EPUB, MOBI). Empty
    ; uses Literata (introduced in version 3.7.21)
    FontFamily = Literata

    ; default CJK body font for reflowable ebooks. Empty uses Source Han Serif
    ; SC (introduced in version 3.7.21)
    CjkFontFamily = Source Han Serif SC

    ; optional override: bundled CJK font file in fonts\ when auto-detect by
    ; CjkFontFamily fails (introduced in version 3.7.21)
    CjkFontFile =

    ; if true, the reader Latin and CJK fonts replace the book font on
    ; paragraphs, lists and table cells for every ebook type. Headings and
    ; separately styled notes keep the book's font. false uses the reader fonts
    ; only as a fallback (introduced in version 3.7.154)
    OverrideBookFont = false

    ; page width for flowed ebooks. 0 uses the built-in book page
    LayoutDx = 0

    ; page height for flowed ebooks. 0 uses the built-in book page
    LayoutDy = 0

    ; if true, we ignore ebook's CSS
    IgnoreDocumentCSS = false

    ; custom CSS. Might need to set IgnoreDocumentCSS = true
    CustomCSS =

    ; if true, large reflowable EPUBs count chapters in the background for
    ; faster first paint
    EpubProgressiveLoad = true

    ; if true, emit structured EPUB performance events as JSON lines in the log
    EpubPerfLog = false

    ; if given, sets the canvas background color for ebook documents (epub, mobi
    ; etc.) (introduced in version 3.7)
    WindowBgCol = 
]

; customization options for Comic Book UI
ComicBookUI [
    ; top, right, bottom and left margin (in that order) between window and
    ; document
    WindowMargin = 0 0 0 0

    ; horizontal and vertical distance between two pages in facing and book view
    ; modes
    PageSpacing = 4 4

    ; if true, default to displaying Comic Book files in manga mode (from right
    ; to left if showing 2 pages at a time)
    CbxMangaMode = false

    ; if given, sets the canvas background color for comic book files. empty
    ; follows the current theme (introduced in version 3.7)
    WindowBgCol = 
]

; customization options for image files UI
ImageUI [
    ; if given, sets the canvas background color for image files. empty follows
    ; the current theme (introduced in version 3.7)
    WindowBgCol = 

    ; default zoom for image files. valid values: fit page, fit width, fit
    ; content, shrink to fit or percent like 100% (introduced in version 3.7)
    DefaultZoom = shrink to fit
]

; open exported images after saving
ImageOpenAfterSave = false

; open the output subfolder after all PDF pages are exported successfully
PageImagesOpenFolderAfterExport = true

; last successful image export folder; falls back to the default if unavailable
ImageSaveFolder =

; customization options for CHM UI. If UseFixedPageUI is true, FixedPageUI
; settings apply instead
ChmUI [
    ; if true, the UI used for PDF documents will be used for CHM documents as
    ; well
    UseFixedPageUI = false
]

; default values for annotations in PDF documents (introduced in version 3.3)
Annotations [
    ; highlight annotation color
    HighlightColor = #ffff00

    ; underline annotation color
    UnderlineColor = #00ff00

    ; squiggly annotation color (introduced in version 3.5)
    SquigglyColor = #ff00ff

    ; strike out annotation color (introduced in version 3.5)
    StrikeOutColor = #ff0000

    ; text color of free text annotation (introduced in version 3.5)
    FreeTextColor = #3f3a36

    ; background color of free text annotation (introduced in version 3.6)
    FreeTextBackgroundColor = #f4efe6

    ; opacity of free text annotation in percent (0-100); 0 - fully transparent
    ; (invisible), 50 - half transparent, 100 - fully opaque (introduced in
    ; version 3.6)
    FreeTextOpacity = 100

    ; size of free text annotation (introduced in version 3.5)
    FreeTextSize = 14

    ; width of free text annotation border (introduced in version 3.5)
    FreeTextBorderWidth = 0

    ; text icon annotation color
    TextIconColor = 

    ; type of text annotation icon: comment, caret, help, insert, key, new
    ; paragraph, note, paragraph. If not set: comment.
    TextIconType = 

    ; default author for created annotations, use (none) to not add an author at
    ; all. If not set will use Windows user name (introduced in version 3.4)
    DefaultAuthor = 

    ; if true, a small toolbar with annotation actions (highlight, underline
    ; etc.) and Ask AI pops up after selecting text in PDF documents that
    ; support annotations. Set to false to disable it (introduced in version
    ; 3.7)
    SelectionToolbar = true

    ; font for new free text. A Windows family name, or Helv, Cour, TiRo
    FreeTextFont = Microsoft YaHei UI

    ; remembered free-text box width in PDF points; 0 keeps the engine default
    FreeTextWidth = 0

    ; remembered free-text box height in PDF points; 0 keeps the engine default
    FreeTextHeight = 0

    ; up to three recently chosen free text fonts, newest first, separated by |
    FreeTextRecentFonts = 

    ; last drawn style of each annotation type, used the next time that type is
    ; drawn
    LastDrawStyle = 

    ; selection toolbar buttons and their order, as |-separated command names.
    ; Only the selection-toolbar commands are kept. An empty value shows no
    ; buttons after text selection. The default order is Copy, Look Up,
    ; Translate, Ask AI, Read Aloud, Highlight, Underline, Squiggly, Strike Out,
    ; Cover
    SelectionToolbarButtons = CmdCopySelection|CmdLookupSelection|CmdTranslateSelection|CmdAnalyzeSelectionWithDoubao|CmdReadAloudSelection|CmdCreateAnnotHighlight|CmdCreateAnnotUnderline|CmdCreateAnnotSquiggly|CmdCreateAnnotStrikeOut|CmdCreateCover
]

; list of additional external viewers for various file types. See docs for more information (https://www.sumatrapdfreader.org/docs/Customize-external-viewers)
ExternalViewers [
  [
    ; command line with which to call the external viewer, may contain %p for
    ; page number and "%1" for the file name (add quotation marks around paths
    ; containing spaces)
    CommandLine =

    ; name of the external viewer to be shown in the menu (implied by
    ; CommandLine if missing)
    Name =

    ; optional filter for which file types the menu item is to be shown;
    ; separate multiple entries using ';' and don't include any spaces (e.g.
    ; *.pdf;*.xps for all PDF and XPS documents)
    Filter =

    ; optional: keyboard shortcut e.g. Alt + 7 (introduced in version 3.6)
    Key =

    ; if given, shows in toolbar (introduced in version 3.7)
    ToolbarText =
  ]
]

; customization options for how we show forward search results (used from LaTeX
; editors)
ForwardSearch [
    ; when set to a positive value, the forward search highlight style will be
    ; changed to a rectangle at the left of the page (with the indicated amount
    ; of margin from the page margin)
    HighlightOffset = 0

    ; width of the highlight rectangle (if HighlightOffset is > 0)
    HighlightWidth = 15

    ; color used for the forward search highlight
    HighlightColor = #6581ff

    ; if true, highlight remains visible until the next mouse click (instead of
    ; fading away immediately)
    HighlightPermanent = false
]

; these override the default settings in the Print dialog
PrinterDefaults [
    ; default value for scaling (shrink, fit, none)
    PrintScale = shrink
]

; options for fullscreen mode (introduced in version 3.7)
Fullscreen [
    ; if true, show the toolbar in fullscreen mode
    ShowToolbar = false

    ; if true, show the menu bar in fullscreen mode
    ShowMenubar = false
]

; list of handlers for selected text, shown in context menu when text selection
; is active. See docs for more information (https://www.sumatrapdfreader.org/docs/Customize-search-translation-services)
SelectionHandlers [
  [
    ; url to invoke for the selection. ${selection} will be replaced with
    ; current selection and ${userlang} with language code for current UI (e.g.
    ; 'de' for German)
    URL =

    ; name shown in context menu
    Name =

    ; keyboard shortcut (introduced in version 3.6)
    Key =
  ]
]

; custom keyboard shortcuts
Shortcuts [
  [
    ; command
    Cmd = 

    ; keyboard shortcut (e.g. Ctrl-Alt-F)
    Key = 

    ; name shown in command palette (introduced in version 3.6)
    Name =

    ; if given, shows in toolbar (introduced in version 3.6)
    ToolbarText =
  ]
]

; color themes (introduced in version 3.6)
Themes [
  [
    ; name of the theme
    Name = 

    ; text color
    TextColor = 

    ; background color
    BackgroundColor = 

    ; control background color
    ControlBackgroundColor = 

    ; link color
    LinkColor = 

    ; should we colorize Windows controls and window areas
    ColorizeControls = false
  ]
]

; saved groups of tabs (introduced in version 3.7)
TabGroups [
  [
    ; name of the tab group
    Name = 

    ; files in the tab group
    TabFiles [
      [
        ; file path
        Path = 
      ]
    ]
  ]
]

; remembered Windows voice for Read Aloud (introduced in version 3.7)
ReadAloudSystemVoiceId =

; remembered downloaded voice for Read Aloud (introduced in version 3.7)
ReadAloudOfflineVoiceId =

; remembered Edge online voice for Read Aloud (introduced in version 3.7)
ReadAloudEdgeVoiceId =

; DPAPI encrypted configuration for Azure and JoyInside speech (introduced in
; version 3.7)
ReadAloudOnlineSpeechConfig =

; voice id for Read Aloud text-to-speech; empty or unset means system default.
; Voice ids match those used internally by the Read Aloud Voice menu (WinRT
; voice id or SAPI token id) (introduced in version 3.7)
ReadAloudVoiceId =

; legacy single speaking rate; kept for migration, prefer
; ReadAloudSpeakingRateZh/En (introduced in version 3.7)
ReadAloudSpeakingRate = 1

; speaking rate for Chinese text in Read Aloud; 1.0 is normal speed (introduced
; in version 3.7)
ReadAloudSpeakingRateZh = 1

; speaking rate for English text in Read Aloud; 1.0 is normal speed (introduced
; in version 3.7)
ReadAloudSpeakingRateEn = 1

; voice id of the Chinese voice used by local smart bilingual Read Aloud; empty
; or unset means auto-pick best local Chinese voice (introduced in version 3.7)
ReadAloudSmartVoiceZh =

; voice id of the English voice used by local smart bilingual Read Aloud; empty
; or unset means auto-pick best local English voice (introduced in version 3.7)
ReadAloudSmartVoiceEn =

; voice id of the Chinese voice used by online smart bilingual Read Aloud; empty
; or unset means auto-pick best online Chinese voice (introduced in version 3.7)
ReadAloudSmartOnlineVoiceZh =

; voice id of the English voice used by online smart bilingual Read Aloud; empty
; or unset means auto-pick best online English voice (introduced in version 3.7)
ReadAloudSmartOnlineVoiceEn =

; voice id used by online multilingual Read Aloud; empty or unset means
; auto-pick the first multilingual voice (introduced in version 3.7)
ReadAloudMultilingualVoice =

; color used to highlight the text being read aloud (text-to-speech and EPUB 3
; narration) (introduced in version 3.7)
ReadAloudHighlightColor = #ffff00

; if true, the view scrolls to keep the text being read aloud visible
; (introduced in version 3.7)
ReadAloudAutoFollow = true

; read-aloud playback volume from 0 to 1; does not change the system volume
; (introduced in version 3.7)
ReadAloudVolume = 1

; if true, EPUB 3 books with media overlays are read aloud with the publisher's
; recorded narration instead of text-to-speech (introduced in version 3.7)
NarrationUseBookAudio = true

; if true, EPUB 3 narration highlights the current phrase with the book's own
; media:active-class color when it defines one (introduced in version 3.7)
NarrationUseBookHighlightColor = true

; playback speed of EPUB 3 narration audio; 1.0 is normal speed (introduced in
; version 3.7)
NarrationSpeed = 1

; if true, the toolbar page box shows the PDF page label. Documents whose labels
; do not differ from physical page numbers still show the physical page. The
; page box right-click menu switches this (introduced in version 3.7)
UseDocumentPageLabels = false

; a whitespace separated list of passwords to try when opening a password
; protected document (passwords containing spaces must be quoted) (introduced in
; version 2.4)
DefaultPasswords =

; ISO code (langs.html) of the current UI language
UiLanguage =

; version for which the update prompt is temporarily snoozed
VersionToSkip =

; default state of the window. 1 is normal, 2 is maximized, 3 is fullscreen, 4
; is minimized
WindowState = 1

; default position (x, y) and size (width, height) of the window
WindowPos = 0 0 0 0

; position/size of the floating find window (see SearchUIFloating)
SearchUIWindowPos = 0 0 0 0

; information about opened files (in most recently used order)
FileStates [
  [
    ; path of the document
    FilePath =

    ; Values which are persisted for bookmarks/favorites
    Favorites [
      [
        ; name of this favorite as shown in the menu
        Name =

        ; number of the bookmarked page
        PageNo = 0

        ; label for this page (only present if logical and physical page numbers
        ; are not the same)
        PageLabel =

        ; sequence number assigned when this favorite was added. Lower numbers
        ; sort first in the added-order view
        AddedSeq = 0
      ]
    ]

    ; a document can be "pinned" to the Frequently Read list so that it isn't
    ; displaced by recently opened documents
    IsPinned = false

    ; if true, the file is considered missing and won't be shown in any list
    IsMissing = false

    ; number of times this document has been opened recently
    OpenCount = 0

    ; data required to open a password protected document without having to ask
    ; for the password again
    DecryptionKey =

    ; if true, we use global defaults when opening this file (instead of the
    ; values below)
    UseDefaultState = false

    ; layout of pages. valid values: automatic, single page, facing, book view,
    ; continuous, continuous facing, continuous book view
    DisplayMode = automatic

    ; how far this document has been scrolled (in x and y direction)
    ScrollPos = 0 0

    ; number of the last read page
    PageNo = 1

    ; zoom (in %) or one of those values: fit page, fit width, fit content
    Zoom = fit page

    ; how far pages have been rotated as a multiple of 90 degrees
    Rotation = 0

    ; state of the window. 1 is normal, 2 is maximized, 3 is fullscreen, 4 is
    ; minimized
    WindowState = 0

    ; default position (can be on any monitor)
    WindowPos = 0 0 0 0

    ; if true, we show table of contents (Bookmarks) sidebar if it's present in
    ; the document
    ShowToc = true

    ; which sidebar view was showing for this document: bookmarks, thumbnails,
    ; or favorites
    SidebarView = bookmarks

    ; sidebar visibility was set manually for this file
    SidebarVisibilityManual = false

    ; width of the left sidebar panel containing the table of contents
    SidebarDx = 0

    ; ebook font size in CSS pixels for this file, 0 inherits the reading
    ; options default
    EbookFontSize = 0

    ; legacy single-page font size for this file, migrated to EbookFontSize
    EbookSinglePageFontSize = 0

    ; legacy facing-view font size for this file, migrated to EbookFontSize
    EbookFacingFontSize = 0

    ; per-book EPUB paragraph spacing preset
    EpubParagraphSpacing = 0

    ; per-book EPUB line spacing preset
    EpubLineSpacing = 0

    ; per-book EPUB first-line indent preset
    EpubFirstLineIndent = 0

    ; per-book EPUB text alignment preset
    EpubTextAlignment = 0

    ; 0 follows saved layout settings, 1 enables enhanced layout, 2 uses
    ; original layout
    EpubParagraphLayoutMode = 0

    ; if true, the document is displayed right-to-left in facing and book view
    ; modes (only used for comic book documents)
    DisplayR2L = false

    ; if given, overrides the background color for this document (introduced in
    ; version 3.7)
    BgCol = 

    ; if given, overrides the tab color for this document (introduced in version
    ; 3.7)
    TabCol = 

    ; page display brightness for this document (-100..100). 0 means no change
    ; (introduced in version 3.8)
    DisplayFilterBrightness = 0

    ; page display contrast for this document (-100..100). 0 means no change
    ; (introduced in version 3.8)
    DisplayFilterContrast = 0

    ; page display sharpness for this document (0..100). 0 means off (introduced
    ; in version 3.8)
    DisplayFilterSharpness = 0

    ; page display enhancement mode for this document (0=off, 4=auto
    ; Mild/Strong; 1/2/3 migrate to auto) (introduced in version 3.8)
    DisplayFilterMode = 0

    ; page display enhancement strength for this document (0=standard, 1=light,
    ; 2=strong). Kept when enhancement is off (introduced in version 3.8)
    DisplayFilterStrength = 0

    ; toolbar auto OCR for this document. Never inferred from a missing text
    ; layer; the user turns it on per file (introduced in version 3.8)
    AutoOcrOn = false

    ; data required to restore the last read page in the ebook UI
    ReparseIdx = 0

    ; data required to determine which parts of the table of contents have been
    ; expanded
    TocState =
  ]
]

; state of the last session, usage depends on RestoreSession (introduced in
; version 3.1)
SessionData [
  [
    ; data required for restoring the view state of a single tab
    TabStates [
      [
        ; path of the document
        FilePath =

        ; same as FileStates -> DisplayMode
        DisplayMode = automatic

        ; number of the last read page
        PageNo = 1

        ; same as FileStates -> Zoom
        Zoom = fit page

        ; same as FileStates -> Rotation
        Rotation = 0

        ; how far this document has been scrolled (in x and y direction)
        ScrollPos = 0 0

        ; if true, the table of contents was shown when the document was closed
        ShowToc = true

        ; sidebar visibility was set manually for this tab
        SidebarVisibilityManual = false

        ; same as FileStates -> TocState
        TocState =
      ]
    ]

    ; index of the currently selected tab (1-based)
    TabIndex = 1

    ; same as FileState -> WindowState
    WindowState = 0

    ; default position (can be on any monitor)
    WindowPos = 0 0 0 0

    ; width of favorites/bookmarks sidebar (if shown)
    SidebarDx = 0
  ]
]

; data required for reloading documents after an auto-update (introduced in
; version 3.0)
ReopenOnce =

; data required to determine when SumatraPDF last checked for updates
TimeOfLastUpdateCheck = 0 0

; data required to defer the update prompt for VersionToSkip
TimeOfUpdateCheckSnooze = 0 0

; value required to determine recency for the OpenCount value in FileStates
OpenCountWeek = 0

; position of the document properties window
PropWinPos = 0 0
```

## Syntax for color values

The syntax for colors is: `#rrggbb` or `#aarrggbb`.

The components are hex values (ranging from 00 to FF) and stand for:
- `aa` : alpha (transparency). ff is fully transparent, 0 is not transparent, and 7f is 50% transparent
- `rr` : red component
- `gg` : green component
- `bb` : blue component

For example #ff0000 means red color. #7fff0000 is half-transparent red.

